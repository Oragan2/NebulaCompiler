#include "lexer.h"
#include "parser.h"
#include "test_helpers.h"
#include <gtest/gtest.h>
#include <variant>

using namespace nbuFrontend;

TEST(ParserTest, ParsesGlobalVariableDeclaration) {
    auto Nodes = nbuTest::parseSource("float32 cart = 13.5; int32 uninit;");
    ASSERT_EQ(Nodes.size(), 2U);

    ASSERT_TRUE(std::holds_alternative<VariableDeclareNode>(Nodes[0]));
    const auto& G0 = std::get<VariableDeclareNode>(Nodes[0]);
    EXPECT_EQ(G0.name, "cart");
    EXPECT_EQ(G0.type.kind, Type::Kind::FLOAT32);
    ASSERT_NE(G0.info, nullptr);
    ASSERT_TRUE(std::holds_alternative<FloatAST>(*G0.info));
    EXPECT_DOUBLE_EQ(std::get<FloatAST>(*G0.info).value, 13.5);

    ASSERT_TRUE(std::holds_alternative<VariableDeclareNode>(Nodes[1]));
    const auto& G1 = std::get<VariableDeclareNode>(Nodes[1]);
    EXPECT_EQ(G1.name, "uninit");
    EXPECT_EQ(G1.type.kind, Type::Kind::INT32);
    EXPECT_EQ(G1.info, nullptr);
}

TEST(ParserTest, ParsesOperatorPrecedence) {
    auto Nodes = nbuTest::parseSource("int32 main() { return 1 + 2 * 3; }");
    ASSERT_EQ(Nodes.size(), 1U);
    const auto& Fn = std::get<FuncStmtNode>(Nodes[0]);
    const auto& Block = std::get<BlockStmtNode>(*Fn.code);
    ASSERT_EQ(Block.codes.size(), 1U);
    const auto& Ret = std::get<ReturnStmtNode>(*Block.codes[0]);
    ASSERT_TRUE(std::holds_alternative<BinaryOpNode>(*Ret.expression));

    const auto& Add = std::get<BinaryOpNode>(*Ret.expression);
    EXPECT_EQ(Add.op, TokenType::PLUS);
    EXPECT_TRUE(std::holds_alternative<IntAST>(*Add.left));
    ASSERT_TRUE(std::holds_alternative<BinaryOpNode>(*Add.right));
    const auto& Mul = std::get<BinaryOpNode>(*Add.right);
    EXPECT_EQ(Mul.op, TokenType::STAR);
}

TEST(ParserTest, ParsesStructAndEnumDeclarations) {
    auto Nodes = nbuTest::parseSource(R"(
        enum Flags {
            A = 1,
            B = 2
        }
        struct Pair {
            uint32 first,
            vaddr ptr,
        }
    )");
    ASSERT_EQ(Nodes.size(), 2U);

    ASSERT_TRUE(std::holds_alternative<EnumDeclNode>(Nodes[0]));
    const auto& En = std::get<EnumDeclNode>(Nodes[0]);
    EXPECT_EQ(En.name, "Flags");
    ASSERT_EQ(En.members.size(), 2U);
    EXPECT_EQ(En.members[0].first, "A");
    EXPECT_EQ(En.members[0].second, 1);

    ASSERT_TRUE(std::holds_alternative<StructDeclNode>(Nodes[1]));
    const auto& St = std::get<StructDeclNode>(Nodes[1]);
    EXPECT_EQ(St.structName, "Pair");
    ASSERT_EQ(St.fields.size(), 2U);
    EXPECT_EQ(St.fields[0].first, "first");
    EXPECT_EQ(St.fields[0].second.kind, Type::Kind::UINT32);
    EXPECT_EQ(St.fields[1].first, "ptr");
    EXPECT_EQ(St.fields[1].second.kind, Type::Kind::VADDR);
}

TEST(ParserTest, ParsesIfElseAndFunctionCalls) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            if (1 == 1)
                foo(42);
            else
                return 0;
        }
    )");
    ASSERT_EQ(Nodes.size(), 1U);
    const auto& Fn = std::get<FuncStmtNode>(Nodes[0]);
    const auto& Block = std::get<BlockStmtNode>(*Fn.code);
    ASSERT_EQ(Block.codes.size(), 1U);
    ASSERT_TRUE(std::holds_alternative<IfStmtNode>(*Block.codes[0]));

    const auto& IfNode = std::get<IfStmtNode>(*Block.codes[0]);
    ASSERT_NE(IfNode.condition, nullptr);
    ASSERT_NE(IfNode.ifNode, nullptr);
    ASSERT_NE(IfNode.elseNode, nullptr);
    ASSERT_TRUE(std::holds_alternative<FuncCallStmtNode>(*IfNode.ifNode));
    const auto& Call = std::get<FuncCallStmtNode>(*IfNode.ifNode);
    EXPECT_EQ(Call.name, "foo");
    EXPECT_EQ(Call.callParameters.size(), 1U);
}

