#include "nebula_index.h"
#include "json.h"
#include "lexer.h"
#include "parser.h"
#include "semantic.h"

#include <atomic>
#include <cctype>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <utility>
#include <vector>

namespace nbuLSP {

auto posToJson(const Position& P) -> Json {
    Json J = Json::object();
    J["line"] = P.line;
    J["character"] = P.character;
    return J;
}

auto rangeToJson(const Range& R) -> Json {
    Json J = Json::object();
    J["start"] = posToJson(R.start);
    J["end"] = posToJson(R.end);
    return J;
}

namespace {

struct LspTok {
    enum class Kind { Ident, Number, Symbol, Eof };
    Kind kind = Kind::Eof;
    std::string text;
    Range range;
};

const std::unordered_set<std::string> KTypeKeywords = {
    "int8", "int16", "int32", "int64",
    "uint8", "uint16", "uint32", "uint64",
    "float32", "float64", "vaddr", "paddr", "void",
};

const std::unordered_set<std::string> KKeywords = {
    "return", "if", "else", "enum", "struct", "asm",
    "int8", "int16", "int32", "int64",
    "uint8", "uint16", "uint32", "uint64",
    "float32", "float64", "vaddr", "paddr", "void",
};

auto isIdentStart(char C) -> bool {
    return (std::isalpha(static_cast<unsigned char>(C)) != 0) || C == '_';
}

auto isIdentChar(char C) -> bool {
    return (std::isalnum(static_cast<unsigned char>(C)) != 0) || C == '_';
}

auto tokenizeSource(const std::string& Text) -> std::vector<LspTok> {
    std::vector<LspTok> Toks;
    int Line = 0;
    int Col = 0;
    size_t I = 0;
    const size_t N = Text.size();

    while (I < N) {
        char const C = Text[I];
        if (C == '\n') {
            ++Line;
            Col = 0;
            ++I;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(C)) != 0) {
            ++Col;
            ++I;
            continue;
        }
        // Line comments //
        if (C == '/' && I + 1 < N && Text[I + 1] == '/') {
            while (I < N && Text[I] != '\n') { ++I;
}
            continue;
        }
        // Block comments /* */
        if (C == '/' && I + 1 < N && Text[I + 1] == '*') {
            I += 2;
            Col += 2;
            while (I + 1 < N && (Text[I] != '*' || Text[I + 1] != '/')) {
                if (Text[I] == '\n') { ++Line; Col = 0; }
                else { { ++Col;
}
}
                ++I;
            }
            if (I + 1 < N) { I += 2; Col += 2; }
            continue;
        }
        if (isIdentStart(C)) {
            int StartCol = Col;
            size_t const Start = I;
            while (I < N && isIdentChar(Text[I])) {
                ++I;
                ++Col;
            }
            Toks.push_back(LspTok{
                .kind=LspTok::Kind::Ident,
                .text=Text.substr(Start, I - Start),
                .range=Range{.start={.line=Line, .character=StartCol}, .end={.line=Line, .character=Col}},
            });
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(C)) != 0) {
            int StartCol = Col;
            size_t const Start = I;
            while (I < N && ((std::isdigit(static_cast<unsigned char>(Text[I])) != 0) || Text[I] == '.')) {
                ++I;
                ++Col;
            }
            Toks.push_back(LspTok{
                .kind=LspTok::Kind::Number,
                .text=Text.substr(Start, I - Start),
                .range=Range{.start={.line=Line, .character=StartCol}, .end={.line=Line, .character=Col}},
            });
            continue;
        }
        // Two-char symbols
        if (I + 1 < N) {
            std::string const Two = Text.substr(I, 2);
            if (Two == "::" || Two == "==" || Two == "!=" || Two == "<=" || Two == ">=" ||
                Two == "<<" || Two == ">>" || Two == "&&" || Two == "||" || Two == "^^") {
                Toks.push_back(LspTok{
                    .kind=LspTok::Kind::Symbol,
                    .text=Two,
                    .range=Range{.start={.line=Line, .character=Col}, .end={.line=Line, .character=Col + 2}},
                });
                I += 2;
                Col += 2;
                continue;
            }
        }
        Toks.push_back(LspTok{
            .kind=LspTok::Kind::Symbol,
            .text=std::string(1, C),
            .range=Range{.start={.line=Line, .character=Col}, .end={.line=Line, .character=Col + 1}},
        });
        ++I;
        ++Col;
    }
    Toks.push_back(LspTok{.kind=LspTok::Kind::Eof, .text="", .range=Range{.start={.line=Line, .character=Col}, .end={.line=Line, .character=Col}}});
    return Toks;
}

