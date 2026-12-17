#include "type.h"
#include "parser.h"
#include "lexer.h"
#include "diagnostics.h"
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>
#include <iostream>
#include <sstream>
#include <cctype>
#include <string>

template<class... Ts> struct overloads : Ts... { using Ts::operator()...; };
template<class... Ts> overloads(Ts...) -> overloads<Ts...>;

namespace nbuFrontend {
    Parser::Parser(const std::vector<Token>& tokens) : tokens{tokens}, cursor{0} {}
    Parser::Parser(const std::vector<Token>& tokens, DiagnosticEngine& diagnostics) : tokens{tokens}, cursor{0}, diagnostics{&diagnostics} {}

    std::unordered_set<std::string> readWriteNameTable {
        "read8",
        "read16",
        "read32",
        "read64",
        "write64",
        "write32",
        "write16",
        "write8"
    };

    SourceLocation locationOf(const ASTNode& node) {
        return std::visit([](const auto& n) { return n.loc; }, node);
    }

    //debug function
    std::ostream& operator<<(std::ostream& os, const ASTNode& node) {
        std::visit(overloads {
            [&](const IntAST& n) {os << "int";},
            [&](const FloatAST& n) {os << "float";},
            [&](const ReturnStmtNode& n) {os << "return";},
            [&](const BinaryOpNode& n) {os << "binaryOp";},
            [&](const VariableDeclareNode& n) {os << "varDecl";},
            [&](const VariableAccessNode& n) {os << "varAcc";},
            [&](const ArrayAccessNode& n) {os << "arrayAcc";},
            [&](const UnaryOpNode& n) {os << "unaryOp";},
            [&](const IfStmtNode& n) {os << "if";},
            [&](const BlockStmtNode& n) {os << "block";},
            [&](const FuncStmtNode& n) {os << "funcDec";},
            [&](const FuncCallStmtNode& n) {os << "funcCall";},
            [&](const VariableModNode& n) {os << "varMod";},
            [&](const PromotionNode& n) {os << "Promot";},
            [&](const readAddrNode& n) {os << "read";},
            [&](const writeAddrNode& n) {os << "write";},
            [&](const asmNode& n) {os << "asm";},
            [&](const EnumDeclNode& n) {os << "enum";},
            [&](const EnumAccessNode& n) {os << "enumAcc";},
            [&](const StructDeclNode& n) {os << "struct";},
            [&](const StructAccessNode& n) {os << "structAcc";},
            [&](const LoopNode& n) {os << "loop";},
        },node);
        return os;
    }

    inline const Token& Parser::peek() { return tokens[cursor]; }

    Token Parser::consume(TokenType expected) {
        if (expected == peek().type) {
            return tokens[cursor++];
        }
        print_error((std::string)"received "+peek().type+" Expected "+expected);
    }

    ASTNode Parser::parse_sentence(bool consumeSemicolon) {
        if (peek().type == TokenType::RETURN) 
            return parse_return_sentence(consumeSemicolon);
        if (typeTable.contains(peek().val))
            return parse_variable_sentence(consumeSemicolon);
        if (peek().type == TokenType::IF)
            return parse_if_sentence();
        if (peek().type == TokenType::WHILE)
            return parse_while_sentence();
        if (peek().type == TokenType::FOR)
            return parse_for_sentence();
        if (peek().type == TokenType::IDENTIFIER)
            return parse_identifier_sentence(consumeSemicolon);
        if (peek().type == TokenType::STAR)
            return parse_deref_sentence(consumeSemicolon);
        if (peek().type == TokenType::ASM)
            return parse_asm();
        print_error("Unknow keyword : "+peek().val);
    }

    static std::string toLowerAscii(std::string s) {
        for (char& c : s) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return s;
    }

    static std::string trimAscii(const std::string& s) {
        size_t start = 0;
        while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
        size_t end = s.size();
        while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
        return s.substr(start, end - start);
    }

    static bool isX86RegisterName(const std::string& lower) {
        static const std::unordered_set<std::string> kRegs = {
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
            "gdtr","idtr","ldtr","tr","rflags","eflags","flags"
        };
        return kRegs.count(lower) > 0;
    }

