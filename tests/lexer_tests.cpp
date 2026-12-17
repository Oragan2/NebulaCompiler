#include "lexer.h"
#include "test_helpers.h"
#include <cstddef>
#include <gtest/gtest.h>
#include <vector>

using nbuFrontend::TokenType;

TEST(LexerTest, KeywordsAndTypes) {
    auto Tokens = nbuTest::lexSource("int32 uint32 int64 uint64 float32 float64 vaddr paddr void return if else enum struct asm");
    ASSERT_GE(Tokens.size(), 16U);
    EXPECT_EQ(Tokens[0].Type, TokenType::INT32);
    EXPECT_EQ(Tokens[1].Type, TokenType::UINT32);
    EXPECT_EQ(Tokens[2].Type, TokenType::INT64);
    EXPECT_EQ(Tokens[3].Type, TokenType::UINT64);
    EXPECT_EQ(Tokens[4].Type, TokenType::FLOAT32);
    EXPECT_EQ(Tokens[5].Type, TokenType::FLOAT64);
    EXPECT_EQ(Tokens[6].Type, TokenType::VADDR);
    EXPECT_EQ(Tokens[7].Type, TokenType::PADDR);
    EXPECT_EQ(Tokens[8].Type, TokenType::VOID);
    EXPECT_EQ(Tokens[9].Type, TokenType::RETURN);
    EXPECT_EQ(Tokens[10].Type, TokenType::IF);
    EXPECT_EQ(Tokens[11].Type, TokenType::ELSE);
    EXPECT_EQ(Tokens[12].Type, TokenType::ENUM);
    EXPECT_EQ(Tokens[13].Type, TokenType::STRUCT);
    EXPECT_EQ(Tokens[14].Type, TokenType::ASM);
    EXPECT_EQ(Tokens.back().Type, TokenType::EOFTOKEN);
}

TEST(LexerTest, NumbersAndIdentifiers) {
    auto Tokens = nbuTest::lexSource("int32 x = 42; float32 y = 13.5;");
    ASSERT_EQ(Tokens.size(), 11U);
    EXPECT_EQ(Tokens[0].Type, TokenType::INT32);
    EXPECT_EQ(Tokens[1].Type, TokenType::IDENTIFIER);
    EXPECT_EQ(Tokens[1].Val, "x");
    EXPECT_EQ(Tokens[2].Type, TokenType::EQUAL);
    EXPECT_EQ(Tokens[3].Type, TokenType::INT_SIGNED_32);
    EXPECT_EQ(Tokens[3].Val, "42");
    EXPECT_EQ(Tokens[4].Type, TokenType::SEMICOLON);

    EXPECT_EQ(Tokens[5].Type, TokenType::FLOAT32);
    EXPECT_EQ(Tokens[6].Type, TokenType::IDENTIFIER);
    EXPECT_EQ(Tokens[6].Val, "y");
    EXPECT_EQ(Tokens[7].Type, TokenType::EQUAL);
    EXPECT_EQ(Tokens[8].Type, TokenType::FLOAT_SIGNED_32);
    EXPECT_EQ(Tokens[8].Val, "13.5");
    EXPECT_EQ(Tokens[9].Type, TokenType::SEMICOLON);
    EXPECT_EQ(Tokens[10].Type, TokenType::EOFTOKEN);
}

TEST(LexerTest, OperatorsAndPunctuation) {
    auto Tokens = nbuTest::lexSource("+ - * / % == != < > <= >= << >> & | ^ && || ^^ A::B . , ( ) { } [ ]");
    std::vector<TokenType> Expected = {
        TokenType::PLUS, TokenType::MINUS, TokenType::STAR, TokenType::SLASH, TokenType::PERCENT,
        TokenType::EQUALEQUAL, TokenType::DIFFERENT, TokenType::LT, TokenType::MT,
        TokenType::LTE, TokenType::MTE, TokenType::SHIFTL, TokenType::SHIFTR,
        TokenType::AND, TokenType::OR, TokenType::XOR,
        TokenType::ANDAND, TokenType::OROR, TokenType::XORXOR,
        TokenType::IDENTIFIER, TokenType::DOUBLEDOT, TokenType::IDENTIFIER,
        TokenType::DOT, TokenType::COMMA,
        TokenType::LPARAM, TokenType::RPARAM, TokenType::LBRAK, TokenType::RBRAK,
        TokenType::LBRACKET, TokenType::RBRACKET,
        TokenType::EOFTOKEN,
    };
    ASSERT_EQ(Tokens.size(), Expected.size());
    for (size_t I = 0; I < Expected.size(); ++I) {
        EXPECT_EQ(Tokens[I].Type, Expected[I]) << "Mismatch at token index " << I;
    }
}

TEST(LexerTest, AsmBlockCapturesRawInstructions) {
    auto Tokens = nbuTest::lexSource("asm { xor rax, rax }");
    ASSERT_EQ(Tokens.size(), 5U);
    EXPECT_EQ(Tokens[0].Type, TokenType::ASM);
    EXPECT_EQ(Tokens[1].Type, TokenType::LBRAK);
    EXPECT_EQ(Tokens[2].Type, TokenType::ASM_INSTRUCTIONS);
    EXPECT_NE(Tokens[2].Val.find("xor rax, rax"), std::string::npos);
    EXPECT_EQ(Tokens[3].Type, TokenType::RBRAK);
    EXPECT_EQ(Tokens[4].Type, TokenType::EOFTOKEN);
}
