#include "parser.h"
#include "semantic.h"
#include "test_helpers.h"
#include <gtest/gtest.h>
#include <variant>

using namespace nbuFrontend;

TEST(SemanticTest, ValidProgramProducesZeroErrors) {
    auto Nodes = nbuTest::parseSource(R"(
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
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_EQ(Errors, 0);
    EXPECT_EQ(Warnings, 0);
    EXPECT_TRUE(Sem.getGlobals().contains("g"));
    EXPECT_EQ(Sem.getGlobals().at("g").type.kind, Type::Kind::FLOAT32);
}

TEST(SemanticTest, ForLoopVariableIsVisibleInsideLoop) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            for (int32 i = 0; i < 10; i = i + 1;) {
                int32 value = i;
            }
            return 0;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_EQ(Errors, 0);
    EXPECT_EQ(Warnings, 0);
}

TEST(SemanticTest, ForLoopVariableIsNotVisibleAfterLoop) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            for (int32 i = 0; i < 3; i = i + 1;) {
            }
            return i;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_GE(Errors, 1);
}

TEST(SemanticTest, ForLoopVariableShadowsOuterVariable) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int64 i = 99;
            for (int32 i = 0; i < 3; i = i + 1;) {
                int32 value = i;
            }
            return 0;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_EQ(Errors, 0);

    const auto& MainFn = std::get<FuncStmtNode>(Sem.getNodes()[0]);
    const auto& Block = std::get<BlockStmtNode>(*MainFn.code);
    const auto& Loop = std::get<LoopNode>(*Block.codes[1]);
    const auto& LoopBody = std::get<BlockStmtNode>(*Loop.body);
    const auto& ValueDecl = std::get<VariableDeclareNode>(*LoopBody.codes[0]);
    const auto& Access = std::get<VariableAccessNode>(*ValueDecl.info);
    EXPECT_EQ(Access.precision.kind, Type::Kind::INT32);
    EXPECT_EQ(Access.info.type.kind, Type::Kind::INT32);
}

TEST(SemanticTest, WarnsOnImplicitConversion) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32 signedValue = 1;
            uint32 unsignedValue = signedValue;
            return 0;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_EQ(Errors, 0);
    EXPECT_GE(Warnings, 1);
}

