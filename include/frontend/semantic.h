#ifndef SEMANTIC_H
#define SEMANTIC_H

#include "type.h"
#include "parser.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <utility>

namespace nbuFrontend {

    class Semantic {
        public:
        Semantic(std::vector<ASTNode>& nodes);
        Semantic(std::vector<ASTNode>& nodes, DiagnosticEngine& diagnostics);
        std::pair<int, int> semanticAnalyses();
        std::vector<ASTNode>& getNodes();
        std::unordered_map<std::string, EnumVariantInfo>& getEnums() {return globalEnumRegistry;}
        std::unordered_map<std::string, StructTypeInfo>& getStruct() {return globalStructRegistery;}
        std::unordered_map<std::string, SymboleInfo>& getGlobals() {return globalSymbolTable;}
        
        private:
        std::vector<ASTNode>& nodes;
        std::unordered_map<std::string, FunctionInfo> functions;
        std::unordered_map<std::string, SymboleInfo> globalSymbolTable;
        std::unordered_map<std::string, EnumVariantInfo> globalEnumRegistry;
        std::unordered_map<std::string, StructTypeInfo> globalStructRegistery;
        std::vector<std::unordered_map<std::string, SymboleInfo>> scopeStack;
        FunctionInfo currentFunc;
        unsigned int errorNumber = 0;
        unsigned int warningNumber = 0;
        DiagnosticEngine* diagnostics = nullptr;
        unsigned int offset = 0;
        unsigned int functionCounter = 0;

        void codeSemanticAnalyses(ASTNode& node);
        Type type_precision(const ASTNode& node);
        static Type resolve_type(const Type& left, const Type& right);
        SymboleInfo resolveVariable(const ASTNode& n);
        Type tryPromote(const Type& currentType, const Type& promoteTo);
        bool hasReturn(const ASTNode& n);
        void applyExpectedType(ASTNode& node, const Type& expected);
        static bool isIntegerKind(Type::Kind kind) ;
        static bool isFloatKind(Type::Kind kind) ;
        bool isNumericType(const Type& type) const;
        std::pair<size_t, size_t> sizeAndAlignment(const Type& type) const;
        void print_error(const SourceLocation& location, const std::string& msg);
        void print_warning(const SourceLocation& location, const std::string& msg);
        void warnImplicitConversion(const Type& from, const Type& to, const SourceLocation& location);
        bool isLossyConversion(const Type& from, const Type& to) const;
        void structSize(StructTypeInfo& info);
    };
}

#endif