#include "lsp_server.h"
#include <cstdlib>
#include <sstream>

namespace nbuLSP {

LspServer::LspServer(std::istream& in, std::ostream& out) : in_(in), out_(out) {}

void LspServer::sendMessage(const Json& msg) {
    std::string body = msg.dump();
    out_ << "Content-Length: " << body.size() << "\r\n\r\n" << body;
    out_.flush();
}

void LspServer::sendResponse(const Json& id, const Json& result) {
    Json resp = Json::object();
    resp["jsonrpc"] = "2.0";
    resp["id"] = id;
    resp["result"] = result;
    sendMessage(resp);
}

void LspServer::sendError(const Json& id, int code, const std::string& message) {
    Json err = Json::object();
    err["code"] = code;
    err["message"] = message;
    Json resp = Json::object();
    resp["jsonrpc"] = "2.0";
    resp["id"] = id;
    resp["error"] = std::move(err);
    sendMessage(resp);
}

void LspServer::sendNotification(const std::string& method, const Json& params) {
    Json notif = Json::object();
    notif["jsonrpc"] = "2.0";
    notif["method"] = method;
    notif["params"] = params;
    sendMessage(notif);
}

void LspServer::publishDiagnostics(const std::string& uri, const DocumentIndex& doc) {
    Json diags = Json::array();
    for (const auto& d : doc.diagnostics) {
        Json item = Json::object();
        item["range"] = rangeToJson(d.range);
        item["severity"] = d.severity;
        item["source"] = "nbu-lsp";
        item["message"] = d.message;
        diags.push_back(std::move(item));
    }
    Json params = Json::object();
    params["uri"] = uri;
    params["diagnostics"] = std::move(diags);
    sendNotification("textDocument/publishDiagnostics", params);
}

bool LspServer::handleMessage(const std::string& rawJson) {
    Json msg;
    try {
        msg = Json::parse(rawJson);
    } catch (const std::exception&) {
        return true;
    }

    const std::string method = msg["method"].asString();
    const bool hasId = msg.contains("id");
    const Json id = msg["id"];
    const Json& params = msg["params"];

    if (method == "initialize") {
        Json caps = Json::object();
        caps["textDocumentSync"] = 1; // Full
        caps["definitionProvider"] = true;
        caps["referencesProvider"] = true;
        caps["hoverProvider"] = true;
        caps["inlayHintProvider"] = true;
        caps["documentSymbolProvider"] = true;

        Json renameOpts = Json::object();
        renameOpts["prepareProvider"] = true;
        caps["renameProvider"] = std::move(renameOpts);

        Json compOpts = Json::object();
        Json triggers = Json::array();
        triggers.push_back(".");
        triggers.push_back(":");
        compOpts["triggerCharacters"] = std::move(triggers);
        caps["completionProvider"] = std::move(compOpts);

        Json serverInfo = Json::object();
        serverInfo["name"] = "nbu-lsp";
        serverInfo["version"] = "0.1.0";

        Json res = Json::object();
        res["capabilities"] = std::move(caps);
        res["serverInfo"] = std::move(serverInfo);
        sendResponse(id, res);
        return true;
    }

    if (method == "initialized") {
        return true;
    }

    if (method == "shutdown") {
        shutdownRequested_ = true;
        if (hasId) sendResponse(id, Json(nullptr));
        return true;
    }

    if (method == "exit") {
        exitRequested_ = true;
        return false;
    }

    if (method == "textDocument/didOpen") {
        const auto& td = params["textDocument"];
        std::string uri = td["uri"].asString();
        std::string text = td["text"].asString();
        auto idx = DocumentIndex::analyze(uri, text);
        publishDiagnostics(uri, idx);
        documents_[uri] = std::move(idx);
        return true;
    }

    if (method == "textDocument/didChange") {
        std::string uri = params["textDocument"]["uri"].asString();
        const auto& changes = params["contentChanges"].asArray();
        if (!changes.empty()) {
            std::string text = changes.back()["text"].asString();
            auto idx = DocumentIndex::analyze(uri, text);
            publishDiagnostics(uri, idx);
            documents_[uri] = std::move(idx);
        }
        return true;
    }

    if (method == "textDocument/didClose") {
        std::string uri = params["textDocument"]["uri"].asString();
        documents_.erase(uri);
        return true;
    }

    auto getDocAndPos = [&](std::string& uriOut, Position& posOut) -> const DocumentIndex* {
        uriOut = params["textDocument"]["uri"].asString();
        posOut.line = static_cast<int>(params["position"]["line"].asInt());
        posOut.character = static_cast<int>(params["position"]["character"].asInt());
        auto it = documents_.find(uriOut);
        return it != documents_.end() ? &it->second : nullptr;
    };

    if (method == "textDocument/definition") {
        std::string uri;
        Position pos;
        const auto* doc = getDocAndPos(uri, pos);
        if (!doc) {
            sendResponse(id, Json(nullptr));
            return true;
        }
        const SymbolDef* sym = doc->findSymbolAt(pos);
        if (!sym) {
            sendResponse(id, Json(nullptr));
            return true;
        }
        Json loc = Json::object();
        loc["uri"] = uri;
        loc["range"] = rangeToJson(sym->defRange);
        sendResponse(id, loc);
        return true;
    }

    if (method == "textDocument/references") {
        std::string uri;
        Position pos;
        const auto* doc = getDocAndPos(uri, pos);
        if (!doc) {
            sendResponse(id, Json::array());
            return true;
        }
        bool includeDecl = params["context"]["includeDeclaration"].asBool(true);
        auto ranges = doc->findReferencesAt(pos, includeDecl);
        Json arr = Json::array();
        for (const auto& r : ranges) {
            Json loc = Json::object();
            loc["uri"] = uri;
            loc["range"] = rangeToJson(r);
            arr.push_back(std::move(loc));
        }
        sendResponse(id, arr);
        return true;
    }

    if (method == "textDocument/hover") {
        std::string uri;
        Position pos;
        const auto* doc = getDocAndPos(uri, pos);
        sendResponse(id, doc ? doc->getHover(pos) : Json(nullptr));
        return true;
    }

    if (method == "textDocument/inlayHint") {
        std::string uri = params["textDocument"]["uri"].asString();
        auto it = documents_.find(uri);
        if (it == documents_.end()) {
            sendResponse(id, Json::array());
            return true;
        }
        Range range;
        range.start.line = static_cast<int>(params["range"]["start"]["line"].asInt());
        range.start.character = static_cast<int>(params["range"]["start"]["character"].asInt());
        range.end.line = static_cast<int>(params["range"]["end"]["line"].asInt());
        range.end.character = static_cast<int>(params["range"]["end"]["character"].asInt());
        sendResponse(id, it->second.getInlayHints(range));
        return true;
    }

    if (method == "textDocument/completion") {
        std::string uri;
        Position pos;
        const auto* doc = getDocAndPos(uri, pos);
        sendResponse(id, doc ? doc->getCompletion(pos) : Json::array());
        return true;
    }

    if (method == "textDocument/documentSymbol") {
        std::string uri = params["textDocument"]["uri"].asString();
        auto it = documents_.find(uri);
        sendResponse(id, it != documents_.end() ? it->second.getDocumentSymbols() : Json::array());
        return true;
    }

    if (method == "textDocument/prepareRename") {
        std::string uri;
        Position pos;
        const auto* doc = getDocAndPos(uri, pos);
        sendResponse(id, doc ? doc->getPrepareRename(pos) : Json(nullptr));
        return true;
    }

    if (method == "textDocument/rename") {
        std::string uri;
        Position pos;
        const auto* doc = getDocAndPos(uri, pos);
        std::string newName = params["newName"].asString();
        sendResponse(id, doc ? doc->getRename(pos, newName) : Json(nullptr));
        return true;
    }

    if (hasId) {
        sendError(id, -32601, "Method not found: " + method);
    }
    return true;
}

int LspServer::run() {
    std::string line;
    while (std::getline(in_, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        size_t contentLength = 0;
        if (line.rfind("Content-Length:", 0) == 0) {
            contentLength = static_cast<size_t>(std::stoul(line.substr(15)));
        }
        // Read remaining headers until empty line
        while (std::getline(in_, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) break;
            if (line.rfind("Content-Length:", 0) == 0) {
                contentLength = static_cast<size_t>(std::stoul(line.substr(15)));
            }
        }
        if (contentLength == 0) continue;

        std::string body(contentLength, '\0');
        in_.read(&body[0], static_cast<std::streamsize>(contentLength));
        if (!in_) break;

        if (!handleMessage(body)) break;
    }
    return shutdownRequested_ ? 0 : 1;
}

} // namespace nbuLSP
