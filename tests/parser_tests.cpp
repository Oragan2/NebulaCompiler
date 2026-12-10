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
    ASSERT_TRUE(std::holds_alternative<FloatAST>(*g0.info));
    EXPECT_DOUBLE_EQ(std::get<FloatAST>(*g0.info).value, 13.5);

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
    EXPECT_TRUE(std::holds_alternative<IntAST>(*add.left));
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

TEST(ParserTest, ParsesInfiniteForLoop) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            for (;;) {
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
    EXPECT_EQ(loop.initField, nullptr);
    EXPECT_EQ(loop.condition, nullptr);
    EXPECT_EQ(loop.EndLoopLine, nullptr);
    ASSERT_NE(loop.body, nullptr);
}


TEST(ParserTest, ParsesPointerDeclarationLevels) {
    auto nodes = nbuTest::parseSource(R"(
        int32* a;
        int32** b;
        float64*** c;
        int32** main(int32* p) {
            int32* local;
            return p;
        }
    )");
    ASSERT_EQ(nodes.size(), 4u);

    EXPECT_EQ(std::get<VariableDeclareNode>(nodes[0]).type.pointerLevel, 1u);
    EXPECT_EQ(std::get<VariableDeclareNode>(nodes[1]).type.pointerLevel, 2u);
    EXPECT_EQ(std::get<VariableDeclareNode>(nodes[2]).type.pointerLevel, 3u);

    const auto& fn = std::get<FuncStmtNode>(nodes[3]);
    EXPECT_EQ(fn.retType.pointerLevel, 2u);
    ASSERT_EQ(fn.parameters.size(), 1u);
    EXPECT_EQ(std::get<VariableDeclareNode>(*fn.parameters[0]).type.pointerLevel, 1u);

    const auto& block = std::get<BlockStmtNode>(*fn.code);
    ASSERT_EQ(block.codes.size(), 2u);
    EXPECT_EQ(std::get<VariableDeclareNode>(*block.codes[0]).type.pointerLevel, 1u);
}

TEST(ParserTest, ParsesDereferenceLevelsOnAccesses) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32** p;
            int32 v = **p;
            *p = 3;
            return v;
        }
    )");
    ASSERT_EQ(nodes.size(), 1u);
    const auto& fn = std::get<FuncStmtNode>(nodes[0]);
    const auto& block = std::get<BlockStmtNode>(*fn.code);
    ASSERT_EQ(block.codes.size(), 4u);

    const auto& vDecl = std::get<VariableDeclareNode>(*block.codes[1]);
    ASSERT_TRUE(std::holds_alternative<VariableAccessNode>(*vDecl.info));
    EXPECT_EQ(std::get<VariableAccessNode>(*vDecl.info).derefLevel, 2u);

    const auto& mod = std::get<VariableModNode>(*block.codes[2]);
    ASSERT_TRUE(std::holds_alternative<VariableAccessNode>(*mod.variable));
    EXPECT_EQ(std::get<VariableAccessNode>(*mod.variable).derefLevel, 1u);
}


