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

TEST(SemanticTest, AsmBlockClobberWarningsAndSpecialRegErrors) {
    // Missing base register in () -> warning, 0 errors
    {
        auto nodes = nbuTest::parseSource(R"(
            int32 main() {
                int32 x = 1;
                asm {
                    mov rax, %x
                }()
                return 0;
            }
        )");
        Semantic sem(nodes);
        auto [errors, warnings] = sem.semanticAnalyses();
        EXPECT_EQ(errors, 0);
        EXPECT_EQ(warnings, 1);
    }

    // Missing cr3 in () -> error
    {
        auto nodes = nbuTest::parseSource(R"(
            int32 main() {
                asm {
                    mov cr3, rax
                }(rax)
                return 0;
            }
        )");
        Semantic sem(nodes);
        auto [errors, warnings] = sem.semanticAnalyses();
        EXPECT_EQ(errors, 1);
        EXPECT_EQ(warnings, 0);
    }

    // Declared rax and cr3 -> 0 errors, 0 warnings
    {
        auto nodes = nbuTest::parseSource(R"(
            int32 main() {
                int32 x = 1;
                asm {
                    mov rax, %x
                    mov cr3, rax
                }(rax, cr3)
                return 0;
            }
        )");
        Semantic sem(nodes);
        auto [errors, warnings] = sem.semanticAnalyses();
        EXPECT_EQ(errors, 0);
        EXPECT_EQ(warnings, 0);
    }
}


TEST(SemanticTest, AllowsDereferenceWithinPointerLevel) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32** p;
            int32* q = *p;
            int32 v = **p;
            *p = q;
            return v;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_EQ(errors, 0);

    const auto& mainFn = std::get<FuncStmtNode>(sem.getNodes()[0]);
    const auto& block = std::get<BlockStmtNode>(*mainFn.code);
    const auto& pDecl = std::get<VariableDeclareNode>(*block.codes[0]);
    EXPECT_EQ(pDecl.type.pointerLevel, 2u);
    EXPECT_EQ(pDecl.vInfo.size, 8u);

    const auto& qDecl = std::get<VariableDeclareNode>(*block.codes[1]);
    EXPECT_EQ(qDecl.type.pointerLevel, 1u);
    EXPECT_EQ(qDecl.vInfo.stackOffset, 8u);
    const auto& qInit = std::get<VariableAccessNode>(*qDecl.info);
    EXPECT_EQ(qInit.derefLevel, 1u);
    EXPECT_EQ(qInit.precision.pointerLevel, 1u);

    const auto& vDecl = std::get<VariableDeclareNode>(*block.codes[2]);
    const auto& vInit = std::get<VariableAccessNode>(*vDecl.info);
    EXPECT_EQ(vInit.derefLevel, 2u);
    EXPECT_EQ(vInit.precision.kind, Type::Kind::INT32);
    EXPECT_EQ(vInit.precision.pointerLevel, 0u);
}

TEST(SemanticTest, RejectsDereferenceBeyondPointerLevel) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32* p;
            int32 v = **p;
            return v;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_GE(errors, 1);
}

TEST(SemanticTest, RejectsPointerLevelMismatch) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32* p;
            int32** q = p;
            return 0;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_GE(errors, 1);
}