auto posInRange(Position P, const Range& R) -> bool {
    if (P.line < R.start.line || P.line > R.end.line) { return false;
}
    if (P.line == R.start.line && P.character < R.start.character) { return false;
}
    if (P.line == R.end.line && P.character >= R.end.character) { return false;
}
    return true;
}

auto addSymbol(DocumentIndex& Idx, SymbolDef Def) -> int {
    Def.id = static_cast<int>(Idx.symbols.size());
    Idx.symbols.push_back(std::move(Def));
    return Idx.symbols.back().id;
}

void runCompilerDiagnostics(const std::string& Text, std::vector<Diagnostic>& OutDiags) {
    static std::atomic<int> Counter{0};
    auto const TmpPath = std::filesystem::temp_directory_path() /
                   ("nbu_lsp_diag_" + std::to_string(Counter.fetch_add(1)) + ".ne");
    {
        std::ofstream Ofs(TmpPath);
        Ofs << Text;
    }

    // Capture std::cerr so nothing leaks to LSP stdout/stderr
    std::ostringstream const ErrStream;
    std::streambuf* OldCerr = std::cerr.rdbuf(ErrStream.rdbuf());

    try {
        std::ifstream Ifs(TmpPath);
        auto const Tokens = nbuFrontend::lexer(Ifs);
        Ifs.close();
        nbuFrontend::Parser Parser(Tokens);
        auto Nodes = Parser.parse();
        nbuFrontend::Semantic Semantic(Nodes);
        Semantic.semanticAnalyses();
    } catch (const std::exception& E) {
        Diagnostic D;
        D.range = Range{.start={.line=0, .character=0}, .end={.line=0, .character=1}};
        D.severity = 1;
        D.message = E.what();
        OutDiags.push_back(std::move(D));
    }

    std::cerr.rdbuf(OldCerr);
    std::filesystem::remove(TmpPath);

    std::istringstream Iss(ErrStream.str());
    std::string ErrLine;
    while (std::getline(Iss, ErrLine)) {
        if (ErrLine.empty()) { continue;
}
        Diagnostic D;
        D.range = Range{.start={.line=0, .character=0}, .end={.line=0, .character=1}};
        D.severity = (ErrLine.starts_with("Warning")) ? 2 : 1;
        D.message = ErrLine;
        OutDiags.push_back(std::move(D));
    }
}

} // namespace

