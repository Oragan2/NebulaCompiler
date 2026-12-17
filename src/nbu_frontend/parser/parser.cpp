#include "type.h"
#include "parser.h"
#include "lexer.h"
#include "diagnostics.h"
#include <cstddef>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#include <iostream>
#include <sstream>
#include <cctype>
#include <string>

namespace {
template<class... Ts> struct Overloads : Ts... { using Ts::operator()...; }; // NOLINT(misc-multiple-inheritance)
template<class... Ts> Overloads(Ts...) -> Overloads<Ts...>;
} // namespace

namespace nbuFrontend {
    Parser::Parser(const std::vector<Token>& Tokens) : tokens{Tokens}, cursor{0} {}
    Parser::Parser(const std::vector<Token>& Tokens, DiagnosticEngine& Diagnostics) : tokens{Tokens}, cursor{0}, diagnostics{&Diagnostics} {}

    namespace {
    auto getReadWriteNameTable() -> const std::unordered_set<std::string>& {
        static const std::unordered_set<std::string> KReadWriteNameTable {
            "read8",
            "read16",
            "read32",
            "read64",
            "write64",
            "write32",
            "write16",
            "write8",
        };
        return KReadWriteNameTable;
    }
    } // namespace

    auto locationOf(const ASTNode& Node) -> SourceLocation {
        return std::visit([](const auto& N) -> auto { return N.loc; }, Node);
    }

    //debug function
    auto operator<<(std::ostream& Os, const ASTNode& Node) -> std::ostream& {
        std::visit(Overloads {
            [&](const IntAST&) -> void {Os << "int";},
            [&](const FloatAST&) -> void {Os << "float";},
            [&](const ReturnStmtNode&) -> void {Os << "return";},
            [&](const BinaryOpNode&) -> void {Os << "binaryOp";},
            [&](const VariableDeclareNode&) -> void {Os << "varDecl";},
            [&](const VariableAccessNode&) -> void {Os << "varAcc";},
            [&](const ArrayAccessNode&) -> void {Os << "arrayAcc";},
            [&](const UnaryOpNode&) -> void {Os << "unaryOp";},
            [&](const IfStmtNode&) -> void {Os << "if";},
            [&](const BlockStmtNode&) -> void {Os << "block";},
            [&](const FuncStmtNode&) -> void {Os << "funcDec";},
            [&](const FuncCallStmtNode&) -> void {Os << "funcCall";},
            [&](const VariableModNode&) -> void {Os << "varMod";},
            [&](const PromotionNode&) -> void {Os << "Promot";},
            [&](const readAddrNode&) -> void {Os << "read";},
            [&](const writeAddrNode&) -> void {Os << "write";},
            [&](const asmNode&) -> void {Os << "asm";},
            [&](const EnumDeclNode&) -> void {Os << "enum";},
            [&](const EnumAccessNode&) -> void {Os << "enumAcc";},
            [&](const StructDeclNode&) -> void {Os << "struct";},
            [&](const StructAccessNode&) -> void {Os << "structAcc";},
            [&](const LoopNode&) -> void {Os << "loop";},
        },Node);
        return Os;
    }

    inline auto Parser::peek() -> const Token& { return tokens[cursor]; }

    auto Parser::consume(TokenType Expected) -> Token {
        if (Expected == peek().Type) {
            return tokens[cursor++];
        }
        print_error(std::string("received ")+peek().Type+" Expected "+Expected);
    }

    auto Parser::parse_sentence(bool ConsumeSemicolon) -> ASTNode {
        if (peek().Type == TokenType::RETURN) { 
            return parse_return_sentence(ConsumeSemicolon);
}
        if (TypeTable.contains(peek().Val)) {
            return parse_variable_sentence(ConsumeSemicolon);
}
        if (peek().Type == TokenType::IF) {
            return parse_if_sentence();
}
        if (peek().Type == TokenType::WHILE) {
            return parse_while_sentence();
}
        if (peek().Type == TokenType::FOR) {
            return parse_for_sentence();
}
        if (peek().Type == TokenType::IDENTIFIER) {
            return parse_identifier_sentence(ConsumeSemicolon);
}
        if (peek().Type == TokenType::STAR) {
            return parse_deref_sentence(ConsumeSemicolon);
}
        if (peek().Type == TokenType::ASM) {
            return parse_asm();
}
        print_error("Unknow keyword : "+peek().Val);
    }