    static AsmOperand parseAsmOperand(const std::string& raw) {
        std::string tok = trimAscii(raw);
        AsmOperand op;
        op.text = tok;
        if (tok.empty()) return op;
        if (tok[0] == '%') {
            op.kind = AsmOperand::Kind::Var;
            op.varName = tok.substr(1);
            return op;
        }
        if (tok.front() == '[' && tok.back() == ']') {
            op.kind = AsmOperand::Kind::Mem;
            return op;
        }
        if (std::isdigit(static_cast<unsigned char>(tok[0])) || tok[0] == '-' || tok[0] == '+') {
            op.kind = AsmOperand::Kind::Imm;
            return op;
        }
        std::string lower = toLowerAscii(tok);
        if (isX86RegisterName(lower)) {
            op.kind = AsmOperand::Kind::Reg;
            op.text = lower;
            return op;
        }
        op.kind = AsmOperand::Kind::Label;
        return op;
    }

    static std::vector<AsmInstruction> parseAsmInstructions(const std::string& rawAsm) {
        std::vector<AsmInstruction> insts;
        std::istringstream iss(rawAsm);
        std::string line;
        while (std::getline(iss, line)) {
            // Strip ';' asm comments
            auto semi = line.find(';');
            if (semi != std::string::npos) line = line.substr(0, semi);
            line = trimAscii(line);
            if (line.empty()) continue;

            // Split mnemonic and operands
            size_t sp = 0;
            while (sp < line.size() && !std::isspace(static_cast<unsigned char>(line[sp]))) ++sp;
            AsmInstruction inst;
            inst.mnemonic = toLowerAscii(line.substr(0, sp));
            std::string rest = trimAscii(line.substr(sp));
            if (!rest.empty()) {
                size_t start = 0;
                int bracketDepth = 0;
                for (size_t i = 0; i <= rest.size(); ++i) {
                    if (i < rest.size()) {
                        if (rest[i] == '[') ++bracketDepth;
                        else if (rest[i] == ']' && bracketDepth > 0) --bracketDepth;
                    }
                    if (i == rest.size() || (rest[i] == ',' && bracketDepth == 0)) {
                        std::string part = trimAscii(rest.substr(start, i - start));
                        if (!part.empty()) {
                            inst.operands.push_back(parseAsmOperand(part));
                        }
                        start = i + 1;
                    }
                }
            }
            insts.push_back(std::move(inst));
        }
        return insts;
    }

    ASTNode Parser::parse_asm() {
        asmNode ret;
        ret.loc = tokenLocation(peek());
        consume(TokenType::ASM);
        consume(TokenType::LBRAK);
        ret.rawAsm = peek().val;
        consume(TokenType::ASM_INSTRUCTIONS);
        consume(TokenType::RBRAK);
        consume(TokenType::LPARAM);
        while (peek().type != TokenType::RPARAM && peek().type != TokenType::EOFTOKEN) {
            if (peek().type == TokenType::IDENTIFIER) {
                ret.clobbers.push_back(toLowerAscii(consume(TokenType::IDENTIFIER).val));
                if (peek().type == TokenType::COMMA) {
                    consume(TokenType::COMMA);
                } else {
                    break;
                }
            } else {
                print_error("Expected register name in asm clobber list, got: " + peek().val);
            }
        }
        consume(TokenType::RPARAM);
        ret.instructions = parseAsmInstructions(ret.rawAsm);
        return ret;
    }

    ASTNode Parser::parse_function_call(const std::string& name, const SourceLocation& loc) {
        FuncCallStmtNode ret;
        ret.loc = loc;
        while (peek().type != TokenType::RPARAM) {
            ASTNode expr = parse_expression(Precedence::LOWEST);
            ret.callParameters.push_back(arena.allocate<ASTNode>(expr));
            if (peek().type != TokenType::RPARAM)
                consume(TokenType::COMMA);
        }
        ret.name = name;
        consume(TokenType::RPARAM);
        return ret;
    }