TEST(SemanticTest, TypesLiteralNodesFromSurroundingTypes) {
    auto nodes = nbuTest::parseSource(R"(
        int64 a = 1;
        float64 b = 1.5;
        uint32 c = 2;
        int32 main() {
            int64 d = 1 + 2;
            float64 e = 1.5 + 2.5;
            int64 f = -3;
            return 0;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_EQ(errors, 0);
    EXPECT_EQ(warnings, 0);

    const auto& aDecl = std::get<VariableDeclareNode>(sem.getNodes()[0]);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*aDecl.info));
    EXPECT_EQ(std::get<IntAST>(*aDecl.info).precision.kind, Type::Kind::INT64);

    const auto& bDecl = std::get<VariableDeclareNode>(sem.getNodes()[1]);
    ASSERT_TRUE(std::holds_alternative<FloatAST>(*bDecl.info));
    EXPECT_EQ(std::get<FloatAST>(*bDecl.info).precision.kind, Type::Kind::FLOAT64);

    const auto& cDecl = std::get<VariableDeclareNode>(sem.getNodes()[2]);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*cDecl.info));
    EXPECT_EQ(std::get<IntAST>(*cDecl.info).precision.kind, Type::Kind::UINT32);

    const auto& mainFn = std::get<FuncStmtNode>(sem.getNodes()[3]);
    const auto& block = std::get<BlockStmtNode>(*mainFn.code);

    const auto& dDecl = std::get<VariableDeclareNode>(*block.codes[0]);
    ASSERT_TRUE(std::holds_alternative<BinaryOpNode>(*dDecl.info));
    const auto& dAdd = std::get<BinaryOpNode>(*dDecl.info);
    EXPECT_EQ(dAdd.precision.kind, Type::Kind::INT64);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*dAdd.left));
    ASSERT_TRUE(std::holds_alternative<IntAST>(*dAdd.right));
    EXPECT_EQ(std::get<IntAST>(*dAdd.left).precision.kind, Type::Kind::INT64);
    EXPECT_EQ(std::get<IntAST>(*dAdd.right).precision.kind, Type::Kind::INT64);

    const auto& eDecl = std::get<VariableDeclareNode>(*block.codes[1]);
    ASSERT_TRUE(std::holds_alternative<BinaryOpNode>(*eDecl.info));
    const auto& eAdd = std::get<BinaryOpNode>(*eDecl.info);
    EXPECT_EQ(eAdd.precision.kind, Type::Kind::FLOAT64);
    ASSERT_TRUE(std::holds_alternative<FloatAST>(*eAdd.left));
    ASSERT_TRUE(std::holds_alternative<FloatAST>(*eAdd.right));
    EXPECT_EQ(std::get<FloatAST>(*eAdd.left).precision.kind, Type::Kind::FLOAT64);
    EXPECT_EQ(std::get<FloatAST>(*eAdd.right).precision.kind, Type::Kind::FLOAT64);

    const auto& fDecl = std::get<VariableDeclareNode>(*block.codes[2]);
    ASSERT_TRUE(std::holds_alternative<UnaryOpNode>(*fDecl.info));
    const auto& fNeg = std::get<UnaryOpNode>(*fDecl.info);
    EXPECT_EQ(fNeg.precision.kind, Type::Kind::INT64);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*fNeg.operand));
    EXPECT_EQ(std::get<IntAST>(*fNeg.operand).precision.kind, Type::Kind::INT64);
}


TEST(SemanticTest, ComputesArrayStorageAndAccessTypes) {
    auto nodes = nbuTest::parseSource(R"(
        int32[4] global;
        int32 main() {
            int64[3] local;
            local[2] = 7;
            int64 v = local[2];
            return 0;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_EQ(errors, 0);

    ASSERT_TRUE(sem.getGlobals().contains("global"));
    const auto& globalInfo = sem.getGlobals().at("global");
    EXPECT_EQ(globalInfo.size, 16u);
    EXPECT_EQ(globalInfo.length, 4u);
    EXPECT_EQ(globalInfo.type.kind, Type::Kind::INT32);

    const auto& mainFn = std::get<FuncStmtNode>(sem.getNodes()[1]);
    const auto& block = std::get<BlockStmtNode>(*mainFn.code);
    const auto& localDecl = std::get<VariableDeclareNode>(*block.codes[0]);
    EXPECT_EQ(localDecl.vInfo.size, 24u);
    EXPECT_EQ(localDecl.vInfo.length, 3u);
    EXPECT_EQ(localDecl.vInfo.type.kind, Type::Kind::INT64);

    const auto& mod = std::get<VariableModNode>(*block.codes[1]);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*mod.variable));
    const auto& access = std::get<ArrayAccessNode>(*mod.variable);
    EXPECT_EQ(access.precision.kind, Type::Kind::INT64);
    EXPECT_EQ(access.info.length, 3u);
    EXPECT_EQ(access.info.stackOffset, 0u);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*mod.info));
    EXPECT_EQ(std::get<IntAST>(*mod.info).precision.kind, Type::Kind::INT64);
}

TEST(SemanticTest, RejectsIndexingNonArrayVariable) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32 value;
            int32 x = value[0];
            return x;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_GE(errors, 1);
}

TEST(SemanticTest, RejectsNonIntegerArrayIndex) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32[3] values;
            int32 x = values[1.5];
            return x;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_GE(errors, 1);
}


TEST(SemanticTest, AlignsArrayStorageToElementAlignment) {
    auto nodes = nbuTest::parseSource(R"(
        int32 main() {
            int8[3] bytes;
            int64[2] words;
            return 0;
        }
    )");
    Semantic sem(nodes);
    auto [errors, warnings] = sem.semanticAnalyses();
    EXPECT_EQ(errors, 0);

    const auto& mainFn = std::get<FuncStmtNode>(sem.getNodes()[0]);
    const auto& block = std::get<BlockStmtNode>(*mainFn.code);
    const auto& bytesDecl = std::get<VariableDeclareNode>(*block.codes[0]);
    const auto& wordsDecl = std::get<VariableDeclareNode>(*block.codes[1]);
    EXPECT_EQ(bytesDecl.vInfo.size, 3u);
    EXPECT_EQ(bytesDecl.vInfo.stackOffset, 0u);
    EXPECT_EQ(wordsDecl.vInfo.size, 16u);
    EXPECT_EQ(wordsDecl.vInfo.stackOffset, 8u);
}
