#include "nebula_index.h"
#include "lexer.h"
#include "parser.h"
#include "semantic.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unordered_set>

namespace nbuLSP {

Json posToJson(const Position& p) {
    Json j = Json::object();
    j["line"] = p.line;
    j["character"] = p.character;
    return j;
}

Json rangeToJson(const Range& r) {
    Json j = Json::object();
    j["start"] = posToJson(r.start);
    j["end"] = posToJson(r.end);
    return j;
}

namespace {

struct LspTok {
    enum class Kind { Ident, Number, Symbol, Eof };
    Kind kind = Kind::Eof;
    std::string text;
    Range range;
};

const std::unordered_set<std::string> kTypeKeywords = {
    "int8", "int16", "int32", "int64",
    "uint8", "uint16", "uint32", "uint64",
    "float32", "float64", "vaddr", "paddr", "void"
};

const std::unordered_set<std::string> kKeywords = {
    "return", "if", "else", "enum", "struct", "asm",
    "int8", "int16", "int32", "int64",
    "uint8", "uint16", "uint32", "uint64",
    "float32", "float64", "vaddr", "paddr", "void"
};

bool isIdentStart(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

bool isIdentChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

std::vector<LspTok> tokenizeSource(const std::string& text) {
    std::vector<LspTok> toks;
    int line = 0;
    int col = 0;
    size_t i = 0;
    const size_t n = text.size();

    while (i < n) {
        char c = text[i];
        if (c == '\n') {
            ++line;
            col = 0;
            ++i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++col;
            ++i;
            continue;
        }
        // Line comments //
        if (c == '/' && i + 1 < n && text[i + 1] == '/') {
            while (i < n && text[i] != '\n') ++i;
            continue;
        }
        // Block comments /* */
        if (c == '/' && i + 1 < n && text[i + 1] == '*') {
            i += 2;
            col += 2;
            while (i + 1 < n && !(text[i] == '*' && text[i + 1] == '/')) {
                if (text[i] == '\n') { ++line; col = 0; }
                else ++col;
                ++i;
            }
            if (i + 1 < n) { i += 2; col += 2; }
            continue;
        }
        if (isIdentStart(c)) {
            int startCol = col;
            size_t start = i;
            while (i < n && isIdentChar(text[i])) {
                ++i;
                ++col;
            }
            toks.push_back(LspTok{
                LspTok::Kind::Ident,
                text.substr(start, i - start),
                Range{{line, startCol}, {line, col}}
            });
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            int startCol = col;
            size_t start = i;
            while (i < n && (std::isdigit(static_cast<unsigned char>(text[i])) || text[i] == '.')) {
                ++i;
                ++col;
            }
            toks.push_back(LspTok{
                LspTok::Kind::Number,
                text.substr(start, i - start),
                Range{{line, startCol}, {line, col}}
            });
            continue;
        }
        // Two-char symbols
        if (i + 1 < n) {
            std::string two = text.substr(i, 2);
            if (two == "::" || two == "==" || two == "!=" || two == "<=" || two == ">=" ||
                two == "<<" || two == ">>" || two == "&&" || two == "||" || two == "^^") {
                toks.push_back(LspTok{
                    LspTok::Kind::Symbol,
                    two,
                    Range{{line, col}, {line, col + 2}}
                });
                i += 2;
                col += 2;
                continue;
            }
        }
        toks.push_back(LspTok{
            LspTok::Kind::Symbol,
            std::string(1, c),
            Range{{line, col}, {line, col + 1}}
        });
        ++i;
        ++col;
    }
    toks.push_back(LspTok{LspTok::Kind::Eof, "", Range{{line, col}, {line, col}}});
    return toks;
}

bool posInRange(Position p, const Range& r) {
    if (p.line < r.start.line || p.line > r.end.line) return false;
    if (p.line == r.start.line && p.character < r.start.character) return false;
    if (p.line == r.end.line && p.character >= r.end.character) return false;
    return true;
}

int addSymbol(DocumentIndex& idx, SymbolDef def) {
    def.id = static_cast<int>(idx.symbols.size());
    idx.symbols.push_back(std::move(def));
    return idx.symbols.back().id;
}

void runCompilerDiagnostics(const std::string& text, std::vector<Diagnostic>& outDiags) {
    static std::atomic<int> counter{0};
    auto tmpPath = std::filesystem::temp_directory_path() /
                   ("nbu_lsp_diag_" + std::to_string(counter.fetch_add(1)) + ".ne");
    {
        std::ofstream ofs(tmpPath);
        ofs << text;
    }

    // Capture std::cerr so nothing leaks to LSP stdout/stderr
    std::ostringstream errStream;
    std::streambuf* oldCerr = std::cerr.rdbuf(errStream.rdbuf());

    try {
        std::ifstream ifs(tmpPath);
        auto tokens = nbuFrontend::lexer(ifs);
        ifs.close();
        nbuFrontend::Parser parser(tokens);
        auto nodes = parser.parse();
        nbuFrontend::Semantic semantic(nodes);
        semantic.semanticAnalyses();
    } catch (const std::exception& e) {
        Diagnostic d;
        d.range = Range{{0, 0}, {0, 1}};
        d.severity = 1;
        d.message = e.what();
        outDiags.push_back(std::move(d));
    }

    std::cerr.rdbuf(oldCerr);
    std::filesystem::remove(tmpPath);

    std::istringstream iss(errStream.str());
    std::string errLine;
    while (std::getline(iss, errLine)) {
        if (errLine.empty()) continue;
        Diagnostic d;
        d.range = Range{{0, 0}, {0, 1}};
        d.severity = (errLine.rfind("Warning", 0) == 0) ? 2 : 1;
        d.message = errLine;
        outDiags.push_back(std::move(d));
    }
}

} // namespace

DocumentIndex DocumentIndex::analyze(const std::string& uri, const std::string& text) {
    DocumentIndex idx;
    idx.uri = uri;
    idx.text = text;

    runCompilerDiagnostics(text, idx.diagnostics);

    auto toks = tokenizeSource(text);
    const size_t n = toks.size();

    std::unordered_map<std::string, int> structIds;
    std::unordered_map<std::string, int> enumIds;
    std::unordered_map<std::string, int> funcIds;
    std::unordered_map<std::string, int> globalVarIds;

    auto isTypeName = [&](const std::string& name) {
        return kTypeKeywords.count(name) > 0 || structIds.count(name) > 0 || enumIds.count(name) > 0;
    };

    // Pass 1: Index top-level structs, enums, functions, and globals
    int braceDepth = 0;
    for (size_t i = 0; i + 1 < n; ++i) {
        const auto& t = toks[i];
        if (t.text == "{") { ++braceDepth; continue; }
        if (t.text == "}") { if (braceDepth > 0) --braceDepth; continue; }
        if (braceDepth != 0) continue;

        // enum Name { A = 1, B }
        if (t.kind == LspTok::Kind::Ident && t.text == "enum" && i + 2 < n && toks[i + 1].kind == LspTok::Kind::Ident) {
            std::string enumName = toks[i + 1].text;
            SymbolDef edef;
            edef.name = enumName;
            edef.typeStr = "enum " + enumName;
            edef.detail = "enum " + enumName;
            edef.kind = SymbolKind::Enum;
            edef.defRange = toks[i + 1].range;
            int eid = addSymbol(idx, std::move(edef));
            enumIds[enumName] = eid;
            idx.refs.push_back(SymbolRef{eid, toks[i + 1].range});

            // Scan enum body
            size_t j = i + 2;
            if (j < n && toks[j].text == "{") {
                ++j;
                int nextVal = 0;
                while (j < n && toks[j].text != "}") {
                    if (toks[j].kind == LspTok::Kind::Ident) {
                        std::string mName = toks[j].text;
                        Range mRange = toks[j].range;
                        int val = nextVal;
                        if (j + 2 < n && toks[j + 1].text == "=" && toks[j + 2].kind == LspTok::Kind::Number) {
                            val = std::stoi(toks[j + 2].text);
                            j += 2;
                        }
                        nextVal = val + 1;
                        SymbolDef mdef;
                        mdef.name = mName;
                        mdef.typeStr = enumName;
                        mdef.detail = enumName + "::" + mName + " = " + std::to_string(val);
                        mdef.kind = SymbolKind::EnumMember;
                        mdef.defRange = mRange;
                        mdef.parentName = enumName;
                        int mid = addSymbol(idx, std::move(mdef));
                        idx.refs.push_back(SymbolRef{mid, mRange});
                    }
                    ++j;
                }
                i = j;
            }
            continue;
        }

        // struct Name { type field, ... }
        if (t.kind == LspTok::Kind::Ident && t.text == "struct" && i + 2 < n && toks[i + 1].kind == LspTok::Kind::Ident) {
            std::string structName = toks[i + 1].text;
            SymbolDef sdef;
            sdef.name = structName;
            sdef.typeStr = "struct " + structName;
            sdef.detail = "struct " + structName;
            sdef.kind = SymbolKind::Struct;
            sdef.defRange = toks[i + 1].range;
            int sid = addSymbol(idx, std::move(sdef));
            structIds[structName] = sid;
            idx.refs.push_back(SymbolRef{sid, toks[i + 1].range});

            size_t j = i + 2;
            if (j < n && toks[j].text == "{") {
                ++j;
                while (j < n && toks[j].text != "}") {
                    if (toks[j].kind == LspTok::Kind::Ident && j + 1 < n && toks[j + 1].kind == LspTok::Kind::Ident) {
                        SymbolDef fdef;
                        fdef.name = toks[j + 1].text;
                        fdef.typeStr = toks[j].text;
                        fdef.detail = toks[j].text + " " + structName + "." + toks[j + 1].text;
                        fdef.kind = SymbolKind::Field;
                        fdef.defRange = toks[j + 1].range;
                        fdef.parentName = structName;
                        int fid = addSymbol(idx, std::move(fdef));
                        idx.refs.push_back(SymbolRef{fid, toks[j + 1].range});
                        j += 2;
                    } else {
                        ++j;
                    }
                }
                i = j;
            }
            continue;
        }

        // Function or global variable: <type> <name> ...
        if (t.kind == LspTok::Kind::Ident && isTypeName(t.text) && i + 2 < n && toks[i + 1].kind == LspTok::Kind::Ident) {
            std::string typeName = t.text;
            std::string name = toks[i + 1].text;
            Range nameRange = toks[i + 1].range;

            if (toks[i + 2].text == "(") {
                // Function declaration
                SymbolDef fdef;
                fdef.name = name;
                fdef.typeStr = typeName;
                fdef.kind = SymbolKind::Function;
                fdef.defRange = nameRange;

                std::string sig = typeName + " " + name + "(";
                size_t j = i + 3;
                bool firstParam = true;
                std::vector<std::pair<std::string, Range>> paramDefs;
                while (j < n && toks[j].text != ")") {
                    if (toks[j].kind == LspTok::Kind::Ident && j + 1 < n && toks[j + 1].kind == LspTok::Kind::Ident) {
                        std::string pType = toks[j].text;
                        std::string pName = toks[j + 1].text;
                        if (!firstParam) sig += ", ";
                        firstParam = false;
                        sig += pType + " " + pName;
                        fdef.params.emplace_back(pType, pName);
                        paramDefs.emplace_back(pType + " " + pName, toks[j + 1].range);
                        j += 2;
                    } else {
                        ++j;
                    }
                }
                sig += ")";
                fdef.detail = sig;

                // Find function body end line
                int bodyStartLine = toks[j].range.start.line;
                int bodyEndLine = bodyStartLine;
                size_t k = j + 1;
                if (k < n && toks[k].text == "{") {
                    int d = 0;
                    while (k < n) {
                        if (toks[k].text == "{") ++d;
                        else if (toks[k].text == "}") {
                            --d;
                            if (d == 0) {
                                bodyEndLine = toks[k].range.end.line;
                                break;
                            }
                        }
                        ++k;
                    }
                } else {
                    while (k < n && toks[k].text != ";") ++k;
                    if (k < n) bodyEndLine = toks[k].range.end.line;
                }
                fdef.scopeStartLine = bodyStartLine;
                fdef.scopeEndLine = bodyEndLine;

                int fid = addSymbol(idx, std::move(fdef));
                funcIds[name] = fid;
                idx.refs.push_back(SymbolRef{fid, nameRange});

                for (size_t p = 0; p < idx.symbols[fid].params.size(); ++p) {
                    const auto& [pType, pName] = idx.symbols[fid].params[p];
                    SymbolDef pdef;
                    pdef.name = pName;
                    pdef.typeStr = pType;
                    pdef.detail = "(parameter) " + pType + " " + pName;
                    pdef.kind = SymbolKind::Parameter;
                    pdef.defRange = paramDefs[p].second;
                    pdef.scopeStartLine = bodyStartLine;
                    pdef.scopeEndLine = bodyEndLine;
                    int pid = addSymbol(idx, std::move(pdef));
                    idx.refs.push_back(SymbolRef{pid, paramDefs[p].second});
                }
            } else {
                // Global variable
                SymbolDef vdef;
                vdef.name = name;
                vdef.typeStr = typeName;
                vdef.detail = "(global) " + typeName + " " + name;
                vdef.kind = SymbolKind::Variable;
                vdef.defRange = nameRange;
                int vid = addSymbol(idx, std::move(vdef));
                globalVarIds[name] = vid;
                idx.refs.push_back(SymbolRef{vid, nameRange});
            }
        }
    }

    // Pass 2: Index local variables, references, member accesses, and call-site inlay hints
    // Track function scopes
    for (size_t i = 0; i + 1 < n; ++i) {
        const auto& t = toks[i];

        // Local variable declaration: <type> <ident> (= or ;), inside a function
        if (t.kind == LspTok::Kind::Ident && isTypeName(t.text) && i + 2 < n &&
            toks[i + 1].kind == LspTok::Kind::Ident && toks[i + 2].text != "(") {
            int line = t.range.start.line;
            // Check if inside any function body
            const SymbolDef* enclosingFn = nullptr;
            for (const auto& s : idx.symbols) {
                if (s.kind == SymbolKind::Function && line >= s.scopeStartLine && line <= s.scopeEndLine) {
                    enclosingFn = &s;
                    break;
                }
            }
            if (enclosingFn != nullptr) {
                SymbolDef ldef;
                ldef.name = toks[i + 1].text;
                ldef.typeStr = t.text;
                ldef.detail = "(local) " + t.text + " " + toks[i + 1].text;
                ldef.kind = SymbolKind::Variable;
                ldef.defRange = toks[i + 1].range;
                ldef.scopeStartLine = line;
                ldef.scopeEndLine = enclosingFn->scopeEndLine;
                int lid = addSymbol(idx, std::move(ldef));
                idx.refs.push_back(SymbolRef{lid, toks[i + 1].range});
                ++i;
                continue;
            }
        }

        // Enum::Member
        if (t.kind == LspTok::Kind::Ident && i + 2 < n && toks[i + 1].text == "::" && toks[i + 2].kind == LspTok::Kind::Ident) {
            auto eit = enumIds.find(t.text);
            if (eit != enumIds.end()) {
                idx.refs.push_back(SymbolRef{eit->second, t.range});
                for (const auto& s : idx.symbols) {
                    if (s.kind == SymbolKind::EnumMember && s.parentName == t.text && s.name == toks[i + 2].text) {
                        idx.refs.push_back(SymbolRef{s.id, toks[i + 2].range});
                        break;
                    }
                }
            }
            i += 2;
            continue;
        }

        // var.field
        if (t.kind == LspTok::Kind::Ident && i + 2 < n && toks[i + 1].text == "." && toks[i + 2].kind == LspTok::Kind::Ident) {
            // Resolve var's type
            std::string varType;
            for (int si = static_cast<int>(idx.symbols.size()) - 1; si >= 0; --si) {
                const auto& s = idx.symbols[si];
                if ((s.kind == SymbolKind::Variable || s.kind == SymbolKind::Parameter) &&
                    s.name == t.text &&
                    t.range.start.line >= s.scopeStartLine && t.range.start.line <= s.scopeEndLine) {
                    idx.refs.push_back(SymbolRef{s.id, t.range});
                    varType = s.typeStr;
                    break;
                }
            }
            if (!varType.empty()) {
                for (const auto& s : idx.symbols) {
                    if (s.kind == SymbolKind::Field && s.parentName == varType && s.name == toks[i + 2].text) {
                        idx.refs.push_back(SymbolRef{s.id, toks[i + 2].range});
                        break;
                    }
                }
            }
            i += 2;
            continue;
        }

        // Function call: ident ( ... ) -> reference + inlay hints
        if (t.kind == LspTok::Kind::Ident && i + 1 < n && toks[i + 1].text == "(") {
            auto fit = funcIds.find(t.text);
            if (fit != funcIds.end()) {
                const auto& fn = idx.symbols[fit->second];
                // Skip if this is the declaration itself
                if (t.range.start.line != fn.defRange.start.line || t.range.start.character != fn.defRange.start.character) {
                    idx.refs.push_back(SymbolRef{fn.id, t.range});

                    // Collect argument start positions for inlay hints
                    if (!fn.params.empty()) {
                        size_t j = i + 2;
                        int parenDepth = 1;
                        size_t argIdx = 0;
                        if (j < n && toks[j].text != ")" && argIdx < fn.params.size()) {
                            idx.inlayHints.push_back(CallArgHint{
                                toks[j].range.start,
                                fn.params[argIdx].second,
                                fn.params[argIdx].first
                            });
                            ++argIdx;
                        }
                        while (j < n && parenDepth > 0) {
                            if (toks[j].text == "(") ++parenDepth;
                            else if (toks[j].text == ")") --parenDepth;
                            else if (toks[j].text == "," && parenDepth == 1 && j + 1 < n && argIdx < fn.params.size()) {
                                idx.inlayHints.push_back(CallArgHint{
                                    toks[j + 1].range.start,
                                    fn.params[argIdx].second,
                                    fn.params[argIdx].first
                                });
                                ++argIdx;
                            }
                            ++j;
                        }
                    }
                }
            }
            continue;
        }

        // Plain identifier reference (variable, struct type, enum type)
        if (t.kind == LspTok::Kind::Ident && kKeywords.count(t.text) == 0) {
            // Check if already recorded as a ref at this exact position
            bool already = false;
            for (const auto& r : idx.refs) {
                if (r.range.start.line == t.range.start.line && r.range.start.character == t.range.start.character) {
                    already = true;
                    break;
                }
            }
            if (already) continue;

            // Search locals/params in reverse order, then globals/structs/enums
            int resolvedId = -1;
            for (int si = static_cast<int>(idx.symbols.size()) - 1; si >= 0; --si) {
                const auto& s = idx.symbols[si];
                if (s.name == t.text && t.range.start.line >= s.scopeStartLine && t.range.start.line <= s.scopeEndLine) {
                    resolvedId = s.id;
                    break;
                }
            }
            if (resolvedId == -1) {
                if (auto it = globalVarIds.find(t.text); it != globalVarIds.end()) resolvedId = it->second;
                else if (auto it = structIds.find(t.text); it != structIds.end()) resolvedId = it->second;
                else if (auto it = enumIds.find(t.text); it != enumIds.end()) resolvedId = it->second;
            }
            if (resolvedId != -1) {
                idx.refs.push_back(SymbolRef{resolvedId, t.range});
            }
        }
    }

    return idx;
}

const SymbolDef* DocumentIndex::findSymbolAt(Position pos) const {
    for (const auto& r : refs) {
        if (posInRange(pos, r.range) && r.symbolId >= 0 && r.symbolId < static_cast<int>(symbols.size())) {
            return &symbols[r.symbolId];
        }
    }
    for (const auto& s : symbols) {
        if (posInRange(pos, s.defRange)) {
            return &s;
        }
    }
    return nullptr;
}

std::vector<Range> DocumentIndex::findReferencesAt(Position pos, bool includeDeclaration) const {
    std::vector<Range> out;
    const SymbolDef* sym = findSymbolAt(pos);
    if (!sym) return out;
    for (const auto& r : refs) {
        if (r.symbolId == sym->id) {
            if (!includeDeclaration &&
                r.range.start.line == sym->defRange.start.line &&
                r.range.start.character == sym->defRange.start.character) {
                continue;
            }
            out.push_back(r.range);
        }
    }
    return out;
}

Json DocumentIndex::getHover(Position pos) const {
    const SymbolDef* sym = findSymbolAt(pos);
    if (!sym) return Json(nullptr);

    Json contents = Json::object();
    contents["kind"] = "markdown";
    contents["value"] = "```nebula\n" + sym->detail + "\n```";

    Json res = Json::object();
    res["contents"] = std::move(contents);
    return res;
}

Json DocumentIndex::getInlayHints(Range range) const {
    Json arr = Json::array();
    for (const auto& h : inlayHints) {
        if (h.pos.line < range.start.line || h.pos.line > range.end.line) continue;
        Json hint = Json::object();
        hint["position"] = posToJson(h.pos);
        hint["label"] = h.paramName + ":";
        hint["kind"] = 2; // Parameter
        hint["paddingRight"] = true;
        arr.push_back(std::move(hint));
    }
    return arr;
}

Json DocumentIndex::getCompletion(Position pos) const {
    Json items = Json::array();

    // Check if completing after '.' or '::'
    auto toks = tokenizeSource(text);
    std::string prefixIdent;
    std::string op;
    for (size_t i = 0; i < toks.size(); ++i) {
        if (toks[i].range.end.line == pos.line && toks[i].range.end.character <= pos.character) {
            if ((toks[i].text == "." || toks[i].text == "::") && i > 0 && toks[i - 1].kind == LspTok::Kind::Ident) {
                // Make sure there's no space/other token between op and cursor
                if (toks[i].range.end.character == pos.character ||
                    (i + 1 < toks.size() && posInRange(pos, toks[i + 1].range))) {
                    op = toks[i].text;
                    prefixIdent = toks[i - 1].text;
                }
            }
        }
    }

    if (op == "::") {
        for (const auto& s : symbols) {
            if (s.kind == SymbolKind::EnumMember && s.parentName == prefixIdent) {
                Json item = Json::object();
                item["label"] = s.name;
                item["kind"] = 20; // EnumMember
                item["detail"] = s.detail;
                items.push_back(std::move(item));
            }
        }
        return items;
    }

    if (op == ".") {
        std::string varType;
        for (int si = static_cast<int>(symbols.size()) - 1; si >= 0; --si) {
            const auto& s = symbols[si];
            if ((s.kind == SymbolKind::Variable || s.kind == SymbolKind::Parameter) && s.name == prefixIdent) {
                varType = s.typeStr;
                break;
            }
        }
        for (const auto& s : symbols) {
            if (s.kind == SymbolKind::Field && s.parentName == varType) {
                Json item = Json::object();
                item["label"] = s.name;
                item["kind"] = 5; // Field
                item["detail"] = s.typeStr;
                items.push_back(std::move(item));
            }
        }
        return items;
    }

    // General completion: symbols in scope + keywords + intrinsics
    std::unordered_set<std::string> seen;
    for (const auto& s : symbols) {
        if (s.kind == SymbolKind::Field || s.kind == SymbolKind::EnumMember) continue;
        if (pos.line < s.scopeStartLine || pos.line > s.scopeEndLine) continue;
        if (!seen.insert(s.name).second) continue;

        Json item = Json::object();
        item["label"] = s.name;
        item["detail"] = s.detail;
        if (s.kind == SymbolKind::Function) item["kind"] = 3; // Function
        else if (s.kind == SymbolKind::Struct) item["kind"] = 22; // Struct
        else if (s.kind == SymbolKind::Enum) item["kind"] = 13; // Enum
        else item["kind"] = 6; // Variable
        items.push_back(std::move(item));
    }

    for (const auto& kw : kKeywords) {
        Json item = Json::object();
        item["label"] = kw;
        item["kind"] = 14; // Keyword
        items.push_back(std::move(item));
    }

    for (const char* intr : {"read8", "read16", "read32", "read64", "write8", "write16", "write32", "write64"}) {
        Json item = Json::object();
        item["label"] = intr;
        item["kind"] = 3; // Function
        item["detail"] = "builtin memory intrinsic";
        items.push_back(std::move(item));
    }

    return items;
}

Json DocumentIndex::getDocumentSymbols() const {
    Json arr = Json::array();
    for (const auto& s : symbols) {
        if (s.kind == SymbolKind::Parameter || s.kind == SymbolKind::Field || s.kind == SymbolKind::EnumMember) {
            continue;
        }
        if (s.kind == SymbolKind::Variable && s.scopeStartLine > 0) {
            continue; // only top-level globals in outline, like clangd
        }
        Json ds = Json::object();
        ds["name"] = s.name;
        ds["detail"] = s.detail;
        ds["kind"] = static_cast<int>(s.kind);
        ds["range"] = rangeToJson(s.defRange);
        ds["selectionRange"] = rangeToJson(s.defRange);

        if (s.kind == SymbolKind::Struct || s.kind == SymbolKind::Enum) {
            Json children = Json::array();
            for (const auto& c : symbols) {
                if ((c.kind == SymbolKind::Field || c.kind == SymbolKind::EnumMember) && c.parentName == s.name) {
                    Json cs = Json::object();
                    cs["name"] = c.name;
                    cs["detail"] = c.detail;
                    cs["kind"] = static_cast<int>(c.kind);
                    cs["range"] = rangeToJson(c.defRange);
                    cs["selectionRange"] = rangeToJson(c.defRange);
                    children.push_back(std::move(cs));
                }
            }
            ds["children"] = std::move(children);
        }
        arr.push_back(std::move(ds));
    }
    return arr;
}

Json DocumentIndex::getPrepareRename(Position pos) const {
    const SymbolDef* sym = findSymbolAt(pos);
    if (!sym) return Json(nullptr);
    for (const auto& r : refs) {
        if (posInRange(pos, r.range)) {
            return rangeToJson(r.range);
        }
    }
    return rangeToJson(sym->defRange);
}

Json DocumentIndex::getRename(Position pos, const std::string& newName) const {
    auto ranges = findReferencesAt(pos, true);
    if (ranges.empty()) return Json(nullptr);

    Json edits = Json::array();
    for (const auto& r : ranges) {
        Json edit = Json::object();
        edit["range"] = rangeToJson(r);
        edit["newText"] = newName;
        edits.push_back(std::move(edit));
    }

    Json changes = Json::object();
    changes[uri] = std::move(edits);

    Json res = Json::object();
    res["changes"] = std::move(changes);
    return res;
}

} // namespace nbuLSP