    ASTNode Parser::parse_identifier_sentence(bool consumeSemicolon) {
        Token info = peek();
        if (readWriteNameTable.contains(info.val)) {
            consume(TokenType::IDENTIFIER);
            consume(TokenType::LPARAM);
            ASTNode addr = parse_expression(Precedence::LOWEST);
            if (info.val.find("read") != std::string::npos) {
                readAddrNode ret;
                ret.loc = tokenLocation(info);
                ret.quantity = std::stoi(info.val.data()+4)/8;
                ret.addr = arena.allocate<ASTNode>(addr);
                consume(TokenType::RPARAM);
                if (consumeSemicolon)
                    consume(TokenType::SEMICOLON);
                return ret;
            }
            else {
                writeAddrNode ret;
                ret.loc = tokenLocation(info);
                ret.quantity = std::stoi(info.val.data()+5)/8;
                ret.addr = arena.allocate<ASTNode>(addr);
                consume(TokenType::COMMA);
                ret.value = arena.allocate<ASTNode>(parse_expression(Precedence::LOWEST));
                consume(TokenType::RPARAM);
                if (consumeSemicolon)
                    consume(TokenType::SEMICOLON);
                return ret;
            }
        }
        if (TokenType::LPARAM == tokens[cursor+1].type) {
            consume(TokenType::IDENTIFIER);
            consume(TokenType::LPARAM);
            ASTNode ret = parse_function_call(info.val, tokenLocation(info));
            if (consumeSemicolon)
                consume(TokenType::SEMICOLON);
            return ret;
        }
        if (tokens[cursor+1].type == TokenType::EQUAL || tokens[cursor+1].type == TokenType::DOT ||
            tokens[cursor+1].type == TokenType::LBRACKET || tokens[cursor+1].type == TokenType::PLUSEQUAL ||
            tokens[cursor+1].type == TokenType::MINUSEQUAL || tokens[cursor+1].type == TokenType::STAREQUAL ||
            tokens[cursor+1].type == TokenType::DIVIDEEQUAL) {
            VariableModNode ret;
            ret.loc = tokenLocation(info);
            ret.variable = arena.allocate<ASTNode>(parse_primary());
            TokenType op;
            if (peek().type == TokenType::PLUSEQUAL || peek().type == TokenType::MINUSEQUAL || peek().type == TokenType::STAREQUAL || peek().type == TokenType::DIVIDEEQUAL)
                op = peek().type;
            else
                op = TokenType::EQUAL;
            consume(op);
            ASTNode expr = parse_expression(Precedence::LOWEST);
            ret.info = arena.allocate<ASTNode>(expr);
            ret.op = op;
            if (consumeSemicolon)
                consume(TokenType::SEMICOLON);
            return ret;
        }
        print_error("Unknown identifer: " + info.val);
    }

    ASTNode Parser::parse_deref_sentence(bool consumeSemicolon) {
        ASTNode variable = parse_expression(Precedence::PREFIX);
        if (!std::holds_alternative<VariableAccessNode>(variable)) {
            print_error("Only variable accesses can be dereferenced");
        }
        VariableModNode ret;
        ret.loc = locationOf(variable);
        ret.variable = arena.allocate<ASTNode>(variable);
        consume(TokenType::EQUAL);
        ret.info = arena.allocate<ASTNode>(parse_expression(Precedence::LOWEST));
        if (consumeSemicolon)
            consume(TokenType::SEMICOLON);
        return ret;
    }

    ASTNode Parser::parse_if_sentence() {
        IfStmtNode ret;
        ret.loc = tokenLocation(peek());
        consume(TokenType::IF);
        consume(TokenType::LPARAM);
        ASTNode condition = parse_expression(Precedence::LOWEST);
        ret.condition = arena.allocate<ASTNode>(condition);
        consume(TokenType::RPARAM);

        if (peek().type == TokenType::LBRAK) 
            ret.ifNode = arena.allocate<ASTNode>(parse_block());
        else 
            ret.ifNode = arena.allocate<ASTNode>(parse_sentence());
        
        if (peek().type == TokenType::ELSE) {
            consume(TokenType::ELSE);
            ret.elseNode = arena.allocate<ASTNode>(parse_sentence());
        }
        else
            ret.elseNode = nullptr;

        return ret;
    }

    ASTNode Parser::parse_while_sentence() {
        LoopNode ret;
        ret.loc = tokenLocation(peek());
        consume(TokenType::WHILE);
        consume(TokenType::LPARAM);
        ASTNode condition = parse_expression(Precedence::LOWEST);
        ret.condition = arena.allocate<ASTNode>(condition);
        consume(TokenType::RPARAM);
        ASTNode block = parse_block();
        ret.body = arena.allocate<ASTNode>(block);
        ret.EndLoopLine = nullptr;
        ret.initField = nullptr;
        return ret;
    }

