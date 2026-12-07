#include "test_helpers.h"
#include <gtest/gtest.h>
#include <variant>

using namespace nbuFrontend;

TEST(ParserTest, ParsesGlobalVariableDeclaration) {
    auto nodes = nbuTest::parseSource("float32 cart = 13.5; int32 uninit;");
    ASSERT_EQ(nodes.size(), 2u);

    ASSERT_TRUE(std::holds_alternative<VariableDeclareNode>(nodes[0]));
    const auto& g0 = std::get<VariableDeclareNode>(nodes[0]);
    EXPECT_EQ(g0.name, "cart");
    EXPECT_EQ(g0.type.kind, Type::Kind::FLOAT32);
    ASSERT_NE(g0.info, nullptr);
    ASSERT_TRUE(std::holds_alternative<Float32LiteralNode>(*g0.info));
    EXPECT_FLOAT_EQ(std::get<Float32LiteralNode>(*g0.info).value, 13.5f);

    ASSERT_TRUE(std::holds_alternative<VariableDeclareNode>(nodes[1]));
    const auto& g1 = std::get<VariableDeclareNode>(nodes[1]);
    EXPECT_EQ(g1.name, "uninit");
    EXPECT_EQ(g1.type.kind, Type::Kind::INT32);
    EXPECT_EQ(g1.info, nullptr);
}

TEST(ParserTest, ParsesOperatorPrecedence) {
    auto nodes = nbuTest::parseSource("int32 main() { return 1 + 2 * 3; }");
    ASSERT_EQ(nodes.size(), 1u);
    const auto& fn = std::get<FuncStmtNode>(nodes[0]);
    const auto& block = std::get<BlockStmtNode>(*fn.code);
    ASSERT_EQ(block.codes.size(), 1u);
    const auto& ret = std::get<ReturnStmtNode>(*block.codes[0]);
    ASSERT_TRUE(std::holds_alternative<BinaryOpNode>(*ret.expression));

    const auto& add = std::get<BinaryOpNode>(*ret.expression);
    EXPECT_EQ(add.op, TokenType::PLUS);
    EXPECT_TRUE(std::holds_alternative<Int32LiteralNode>(*add.left));
    ASSERT_TRUE(std::holds_alternative<BinaryOpNode>(*add.right));
    const auto& mul = std::get<BinaryOpNode>(*add.right);
    EXPECT_EQ(mul.op, TokenType::STAR);
}

TEST(ParserTest, ParsesStructAndEnumDeclarations) {
    auto nodes = nbuTest::parseSource(R"(
        enum Flags {
            A = 1,
            B = 2
        }
        struct Pair {
            uint32 first,
            vaddr ptr,
        }
    )");
    ASSERT_EQ(nodes.size(), 2u);

    ASSERT_TRUE(std::holds_alternative<EnumDeclNode>(nodes[0]));
    const auto& en = std::get<EnumDeclNode>(nodes[0]);
    EXPECT_EQ(en.name, "Flags");
    ASSERT_EQ(en.members.size(), 2u);
    EXPECT_EQ(en.members[0].first, "A");
    EXPECT_EQ(en.members[0].second, 1);

    ASSERT_TRUE(std::holds_alternative<StructDeclNode>(nodes[1]));
    const auto& st = std::get<StructDeclNode>(nodes[1]);
    EXPECT_EQ(st.structName, "Pair");
    ASSERT_EQ(st.fields.size(), 2u);
    EXPECT_EQ(st.fields[0].first, "first");
    EXPECT_EQ(st.fields[0].second.kind, Type::Kind::UINT32);
    EXPECT_EQ(st.fields[1].first, "ptr");
    EXPECT_EQ(st.fields[1].second.kind, Type::Kind::VADDR);
}

TEST(ParserTest, ParsesIfElseAndFunctionCalls) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            if (1 == 1)
                foo(42);
            else
                return 0;
        }
    )");
    ASSERT_EQ(nodes.size(), 1u);
    const auto& fn = std::get<FuncStmtNode>(nodes[0]);
    const auto& block = std::get<BlockStmtNode>(*fn.code);
    ASSERT_EQ(block.codes.size(), 1u);
    ASSERT_TRUE(std::holds_alternative<IfStmtNode>(*block.codes[0]));

    const auto& ifNode = std::get<IfStmtNode>(*block.codes[0]);
    ASSERT_NE(ifNode.condition, nullptr);
    ASSERT_NE(ifNode.ifNode, nullptr);
    ASSERT_NE(ifNode.elseNode, nullptr);
    ASSERT_TRUE(std::holds_alternative<FuncCallStmtNode>(*ifNode.ifNode));
    const auto& call = std::get<FuncCallStmtNode>(*ifNode.ifNode);
    EXPECT_EQ(call.name, "foo");
    EXPECT_EQ(call.callParameters.size(), 1u);
}

TEST(ParserTest, ParsesForLoopWithoutTrailingUpdateSemicolon) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            for (int32 i = 0; i < 3; i = i + 1) {
            }
            return 0;
        }
    )");
    ASSERT_EQ(nodes.size(), 1u);
    const auto& fn = std::get<FuncStmtNode>(nodes[0]);
    const auto& block = std::get<BlockStmtNode>(*fn.code);
    ASSERT_EQ(block.codes.size(), 2u);
    ASSERT_TRUE(std::holds_alternative<LoopNode>(*block.codes[0]));

    const auto& loop = std::get<LoopNode>(*block.codes[0]);
    ASSERT_NE(loop.initField, nullptr);
    ASSERT_NE(loop.condition, nullptr);
    ASSERT_NE(loop.EndLoopLine, nullptr);
    ASSERT_TRUE(std::holds_alternative<VariableDeclareNode>(*loop.initField));
    EXPECT_EQ(std::get<VariableDeclareNode>(*loop.initField).name, "i");
    ASSERT_TRUE(std::holds_alternative<VariableModNode>(*loop.EndLoopLine));
}