    namespace {
    auto toLowerAscii(std::string S) -> std::string {
        for (char& C : S) {
            C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
        }
        return S;
    }

    auto trimAscii(const std::string& S) -> std::string {
        size_t Start = 0;
        while (Start < S.size() && (std::isspace(static_cast<unsigned char>(S[Start])) != 0)) { ++Start;
}
        size_t End = S.size();
        while (End > Start && (std::isspace(static_cast<unsigned char>(S[End - 1])) != 0)) { --End;
}
        return S.substr(Start, End - Start);
    }

    auto isX86RegisterName(const std::string& Lower) -> bool {
        static const std::unordered_set<std::string> KRegs = {
            "rax","eax","ax","al","ah",
            "rbx","ebx","bx","bl","bh",
            "rcx","ecx","cx","cl","ch",
            "rdx","edx","dx","dl","dh",
            "rsi","esi","si","sil",
            "rdi","edi","di","dil",
            "rbp","ebp","bp","bpl",
            "rsp","esp","sp","spl",
            "r8","r8d","r8w","r8b","r9","r9d","r9w","r9b",
            "r10","r10d","r10w","r10b","r11","r11d","r11w","r11b",
            "r12","r12d","r12w","r12b","r13","r13d","r13w","r13b",
            "r14","r14d","r14w","r14b","r15","r15d","r15w","r15b",
            "xmm0","xmm1","xmm2","xmm3","xmm4","xmm5","xmm6","xmm7",
            "xmm8","xmm9","xmm10","xmm11","xmm12","xmm13","xmm14","xmm15",
            "cr0","cr2","cr3","cr4","cr8",
            "dr0","dr1","dr2","dr3","dr6","dr7",
            "cs","ds","es","fs","gs","ss",
            "gdtr","idtr","ldtr","tr","rflags","eflags","flags",
        };
        return KRegs.contains(Lower);
    }

    auto parseAsmOperand(const std::string& Raw) -> AsmOperand {
        std::string Tok = trimAscii(Raw);
        AsmOperand Op;
        Op.text = Tok;
        if (Tok.empty()) { return Op;
}
        if (Tok[0] == '%') {
            Op.kind = AsmOperand::Kind::Var;
            Op.varName = Tok.substr(1);
            return Op;
        }
        if (Tok.front() == '[' && Tok.back() == ']') {
            Op.kind = AsmOperand::Kind::Mem;
            return Op;
        }
        if ((std::isdigit(static_cast<unsigned char>(Tok[0])) != 0) || Tok[0] == '-' || Tok[0] == '+') {
            Op.kind = AsmOperand::Kind::Imm;
            return Op;
        }
        std::string const Lower = toLowerAscii(Tok);
        if (isX86RegisterName(Lower)) {
            Op.kind = AsmOperand::Kind::Reg;
            Op.text = Lower;
            return Op;
        }
        Op.kind = AsmOperand::Kind::Label;
        return Op;
    }