auto DocumentIndex::analyze(const std::string& Uri, const std::string& Text) -> DocumentIndex {
    DocumentIndex Idx;
    Idx.uri = Uri;
    Idx.text = Text;

    runCompilerDiagnostics(Text, Idx.diagnostics);

    auto Toks = tokenizeSource(Text);
    const size_t N = Toks.size();

    std::unordered_map<std::string, int> StructIds;
    std::unordered_map<std::string, int> EnumIds;
    std::unordered_map<std::string, int> FuncIds;
    std::unordered_map<std::string, int> GlobalVarIds;

    auto const IsTypeName = [&](const std::string& name) -> bool {
        return KTypeKeywords.contains(name) || StructIds.contains(name) || EnumIds.contains(name);
    };

    // Pass 1: Index top-level structs, enums, functions, and globals
    int BraceDepth = 0;
    for (size_t I = 0; I + 1 < N; ++I) {
        const auto& T = Toks[I];
        if (T.text == "{") { ++BraceDepth; continue; }
        if (T.text == "}") { if (BraceDepth > 0) { --BraceDepth; 
}continue; }
        if (BraceDepth != 0) { continue;
}

        // enum Name { A = 1, B }
        if (T.kind == LspTok::Kind::Ident && T.text == "enum" && I + 2 < N && Toks[I + 1].kind == LspTok::Kind::Ident) {
            std::string const EnumName = Toks[I + 1].text;
            SymbolDef Edef;
            Edef.name = EnumName;
            Edef.typeStr = "enum " + EnumName;
            Edef.detail = "enum " + EnumName;
            Edef.kind = SymbolKind::Enum;
            Edef.defRange = Toks[I + 1].range;
            int const Eid = addSymbol(Idx, std::move(Edef));
            EnumIds[EnumName] = Eid;
            Idx.refs.push_back(SymbolRef{.symbolId=Eid, .range=Toks[I + 1].range});

            // Scan enum body
            size_t J = I + 2;
            if (J < N && Toks[J].text == "{") {
                ++J;
                int NextVal = 0;
                while (J < N && Toks[J].text != "}") {
                    if (Toks[J].kind == LspTok::Kind::Ident) {
                        std::string const MName = Toks[J].text;
                        Range const MRange = Toks[J].range;
                        int Val = NextVal;
                        if (J + 2 < N && Toks[J + 1].text == "=" && Toks[J + 2].kind == LspTok::Kind::Number) {
                            Val = std::stoi(Toks[J + 2].text);
                            J += 2;
                        }
                        NextVal = Val + 1;
                        SymbolDef Mdef;
                        Mdef.name = MName;
                        Mdef.typeStr = EnumName;
                        Mdef.detail = EnumName + "::" + MName + " = " + std::to_string(Val);
                        Mdef.kind = SymbolKind::EnumMember;
                        Mdef.defRange = MRange;
                        Mdef.parentName = EnumName;
                        int const Mid = addSymbol(Idx, std::move(Mdef));
                        Idx.refs.push_back(SymbolRef{.symbolId=Mid, .range=MRange});
                    }
                    ++J;
                }
                I = J;
            }
            continue;
        }

        // struct Name { type field, ... }
        if (T.kind == LspTok::Kind::Ident && T.text == "struct" && I + 2 < N && Toks[I + 1].kind == LspTok::Kind::Ident) {
            std::string const StructName = Toks[I + 1].text;
            SymbolDef Sdef;
            Sdef.name = StructName;
            Sdef.typeStr = "struct " + StructName;
            Sdef.detail = "struct " + StructName;
            Sdef.kind = SymbolKind::Struct;
            Sdef.defRange = Toks[I + 1].range;
            int const Sid = addSymbol(Idx, std::move(Sdef));
            StructIds[StructName] = Sid;
            Idx.refs.push_back(SymbolRef{.symbolId=Sid, .range=Toks[I + 1].range});

            size_t J = I + 2;
            if (J < N && Toks[J].text == "{") {
                ++J;
                while (J < N && Toks[J].text != "}") {
                    if (Toks[J].kind == LspTok::Kind::Ident && J + 1 < N && Toks[J + 1].kind == LspTok::Kind::Ident) {
                        SymbolDef Fdef;
                        Fdef.name = Toks[J + 1].text;
                        Fdef.typeStr = Toks[J].text;
                        Fdef.detail = Toks[J].text + " " + StructName + "." + Toks[J + 1].text;
                        Fdef.kind = SymbolKind::Field;
                        Fdef.defRange = Toks[J + 1].range;
                        Fdef.parentName = StructName;
                        int const Fid = addSymbol(Idx, std::move(Fdef));
                        Idx.refs.push_back(SymbolRef{.symbolId=Fid, .range=Toks[J + 1].range});
                        J += 2;
                    } else {
                        ++J;
                    }
                }
                I = J;
            }
            continue;
        }

        // Function or global variable: <type> <name> ...
        if (T.kind == LspTok::Kind::Ident && IsTypeName(T.text) && I + 2 < N && Toks[I + 1].kind == LspTok::Kind::Ident) {
            std::string const TypeName = T.text;
            std::string const Name = Toks[I + 1].text;
            Range const NameRange = Toks[I + 1].range;

            if (Toks[I + 2].text == "(") {
                // Function declaration
                SymbolDef Fdef;
                Fdef.name = Name;
                Fdef.typeStr = TypeName;
                Fdef.kind = SymbolKind::Function;
                Fdef.defRange = NameRange;

                std::string Sig = TypeName + " " + Name + "(";
                size_t J = I + 3;
                bool FirstParam = true;
                std::vector<std::pair<std::string, Range>> ParamDefs;
                while (J < N && Toks[J].text != ")") {
                    if (Toks[J].kind == LspTok::Kind::Ident && J + 1 < N && Toks[J + 1].kind == LspTok::Kind::Ident) {
                        std::string const PType = Toks[J].text;
                        std::string const PName = Toks[J + 1].text;
                        if (!FirstParam) { Sig += ", ";
}
                        FirstParam = false;
                        Sig += PType + " " + PName;
                        Fdef.params.emplace_back(PType, PName);
                        ParamDefs.emplace_back(PType + " " + PName, Toks[J + 1].range);
                        J += 2;
                    } else {
                        ++J;
                    }
                }
                Sig += ')';
                Fdef.detail = Sig;

                // Find function body end line
                int const BodyStartLine = Toks[J].range.start.line;
                int BodyEndLine = BodyStartLine;
                size_t K = J + 1;
                if (K < N && Toks[K].text == "{") {
                    int D = 0;
                    while (K < N) {
                        if (Toks[K].text == "{") { { ++D;
                        } } else if (Toks[K].text == "}") {
                            --D;
                            if (D == 0) {
                                BodyEndLine = Toks[K].range.end.line;
                                break;
                            }
                        }
                        ++K;
                    }
                } else {
                    while (K < N && Toks[K].text != ";") { ++K;
}
                    if (K < N) { BodyEndLine = Toks[K].range.end.line;
}
                }
                Fdef.scopeStartLine = BodyStartLine;
                Fdef.scopeEndLine = BodyEndLine;

                int const Fid = addSymbol(Idx, std::move(Fdef));
                FuncIds[Name] = Fid;
                Idx.refs.push_back(SymbolRef{.symbolId=Fid, .range=NameRange});

                for (size_t P = 0; P < Idx.symbols[Fid].params.size(); ++P) {
                    const auto& [PType, PName] = Idx.symbols[Fid].params[P];
                    SymbolDef Pdef;
                    Pdef.name = PName;
                    Pdef.typeStr = PType;
                    Pdef.detail = "(parameter) " + PType + " " + PName;
                    Pdef.kind = SymbolKind::Parameter;
                    Pdef.defRange = ParamDefs[P].second;
                    Pdef.scopeStartLine = BodyStartLine;
                    Pdef.scopeEndLine = BodyEndLine;
                    int const Pid = addSymbol(Idx, std::move(Pdef));
                    Idx.refs.push_back(SymbolRef{.symbolId=Pid, .range=ParamDefs[P].second});
                }
            } else {
                // Global variable
                SymbolDef Vdef;
                Vdef.name = Name;
                Vdef.typeStr = TypeName;
                Vdef.detail = "(global) " + TypeName + " " + Name;
                Vdef.kind = SymbolKind::Variable;
                Vdef.defRange = NameRange;
                int const Vid = addSymbol(Idx, std::move(Vdef));
                GlobalVarIds[Name] = Vid;
                Idx.refs.push_back(SymbolRef{.symbolId=Vid, .range=NameRange});
            }
        }
    }

    // Pass 2: Index local variables, references, member accesses, and call-site inlay hints
    // Track function scopes
    for (size_t I = 0; I + 1 < N; ++I) {
        const auto& t = Toks[I];

        // Local variable declaration: <type> <ident> (= or ;), inside a function
        if (t.kind == LspTok::Kind::Ident && IsTypeName(t.text) && I + 2 < N &&
            Toks[I + 1].kind == LspTok::Kind::Ident && Toks[I + 2].text != "(") {
            int const Line = t.range.start.line;
            // Check if inside any function body
            const SymbolDef* EnclosingFn = nullptr;
            for (const auto& S : Idx.symbols) {
                if (S.kind == SymbolKind::Function && Line >= S.scopeStartLine && Line <= S.scopeEndLine) {
                    EnclosingFn = &S;
                    break;
                }
            }
            if (EnclosingFn != nullptr) {
                SymbolDef Ldef;
                Ldef.name = Toks[I + 1].text;
                Ldef.typeStr = t.text;
                Ldef.detail = "(local) " + t.text + " " + Toks[I + 1].text;
                Ldef.kind = SymbolKind::Variable;
                Ldef.defRange = Toks[I + 1].range;
                Ldef.scopeStartLine = Line;
                Ldef.scopeEndLine = EnclosingFn->scopeEndLine;
                int const Lid = addSymbol(Idx, std::move(Ldef));
                Idx.refs.push_back(SymbolRef{.symbolId=Lid, .range=Toks[I + 1].range});
                ++I;
                continue;
            }
        }

        // Enum::Member
        if (t.kind == LspTok::Kind::Ident && I + 2 < N && Toks[I + 1].text == "::" && Toks[I + 2].kind == LspTok::Kind::Ident) {
            auto const Eit = EnumIds.find(t.text);
            if (Eit != EnumIds.end()) {
                Idx.refs.push_back(SymbolRef{.symbolId=Eit->second, .range=t.range});
                for (const auto& S : Idx.symbols) {
                    if (S.kind == SymbolKind::EnumMember && S.parentName == t.text && S.name == Toks[I + 2].text) {
                        Idx.refs.push_back(SymbolRef{.symbolId=S.id, .range=Toks[I + 2].range});
                        break;
                    }
                }
            }
            I += 2;
            continue;
        }

        // var.field
        if (t.kind == LspTok::Kind::Ident && I + 2 < N && Toks[I + 1].text == "." && Toks[I + 2].kind == LspTok::Kind::Ident) {
            // Resolve var's type
            std::string VarType;
            for (int Si = static_cast<int>(Idx.symbols.size()) - 1; Si >= 0; --Si) {
                const auto& S = Idx.symbols[Si];
                if ((S.kind == SymbolKind::Variable || S.kind == SymbolKind::Parameter) &&
                    S.name == t.text &&
                    t.range.start.line >= S.scopeStartLine && t.range.start.line <= S.scopeEndLine) {
                    Idx.refs.push_back(SymbolRef{.symbolId=S.id, .range=t.range});
                    VarType = S.typeStr;
                    break;
                }
            }
            if (!VarType.empty()) {
                for (const auto& S : Idx.symbols) {
                    if (S.kind == SymbolKind::Field && S.parentName == VarType && S.name == Toks[I + 2].text) {
                        Idx.refs.push_back(SymbolRef{.symbolId=S.id, .range=Toks[I + 2].range});
                        break;
                    }
                }
            }
            I += 2;
            continue;
        }

        // Function call: ident ( ... ) -> reference + inlay hints
        if (t.kind == LspTok::Kind::Ident && I + 1 < N && Toks[I + 1].text == "(") {
            auto const Fit = FuncIds.find(t.text);
            if (Fit != FuncIds.end()) {
                const auto& Fn = Idx.symbols[Fit->second];
                // Skip if this is the declaration itself
                if (t.range.start.line != Fn.defRange.start.line || t.range.start.character != Fn.defRange.start.character) {
                    Idx.refs.push_back(SymbolRef{.symbolId=Fn.id, .range=t.range});

                    // Collect argument start positions for inlay hints
                    if (!Fn.params.empty()) {
                        size_t J = I + 2;
                        int ParenDepth = 1;
                        size_t ArgIdx = 0;
                        if (J < N && Toks[J].text != ")" && ArgIdx < Fn.params.size()) {
                            Idx.inlayHints.push_back(CallArgHint{
                                .pos=Toks[J].range.start,
                                .paramName=Fn.params[ArgIdx].second,
                                .paramType=Fn.params[ArgIdx].first,
                            });
                            ++ArgIdx;
                        }
                        while (J < N && ParenDepth > 0) {
                            if (Toks[J].text == "(") { { ++ParenDepth;
                            } } else if (Toks[J].text == ")") { { --ParenDepth;
                            } } else if (Toks[J].text == "," && ParenDepth == 1 && J + 1 < N && ArgIdx < Fn.params.size()) {
                                Idx.inlayHints.push_back(CallArgHint{
                                    .pos=Toks[J + 1].range.start,
                                    .paramName=Fn.params[ArgIdx].second,
                                    .paramType=Fn.params[ArgIdx].first,
                                });
                                ++ArgIdx;
                            }
                            ++J;
                        }
                    }
                }
            }
            continue;
        }

        // Plain identifier reference (variable, struct type, enum type)
        if (t.kind == LspTok::Kind::Ident && !KKeywords.contains(t.text)) {
            // Check if already recorded as a ref at this exact position
            bool Already = false;
            for (const auto& R : Idx.refs) {
                if (R.range.start.line == t.range.start.line && R.range.start.character == t.range.start.character) {
                    Already = true;
                    break;
                }
            }
            if (Already) { continue;
}

            // Search locals/params in reverse order, then globals/structs/enums
            int ResolvedId = -1;
            for (int Si = static_cast<int>(Idx.symbols.size()) - 1; Si >= 0; --Si) {
                const auto& S = Idx.symbols[Si];
                if (S.name == t.text && t.range.start.line >= S.scopeStartLine && t.range.start.line <= S.scopeEndLine) {
                    ResolvedId = S.id;
                    break;
                }
            }
            if (ResolvedId == -1) {
                if (auto const It = GlobalVarIds.find(t.text); It != GlobalVarIds.end()) { ResolvedId = It->second;
                } else if (auto const It = StructIds.find(t.text); It != StructIds.end()) { ResolvedId = It->second;
                } else if (auto const It = EnumIds.find(t.text); It != EnumIds.end()) { ResolvedId = It->second;
}
            }
            if (ResolvedId != -1) {
                Idx.refs.push_back(SymbolRef{.symbolId=ResolvedId, .range=t.range});
            }
        }
    }

    return Idx;
}