TEST(ParserTest, ParsesArrayDeclarationsAndAccesses) {
    auto nodes = nbuTest::parseSource(R"(
        int32[4] global;
        int32 main() {
            int32[3] local;
            local[1] = 5;
            global[2] = local[1];
            return local[0];
        }
    )");
    ASSERT_EQ(nodes.size(), 2u);

    const auto& globalDecl = std::get<VariableDeclareNode>(nodes[0]);
    EXPECT_EQ(globalDecl.name, "global");
    EXPECT_EQ(globalDecl.length, 4u);
    EXPECT_EQ(globalDecl.type.kind, Type::Kind::INT32);

    const auto& fn = std::get<FuncStmtNode>(nodes[1]);
    const auto& block = std::get<BlockStmtNode>(*fn.code);
    ASSERT_EQ(block.codes.size(), 4u);

    const auto& localDecl = std::get<VariableDeclareNode>(*block.codes[0]);
    EXPECT_EQ(localDecl.name, "local");
    EXPECT_EQ(localDecl.length, 3u);

    const auto& localWrite = std::get<VariableModNode>(*block.codes[1]);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*localWrite.variable));
    const auto& localAccess = std::get<ArrayAccessNode>(*localWrite.variable);
    EXPECT_EQ(localAccess.name, "local");
    ASSERT_TRUE(std::holds_alternative<IntAST>(*localAccess.index));
    EXPECT_EQ(std::get<IntAST>(*localAccess.index).value, 1);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*localWrite.info));
    EXPECT_EQ(std::get<IntAST>(*localWrite.info).value, 5);

    const auto& globalWrite = std::get<VariableModNode>(*block.codes[2]);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*globalWrite.variable));
    const auto& globalAccess = std::get<ArrayAccessNode>(*globalWrite.variable);
    EXPECT_EQ(globalAccess.name, "global");
    ASSERT_TRUE(std::holds_alternative<IntAST>(*globalAccess.index));
    EXPECT_EQ(std::get<IntAST>(*globalAccess.index).value, 2);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*globalWrite.info));
    EXPECT_EQ(std::get<ArrayAccessNode>(*globalWrite.info).name, "local");

    const auto& ret = std::get<ReturnStmtNode>(*block.codes[3]);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*ret.expression));
    EXPECT_EQ(std::get<ArrayAccessNode>(*ret.expression).name, "local");
}

TEST(ParserTest, ParsesArraysOfPointers) {
    auto nodes = nbuTest::parseSource(R"(
        int32*[3] table;
        int32 main() {
            int32*[2] local;
            return 0;
        }
    )");
    ASSERT_EQ(nodes.size(), 2u);
    const auto& globalDecl = std::get<VariableDeclareNode>(nodes[0]);
    EXPECT_EQ(globalDecl.length, 3u);
    EXPECT_EQ(globalDecl.type.pointerLevel, 1u);

    const auto& fn = std::get<FuncStmtNode>(nodes[1]);
    const auto& block = std::get<BlockStmtNode>(*fn.code);
    const auto& localDecl = std::get<VariableDeclareNode>(*block.codes[0]);
    EXPECT_EQ(localDecl.length, 2u);
    EXPECT_EQ(localDecl.type.pointerLevel, 1u);
}

TEST(ParserTest, ParsesAsmBlockWithClobbersAndVarOperands) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32 x = 5;
            asm {
                mov rax, %x
                mov cr3, rax
            }(rax, cr3)
            return 0;
        }
    )");
    ASSERT_EQ(nodes.size(), 1u);
    const auto& fn = std::get<FuncStmtNode>(nodes[0]);
    const auto& block = std::get<BlockStmtNode>(*fn.code);
    ASSERT_EQ(block.codes.size(), 3u);
    ASSERT_TRUE(std::holds_alternative<asmNode>(*block.codes[1]));
    const auto& a = std::get<asmNode>(*block.codes[1]);
    ASSERT_EQ(a.clobbers.size(), 2u);
    EXPECT_EQ(a.clobbers[0], "rax");
    EXPECT_EQ(a.clobbers[1], "cr3");
    ASSERT_EQ(a.instructions.size(), 2u);
    EXPECT_EQ(a.instructions[0].mnemonic, "mov");
    EXPECT_EQ(a.instructions[0].operands[0].kind, AsmOperand::Kind::Reg);
    EXPECT_EQ(a.instructions[0].operands[0].text, "rax");
    EXPECT_EQ(a.instructions[0].operands[1].kind, AsmOperand::Kind::Var);
    EXPECT_EQ(a.instructions[0].operands[1].varName, "x");
    EXPECT_EQ(a.instructions[1].operands[0].kind, AsmOperand::Kind::Reg);
    EXPECT_EQ(a.instructions[1].operands[0].text, "cr3");
}
