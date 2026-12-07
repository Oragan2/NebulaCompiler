#include "test_helpers.h"
#include <gtest/gtest.h>
#include <variant>

using namespace nbuFrontend;

TEST(SemanticTest, ValidProgramProducesZeroErrors) {
    auto nodes = nbuTest::parseSource(R"(
        float32 g = 1.5;
        int32 inc(int32 x) {
            return x + 1;
        }
        int32 main() {
            int32 a = 5;
            a = inc(a);
            return a;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_EQ(errors, 0);
    EXPECT_EQ(warnings, 0);
    EXPECT_TRUE(sem.getGlobals().contains("g"));
    EXPECT_EQ(sem.getGlobals().at("g").type.kind, Type::Kind::FLOAT32);
}

TEST(SemanticTest, ForLoopVariableIsVisibleInsideLoop) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            for (int32 i = 0; i < 10; i = i + 1;) {
                int32 value = i;
            }
            return 0;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_EQ(errors, 0);
    EXPECT_EQ(warnings, 0);
}

TEST(SemanticTest, ForLoopVariableIsNotVisibleAfterLoop) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            for (int32 i = 0; i < 3; i = i + 1;) {
            }
            return i;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_GE(errors, 1);
}

TEST(SemanticTest, ForLoopVariableShadowsOuterVariable) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int64 i = 99;
            for (int32 i = 0; i < 3; i = i + 1;) {
                int32 value = i;
            }
            return 0;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_EQ(errors, 0);

    const auto& mainFn = std::get<FuncStmtNode>(sem.getNodes()[0]);
    const auto& block = std::get<BlockStmtNode>(*mainFn.code);
    const auto& loop = std::get<LoopNode>(*block.codes[1]);
    const auto& loopBody = std::get<BlockStmtNode>(*loop.body);
    const auto& valueDecl = std::get<VariableDeclareNode>(*loopBody.codes[0]);
    const auto& access = std::get<VariableAccessNode>(*valueDecl.info);
    EXPECT_EQ(access.precision.kind, Type::Kind::INT32);
    EXPECT_EQ(access.info.type.kind, Type::Kind::INT32);
}

TEST(SemanticTest, WarnsOnImplicitConversion) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32 signedValue = 1;
            uint32 unsignedValue = signedValue;
            return 0;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_EQ(errors, 0);
    EXPECT_GE(warnings, 1);
}

TEST(SemanticTest, ResolvesFunctionCallArguments) {
    auto nodes = nbuTest::parseSource(R"(
        uint32 inc(uint32 v) {
            return v + 1;
        }
        int32 main() {
            int32 pad = 1;
            int32 x = 3;
            x = inc(x);
            return x;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    ASSERT_EQ(errors, 0);

    const auto& mainFn = std::get<FuncStmtNode>(sem.getNodes()[1]);
    const auto& block = std::get<BlockStmtNode>(*mainFn.code);
    // block.codes[2] is: x = inc(x);
    const auto& mod = std::get<VariableModNode>(*block.codes[2]);
    // Return promotion wraps FuncCallStmtNode
    const auto& promRet = std::get<PromotionNode>(*mod.info);
    const auto& call = std::get<FuncCallStmtNode>(*promRet.info);
    // Arg promotion wraps VariableAccessNode
    ASSERT_TRUE(std::holds_alternative<PromotionNode>(*call.callParameters[0]));
    const auto& promArg = std::get<PromotionNode>(*call.callParameters[0]);
    ASSERT_TRUE(std::holds_alternative<VariableAccessNode>(*promArg.info));
    const auto& varAccess = std::get<VariableAccessNode>(*promArg.info);
    EXPECT_EQ(varAccess.name, "x");
    EXPECT_EQ(varAccess.precision.kind, Type::Kind::INT32);
    EXPECT_EQ(varAccess.info.stackOffset, 4u);
}

TEST(SemanticTest, ReportsUndeclaredVariableAndMissingReturn) {
    auto nodes = nbuTest::parseSource(R"(
        int32 bad() {
            int32 a = unknownVar;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_GE(errors, 2);
}

TEST(SemanticTest, ReportsWrongArgumentCountAndUnknownFunction) {
    auto nodes = nbuTest::parseSource(R"(
        int32 foo(int32 a) { return a; }
        int32 main() {
            foo(1, 2);
            missingFunc();
            return 0;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_GE(errors, 2);
}

TEST(SemanticTest, ComputesStructFieldOffsets) {
    auto nodes = nbuTest::parseSource(R"(
        struct TaskState {
            uint32 back_link,
            vaddr esp0,
            uint32 ss0,
        }
        int32 main() { return 0; }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    ASSERT_EQ(errors, 0);
    ASSERT_TRUE(sem.getStruct().contains("TaskState"));
    const auto& info = sem.getStruct().at("TaskState");
    ASSERT_EQ(info.fields.size(), 3u);
    EXPECT_EQ(info.fields[0].offset, 0u);
    EXPECT_EQ(info.fields[1].offset, 8u);
    EXPECT_EQ(info.fields[2].offset, 16u);
    EXPECT_EQ(info.size, 24u);
}