auto DocumentIndex::findSymbolAt(Position Pos) const -> const SymbolDef* {
    for (const auto& R : refs) {
        if (posInRange(Pos, R.range) && R.symbolId >= 0 && std::cmp_less(R.symbolId ,symbols.size())) {
            return &symbols[R.symbolId];
        }
    }
    for (const auto& S : symbols) {
        if (posInRange(Pos, S.defRange)) {
            return &S;
        }
    }
    return nullptr;
}

auto DocumentIndex::findReferencesAt(Position Pos, bool IncludeDeclaration) const -> std::vector<Range> {
    std::vector<Range> Out;
    const SymbolDef* Sym = findSymbolAt(Pos);
    if (!Sym) { return Out;
}
    for (const auto& R : refs) {
        if (R.symbolId == Sym->id) {
            if (!IncludeDeclaration &&
                R.range.start.line == Sym->defRange.start.line &&
                R.range.start.character == Sym->defRange.start.character) {
                continue;
            }
            Out.push_back(R.range);
        }
    }
    return Out;
}

auto DocumentIndex::getHover(Position Pos) const -> Json {
    const SymbolDef* Sym = findSymbolAt(Pos);
    if (!Sym) { return {nullptr};
}

    Json Contents = Json::object();
    Contents["kind"] = "markdown";
    Contents["value"] = "```nebula\n" + Sym->detail + "\n```";

    Json Res = Json::object();
    Res["contents"] = std::move(Contents);
    return Res;
}