TEST(SemanticTest, ResolvesFunctionCallArguments) {
    auto Nodes = nbuTest::parseSource(R"(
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
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    ASSERT_EQ(Errors, 0);

    const auto& MainFn = std::get<FuncStmtNode>(Sem.getNodes()[1]);
    const auto& Block = std::get<BlockStmtNode>(*MainFn.code);
    // block.codes[2] is: x = inc(x);
    const auto& Mod = std::get<VariableModNode>(*Block.codes[2]);
    // Return promotion wraps FuncCallStmtNode
    const auto& PromRet = std::get<PromotionNode>(*Mod.info);
    const auto& Call = std::get<FuncCallStmtNode>(*PromRet.info);
    // Arg promotion wraps VariableAccessNode
    ASSERT_TRUE(std::holds_alternative<PromotionNode>(*Call.callParameters[0]));
    const auto& PromArg = std::get<PromotionNode>(*Call.callParameters[0]);
    ASSERT_TRUE(std::holds_alternative<VariableAccessNode>(*PromArg.info));
    const auto& VarAccess = std::get<VariableAccessNode>(*PromArg.info);
    EXPECT_EQ(VarAccess.name, "x");
    EXPECT_EQ(VarAccess.precision.kind, Type::Kind::INT32);
    EXPECT_EQ(VarAccess.info.stackOffset, 4U);
}

TEST(SemanticTest, ReportsUndeclaredVariableAndMissingReturn) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 bad() {
            int32 a = unknownVar;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_GE(Errors, 2);
}

TEST(SemanticTest, ReportsWrongArgumentCountAndUnknownFunction) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 foo(int32 a) { return a; }
        int32 main() {
            foo(1, 2);
            missingFunc();
            return 0;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_GE(Errors, 2);
}

TEST(SemanticTest, ComputesStructFieldOffsets) {
    auto Nodes = nbuTest::parseSource(R"(
        struct TaskState {
            uint32 back_link,
            vaddr esp0,
            uint32 ss0,
        }
        int32 main() { return 0; }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    ASSERT_EQ(Errors, 0);
    ASSERT_TRUE(Sem.getStruct().contains("TaskState"));
    const auto& Info = Sem.getStruct().at("TaskState");
    ASSERT_EQ(Info.fields.size(), 3U);
    EXPECT_EQ(Info.fields[0].offset, 0U);
    EXPECT_EQ(Info.fields[1].offset, 8U);
    EXPECT_EQ(Info.fields[2].offset, 16U);
    EXPECT_EQ(Info.size, 24U);
}

TEST(SemanticTest, AsmBlockClobberWarningsAndSpecialRegErrors) {
    // Missing base register in () -> warning, 0 errors
    {
        auto Nodes = nbuTest::parseSource(R"(
            int32 main() {
                int32 x = 1;
                asm {
                    mov rax, %x
                }()
                return 0;
            }
        )");
        Semantic Sem(Nodes);
        auto [Errors, Warnings] = Sem.semanticAnalyses();
        EXPECT_EQ(Errors, 0);
        EXPECT_EQ(Warnings, 1);
    }

    // Missing cr3 in () -> error
    {
        auto Nodes = nbuTest::parseSource(R"(
            int32 main() {
                asm {
                    mov cr3, rax
                }(rax)
                return 0;
            }
        )");
        Semantic Sem(Nodes);
        auto [Errors, Warnings] = Sem.semanticAnalyses();
        EXPECT_EQ(Errors, 1);
        EXPECT_EQ(Warnings, 0);
    }

    // Declared rax and cr3 -> 0 errors, 0 warnings
    {
        auto Nodes = nbuTest::parseSource(R"(
            int32 main() {
                int32 x = 1;
                asm {
                    mov rax, %x
                    mov cr3, rax
                }(rax, cr3)
                return 0;
            }
        )");
        Semantic Sem(Nodes);
        auto [Errors, Warnings] = Sem.semanticAnalyses();
        EXPECT_EQ(Errors, 0);
        EXPECT_EQ(Warnings, 0);
    }
}


TEST(SemanticTest, AllowsDereferenceWithinPointerLevel) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32** p;
            int32* q = *p;
            int32 v = **p;
            *p = q;
            return v;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_EQ(Errors, 0);

    const auto& MainFn = std::get<FuncStmtNode>(Sem.getNodes()[0]);
    const auto& Block = std::get<BlockStmtNode>(*MainFn.code);
    const auto& PDecl = std::get<VariableDeclareNode>(*Block.codes[0]);
    EXPECT_EQ(PDecl.type.pointerLevel, 2U);
    EXPECT_EQ(PDecl.vInfo.size, 8U);

    const auto& QDecl = std::get<VariableDeclareNode>(*Block.codes[1]);
    EXPECT_EQ(QDecl.type.pointerLevel, 1U);
    EXPECT_EQ(QDecl.vInfo.stackOffset, 8U);
    const auto& QInit = std::get<VariableAccessNode>(*QDecl.info);
    EXPECT_EQ(QInit.derefLevel, 1U);
    EXPECT_EQ(QInit.precision.pointerLevel, 1U);

    const auto& VDecl = std::get<VariableDeclareNode>(*Block.codes[2]);
    const auto& VInit = std::get<VariableAccessNode>(*VDecl.info);
    EXPECT_EQ(VInit.derefLevel, 2U);
    EXPECT_EQ(VInit.precision.kind, Type::Kind::INT32);
    EXPECT_EQ(VInit.precision.pointerLevel, 0U);
}

TEST(SemanticTest, RejectsDereferenceBeyondPointerLevel) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32* p;
            int32 v = **p;
            return v;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_GE(Errors, 1);
}

TEST(SemanticTest, RejectsPointerLevelMismatch) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32* p;
            int32** q = p;
            return 0;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_GE(Errors, 1);
}

TEST(SemanticTest, TypesLiteralNodesFromSurroundingTypes) {
    auto Nodes = nbuTest::parseSource(R"(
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
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_EQ(Errors, 0);
    EXPECT_EQ(Warnings, 0);

    const auto& ADecl = std::get<VariableDeclareNode>(Sem.getNodes()[0]);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*ADecl.info));
    EXPECT_EQ(std::get<IntAST>(*ADecl.info).precision.kind, Type::Kind::INT64);

    const auto& BDecl = std::get<VariableDeclareNode>(Sem.getNodes()[1]);
    ASSERT_TRUE(std::holds_alternative<FloatAST>(*BDecl.info));
    EXPECT_EQ(std::get<FloatAST>(*BDecl.info).precision.kind, Type::Kind::FLOAT64);

    const auto& CDecl = std::get<VariableDeclareNode>(Sem.getNodes()[2]);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*CDecl.info));
    EXPECT_EQ(std::get<IntAST>(*CDecl.info).precision.kind, Type::Kind::UINT32);

    const auto& MainFn = std::get<FuncStmtNode>(Sem.getNodes()[3]);
    const auto& Block = std::get<BlockStmtNode>(*MainFn.code);

    const auto& DDecl = std::get<VariableDeclareNode>(*Block.codes[0]);
    ASSERT_TRUE(std::holds_alternative<BinaryOpNode>(*DDecl.info));
    const auto& DAdd = std::get<BinaryOpNode>(*DDecl.info);
    EXPECT_EQ(DAdd.precision.kind, Type::Kind::INT64);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*DAdd.left));
    ASSERT_TRUE(std::holds_alternative<IntAST>(*DAdd.right));
    EXPECT_EQ(std::get<IntAST>(*DAdd.left).precision.kind, Type::Kind::INT64);
    EXPECT_EQ(std::get<IntAST>(*DAdd.right).precision.kind, Type::Kind::INT64);

    const auto& EDecl = std::get<VariableDeclareNode>(*Block.codes[1]);
    ASSERT_TRUE(std::holds_alternative<BinaryOpNode>(*EDecl.info));
    const auto& EAdd = std::get<BinaryOpNode>(*EDecl.info);
    EXPECT_EQ(EAdd.precision.kind, Type::Kind::FLOAT64);
    ASSERT_TRUE(std::holds_alternative<FloatAST>(*EAdd.left));
    ASSERT_TRUE(std::holds_alternative<FloatAST>(*EAdd.right));
    EXPECT_EQ(std::get<FloatAST>(*EAdd.left).precision.kind, Type::Kind::FLOAT64);
    EXPECT_EQ(std::get<FloatAST>(*EAdd.right).precision.kind, Type::Kind::FLOAT64);

    const auto& FDecl = std::get<VariableDeclareNode>(*Block.codes[2]);
    ASSERT_TRUE(std::holds_alternative<UnaryOpNode>(*FDecl.info));
    const auto& FNeg = std::get<UnaryOpNode>(*FDecl.info);
    EXPECT_EQ(FNeg.precision.kind, Type::Kind::INT64);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*FNeg.operand));
    EXPECT_EQ(std::get<IntAST>(*FNeg.operand).precision.kind, Type::Kind::INT64);
}