    auto parseAsmInstructions(const std::string& RawAsm) -> std::vector<AsmInstruction> {
        std::vector<AsmInstruction> Insts;
        std::istringstream Iss(RawAsm);
        std::string Line;
        while (std::getline(Iss, Line)) {
            // Strip ';' asm comments
            auto const Semi = Line.find(';');
            if (Semi != std::string::npos) { Line = Line.substr(0, Semi);
}
            Line = trimAscii(Line);
            if (Line.empty()) { continue;
}

            // Split mnemonic and operands
            size_t Sp = 0;
            while (Sp < Line.size() && (std::isspace(static_cast<unsigned char>(Line[Sp])) == 0)) { ++Sp;
}
            AsmInstruction Inst;
            Inst.mnemonic = toLowerAscii(Line.substr(0, Sp));
            std::string Rest = trimAscii(Line.substr(Sp));
            if (!Rest.empty()) {
                size_t Start = 0;
                int BracketDepth = 0;
                for (size_t I = 0; I <= Rest.size(); ++I) {
                    if (I < Rest.size()) {
                        if (Rest[I] == '[') { ++BracketDepth;
                        } else if (Rest[I] == ']' && BracketDepth > 0) { --BracketDepth;
}
                    }
                    if (I == Rest.size() || (Rest[I] == ',' && BracketDepth == 0)) {
                        std::string const Part = trimAscii(Rest.substr(Start, I - Start));
                        if (!Part.empty()) {
                            Inst.operands.push_back(parseAsmOperand(Part));
                        }
                        Start = I + 1;
                    }
                }
            }
            Insts.push_back(std::move(Inst));
        }
        return Insts;
    }
    } // namespace

    auto Parser::parse_asm() -> ASTNode {
        asmNode Ret;
        Ret.loc = tokenLocation(peek());
        consume(TokenType::ASM);
        consume(TokenType::LBRAK);
        Ret.rawAsm = peek().Val;
        consume(TokenType::ASM_INSTRUCTIONS);
        consume(TokenType::RBRAK);
        consume(TokenType::LPARAM);
        while (peek().Type != TokenType::RPARAM && peek().Type != TokenType::EOFTOKEN) {
            if (peek().Type == TokenType::IDENTIFIER) {
                Ret.clobbers.push_back(toLowerAscii(consume(TokenType::IDENTIFIER).Val));
                if (peek().Type == TokenType::COMMA) {
                    consume(TokenType::COMMA);
                } else {
                    break;
                }
            } else {
                print_error("Expected register name in asm clobber list, got: " + peek().Val);
            }
        }
        consume(TokenType::RPARAM);
        Ret.instructions = parseAsmInstructions(Ret.rawAsm);
        return Ret;
    }

    auto Parser::parse_function_call(const std::string& Name, const SourceLocation& Loc) -> ASTNode {
        FuncCallStmtNode Ret;
        Ret.loc = Loc;
        while (peek().Type != TokenType::RPARAM) {
            ASTNode const Expr = parse_expression(Precedence::LOWEST);
            Ret.callParameters.push_back(Arena.allocate<ASTNode>(Expr));
            if (peek().Type != TokenType::RPARAM) {
                consume(TokenType::COMMA);
}
        }
        Ret.name = Name;
        consume(TokenType::RPARAM);
        return Ret;
    }

