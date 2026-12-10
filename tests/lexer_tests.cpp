#include "test_helpers.h"
#include <gtest/gtest.h>

using nbuFrontend::TokenType;

TEST(LexerTest, KeywordsAndTypes) {
    auto tokens = nbuTest::lexSource("int32 uint32 int64 uint64 float32 float64 vaddr paddr void return if else enum struct asm");
    ASSERT_GE(tokens.size(), 16u);
    EXPECT_EQ(tokens[0].type, TokenType::INT32);
    EXPECT_EQ(tokens[1].type, TokenType::UINT32);
    EXPECT_EQ(tokens[2].type, TokenType::INT64);
    EXPECT_EQ(tokens[3].type, TokenType::UINT64);
    EXPECT_EQ(tokens[4].type, TokenType::FLOAT32);
    EXPECT_EQ(tokens[5].type, TokenType::FLOAT64);
    EXPECT_EQ(tokens[6].type, TokenType::VADDR);
    EXPECT_EQ(tokens[7].type, TokenType::PADDR);
    EXPECT_EQ(tokens[8].type, TokenType::VOID);
    EXPECT_EQ(tokens[9].type, TokenType::RETURN);
    EXPECT_EQ(tokens[10].type, TokenType::IF);
    EXPECT_EQ(tokens[11].type, TokenType::ELSE);
    EXPECT_EQ(tokens[12].type, TokenType::ENUM);
    EXPECT_EQ(tokens[13].type, TokenType::STRUCT);
    EXPECT_EQ(tokens[14].type, TokenType::ASM);
    EXPECT_EQ(tokens.back().type, TokenType::EOFTOKEN);
}

TEST(LexerTest, NumbersAndIdentifiers) {
    auto tokens = nbuTest::lexSource("int32 x = 42; float32 y = 13.5;");
    ASSERT_EQ(tokens.size(), 11u);
    EXPECT_EQ(tokens[0].type, TokenType::INT32);
    EXPECT_EQ(tokens[1].type, TokenType::IDENTIFIER);
    EXPECT_EQ(tokens[1].val, "x");
    EXPECT_EQ(tokens[2].type, TokenType::EQUAL);
    EXPECT_EQ(tokens[3].type, TokenType::INT_SIGNED_32);
    EXPECT_EQ(tokens[3].val, "42");
    EXPECT_EQ(tokens[4].type, TokenType::SEMICOLON);

    EXPECT_EQ(tokens[5].type, TokenType::FLOAT32);
    EXPECT_EQ(tokens[6].type, TokenType::IDENTIFIER);
    EXPECT_EQ(tokens[6].val, "y");
    EXPECT_EQ(tokens[7].type, TokenType::EQUAL);
    EXPECT_EQ(tokens[8].type, TokenType::FLOAT_SIGNED_32);
    EXPECT_EQ(tokens[8].val, "13.5");
    EXPECT_EQ(tokens[9].type, TokenType::SEMICOLON);
    EXPECT_EQ(tokens[10].type, TokenType::EOFTOKEN);
}

TEST(LexerTest, OperatorsAndPunctuation) {
    auto tokens = nbuTest::lexSource("+ - * / % == != < > <= >= << >> & | ^ && || ^^ A::B . , ( ) { } [ ]");
    std::vector<TokenType> expected = {
        TokenType::PLUS, TokenType::MINUS, TokenType::STAR, TokenType::SLASH, TokenType::PERCENT,
        TokenType::EQUALEQUAL, TokenType::DIFFERENT, TokenType::LT, TokenType::MT,
        TokenType::LTE, TokenType::MTE, TokenType::SHIFTL, TokenType::SHIFTR,
        TokenType::AND, TokenType::OR, TokenType::XOR,
        TokenType::ANDAND, TokenType::OROR, TokenType::XORXOR,
        TokenType::IDENTIFIER, TokenType::DOUBLEDOT, TokenType::IDENTIFIER,
        TokenType::DOT, TokenType::COMMA,
        TokenType::LPARAM, TokenType::RPARAM, TokenType::LBRAK, TokenType::RBRAK,
        TokenType::LBRACKET, TokenType::RBRACKET,
        TokenType::EOFTOKEN
    };
    ASSERT_EQ(tokens.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(tokens[i].type, expected[i]) << "Mismatch at token index " << i;
    }
}

TEST(LexerTest, AsmBlockCapturesRawInstructions) {
    auto tokens = nbuTest::lexSource("asm { xor rax, rax }");
    ASSERT_EQ(tokens.size(), 5u);
    EXPECT_EQ(tokens[0].type, TokenType::ASM);
    EXPECT_EQ(tokens[1].type, TokenType::LBRAK);
    EXPECT_EQ(tokens[2].type, TokenType::ASM_INSTRUCTIONS);
    EXPECT_NE(tokens[2].val.find("xor rax, rax"), std::string::npos);
    EXPECT_EQ(tokens[3].type, TokenType::RBRAK);
    EXPECT_EQ(tokens[4].type, TokenType::EOFTOKEN);
}