TEST(ParserTest, ParsesForLoopWithoutTrailingUpdateSemicolon) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            for (int32 i = 0; i < 3; i = i + 1) {
            }
            return 0;
        }
    )");
    ASSERT_EQ(Nodes.size(), 1U);
    const auto& Fn = std::get<FuncStmtNode>(Nodes[0]);
    const auto& Block = std::get<BlockStmtNode>(*Fn.code);
    ASSERT_EQ(Block.codes.size(), 2U);
    ASSERT_TRUE(std::holds_alternative<LoopNode>(*Block.codes[0]));

    const auto& Loop = std::get<LoopNode>(*Block.codes[0]);
    ASSERT_NE(Loop.initField, nullptr);
    ASSERT_NE(Loop.condition, nullptr);
    ASSERT_NE(Loop.EndLoopLine, nullptr);
    ASSERT_TRUE(std::holds_alternative<VariableDeclareNode>(*Loop.initField));
    EXPECT_EQ(std::get<VariableDeclareNode>(*Loop.initField).name, "i");
    ASSERT_TRUE(std::holds_alternative<VariableModNode>(*Loop.EndLoopLine));
}

TEST(ParserTest, ParsesInfiniteForLoop) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            for (;;) {
            }
            return 0;
        }
    )");
    ASSERT_EQ(Nodes.size(), 1U);
    const auto& Fn = std::get<FuncStmtNode>(Nodes[0]);
    const auto& Block = std::get<BlockStmtNode>(*Fn.code);
    ASSERT_EQ(Block.codes.size(), 2U);
    ASSERT_TRUE(std::holds_alternative<LoopNode>(*Block.codes[0]));

    const auto& Loop = std::get<LoopNode>(*Block.codes[0]);
    EXPECT_EQ(Loop.initField, nullptr);
    EXPECT_EQ(Loop.condition, nullptr);
    EXPECT_EQ(Loop.EndLoopLine, nullptr);
    ASSERT_NE(Loop.body, nullptr);
}


TEST(ParserTest, ParsesPointerDeclarationLevels) {
    auto Nodes = nbuTest::parseSource(R"(
        int32* a;
        int32** b;
        float64*** c;
        int32** main(int32* p) {
            int32* local;
            return p;
        }
    )");
    ASSERT_EQ(Nodes.size(), 4U);

    EXPECT_EQ(std::get<VariableDeclareNode>(Nodes[0]).type.pointerLevel, 1U);
    EXPECT_EQ(std::get<VariableDeclareNode>(Nodes[1]).type.pointerLevel, 2U);
    EXPECT_EQ(std::get<VariableDeclareNode>(Nodes[2]).type.pointerLevel, 3U);

    const auto& Fn = std::get<FuncStmtNode>(Nodes[3]);
    EXPECT_EQ(Fn.retType.pointerLevel, 2U);
    ASSERT_EQ(Fn.parameters.size(), 1U);
    EXPECT_EQ(std::get<VariableDeclareNode>(*Fn.parameters[0]).type.pointerLevel, 1U);

    const auto& Block = std::get<BlockStmtNode>(*Fn.code);
    ASSERT_EQ(Block.codes.size(), 2U);
    EXPECT_EQ(std::get<VariableDeclareNode>(*Block.codes[0]).type.pointerLevel, 1U);
}

TEST(ParserTest, ParsesDereferenceLevelsOnAccesses) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32** p;
            int32 v = **p;
            *p = 3;
            return v;
        }
    )");
    ASSERT_EQ(Nodes.size(), 1U);
    const auto& Fn = std::get<FuncStmtNode>(Nodes[0]);
    const auto& Block = std::get<BlockStmtNode>(*Fn.code);
    ASSERT_EQ(Block.codes.size(), 4U);

    const auto& VDecl = std::get<VariableDeclareNode>(*Block.codes[1]);
    ASSERT_TRUE(std::holds_alternative<VariableAccessNode>(*VDecl.info));
    EXPECT_EQ(std::get<VariableAccessNode>(*VDecl.info).derefLevel, 2U);

    const auto& Mod = std::get<VariableModNode>(*Block.codes[2]);
    ASSERT_TRUE(std::holds_alternative<VariableAccessNode>(*Mod.variable));
    EXPECT_EQ(std::get<VariableAccessNode>(*Mod.variable).derefLevel, 1U);
}