    auto Parser::parse_identifier_sentence(bool ConsumeSemicolon) -> ASTNode {
        Token Info = peek();
        if (getReadWriteNameTable().contains(Info.Val)) {
            consume(TokenType::IDENTIFIER);
            consume(TokenType::LPARAM);
            ASTNode const Addr = parse_expression(Precedence::LOWEST);
            if (Info.Val.find("read") != std::string::npos) {
                readAddrNode Ret;
                Ret.loc = tokenLocation(Info);
                Ret.quantity = static_cast<int8_t>(std::stoi(Info.Val.data()+4)/8);
                Ret.addr = Arena.allocate<ASTNode>(Addr);
                consume(TokenType::RPARAM);
                if (ConsumeSemicolon) {
                    consume(TokenType::SEMICOLON);
}
                return Ret;
            }
            
                writeAddrNode Ret;
                Ret.loc = tokenLocation(Info);
                Ret.quantity = static_cast<int8_t>(std::stoi(Info.Val.data()+5)/8);
                Ret.addr = Arena.allocate<ASTNode>(Addr);
                consume(TokenType::COMMA);
                Ret.value = Arena.allocate<ASTNode>(parse_expression(Precedence::LOWEST));
                consume(TokenType::RPARAM);
                if (ConsumeSemicolon) {
                    consume(TokenType::SEMICOLON);
}
                return Ret;
            
        }
        if (TokenType::LPARAM == tokens[cursor+1].Type) {
            consume(TokenType::IDENTIFIER);
            consume(TokenType::LPARAM);
            ASTNode Ret = parse_function_call(Info.Val, tokenLocation(Info));
            if (ConsumeSemicolon) {
                consume(TokenType::SEMICOLON);
}
            return Ret;
        }
        if (tokens[cursor+1].Type == TokenType::EQUAL || tokens[cursor+1].Type == TokenType::DOT ||
            tokens[cursor+1].Type == TokenType::LBRACKET || tokens[cursor+1].Type == TokenType::PLUSEQUAL ||
            tokens[cursor+1].Type == TokenType::MINUSEQUAL || tokens[cursor+1].Type == TokenType::STAREQUAL ||
            tokens[cursor+1].Type == TokenType::DIVIDEEQUAL) {
            VariableModNode Ret;
            Ret.loc = tokenLocation(Info);
            Ret.variable = Arena.allocate<ASTNode>(parse_primary());
            TokenType Op{};
            if (peek().Type == TokenType::PLUSEQUAL || peek().Type == TokenType::MINUSEQUAL || peek().Type == TokenType::STAREQUAL || peek().Type == TokenType::DIVIDEEQUAL) {
                Op = peek().Type;
            } else {
                Op = TokenType::EQUAL;
}
            consume(Op);
            ASTNode const Expr = parse_expression(Precedence::LOWEST);
            Ret.info = Arena.allocate<ASTNode>(Expr);
            Ret.op = Op;
            if (ConsumeSemicolon) {
                consume(TokenType::SEMICOLON);
}
            return Ret;
        }
        print_error("Unknown identifer: " + Info.Val);
    }

    auto Parser::parse_deref_sentence(bool ConsumeSemicolon) -> ASTNode {
        ASTNode const Variable = parse_expression(Precedence::PREFIX);
        if (!std::holds_alternative<VariableAccessNode>(Variable)) {
            print_error("Only variable accesses can be dereferenced");
        }
        VariableModNode Ret;
        Ret.loc = locationOf(Variable);
        Ret.variable = Arena.allocate<ASTNode>(Variable);
        consume(TokenType::EQUAL);
        Ret.info = Arena.allocate<ASTNode>(parse_expression(Precedence::LOWEST));
        if (ConsumeSemicolon) {
            consume(TokenType::SEMICOLON);
}
        return Ret;
    }

    auto Parser::parse_if_sentence() -> ASTNode {
        IfStmtNode Ret;
        Ret.loc = tokenLocation(peek());
        consume(TokenType::IF);
        consume(TokenType::LPARAM);
        ASTNode const Condition = parse_expression(Precedence::LOWEST);
        Ret.condition = Arena.allocate<ASTNode>(Condition);
        consume(TokenType::RPARAM);

        if (peek().Type == TokenType::LBRAK) { 
            Ret.ifNode = Arena.allocate<ASTNode>(parse_block());
        } else { 
            Ret.ifNode = Arena.allocate<ASTNode>(parse_sentence());
}
        
        if (peek().Type == TokenType::ELSE) {
            consume(TokenType::ELSE);
            Ret.elseNode = Arena.allocate<ASTNode>(parse_sentence());
        }
        else { {
            Ret.elseNode = nullptr;
}
}

        return Ret;
    }

    auto Parser::parse_while_sentence() -> ASTNode {
        LoopNode Ret;
        Ret.loc = tokenLocation(peek());
        consume(TokenType::WHILE);
        consume(TokenType::LPARAM);
        ASTNode const Condition = parse_expression(Precedence::LOWEST);
        Ret.condition = Arena.allocate<ASTNode>(Condition);
        consume(TokenType::RPARAM);
        ASTNode const Block = parse_block();
        Ret.body = Arena.allocate<ASTNode>(Block);
        Ret.EndLoopLine = nullptr;
        Ret.initField = nullptr;
        return Ret;
    }

