#include "lexer.h"
#include <cctype>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace nbuFrontend {
namespace {
  const std::unordered_map<char, nbuFrontend::TokenType>& getSymboleTable() {
    static const std::unordered_map<char, nbuFrontend::TokenType> KSymboleTable{
      {'+', TokenType::PLUS},
      {'*', TokenType::STAR},
      {'-', TokenType::MINUS},
      {'/', TokenType::SLASH},
      {'%', TokenType::PERCENT},
      {'&', TokenType::AND},
      {'|', TokenType::OR},
      {'^', TokenType::XOR},
      {'~', TokenType::NOT},
      {'!', TokenType::EXCLAMATION},
      {'=', TokenType::EQUAL},
      {';', TokenType::SEMICOLON},
      {'<', TokenType::LT},
      {'>', TokenType::MT},
      {'(', TokenType::LPARAM},
      {')', TokenType::RPARAM},
      {'{', TokenType::LBRAK},
      {'}', TokenType::RBRAK},
      {'[', TokenType::LBRACKET},
      {']', TokenType::RBRACKET},
      {',', TokenType::COMMA},
      {'.', TokenType::DOT},
    };
    return KSymboleTable;
  }

  const std::unordered_map<std::string, nbuFrontend::TokenType>& getKeywordMap() {
    static const std::unordered_map<std::string, nbuFrontend::TokenType> KKeywordMap{
      {"return", TokenType::RETURN},
      {"<<", TokenType::SHIFTL},
      {">>", TokenType::SHIFTR},
      {"int32", TokenType::INT32},
      {"uint32", TokenType::UINT32},
      {"&&", TokenType::ANDAND},
      {"||", TokenType::OROR},
      {"^^", TokenType::XORXOR},
      {"<=", TokenType::LTE},
      {">=", TokenType::MTE},
      {"==", TokenType::EQUALEQUAL},
      {"!=", TokenType::DIFFERENT},
      {"if", TokenType::IF},
      {"else", TokenType::ELSE},
      {"float32", TokenType::FLOAT32},
      {"float64", TokenType::FLOAT64},
      {"int64", TokenType::INT64},
      {"uint64", TokenType::UINT64},
      {"vaddr", TokenType::VADDR},
      {"paddr", TokenType::PADDR},
      {"asm", TokenType::ASM},
      {"enum", TokenType::ENUM},
      {"struct", TokenType::STRUCT},
      {"::", TokenType::DOUBLEDOT},
      {"void", TokenType::VOID},
      {"for", TokenType::FOR},
      {"while", TokenType::WHILE},
      {"+=", TokenType::PLUSEQUAL},
      {"-=", TokenType::MINUSEQUAL},
      {"*=", TokenType::STAREQUAL},
      {"/=", TokenType::DIVIDEEQUAL},
    };
    return KKeywordMap;
  }
} // namespace

  auto operator<<(std::ostream &Os, TokenType Token) -> std::ostream & {
    Os << tokenToStr(Token);
    return Os;
  }

  auto operator+(const std::string& Str, TokenType Token) -> std::string {
    return Str+std::string(tokenToStr(Token));
  }

  std::string_view tokenToStr(TokenType Token) {
    switch (Token) {
    case TokenType::INT_SIGNED_32:
      return "valInt32";
    case TokenType::STAR:
      return "*";
    case TokenType::PLUS:
      return "+";
    case TokenType::RETURN:
      return "return";
    case TokenType::SEMICOLON:
      return ";";
    case TokenType::EOFTOKEN:
      return "EOF";
    case TokenType::EXCLAMATION:
      return "!";
    case TokenType::AND:
      return "&";
    case TokenType::MINUS:
      return "-";
    case TokenType::SLASH:
      return "/";
    case TokenType::PERCENT:
      return "%";
    case TokenType::OR:
      return "|";
    case TokenType::XOR:
      return "^";
    case TokenType::NOT:
      return "~";
    case TokenType::SHIFTL:
      return "<<";
    case TokenType::SHIFTR:
      return ">>";
    case TokenType::IDENTIFIER:
      return "identifier";
    case TokenType::INT32:
      return "int32";
    case TokenType::UINT32:
      return "uint32";
    case TokenType::EQUAL:
      return "=";
    case TokenType::EQUALEQUAL:
      return "==";
    case TokenType::DIFFERENT:
      return "!=";
    case TokenType::LT:
      return "<";
    case TokenType::MT:
      return ">";
    case TokenType::LTE:
      return "<=";
    case TokenType::MTE:
      return ">=";
    case TokenType::ANDAND:
      return "&&";
    case TokenType::OROR:
      return "||";
    case TokenType::XORXOR:
      return "^^";
    case TokenType::IF:
      return "if";
    case TokenType::ELSE:
      return "else";
    case TokenType::LPARAM:
      return "(";
    case TokenType::RPARAM:
      return ")";
    case TokenType::LBRAK:
      return "{";
    case TokenType::RBRAK:
      return "}";
    case TokenType::LBRACKET:
      return "[";
    case TokenType::RBRACKET:
      return "]";
    case TokenType::COMMA:
      return ",";
    case TokenType::FLOAT32:
      return "float32";
    case TokenType::FLOAT64:
      return "float64";
    case TokenType::INT64:
      return "int64";
    case TokenType::UINT64:
      return "uint64";
    case TokenType::FLOAT_SIGNED_32:
      return "valFloat32";
    case TokenType::VADDR:
      return "vaddr";
    case TokenType::PADDR:
      return "paddr";
    case TokenType::ASM:
      return "asm";
    case TokenType::ASM_INSTRUCTIONS:
      return "asm instructions";
    case TokenType::ENUM:
      return "enum";
    case TokenType::STRUCT:
      return "struct";
    case TokenType::DOT:
      return ".";
    case TokenType::DOUBLEDOT:
      return "::";
    case TokenType::VOID:
      return "void";
    case TokenType::FOR:
      return "for";
    case TokenType::WHILE:
      return "while";
    case TokenType::PLUSEQUAL:
      return "+=";
    case TokenType::MINUSEQUAL:
      return "-=";
    case TokenType::STAREQUAL:
      return "*=";
    case TokenType::DIVIDEEQUAL:
      return "/=";
    default:
      return "TODO";
    }
  }

  auto lexer(std::istream &File) -> std::vector<Token> {
    std::vector<Token> Tokens;
    std::string Word;
    unsigned int Column = 1;
    unsigned int Line = 1;

    State State = State::START;
    char C = 0;

    auto const FlushToken = [&] -> void {
      if (Word.empty()) {
        return;
}
      if (State == State::TEXT) {
        if (!getKeywordMap().contains(Word)) {
          Tokens.emplace_back(TokenType::IDENTIFIER,Word,Column,Line);
        } else {
          Tokens.emplace_back(getKeywordMap().at(Word),Word,Column,Line);
}
      }
      else if (State == State::NUMBER) {
        if (Word.find('.') > Word.length()) {
          Tokens.emplace_back(TokenType::INT_SIGNED_32,Word,Column,Line);
        } else {
          Tokens.emplace_back(TokenType::FLOAT_SIGNED_32,Word,Column,Line);
}
      }
      Column += Word.length();
      Word.clear();
      State = State::START;
    };

    auto const HandleSymbole = [&] -> void {
      char Tmpc = 0;
      if (File.get(Tmpc)) {
        std::string const Tmp = std::string(1,C)+Tmpc;
        if (getKeywordMap().contains(Tmp)) {
          Tokens.emplace_back(getKeywordMap().at(Tmp), Tmp, Column, Line);
          Column += 2;
          return;
        }
      }
      Tokens.emplace_back(getSymboleTable().at(C),std::string(1,C),Column,Line);
      ++Column;
      File.unget();
    };

    while (File.get(C)) {
      switch (State) {
      case State::START:
        if (std::isspace(C) != 0) {
          if (C == '\n') {
            Column = 1;
            Line += 1;
          } else {
            ++Column;
          }
          continue;
        }
        if (getSymboleTable().contains(C)) {
          HandleSymbole();
          continue;
        }
        State = (std::isdigit(C) != 0) ? State::NUMBER : State::TEXT;
        Word += C;
        break;
      case State::NUMBER:
        if ((std::isdigit(C) != 0) || C == '.') { {
          Word += C;
        } } else {
          FlushToken();

          if (getSymboleTable().contains(C)) { {
            HandleSymbole();
          } } else if (std::isspace(C) == 0) {
            State = State::TEXT;
            Word += C;
          }
          else if (C == '\n') {
            Column = 1;
            Line += 1;
          }
          else {
            ++Column;
          }
        }
        break;
      case State::TEXT:
        if ((std::isalnum(C) != 0) || C == '_') { {
          Word += C;
        } } else if (C == ':') {
          char const NextC = static_cast<int8_t>(File.get());
          if (C == NextC) {
            FlushToken();
            Tokens.emplace_back(TokenType::DOUBLEDOT, "::",Column, Line);
            Column += 2;
            if (getSymboleTable().contains(C)) { {
              HandleSymbole();
            } } else if (std::isspace(C) == 0) {
              State = (std::isdigit(C) != 0) ? State::NUMBER : State::TEXT;
            }
          }
          else {
            File.unget();
          }
        }
        else if (Word == "asm") {
          Tokens.emplace_back(TokenType::ASM, Word, Column, Line);
          Column += 3;
          Word.clear();

          char NextC = 0;
          while (File.get(NextC) && (std::isspace(NextC) != 0)) { 
            if (NextC == '\n') {Column = 1; Line++;} else {Column++;}
}
          
          if (NextC == '{') {
            Tokens.emplace_back(TokenType::LBRAK, "{", Column++, Line);

            std::string RawAsm;
            while (File.get(NextC) && NextC != '}') {
              RawAsm += NextC;
              if (NextC == '\n') {Column = 1; Line++;} else {Column++;};
            }

            Tokens.emplace_back(TokenType::ASM_INSTRUCTIONS, RawAsm, Column, Line);
            Tokens.emplace_back(TokenType::RBRAK, "}", Column++, Line);

            State = State::START;
            continue;
          }
        }
        else {
          FlushToken();
          if (getSymboleTable().contains(C)) { {
            HandleSymbole();
          } } else if (std::isspace(C) == 0) {
            State = (std::isdigit(C) != 0) ? State::NUMBER : State::TEXT;
            Word += C;
          }
          else if (C == '\n') {
            Column = 1;
            Line += 1;
          }
          else {
            ++Column;
          }
        }
        break;
      }
    }

    FlushToken();

    Tokens.emplace_back(TokenType::EOFTOKEN,"\0",Column,Line);
    
    return Tokens;
  }
}