auto DocumentIndex::getInlayHints(Range Range) const -> Json {
    Json Arr = Json::array();
    for (const auto& H : inlayHints) {
        if (H.pos.line < Range.start.line || H.pos.line > Range.end.line) { continue;
}
        Json Hint = Json::object();
        Hint["position"] = posToJson(H.pos);
        Hint["label"] = H.paramName + ":";
        Hint["kind"] = 2; // Parameter
        Hint["paddingRight"] = true;
        Arr.push_back(std::move(Hint));
    }
    return Arr;
}

auto DocumentIndex::getCompletion(Position pos) const -> Json {
    Json Items = Json::array();

    // Check if completing after '.' or '::'
    auto toks = tokenizeSource(text);
    std::string PrefixIdent;
    std::string Op;
    for (size_t i = 0; i < toks.size(); ++i) {
        if ((toks[i].range.end.line == pos.line && toks[i].range.end.character <= pos.character) && ((toks[i].text == "." || toks[i].text == "::") && i > 0 && toks[i - 1].kind == LspTok::Kind::Ident) && (toks[i].range.end.character == pos.character ||
                    (i + 1 < toks.size() && posInRange(pos, toks[i + 1].range)))) 
            
                // Make sure there's no space/other token between op and cursor
                {
                    Op = toks[i].text;
                    PrefixIdent = toks[i - 1].text;
                }
            
        
    }

    if (Op == "::") {
        for (const auto& S : symbols) {
            if (S.kind == SymbolKind::EnumMember && S.parentName == PrefixIdent) {
                Json Item = Json::object();
                Item["label"] = S.name;
                Item["kind"] = 20; // EnumMember
                Item["detail"] = S.detail;
                Items.push_back(std::move(Item));
            }
        }
        return Items;
    }

    if (Op == ".") {
        std::string VarType;
        for (int Si = static_cast<int>(symbols.size()) - 1; Si >= 0; --Si) {
            const auto& S = symbols[Si];
            if ((S.kind == SymbolKind::Variable || S.kind == SymbolKind::Parameter) && S.name == PrefixIdent) {
                VarType = S.typeStr;
                break;
            }
        }
        for (const auto& S : symbols) {
            if (S.kind == SymbolKind::Field && S.parentName == VarType) {
                Json Item = Json::object();
                Item["label"] = S.name;
                Item["kind"] = 5; // Field
                Item["detail"] = S.typeStr;
                Items.push_back(std::move(Item));
            }
        }
        return Items;
    }

    // General completion: symbols in scope + keywords + intrinsics
    std::unordered_set<std::string> Seen;
    for (const auto& S : symbols) {
        if (S.kind == SymbolKind::Field || S.kind == SymbolKind::EnumMember) { continue;
}
        if (pos.line < S.scopeStartLine || pos.line > S.scopeEndLine) { continue;
}
        if (!Seen.insert(S.name).second) { continue;
}

        Json Item = Json::object();
        Item["label"] = S.name;
        Item["detail"] = S.detail;
        if (S.kind == SymbolKind::Function) { Item["kind"] = 3; // Function
        } else if (S.kind == SymbolKind::Struct) { Item["kind"] = 22; // Struct
        } else if (S.kind == SymbolKind::Enum) { Item["kind"] = 13; // Enum
        } else { Item["kind"] = 6; // Variable
}
        Items.push_back(std::move(Item));
    }

    for (const auto& Kw : KKeywords) {
        Json Item = Json::object();
        Item["label"] = Kw;
        Item["kind"] = 14; // Keyword
        Items.push_back(std::move(Item));
    }

    for (const char* Intr : {"read8", "read16", "read32", "read64", "write8", "write16", "write32", "write64"}) {
        Json Item = Json::object();
        Item["label"] = Intr;
        Item["kind"] = 3; // Function
        Item["detail"] = "builtin memory intrinsic";
        Items.push_back(std::move(Item));
    }

    return Items;
}