    auto Parser::parse_for_sentence() -> ASTNode {
        LoopNode Ret;
        Ret.loc = tokenLocation(peek());
        consume(TokenType::FOR);
        consume(TokenType::LPARAM);

        if (peek().Type != TokenType::SEMICOLON) { {
            Ret.initField = Arena.allocate<ASTNode>(parse_sentence());
        } } else {
            Ret.initField = nullptr;
            consume(TokenType::SEMICOLON);
        }

        if (peek().Type != TokenType::SEMICOLON) {
            Ret.condition = Arena.allocate<ASTNode>(parse_expression(Precedence::LOWEST));
        } else {
            Ret.condition = nullptr;
}
        consume(TokenType::SEMICOLON);

        if (peek().Type != TokenType::RPARAM) {
            Ret.EndLoopLine = Arena.allocate<ASTNode>(parse_sentence(false));
            if (peek().Type == TokenType::SEMICOLON) {
                consume(TokenType::SEMICOLON);
}
        }
        else { {
            Ret.EndLoopLine = nullptr;
}
}

        consume(TokenType::RPARAM);
        ASTNode const Block = parse_block();
        Ret.body = Arena.allocate<ASTNode>(Block);
        return Ret;
    }

    auto Parser::parse_block() -> ASTNode {
        BlockStmtNode Ret;
        Ret.loc = tokenLocation(peek());
        consume(TokenType::LBRAK);
        while (peek().Type != TokenType::RBRAK) {
            Ret.codes.push_back(Arena.allocate<ASTNode>(parse_sentence()));
        }
        consume(TokenType::RBRAK);
        return Ret;
    }

    auto Parser::parse_type() -> Type {
        if (!TypeTable.contains(peek().Val)) {
            print_error("Unknown type : "+peek().Val);
}
        Type Type = TypeTable[peek().Val];
        consume(peek().Type);
        while (peek().Type == TokenType::STAR) {
            consume(TokenType::STAR);
            ++Type.pointerLevel;
        }
        return Type;
    }

    auto Parser::parse_array_length() -> size_t {
        if (peek().Type != TokenType::LBRACKET) {
            return 0;
}
        consume(TokenType::LBRACKET);
        if (peek().Type != TokenType::INT_SIGNED_32) {
            print_error("Array length must be a positive integer");
}
        const Token LengthToken = consume(TokenType::INT_SIGNED_32);
        const size_t Length = std::stoull(LengthToken.Val);
        consume(TokenType::RBRACKET);
        if (Length == 0) {
            print_error("Array length must be greater than zero");
}
        return Length;
    }

    auto Parser::parse_variable_sentence(bool ConsumeSemicolon) -> ASTNode {
        VariableDeclareNode Ret;
        Ret.type = parse_type();
        Ret.length = parse_array_length();
        Ret.name = peek().Val;
        Ret.loc = tokenLocation(peek());
        consume(TokenType::IDENTIFIER);
        Ret.info = nullptr;
        if (peek().Type == TokenType::EQUAL) {
            consume(TokenType::EQUAL);
            ASTNode const Info = parse_expression(Precedence::LOWEST);
            Ret.info = Arena.allocate<ASTNode>(Info);
        }
        else { { 
            Ret.info = nullptr;
}
}

        if (ConsumeSemicolon) {
            consume(TokenType::SEMICOLON);
}

        return Ret;
    }

    auto Parser::parse_return_sentence(bool ConsumeSemicolon) -> ASTNode {
        const SourceLocation Loc = tokenLocation(peek());
        consume(TokenType::RETURN);
        ASTNode const Expr = parse_expression(Precedence::LOWEST);
        if (ConsumeSemicolon) {
            consume(TokenType::SEMICOLON);
}
        return ReturnStmtNode{.expression=Arena.allocate<ASTNode>(Expr), .loc=Loc};
    }

