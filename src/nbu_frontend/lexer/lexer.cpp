#include "lexer.h"
#include <cctype>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace nbuFrontend {
  static std::unordered_map<char, TokenType> SymboleTable{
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

  static std::unordered_map<std::string, TokenType> KeywordMap{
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

  auto operator<<(std::ostream &Os, TokenType Token) -> std::ostream & {
    Os << token_to_str(Token);
    return Os;
  }

  auto operator+(const std::string& Str, TokenType Token) -> std::string {
    return Str+token_to_str(Token);
  }

  std::string_view token_to_str(TokenType Token) {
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
    std::string word;
    unsigned int Column = 1;
    unsigned int Line = 1;

    State State = State::START;
    char c = 0;

    auto const FlushToken = [&] -> void {
      if (word.empty()) {
        return;
}
      if (State == State::TEXT) {
        if (!KeywordMap.contains(word)) {
          Tokens.emplace_back(TokenType::IDENTIFIER,word,Column,Line);
        } else {
          Tokens.emplace_back(KeywordMap[word],word,Column,Line);
}
      }
      else if (State == State::NUMBER) {
        if (word.find('.') > word.length()) {
          Tokens.emplace_back(TokenType::INT_SIGNED_32,word,Column,Line);
        } else {
          Tokens.emplace_back(TokenType::FLOAT_SIGNED_32,word,Column,Line);
}
      }
      Column += word.length();
      word.clear();
      State = State::START;
    };

    auto const HandleSymbole = [&] -> void {
      char Tmpc = 0;
      if (File.get(Tmpc)) {
        std::string const tmp = std::string(1,c)+Tmpc;
        if (KeywordMap.contains(tmp)) {
          Tokens.emplace_back(KeywordMap[tmp], tmp, Column, Line);
          Column += 2;
          return;
        }
      }
      Tokens.emplace_back(SymboleTable[c],std::string(1,c),Column,Line);
      ++Column;
      File.unget();
    };

    while (File.get(c)) {
      switch (State) {
      case State::START:
        if (std::isspace(c) != 0) {
          if (c == '\n') {
            Column = 1;
            Line += 1;
          } else {
            ++Column;
          }
          continue;
        }
        if (SymboleTable.contains(c)) {
          HandleSymbole();
          continue;
        }
        State = (std::isdigit(c) != 0) ? State::NUMBER : State::TEXT;
        word += c;
        break;
      case State::NUMBER:
        if ((std::isdigit(c) != 0) || c == '.') { {
          word += c;
        } } else {
          FlushToken();

          if (SymboleTable.contains(c)) { {
            HandleSymbole();
          } } else if (std::isspace(c) == 0) {
            State = State::TEXT;
            word += c;
          }
          else if (c == '\n') {
            Column = 1;
            Line += 1;
          }
          else {
            ++Column;
          }
        }
        break;
      case State::TEXT:
        if ((std::isalnum(c) != 0) || c == '_') { {
          word += c;
        } } else if (c == ':') {
          char const NextC = File.get();
          if (c == NextC) {
            FlushToken();
            Tokens.emplace_back(TokenType::DOUBLEDOT, "::",Column, Line);
            Column += 2;
            if (SymboleTable.contains(c)) { {
              HandleSymbole();
            } } else if (std::isspace(c) == 0) {
              State = (std::isdigit(c) != 0) ? State::NUMBER : State::TEXT;
            }
          }
          else {
            File.unget();
          }
        }
        else if (word == "asm") {
          Tokens.emplace_back(TokenType::ASM, word, Column, Line);
          Column += 3;
          word.clear();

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
          if (SymboleTable.contains(c)) { {
            HandleSymbole();
          } } else if (std::isspace(c) == 0) {
            State = (std::isdigit(c) != 0) ? State::NUMBER : State::TEXT;
            word += c;
          }
          else if (c == '\n') {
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