    ASTNode Parser::parse_for_sentence() {
        LoopNode ret;
        ret.loc = tokenLocation(peek());
        consume(TokenType::FOR);
        consume(TokenType::LPARAM);

        if (peek().type != TokenType::SEMICOLON)
            ret.initField = arena.allocate<ASTNode>(parse_sentence());
        else {
            ret.initField = nullptr;
            consume(TokenType::SEMICOLON);
        }

        if (peek().type != TokenType::SEMICOLON)
            ret.condition = arena.allocate<ASTNode>(parse_expression(Precedence::LOWEST));
        else
            ret.condition = nullptr;
        consume(TokenType::SEMICOLON);

        if (peek().type != TokenType::RPARAM) {
            ret.EndLoopLine = arena.allocate<ASTNode>(parse_sentence(false));
            if (peek().type == TokenType::SEMICOLON)
                consume(TokenType::SEMICOLON);
        }
        else
            ret.EndLoopLine = nullptr;

        consume(TokenType::RPARAM);
        ASTNode block = parse_block();
        ret.body = arena.allocate<ASTNode>(block);
        return ret;
    }

    ASTNode Parser::parse_block() {
        BlockStmtNode ret;
        ret.loc = tokenLocation(peek());
        consume(TokenType::LBRAK);
        while (peek().type != TokenType::RBRAK) {
            ret.codes.push_back(arena.allocate<ASTNode>(parse_sentence()));
        }
        consume(TokenType::RBRAK);
        return ret;
    }

    Type Parser::parse_type() {
        if (!typeTable.contains(peek().val))
            print_error("Unknown type : "+peek().val);
        Type type = typeTable[peek().val];
        consume(peek().type);
        while (peek().type == TokenType::STAR) {
            consume(TokenType::STAR);
            ++type.pointerLevel;
        }
        return type;
    }

    size_t Parser::parse_array_length() {
        if (peek().type != TokenType::LBRACKET)
            return 0;
        consume(TokenType::LBRACKET);
        if (peek().type != TokenType::INT_SIGNED_32)
            print_error("Array length must be a positive integer");
        const Token lengthToken = consume(TokenType::INT_SIGNED_32);
        const size_t length = std::stoull(lengthToken.val);
        consume(TokenType::RBRACKET);
        if (length == 0)
            print_error("Array length must be greater than zero");
        return length;
    }

    ASTNode Parser::parse_variable_sentence(bool consumeSemicolon) {
        VariableDeclareNode ret;
        ret.type = parse_type();
        ret.length = parse_array_length();
        ret.name = peek().val;
        ret.loc = tokenLocation(peek());
        consume(TokenType::IDENTIFIER);
        ret.info = nullptr;
        if (peek().type == TokenType::EQUAL) {
            consume(TokenType::EQUAL);
            ASTNode info = parse_expression(Precedence::LOWEST);
            ret.info = arena.allocate<ASTNode>(info);
        }
        else 
            ret.info = nullptr;

        if (consumeSemicolon)
            consume(TokenType::SEMICOLON);

        return ret;
    }

    ASTNode Parser::parse_return_sentence(bool consumeSemicolon) {
        const SourceLocation loc = tokenLocation(peek());
        consume(TokenType::RETURN);
        ASTNode expr = parse_expression(Precedence::LOWEST);
        if (consumeSemicolon)
            consume(TokenType::SEMICOLON);
        return ReturnStmtNode{arena.allocate<ASTNode>(expr), loc};
    }