    auto Parser::parse_primary() -> ASTNode {
        if (getReadWriteNameTable().contains(peek().Val)) {
            const Token NameToken = peek();
            std::string Name = NameToken.Val;
            consume(TokenType::IDENTIFIER);
            consume(TokenType::LPARAM);
            ASTNode const Addr = parse_expression(Precedence::LOWEST);
            if (Name.find("read") != std::string::npos) {
                readAddrNode Ret;
                Ret.loc = tokenLocation(NameToken);
                Ret.quantity = static_cast<int8_t>(std::stoi(Name.data()+4)/8);
                Ret.addr = Arena.allocate<ASTNode>(Addr);
                consume(TokenType::RPARAM);
                return Ret;
            }
             { {
                print_error("Write can't be used as an expression");
}
}
        }
        if (TokenType::IDENTIFIER == peek().Type) {
            const Token NameToken = peek();
            const std::string& Name = NameToken.Val;
            ASTNode Ret;
            consume(TokenType::IDENTIFIER);
            if (TokenType::LPARAM == peek().Type) {
                consume(TokenType::LPARAM);
                Ret = parse_function_call(Name, tokenLocation(NameToken));
            }
            else if (TokenType::DOUBLEDOT == peek().Type) {
                consume(TokenType::DOUBLEDOT);
                const Token MemberToken = peek();
                std::string const MemName = MemberToken.Val;
                consume(TokenType::IDENTIFIER);
                Ret = EnumAccessNode{.enumName = Name, .enumMember = MemName, .loc = tokenLocation(MemberToken)};
            }
            else {
                Ret = VariableAccessNode{.name = Name, .loc = tokenLocation(NameToken)};
                if (peek().Type == TokenType::LBRACKET) {
                    consume(TokenType::LBRACKET);
                    ASTNode const Index = parse_expression(Precedence::LOWEST);
                    consume(TokenType::RBRACKET);
                    Ret = ArrayAccessNode{
                        .name = Name,
                        .precision = Type{.kind=Type::Kind::INT32},
                        .index = Arena.allocate<ASTNode>(Index),
                        .loc = tokenLocation(NameToken),
                    };
                }
            }
            while (TokenType::DOT == peek().Type) {
                consume(TokenType::DOT);
                const Token FieldToken = peek();
                std::string const FieldName = FieldToken.Val;
                consume(TokenType::IDENTIFIER);
                Ret = StructAccessNode{.baseType = Type{.kind=Type::Kind::INT32}, .finalType = Type{.kind=Type::Kind::INT32}, .firstPart = Arena.allocate<ASTNode>(Ret), .fieldName = FieldName, .loc = tokenLocation(FieldToken)};
            }
            return Ret;
        }
        
            if (peek().Type == TokenType::INT_SIGNED_32) {
                const Token Number = consume(TokenType::INT_SIGNED_32);
                return IntAST{.value = std::stoll(Number.Val), .precision = Type{.kind = Type::Kind::INT32}, .loc = tokenLocation(Number)};
            }
            if (peek().Type == TokenType::FLOAT_SIGNED_32) {
                const Token Number = consume(TokenType::FLOAT_SIGNED_32);
                return FloatAST{.value = std::stod(Number.Val), .precision = Type{.kind = Type::Kind::FLOAT32}, .loc = tokenLocation(Number)};
            }
        
        print_error("Unknown type: "+peek().Type);
    }

    namespace {
    auto getTokenPrecedence(TokenType Type) -> Precedence {
        switch(Type) {
            case TokenType::PLUS:
            case TokenType::MINUS:
                return Precedence::SUM;
            case TokenType::STAR:
            case TokenType::SLASH:
            case TokenType::PERCENT:
                return Precedence::PRODUCT;
            case TokenType::SHIFTL:
            case TokenType::SHIFTR:
                return Precedence::SHIFT;
            case TokenType::EXCLAMATION:
            case TokenType::NOT:
                return Precedence::PREFIX;
            case TokenType::OR:
                return Precedence::BIT_OR;
            case TokenType::AND:
                return Precedence::BIT_AND;
            case TokenType::XOR:
                return Precedence::BIT_XOR;
            case TokenType::OROR:
                return Precedence::LOGICAL_OR;
            case TokenType::ANDAND:
                return Precedence::LOGICAL_AND;
            case TokenType::XORXOR:
                return Precedence::LOGICAL_XOR;
            case TokenType::EQUALEQUAL:
            case TokenType::DIFFERENT:
                return Precedence::EQUALITY;
            case TokenType::LT:
            case TokenType::LTE:
            case TokenType::MT:
            case TokenType::MTE:
                return Precedence::RELATIONAL;
            default:
                return Precedence::LOWEST;
        }
    }
    } // namespace

