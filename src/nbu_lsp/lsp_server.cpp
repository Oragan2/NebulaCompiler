#include "lsp_server.h"
#include "json.h"
#include "nebula_index.h"
#include <cstdlib>
#include <exception>
#include <ios>
#include <istream>
#include <ostream>
#include <string>
#include <utility>

namespace nbuLSP {

LspServer::LspServer(std::istream& In, std::ostream& Out) : in_(In), out_(Out) {}

void LspServer::sendMessage(const Json& Msg) {
    std::string const Body = Msg.dump();
    out_ << "Content-Length: " << Body.size() << "\r\n\r\n" << Body;
    out_.flush();
}

void LspServer::sendResponse(const Json& Id, const Json& Result) {
    Json Resp = Json::object();
    Resp["jsonrpc"] = "2.0";
    Resp["id"] = Id;
    Resp["result"] = Result;
    sendMessage(Resp);
}

void LspServer::sendError(const Json& Id, int Code, const std::string& Message) {
    Json Err = Json::object();
    Err["code"] = Code;
    Err["message"] = Message;
    Json Resp = Json::object();
    Resp["jsonrpc"] = "2.0";
    Resp["id"] = Id;
    Resp["error"] = std::move(Err);
    sendMessage(Resp);
}

void LspServer::sendNotification(const std::string& Method, const Json& Params) {
    Json Notif = Json::object();
    Notif["jsonrpc"] = "2.0";
    Notif["method"] = Method;
    Notif["params"] = Params;
    sendMessage(Notif);
}

void LspServer::publishDiagnostics(const std::string& Uri, const DocumentIndex& Doc) {
    Json Diags = Json::array();
    for (const auto& D : Doc.diagnostics) {
        Json Item = Json::object();
        Item["range"] = rangeToJson(D.range);
        Item["severity"] = D.severity;
        Item["source"] = "nbu-lsp";
        Item["message"] = D.message;
        Diags.push_back(std::move(Item));
    }
    Json Params = Json::object();
    Params["uri"] = Uri;
    Params["diagnostics"] = std::move(Diags);
    sendNotification("textDocument/publishDiagnostics", Params);
}

auto LspServer::handleMessage(const std::string& RawJson) -> bool {
    Json Msg;
    try {
        Msg = Json::parse(RawJson);
    } catch (const std::exception&) {
        return true;
    }

    const std::string Method = Msg["method"].asString();
    const bool HasId = Msg.contains("id");
    const Json Id = Msg["id"];
    const Json& Params = Msg["params"];

    if (Method == "initialize") {
        Json Caps = Json::object();
        Caps["textDocumentSync"] = 1; // Full
        Caps["definitionProvider"] = true;
        Caps["referencesProvider"] = true;
        Caps["hoverProvider"] = true;
        Caps["inlayHintProvider"] = true;
        Caps["documentSymbolProvider"] = true;

        Json RenameOpts = Json::object();
        RenameOpts["prepareProvider"] = true;
        Caps["renameProvider"] = std::move(RenameOpts);

        Json CompOpts = Json::object();
        Json Triggers = Json::array();
        Triggers.push_back(".");
        Triggers.push_back(":");
        CompOpts["triggerCharacters"] = std::move(Triggers);
        Caps["completionProvider"] = std::move(CompOpts);

        Json ServerInfo = Json::object();
        ServerInfo["name"] = "nbu-lsp";
        ServerInfo["version"] = "0.1.0";

        Json Res = Json::object();
        Res["capabilities"] = std::move(Caps);
        Res["serverInfo"] = std::move(ServerInfo);
        sendResponse(Id, Res);
        return true;
    }

    if (Method == "initialized") {
        return true;
    }

    if (Method == "shutdown") {
        shutdownRequested_ = true;
        if (HasId) { sendResponse(Id, Json(nullptr));
}
        return true;
    }

    if (Method == "exit") {
        exitRequested_ = true;
        return false;
    }

    if (Method == "textDocument/didOpen") {
        const auto& Td = Params["textDocument"];
        std::string const Uri = Td["uri"].asString();
        std::string const Text = Td["text"].asString();
        auto Idx = DocumentIndex::analyze(Uri, Text);
        publishDiagnostics(Uri, Idx);
        documents_[Uri] = std::move(Idx);
        return true;
    }

    if (Method == "textDocument/didChange") {
        std::string const Uri = Params["textDocument"]["uri"].asString();
        const auto& Changes = Params["contentChanges"].asArray();
        if (!Changes.empty()) {
            std::string const Text = Changes.back()["text"].asString();
            auto Idx = DocumentIndex::analyze(Uri, Text);
            publishDiagnostics(Uri, Idx);
            documents_[Uri] = std::move(Idx);
        }
        return true;
    }

    if (Method == "textDocument/didClose") {
        std::string const Uri = Params["textDocument"]["uri"].asString();
        documents_.erase(Uri);
        return true;
    }

    auto const GetDocAndPos = [&](std::string& UriOut, Position& PosOut) -> const DocumentIndex* {
        UriOut = Params["textDocument"]["uri"].asString();
        PosOut.line = static_cast<int>(Params["position"]["line"].asInt());
        PosOut.character = static_cast<int>(Params["position"]["character"].asInt());
        auto const It = documents_.find(UriOut);
        return It != documents_.end() ? &It->second : nullptr;
    };

    if (Method == "textDocument/definition") {
        std::string Uri;
        Position Pos;
        const auto* Doc = GetDocAndPos(Uri, Pos);
        if (!Doc) {
            sendResponse(Id, Json(nullptr));
            return true;
        }
        const SymbolDef* Sym = Doc->findSymbolAt(Pos);
        if (!Sym) {
            sendResponse(Id, Json(nullptr));
            return true;
        }
        Json Loc = Json::object();
        Loc["uri"] = Uri;
        Loc["range"] = rangeToJson(Sym->defRange);
        sendResponse(Id, Loc);
        return true;
    }

    if (Method == "textDocument/references") {
        std::string Uri;
        Position Pos;
        const auto* Doc = GetDocAndPos(Uri, Pos);
        if (!Doc) {
            sendResponse(Id, Json::array());
            return true;
        }
        bool const IncludeDecl = Params["context"]["includeDeclaration"].asBool(true);
        auto const Ranges = Doc->findReferencesAt(Pos, IncludeDecl);
        Json Arr = Json::array();
        for (const auto& R : Ranges) {
            Json Loc = Json::object();
            Loc["uri"] = Uri;
            Loc["range"] = rangeToJson(R);
            Arr.push_back(std::move(Loc));
        }
        sendResponse(Id, Arr);
        return true;
    }

    if (Method == "textDocument/hover") {
        std::string Uri;
        Position Pos;
        const auto* Doc = GetDocAndPos(Uri, Pos);
        sendResponse(Id, Doc ? Doc->getHover(Pos) : Json(nullptr));
        return true;
    }

    if (Method == "textDocument/inlayHint") {
        std::string const Uri = Params["textDocument"]["uri"].asString();
        auto const It = documents_.find(Uri);
        if (It == documents_.end()) {
            sendResponse(Id, Json::array());
            return true;
        }
        Range Range;
        Range.start.line = static_cast<int>(Params["range"]["start"]["line"].asInt());
        Range.start.character = static_cast<int>(Params["range"]["start"]["character"].asInt());
        Range.end.line = static_cast<int>(Params["range"]["end"]["line"].asInt());
        Range.end.character = static_cast<int>(Params["range"]["end"]["character"].asInt());
        sendResponse(Id, It->second.getInlayHints(Range));
        return true;
    }

    if (Method == "textDocument/completion") {
        std::string Uri;
        Position Pos;
        const auto* Doc = GetDocAndPos(Uri, Pos);
        sendResponse(Id, Doc ? Doc->getCompletion(Pos) : Json::array());
        return true;
    }

    if (Method == "textDocument/documentSymbol") {
        std::string const Uri = Params["textDocument"]["uri"].asString();
        auto const It = documents_.find(Uri);
        sendResponse(Id, It != documents_.end() ? It->second.getDocumentSymbols() : Json::array());
        return true;
    }

    if (Method == "textDocument/prepareRename") {
        std::string Uri;
        Position Pos;
        const auto* Doc = GetDocAndPos(Uri, Pos);
        sendResponse(Id, Doc ? Doc->getPrepareRename(Pos) : Json(nullptr));
        return true;
    }

    if (Method == "textDocument/rename") {
        std::string Uri;
        Position Pos;
        const auto* Doc = GetDocAndPos(Uri, Pos);
        std::string const NewName = Params["newName"].asString();
        sendResponse(Id, Doc ? Doc->getRename(Pos, NewName) : Json(nullptr));
        return true;
    }

    if (HasId) {
        sendError(Id, -32601, "Method not found: " + Method);
    }
    return true;
}

auto LspServer::run() -> int {
    std::string Line;
    while (std::getline(in_, Line)) {
        if (!Line.empty() && Line.back() == '\r') { Line.pop_back();
}
        if (Line.empty()) { continue;
}

        size_t ContentLength = 0;
        if (Line.starts_with("Content-Length:")) {
            ContentLength = static_cast<size_t>(std::stoul(Line.substr(15)));
        }
        // Read remaining headers until empty line
        while (std::getline(in_, Line)) {
            if (!Line.empty() && Line.back() == '\r') { Line.pop_back();
}
            if (Line.empty()) { break;
}
            if (Line.starts_with("Content-Length:")) {
                ContentLength = static_cast<size_t>(std::stoul(Line.substr(15)));
            }
        }
        if (ContentLength == 0) { continue;
}

        std::string body(ContentLength, '\0');
        in_.read(body.data(), static_cast<std::streamsize>(ContentLength));
        if (!in_) { break;
}

        if (!handleMessage(body)) { break;
}
    }
    return shutdownRequested_ ? 0 : 1;
}

} // namespace nbuLSP