auto DocumentIndex::getDocumentSymbols() const -> Json {
    Json Arr = Json::array();
    for (const auto& S : symbols) {
        if (S.kind == SymbolKind::Parameter || S.kind == SymbolKind::Field || S.kind == SymbolKind::EnumMember) {
            continue;
        }
        if (S.kind == SymbolKind::Variable && S.scopeStartLine > 0) {
            continue; // only top-level globals in outline, like clangd
        }
        Json Ds = Json::object();
        Ds["name"] = S.name;
        Ds["detail"] = S.detail;
        Ds["kind"] = static_cast<int>(S.kind);
        Ds["range"] = rangeToJson(S.defRange);
        Ds["selectionRange"] = rangeToJson(S.defRange);

        if (S.kind == SymbolKind::Struct || S.kind == SymbolKind::Enum) {
            Json Children = Json::array();
            for (const auto& C : symbols) {
                if ((C.kind == SymbolKind::Field || C.kind == SymbolKind::EnumMember) && C.parentName == S.name) {
                    Json Cs = Json::object();
                    Cs["name"] = C.name;
                    Cs["detail"] = C.detail;
                    Cs["kind"] = static_cast<int>(C.kind);
                    Cs["range"] = rangeToJson(C.defRange);
                    Cs["selectionRange"] = rangeToJson(C.defRange);
                    Children.push_back(std::move(Cs));
                }
            }
            Ds["children"] = std::move(Children);
        }
        Arr.push_back(std::move(Ds));
    }
    return Arr;
}

auto DocumentIndex::getPrepareRename(Position Pos) const -> Json {
    const SymbolDef* Sym = findSymbolAt(Pos);
    if (!Sym) { return {nullptr};
}
    for (const auto& R : refs) {
        if (posInRange(Pos, R.range)) {
            return rangeToJson(R.range);
        }
    }
    return rangeToJson(Sym->defRange);
}

auto DocumentIndex::getRename(Position Pos, const std::string& NewName) const -> Json {
    auto const Ranges = findReferencesAt(Pos, true);
    if (Ranges.empty()) { return {nullptr};
}

    Json Edits = Json::array();
    for (const auto& R : Ranges) {
        Json Edit = Json::object();
        Edit["range"] = rangeToJson(R);
        Edit["newText"] = NewName;
        Edits.push_back(std::move(Edit));
    }

    Json Changes = Json::object();
    Changes[uri] = std::move(Edits);

    Json Res = Json::object();
    Res["changes"] = std::move(Changes);
    return Res;
}

} // namespace nbuLSP