    auto Parser::parse_expression(int Precedence) -> ASTNode {
        Token const Token = peek();
        ASTNode Left;

        if (Token.Type == TokenType::STAR) {
            consume(Token.Type);
            const ASTNode Operand = parse_expression(Precedence::PREFIX);
            if (!std::holds_alternative<VariableAccessNode>(Operand)) {
                print_error("Only variable accesses can be dereferenced");
            }
            VariableAccessNode Access = std::get<VariableAccessNode>(Operand);
            ++Access.derefLevel;
            Left = Access;
        } else if (Token.Type == TokenType::EXCLAMATION ||
            Token.Type == TokenType::NOT ||
            Token.Type == TokenType::MINUS) {
            
            consume(Token.Type);

            ASTNode const Operand = parse_expression(Precedence::PREFIX);

            Left = UnaryOpNode{.op = Token.Type, .precision = Type{.kind=Type::Kind::INT32}, .operand = Arena.allocate<ASTNode>(Operand), .loc = tokenLocation(Token)};
        } else {
            Left = parse_primary();
        }

        while (Precedence < getTokenPrecedence(peek().Type)) {
            const struct Token Op = peek();
            consume(Op.Type);

            ASTNode const Right = parse_expression(getTokenPrecedence(Op.Type));

            Left = BinaryOpNode{.op = Op.Type,.precision=Type{.kind=Type::Kind::INT32},.left = Arena.allocate<ASTNode>(Left),.right = Arena.allocate<ASTNode>(Right),.loc = tokenLocation(Op)};
        }
        return Left;
    }

    auto Parser::parse() -> std::vector<ASTNode> {
        std::vector<ASTNode> Astnodes;
        Token Token = peek();
        while (Token.Type != TokenType::EOFTOKEN) {
            if (Token.Type == TokenType::ENUM) {
                Astnodes.push_back(parse_enum());
            }
            else if (Token.Type == TokenType::STRUCT) {
                Astnodes.push_back(parse_struct());
            }
            else if (!TypeTable.contains(peek().Val)) { // support variable & function declarations
                print_error("Only variables or functions can be declared at file root level");
            }
            else {
                Type const Type = parse_type();
                const size_t Length = parse_array_length();
                std::string const Name = peek().Val;
                const SourceLocation Loc = tokenLocation(peek());
                consume(TokenType::IDENTIFIER);
                if (peek().Type == TokenType::LPARAM) {
                    if (Length != 0) {
                        print_error("Functions cannot return arrays");
}
                    Astnodes.push_back(parse_function(Name, Type, Loc));
                }
                else { {
                    Astnodes.push_back(parse_variable_sentence(Name, Type, Loc, Length));
}
}
            }
            Token = peek();
        }
        return Astnodes;
    }

    auto Parser::parse_variable_sentence(const std::string& Name, const Type& Type, const SourceLocation& Loc, size_t Length) -> ASTNode {
        if (peek().Type != TokenType::EQUAL) {
            consume(TokenType::SEMICOLON);
            return VariableDeclareNode{ .name = Name, .type = Type, .length = Length, .info = nullptr, .loc = Loc};
        }
        consume(TokenType::EQUAL);
        ASTNode const Info = parse_expression(Precedence::LOWEST);
        consume(TokenType::SEMICOLON);
        return VariableDeclareNode{.name = Name, .type = Type, .length = Length, .info = Arena.allocate<ASTNode>(Info), .loc = Loc};
    }

