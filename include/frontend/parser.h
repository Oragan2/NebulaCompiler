#ifndef PARSER_H
#define PARSER_H

#include "lexer.h"
#include "type.h"
#include <vector>
#include <variant>
#include <string>
#include <cstdint>
#include <exception>
#include <optional>

namespace nbuFrontend {
    using ASTNode = std::variant<
        struct IntAST,
        struct FloatAST,
        struct ReturnStmtNode,
        struct BinaryOpNode,
        struct VariableDeclareNode,
        struct VariableAccessNode,
        struct ArrayAccessNode,
        struct UnaryOpNode,
        struct IfStmtNode,
        struct BlockStmtNode,
        struct FuncStmtNode,
        struct FuncCallStmtNode,
        struct VariableModNode,
        struct PromotionNode,
        struct readAddrNode,
        struct writeAddrNode,
        struct asmNode,
        struct EnumDeclNode,
        struct EnumAccessNode,
        struct StructDeclNode,
        struct StructAccessNode,
        struct LoopNode
    >;

    std::ostream& operator<<(std::ostream& os, const ASTNode&);
    SourceLocation locationOf(const ASTNode& node);

    struct ParseAbort : std::exception {
        const char* what() const noexcept override { return "parse error"; }
    };

    struct IntAST {
        int64_t value;
        Type precision = Type{.kind = Type::Kind::INT32};
        SourceLocation loc;
    };

    struct FloatAST {
        double value;
        Type precision = Type{.kind = Type::Kind::FLOAT32};
        SourceLocation loc;
    };

    struct ReturnStmtNode {
        ASTNode* expression;
        SourceLocation loc;
    };

    struct BinaryOpNode {
        TokenType op;
        Type precision;
        ASTNode* left;
        ASTNode* right;
        SourceLocation loc;
    };

    struct VariableDeclareNode {
        std::string name;
        Type type;
        size_t length = 0;
        ASTNode* info;
        SymboleInfo vInfo;
        SourceLocation loc;
    };

    struct VariableAccessNode {
        std::string name; 
        Type precision;
        SymboleInfo info;
        unsigned int derefLevel = 0;
        SourceLocation loc;
    };

    struct ArrayAccessNode {
        std::string name;
        Type precision;
        SymboleInfo info;
        ASTNode* index;
        SourceLocation loc;
    };

    struct UnaryOpNode {
        TokenType op;
        Type precision;
        ASTNode* operand;
        SourceLocation loc;
    };

    struct IfStmtNode {
        ASTNode* condition;
        ASTNode* ifNode;
        ASTNode* elseNode;
        SourceLocation loc;
    };

    struct BlockStmtNode {
        std::vector<ASTNode*> codes;
        SourceLocation loc;
    };

    struct FuncStmtNode {
        std::string name;
        Type retType;
        std::vector<ASTNode*> parameters;
        ASTNode* code;
        size_t id;
        SourceLocation loc;
    };

    struct FuncCallStmtNode {
        std::string name;
        std::vector<ASTNode*> callParameters;
        Type retType;
        size_t id;
        SourceLocation loc;
    };

    struct VariableModNode {
        ASTNode* variable;
        ASTNode* info;
        Type precision;
        SymboleInfo vInfo;
        SourceLocation loc;
        TokenType op; // for whether it's a =, +=, -=, *=, /= etc
    };

    struct PromotionNode {
        Type topromote;
        Type was;
        ASTNode* info;
        SourceLocation loc;
    };

    struct readAddrNode {
        ASTNode* addr;
        int8_t quantity;
        SourceLocation loc;
    };

    struct writeAddrNode {
        ASTNode* addr;
        int8_t quantity;
        ASTNode* value;
        SourceLocation loc;
    };

    struct AsmOperand {
        enum class Kind { Reg, Var, Imm, Mem, Label };
        Kind kind = Kind::Label;
        std::string text;
        std::string varName;
        SymboleInfo varInfo{};
    };

    struct AsmInstruction {
        std::string mnemonic;
        std::vector<AsmOperand> operands;
    };

    struct asmNode {
        std::string rawAsm;
        std::vector<std::string> clobbers;
        std::vector<AsmInstruction> instructions;
        std::vector<std::pair<std::string, SymboleInfo>> usedVars;
        SourceLocation loc;
    };

    struct EnumDeclNode {
        std::string name;
        std::vector<std::pair<std::string, int>> members;
        SourceLocation loc;
    };

    struct EnumAccessNode {
        std::string enumName;
        std::string enumMember;
        SourceLocation loc;
    };

    struct StructDeclNode {
        std::string structName;
        std::vector<std::pair<std::string,Type>> fields; // temporary until I find a better way to have preinitialized values
        SourceLocation loc;
    };
    
    struct StructAccessNode {
        Type baseType;
        Type finalType;
        ASTNode* firstPart;
        std::string fieldName;
        StructField info;
        SourceLocation loc;
    };

    struct LoopNode {
        ASTNode* condition;
        ASTNode* body;
        ASTNode* initField;
        ASTNode* EndLoopLine;
        SourceLocation loc;
    };

    enum Precedence {
        LOWEST,
        LOGICAL_OR,
        LOGICAL_AND,
        LOGICAL_XOR,
        BIT_OR,
        BIT_XOR,
        BIT_AND,
        EQUALITY,
        RELATIONAL,
        SHIFT,
        SUM,
        PRODUCT,
        PREFIX
    };
    
    class Parser {
        public:
        std::vector<ASTNode> parse();
        Parser(const std::vector<Token>& tokens);
        Parser(const std::vector<Token>& tokens, DiagnosticEngine& diagnostics);
        
        private:
        Parser();
        const std::vector<Token>& tokens;
        unsigned int cursor;
        DiagnosticEngine* diagnostics = nullptr;

        inline const Token& peek();
        Token consume(TokenType expected);
        [[noreturn]] void print_error(const std::string& msg);
        ASTNode parse_sentence(bool consumeSemicolon = true);
        ASTNode parse_identifier_sentence(bool consumeSemicolon = true);
        ASTNode parse_function_call(const std::string& name, const SourceLocation& loc);
        ASTNode parse_return_sentence(bool consumeSemicolon = true);
        ASTNode parse_variable_sentence(bool consumeSemicolon = true);
        ASTNode parse_variable_sentence(const std::string& name, const Type& type, const SourceLocation& loc, size_t length = 0);
        ASTNode parse_deref_sentence(bool consumeSemicolon = true);
        Type parse_type();
        size_t parse_array_length();
        ASTNode parse_if_sentence();
        ASTNode parse_while_sentence();
        ASTNode parse_for_sentence();
        ASTNode parse_block();
        ASTNode parse_function(const std::string& name, const Type& retValue, const SourceLocation& loc);
        ASTNode parse_parameter();
        ASTNode parse_expression(int precedence);
        ASTNode parse_primary();
        ASTNode parse_asm();
        ASTNode parse_enum();
        ASTNode parse_struct();
    };
}

#endif