    ASTNode Parser::parse_primary() {
        if (readWriteNameTable.contains(peek().val)) {
            const Token nameToken = peek();
            std::string name = nameToken.val;
            consume(TokenType::IDENTIFIER);
            consume(TokenType::LPARAM);
            ASTNode addr = parse_expression(Precedence::LOWEST);
            if (name.find("read") != std::string::npos) {
                readAddrNode ret;
                ret.loc = tokenLocation(nameToken);
                ret.quantity = std::stoi(name.data()+4)/8;
                ret.addr = arena.allocate<ASTNode>(addr);
                consume(TokenType::RPARAM);
                return ret;
            }
            else
                print_error("Write can't be used as an expression");
        }
        else if (TokenType::IDENTIFIER == peek().type) {
            const Token nameToken = peek();
            const std::string& name = nameToken.val;
            ASTNode ret;
            consume(TokenType::IDENTIFIER);
            if (TokenType::LPARAM == peek().type) {
                consume(TokenType::LPARAM);
                ret = parse_function_call(name, tokenLocation(nameToken));
            }
            else if (TokenType::DOUBLEDOT == peek().type) {
                consume(TokenType::DOUBLEDOT);
                const Token memberToken = peek();
                std::string memName = memberToken.val;
                consume(TokenType::IDENTIFIER);
                ret = EnumAccessNode{.enumName = name, .enumMember = memName, .loc = tokenLocation(memberToken)};
            }
            else {
                ret = VariableAccessNode{.name = name, .loc = tokenLocation(nameToken)};
                if (peek().type == TokenType::LBRACKET) {
                    consume(TokenType::LBRACKET);
                    ASTNode index = parse_expression(Precedence::LOWEST);
                    consume(TokenType::RBRACKET);
                    ret = ArrayAccessNode{
                        .name = name,
                        .precision = Type{Type::Kind::INT32},
                        .index = arena.allocate<ASTNode>(index),
                        .loc = tokenLocation(nameToken)
                    };
                }
            }
            while (TokenType::DOT == peek().type) {
                consume(TokenType::DOT);
                const Token fieldToken = peek();
                std::string fieldName = fieldToken.val;
                consume(TokenType::IDENTIFIER);
                ret = StructAccessNode{.baseType = Type{Type::Kind::INT32}, .finalType = Type{Type::Kind::INT32}, .firstPart = arena.allocate<ASTNode>(ret), .fieldName = fieldName, .loc = tokenLocation(fieldToken)};
            }
            return ret;
        }
        else {
            if (peek().type == TokenType::INT_SIGNED_32) {
                const Token number = consume(TokenType::INT_SIGNED_32);
                return IntAST{.value = std::stoll(number.val), .precision = Type{.kind = Type::Kind::INT32}, .loc = tokenLocation(number)};
            }
            if (peek().type == TokenType::FLOAT_SIGNED_32) {
                const Token number = consume(TokenType::FLOAT_SIGNED_32);
                return FloatAST{.value = std::stod(number.val), .precision = Type{.kind = Type::Kind::FLOAT32}, .loc = tokenLocation(number)};
            }
        }
        print_error("Unknown type: "+peek().type);
    }