    auto Parser::parse_parameter() -> ASTNode {
        VariableDeclareNode Ret;
        Ret.info = nullptr;
        Ret.type = parse_type();
        Ret.length = parse_array_length();
        Ret.name = peek().Val;
        Ret.loc = tokenLocation(peek());
        consume(TokenType::IDENTIFIER);
        if (peek().Type == TokenType::EQUAL) {
            consume(TokenType::EQUAL);
            Ret.info = Arena.allocate<ASTNode>(parse_expression(Precedence::LOWEST));
        }
        else { {
            Ret.info = nullptr;
}
}

        return Ret;
    }

    auto Parser::parse_function(const std::string& Name, const Type& RetValue, const SourceLocation& Loc) -> ASTNode {
        FuncStmtNode Ret;
        Ret.name = Name;
        Ret.retType = RetValue;
        Ret.loc = Loc;
        consume(TokenType::LPARAM);
        while (peek().Type != TokenType::RPARAM) {
            Ret.parameters.push_back(Arena.allocate<ASTNode>(parse_parameter()));
            if (peek().Type != TokenType::RPARAM) {
                consume(TokenType::COMMA);
}
        }
        consume(TokenType::RPARAM);
        if (peek().Type == TokenType::LBRAK) { 
            Ret.code = Arena.allocate<ASTNode>(parse_block());
        } else if (peek().Type == TokenType::SEMICOLON) {
            Ret.code = nullptr;
        } else { 
            Ret.code = Arena.allocate<ASTNode>(parse_sentence());
}
        return Ret; 
    }

    auto Parser::parse_enum() -> ASTNode {
        consume(TokenType::ENUM);
        const Token NameToken = peek();
        std::string const Name = NameToken.Val;
        consume(TokenType::IDENTIFIER);
        consume(TokenType::LBRAK);
        int I = 0;
        EnumDeclNode Ret;
        Ret.name = Name;
        Ret.loc = tokenLocation(NameToken);
        while (peek().Type != TokenType::RBRAK) {
            std::string const MemName = peek().Val;
            consume(TokenType::IDENTIFIER);
            if (peek().Type == TokenType::EQUAL) {
                consume(TokenType::EQUAL);
                I = std::stoi(peek().Val);
                consume(TokenType::INT_SIGNED_32);  
            } 
            Ret.members.emplace_back(MemName,I++);
            if (peek().Type != TokenType::RBRAK) { 
                consume(TokenType::COMMA);
}
        }
        TypeTable.emplace(Name, Type{.kind = Type::Kind::ENUM, .name = Name});
        consume(TokenType::RBRAK);
        return Ret;
    }

    auto Parser::parse_struct() -> ASTNode {
        consume(TokenType::STRUCT);
        const Token NameToken = peek();
        const std::string& Name = NameToken.Val;
        consume(TokenType::IDENTIFIER);
        consume(TokenType::LBRAK);
        StructDeclNode Ret;
        Ret.structName = Name;
        Ret.loc = tokenLocation(NameToken);
        while (peek().Type != TokenType::RBRAK) {
            Type const Type = parse_type();
	    std::string const FieldName = peek().Val;
	    Ret.fields.emplace_back(FieldName, Type);
	    consume(TokenType::IDENTIFIER);
            if (peek().Type != TokenType::RBRAK) {
                consume(TokenType::COMMA);
            }
        }
        TypeTable.emplace(Name, Type{.kind = Type::Kind::STRUCT, .name = Name});
        consume(TokenType::RBRAK);
        return Ret;
    }

    [[noreturn]] void Parser::print_error(const std::string& Msg) {
        if (diagnostics != nullptr) {
            diagnostics->error(tokenLocation(peek()), Msg);
        } else {
            std::cerr << "Error : " << Msg << '\n';
            std::cerr << "Line : " << peek().Line << " Column : " << peek().Column << '\n';
        }
        throw ParseAbort{};
    }
}
