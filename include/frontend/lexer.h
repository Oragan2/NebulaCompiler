#ifndef LEXER_HPP
#define LEXER_HPP

#include <cstdint>

#include "diagnostics.h"

#include <fstream>
#include <utility>
#include <vector>
#include <string>

namespace nbuFrontend {
    // the one marked as done mean they are printable to the console
    enum class TokenType {
        RETURN, //done
        INT_SIGNED_32, //done
        SEMICOLON, //done
        PLUS, //done
        MINUS, //done
        STAR, //done
        SLASH, //done
        PERCENT, //done
        AND, //done
        OR, //done
        XOR, //done
        NOT, //done
        EXCLAMATION, //done
        SHIFTL, //done
        SHIFTR, //done
        IDENTIFIER,
        INT32, //done
        UINT32, //done
        EQUAL, //done
        EQUALEQUAL, //done
        DIFFERENT, //done
        LT, //done
        MT, //done
        LTE, //done
        MTE, //done
        ANDAND, //done
        OROR, //done
        XORXOR, //done
        IF, //done
        ELSE, //done
        LPARAM, //done
        RPARAM, //done
        LBRAK, //done
        RBRAK, //done
        LBRACKET, //done
        RBRACKET, //done
        COMMA, //done
        FLOAT64, //done
        FLOAT32, //done
        INT64, //done
        UINT64, //done
        FLOAT_SIGNED_32, //done
        VADDR, //done
        PADDR, //done
        ASM, // done
        ASM_INSTRUCTIONS, // done
        ENUM, //done
        STRUCT, //done
        DOT, //done
        DOUBLEDOT, //done
        VOID, //done
        EOFTOKEN, //done
        FOR,
        WHILE,
        PLUSEQUAL,
        MINUSEQUAL,
        STAREQUAL,
        DIVIDEEQUAL,
    };

    struct Token {
        TokenType Type;
        std::string Val;
        unsigned int Column;
        unsigned int Line;

        Token(TokenType Token, std::string  Value, unsigned int Col, unsigned int Li) : Type{Token}, Val{std::move(Value)}, Column{Col}, Line{Li} {}
        Token(TokenType TokenT, unsigned int Col, unsigned int Li) : Token{TokenT, "", Col, Li} {}
    }; 

    inline SourceLocation tokenLocation(const Token& Token) {
        return SourceLocation{.line=Token.Line, .column=Token.Column, .length=static_cast<unsigned int>(Token.Val.empty() ? 1 : Token.Val.size())};
    }

    enum class State : uint8_t { START, TEXT, NUMBER };

    std::vector<Token> lexer(std::istream& File);
    std::ostream& operator<<(std::ostream& Os, TokenType Token);
    std::string operator+(const std::string& Str, TokenType Token);
    std::string_view tokenToStr(TokenType Token);
}

#endif
