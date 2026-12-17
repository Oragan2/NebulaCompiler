#include "lexer.h"
#include "test_helpers.h"
#include <cstddef>
#include <gtest/gtest.h>
#include <vector>

using nbuFrontend::TokenType;

TEST(LexerTest, KeywordsAndTypes) {
    auto Tokens = nbuTest::lexSource("int32 uint32 int64 uint64 float32 float64 vaddr paddr void return if else enum struct asm");
    ASSERT_GE(Tokens.size(), 16U);
    EXPECT_EQ(Tokens[0].type, TokenType::INT32);
    EXPECT_EQ(Tokens[1].type, TokenType::UINT32);
    EXPECT_EQ(Tokens[2].type, TokenType::INT64);
    EXPECT_EQ(Tokens[3].type, TokenType::UINT64);
    EXPECT_EQ(Tokens[4].type, TokenType::FLOAT32);
    EXPECT_EQ(Tokens[5].type, TokenType::FLOAT64);
    EXPECT_EQ(Tokens[6].type, TokenType::VADDR);
    EXPECT_EQ(Tokens[7].type, TokenType::PADDR);
    EXPECT_EQ(Tokens[8].type, TokenType::VOID);
    EXPECT_EQ(Tokens[9].type, TokenType::RETURN);
    EXPECT_EQ(Tokens[10].type, TokenType::IF);
    EXPECT_EQ(Tokens[11].type, TokenType::ELSE);
    EXPECT_EQ(Tokens[12].type, TokenType::ENUM);
    EXPECT_EQ(Tokens[13].type, TokenType::STRUCT);
    EXPECT_EQ(Tokens[14].type, TokenType::ASM);
    EXPECT_EQ(Tokens.back().type, TokenType::EOFTOKEN);
}

TEST(LexerTest, NumbersAndIdentifiers) {
    auto Tokens = nbuTest::lexSource("int32 x = 42; float32 y = 13.5;");
    ASSERT_EQ(Tokens.size(), 11U);
    EXPECT_EQ(Tokens[0].type, TokenType::INT32);
    EXPECT_EQ(Tokens[1].type, TokenType::IDENTIFIER);
    EXPECT_EQ(Tokens[1].val, "x");
    EXPECT_EQ(Tokens[2].type, TokenType::EQUAL);
    EXPECT_EQ(Tokens[3].type, TokenType::INT_SIGNED_32);
    EXPECT_EQ(Tokens[3].val, "42");
    EXPECT_EQ(Tokens[4].type, TokenType::SEMICOLON);

    EXPECT_EQ(Tokens[5].type, TokenType::FLOAT32);
    EXPECT_EQ(Tokens[6].type, TokenType::IDENTIFIER);
    EXPECT_EQ(Tokens[6].val, "y");
    EXPECT_EQ(Tokens[7].type, TokenType::EQUAL);
    EXPECT_EQ(Tokens[8].type, TokenType::FLOAT_SIGNED_32);
    EXPECT_EQ(Tokens[8].val, "13.5");
    EXPECT_EQ(Tokens[9].type, TokenType::SEMICOLON);
    EXPECT_EQ(Tokens[10].type, TokenType::EOFTOKEN);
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
        EXPECT_EQ(Tokens[I].type, Expected[I]) << "Mismatch at token index " << I;
    }
}

TEST(LexerTest, AsmBlockCapturesRawInstructions) {
    auto Tokens = nbuTest::lexSource("asm { xor rax, rax }");
    ASSERT_EQ(Tokens.size(), 5U);
    EXPECT_EQ(Tokens[0].type, TokenType::ASM);
    EXPECT_EQ(Tokens[1].type, TokenType::LBRAK);
    EXPECT_EQ(Tokens[2].type, TokenType::ASM_INSTRUCTIONS);
    EXPECT_NE(Tokens[2].val.find("xor rax, rax"), std::string::npos);
    EXPECT_EQ(Tokens[3].type, TokenType::RBRAK);
    EXPECT_EQ(Tokens[4].type, TokenType::EOFTOKEN);
}