    Precedence get_token_precedence(TokenType type) {
        switch(type) {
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

    ASTNode Parser::parse_expression(int precedence) {
        Token token = peek();
        ASTNode left;

        if (token.type == TokenType::STAR) {
            consume(token.type);
            ASTNode operand = parse_expression(Precedence::PREFIX);
            if (!std::holds_alternative<VariableAccessNode>(operand)) {
                print_error("Only variable accesses can be dereferenced");
            }
            VariableAccessNode access = std::get<VariableAccessNode>(operand);
            ++access.derefLevel;
            left = access;
        } else if (token.type == TokenType::EXCLAMATION ||
            token.type == TokenType::NOT ||
            token.type == TokenType::MINUS) {
            
            consume(token.type);

            ASTNode operand = parse_expression(Precedence::PREFIX);

            left = UnaryOpNode{.op = token.type, .precision = Type{Type::Kind::INT32}, .operand = arena.allocate<ASTNode>(operand), .loc = tokenLocation(token)};
        } else {
            left = parse_primary();
        }

        while (precedence < get_token_precedence(peek().type)) {
            Token op = peek();
            consume(op.type);

            ASTNode right = parse_expression(get_token_precedence(op.type));

            left = BinaryOpNode{.op = op.type,.precision=Type{Type::Kind::INT32},.left = arena.allocate<ASTNode>(left),.right = arena.allocate<ASTNode>(right),.loc = tokenLocation(op)};
        }
        return left;
    }

    std::vector<ASTNode> Parser::parse() {
        std::vector<ASTNode> astnodes;
        Token token = peek();
        while (token.type != TokenType::EOFTOKEN) {
            if (token.type == TokenType::ENUM) {
                astnodes.push_back(parse_enum());
            }
            else if (token.type == TokenType::STRUCT) {
                astnodes.push_back(parse_struct());
            }
            else if (typeTable.find(peek().val) == typeTable.end()) { // support variable & function declarations
                print_error("Only variables or functions can be declared at file root level");
            }
            else {
                Type type = parse_type();
                const size_t length = parse_array_length();
                std::string name = peek().val;
                const SourceLocation loc = tokenLocation(peek());
                consume(TokenType::IDENTIFIER);
                if (peek().type == TokenType::LPARAM) {
                    if (length != 0)
                        print_error("Functions cannot return arrays");
                    astnodes.push_back(parse_function(name, type, loc));
                }
                else
                    astnodes.push_back(parse_variable_sentence(name, type, loc, length));
            }
            token = peek();
        }
        return astnodes;
    }

    ASTNode Parser::parse_variable_sentence(const std::string& name, Type type, const SourceLocation& loc, size_t length) {
        if (peek().type != TokenType::EQUAL) {
            consume(TokenType::SEMICOLON);
            return VariableDeclareNode{ .name = name, .type = type, .length = length, .info = nullptr, .loc = loc};
        }
        consume(TokenType::EQUAL);
        ASTNode info = parse_expression(Precedence::LOWEST);
        consume(TokenType::SEMICOLON);
        return VariableDeclareNode{.name = name, .type = type, .length = length, .info = arena.allocate<ASTNode>(info), .loc = loc};
    }

    ASTNode Parser::parse_parameter() {
        VariableDeclareNode ret;
        ret.info = nullptr;
        ret.type = parse_type();
        ret.length = parse_array_length();
        ret.name = peek().val;
        ret.loc = tokenLocation(peek());
        consume(TokenType::IDENTIFIER);
        if (peek().type == TokenType::EQUAL) {
            consume(TokenType::EQUAL);
            ret.info = arena.allocate<ASTNode>(parse_expression(Precedence::LOWEST));
        }
        else
            ret.info = nullptr;

        return ret;
    }

    ASTNode Parser::parse_function(const std::string& name, Type retValue, const SourceLocation& loc) {
        FuncStmtNode ret;
        ret.name = name;
        ret.retType = retValue;
        ret.loc = loc;
        consume(TokenType::LPARAM);
        while (peek().type != TokenType::RPARAM) {
            ret.parameters.push_back(arena.allocate<ASTNode>(parse_parameter()));
            if (peek().type != TokenType::RPARAM)
                consume(TokenType::COMMA);
        }
        consume(TokenType::RPARAM);
        if (peek().type == TokenType::LBRAK) 
            ret.code = arena.allocate<ASTNode>(parse_block());
        else if (peek().type == TokenType::SEMICOLON)
            ret.code = nullptr;
        else 
            ret.code = arena.allocate<ASTNode>(parse_sentence());
        return ret; 
    }

    ASTNode Parser::parse_enum() {
        consume(TokenType::ENUM);
        const Token nameToken = peek();
        std::string name = nameToken.val;
        consume(TokenType::IDENTIFIER);
        consume(TokenType::LBRAK);
        int i = 0;
        EnumDeclNode ret;
        ret.name = name;
        ret.loc = tokenLocation(nameToken);
        while (peek().type != TokenType::RBRAK) {
            std::string memName = peek().val;
            consume(TokenType::IDENTIFIER);
            if (peek().type == TokenType::EQUAL) {
                consume(TokenType::EQUAL);
                i = std::stoi(peek().val);
                consume(TokenType::INT_SIGNED_32);  
            } 
            ret.members.emplace_back(memName,i++);
            if (peek().type != TokenType::RBRAK) 
                consume(TokenType::COMMA);
        }
        typeTable.emplace(name, Type{.kind = Type::Kind::ENUM, .name = name});
        consume(TokenType::RBRAK);
        return ret;
    }

    ASTNode Parser::parse_struct() {
        consume(TokenType::STRUCT);
        const Token nameToken = peek();
        const std::string& name = nameToken.val;
        consume(TokenType::IDENTIFIER);
        consume(TokenType::LBRAK);
        StructDeclNode ret;
        ret.structName = name;
        ret.loc = tokenLocation(nameToken);
        while (peek().type != TokenType::RBRAK) {
            Type type = parse_type();
	    std::string fieldName = peek().val;
	    ret.fields.emplace_back(fieldName, type);
	    consume(TokenType::IDENTIFIER);
            if (peek().type != TokenType::RBRAK) {
                consume(TokenType::COMMA);
            }
        }
        typeTable.emplace(name, Type{.kind = Type::Kind::STRUCT, .name = name});
        consume(TokenType::RBRAK);
        return ret;
    }

    [[noreturn]] void Parser::print_error(const std::string& msg) {
        if (diagnostics != nullptr) {
            diagnostics->error(tokenLocation(peek()), msg);
        } else {
            std::cerr << "Error : " << msg << std::endl;
            std::cerr << "Line : " << peek().line << " Column : " << peek().column << std::endl;
        }
        throw ParseAbort{};
    }
}