TEST(SemanticTest, ComputesArrayStorageAndAccessTypes) {
    auto Nodes = nbuTest::parseSource(R"(
        int32[4] global;
        int32 main() {
            int64[3] local;
            local[2] = 7;
            int64 v = local[2];
            return 0;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_EQ(Errors, 0);

    ASSERT_TRUE(Sem.getGlobals().contains("global"));
    const auto& GlobalInfo = Sem.getGlobals().at("global");
    EXPECT_EQ(GlobalInfo.size, 16U);
    EXPECT_EQ(GlobalInfo.length, 4U);
    EXPECT_EQ(GlobalInfo.type.kind, Type::Kind::INT32);

    const auto& MainFn = std::get<FuncStmtNode>(Sem.getNodes()[1]);
    const auto& Block = std::get<BlockStmtNode>(*MainFn.code);
    const auto& LocalDecl = std::get<VariableDeclareNode>(*Block.codes[0]);
    EXPECT_EQ(LocalDecl.vInfo.size, 24U);
    EXPECT_EQ(LocalDecl.vInfo.length, 3U);
    EXPECT_EQ(LocalDecl.vInfo.type.kind, Type::Kind::INT64);

    const auto& Mod = std::get<VariableModNode>(*Block.codes[1]);
    ASSERT_TRUE(std::holds_alternative<ArrayAccessNode>(*Mod.variable));
    const auto& Access = std::get<ArrayAccessNode>(*Mod.variable);
    EXPECT_EQ(Access.precision.kind, Type::Kind::INT64);
    EXPECT_EQ(Access.info.length, 3U);
    EXPECT_EQ(Access.info.stackOffset, 0U);
    ASSERT_TRUE(std::holds_alternative<IntAST>(*Mod.info));
    EXPECT_EQ(std::get<IntAST>(*Mod.info).precision.kind, Type::Kind::INT64);
}

TEST(SemanticTest, RejectsIndexingNonArrayVariable) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32 value;
            int32 x = value[0];
            return x;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_GE(Errors, 1);
}

TEST(SemanticTest, RejectsNonIntegerArrayIndex) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int32[3] values;
            int32 x = values[1.5];
            return x;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_GE(Errors, 1);
}


TEST(SemanticTest, AlignsArrayStorageToElementAlignment) {
    auto Nodes = nbuTest::parseSource(R"(
        int32 main() {
            int8[3] bytes;
            int64[2] words;
            return 0;
        }
    )");
    Semantic Sem(Nodes);
    auto [Errors, Warnings] = Sem.semanticAnalyses();
    EXPECT_EQ(Errors, 0);

    const auto& MainFn = std::get<FuncStmtNode>(Sem.getNodes()[0]);
    const auto& Block = std::get<BlockStmtNode>(*MainFn.code);
    const auto& BytesDecl = std::get<VariableDeclareNode>(*Block.codes[0]);
    const auto& WordsDecl = std::get<VariableDeclareNode>(*Block.codes[1]);
    EXPECT_EQ(BytesDecl.vInfo.size, 3U);
    EXPECT_EQ(BytesDecl.vInfo.stackOffset, 0U);
    EXPECT_EQ(WordsDecl.vInfo.size, 16U);
    EXPECT_EQ(WordsDecl.vInfo.stackOffset, 8U);
}
