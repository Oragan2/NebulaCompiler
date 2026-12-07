#ifndef NBU_LSP_NEBULA_INDEX_H
#define NBU_LSP_NEBULA_INDEX_H

#include "json.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace nbuLSP {

struct Position {
    int line = 0;      // 0-based
    int character = 0; // 0-based
};

struct Range {
    Position start;
    Position end;
};

struct Diagnostic {
    Range range;
    int severity = 1; // 1 = Error, 2 = Warning, 3 = Info, 4 = Hint
    std::string message;
};

enum class SymbolKind {
    Function = 12,
    Variable = 13,
    Parameter = 13,
    Struct = 23,
    Field = 8,
    Enum = 10,
    EnumMember = 22
};

struct SymbolDef {
    int id = -1;
    std::string name;
    std::string typeStr;
    std::string detail; // e.g. full signature or struct/enum summary
    SymbolKind kind = SymbolKind::Variable;
    Range defRange;
    int scopeStartLine = 0;
    int scopeEndLine = 1000000;
    std::string parentName; // for struct fields / enum members
    std::vector<std::pair<std::string, std::string>> params; // (type, name) for functions
};

struct SymbolRef {
    int symbolId = -1;
    Range range;
};

struct CallArgHint {
    Position pos;
    std::string paramName;
    std::string paramType;
};

struct DocumentIndex {
    std::string uri;
    std::string text;
    std::vector<Diagnostic> diagnostics;
    std::vector<SymbolDef> symbols;
    std::vector<SymbolRef> refs;
    std::vector<CallArgHint> inlayHints;

    static DocumentIndex analyze(const std::string& uri, const std::string& text);

    const SymbolDef* findSymbolAt(Position pos) const;
    std::vector<Range> findReferencesAt(Position pos, bool includeDeclaration) const;
    Json getHover(Position pos) const;
    Json getInlayHints(Range range) const;
    Json getCompletion(Position pos) const;
    Json getDocumentSymbols() const;
    Json getRename(Position pos, const std::string& newName) const;
    Json getPrepareRename(Position pos) const;
};

Json rangeToJson(const Range& r);
Json posToJson(const Position& p);

} // namespace nbuLSP

#endif