TEST(ParserTest, ParsesArrayDeclarationsAndAccesses) {
    auto Nodes = nbuTest::parseSource(R"(
        int32[4] global;
        int32 main() {
            int32[3] local;
            local[1] = 5;
            global[2] = local[1];
            return local[0];
        }
    )");
    ASSERT_EQ(Nodes.size(), 2U);

    const auto& GlobalDecl = std::get<VariableDeclareNode>(Nodes[0]);
    EXPECT_EQ(GlobalDecl.name, "global");
    EXPECT_EQ(GlobalDecl.length, 4U);
    EXPECT_EQ(GlobalDecl.type.kind, Type::Kind::INT32);

    const auto& Fn = std::get<FuncStmtNode>(Nodes[1]);
    const auto& Block = std::get<BlockStmtNode>(*Fn.code);
    ASSERT_EQ(Block.codes.size(), 4U);

    const auto& LocalDecl = std::get<VariableDeclareNode>(*Block.codes[0]);
    EXPECT_EQ(LocalDecl.name, "local");
    EXPECT_EQ(LocalDecl.length, 3U);

    const auto& LocalWrite = std::get<VariableModNode>(*Block.codes[1]);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*LocalWrite.variable));
    const auto& LocalAccess = std::get<ArrayAccessNode>(*LocalWrite.variable);
    EXPECT_EQ(LocalAccess.name, "local");
    ASSERT_TRUE(std::holds_alternative<IntAST>(*LocalAccess.index));
    EXPECT_EQ(std::get<IntAST>(*LocalAccess.index).value, 1);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*LocalWrite.info));
    EXPECT_EQ(std::get<IntAST>(*LocalWrite.info).value, 5);

    const auto& GlobalWrite = std::get<VariableModNode>(*Block.codes[2]);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*GlobalWrite.variable));
    const auto& GlobalAccess = std::get<ArrayAccessNode>(*GlobalWrite.variable);
    EXPECT_EQ(GlobalAccess.name, "global");
    ASSERT_TRUE(std::holds_alternative<IntAST>(*GlobalAccess.index));
    EXPECT_EQ(std::get<IntAST>(*GlobalAccess.index).value, 2);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*GlobalWrite.info));
    EXPECT_EQ(std::get<ArrayAccessNode>(*GlobalWrite.info).name, "local");

    const auto& Ret = std::get<ReturnStmtNode>(*Block.codes[3]);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*Ret.expression));
    EXPECT_EQ(std::get<ArrayAccessNode>(*Ret.expression).name, "local");
}

TEST(ParserTest, ParsesArraysOfPointers) {
    auto Nodes = nbuTest::parseSource(R"(
        int32*[3] table;
        int32 main() {
            int32*[2] local;
            return 0;
        }
    )");
    ASSERT_EQ(Nodes.size(), 2U);
    const auto& GlobalDecl = std::get<VariableDeclareNode>(Nodes[0]);
    EXPECT_EQ(GlobalDecl.length, 3U);
    EXPECT_EQ(GlobalDecl.type.pointerLevel, 1U);

    const auto& Fn = std::get<FuncStmtNode>(Nodes[1]);
    const auto& Block = std::get<BlockStmtNode>(*Fn.code);
    const auto& LocalDecl = std::get<VariableDeclareNode>(*Block.codes[0]);
    EXPECT_EQ(LocalDecl.length, 2U);
    EXPECT_EQ(LocalDecl.type.pointerLevel, 1U);
}

TEST(ParserTest, ParsesAsmBlockWithClobbersAndVarOperands) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32 x = 5;
            asm {
                mov rax, %x
                mov cr3, rax
            }(rax, cr3)
            return 0;
        }
    )");
    ASSERT_EQ(Nodes.size(), 1U);
    const auto& Fn = std::get<FuncStmtNode>(Nodes[0]);
    const auto& Block = std::get<BlockStmtNode>(*Fn.code);
    ASSERT_EQ(Block.codes.size(), 3U);
    ASSERT_TRUE(std::holds_alternative<asmNode>(*Block.codes[1]));
    const auto& A = std::get<asmNode>(*Block.codes[1]);
    ASSERT_EQ(A.clobbers.size(), 2U);
    EXPECT_EQ(A.clobbers[0], "rax");
    EXPECT_EQ(A.clobbers[1], "cr3");
    ASSERT_EQ(A.instructions.size(), 2U);
    EXPECT_EQ(A.instructions[0].mnemonic, "mov");
    EXPECT_EQ(A.instructions[0].operands[0].kind, AsmOperand::Kind::Reg);
    EXPECT_EQ(A.instructions[0].operands[0].text, "rax");
    EXPECT_EQ(A.instructions[0].operands[1].kind, AsmOperand::Kind::Var);
    EXPECT_EQ(A.instructions[0].operands[1].varName, "x");
    EXPECT_EQ(A.instructions[1].operands[0].kind, AsmOperand::Kind::Reg);
    EXPECT_EQ(A.instructions[1].operands[0].text, "cr3");
}
