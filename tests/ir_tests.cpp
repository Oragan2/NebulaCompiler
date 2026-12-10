#include "test_helpers.h"
#include <gtest/gtest.h>
#include <cmath>

namespace {

nbuIR::IRProgram compileToIR(const std::string& source) {
    auto nodes = nbuTest::parseSource(source);
    nbuFrontend::Semantic semantic(nodes);
    auto [errors, warnings] = semantic.semanticAnalyses();
    EXPECT_EQ(errors, 0);
    nbuIR::IRTranslator translator(semantic.getNodes(), semantic.getEnums(), semantic.getGlobals());
    return translator.Translate();
}

} // namespace

TEST(IRTest, ValToStrFormatsFloatsAndIntegers) {
    nbuIR::Val f32Const(13.5, nbuIR::Type::F32);
    EXPECT_NE(nbuIR::valToStr(f32Const).find("f32 CONST(13.5"), std::string::npos);

    nbuIR::Val f64Const(2.25, nbuIR::Type::F64);
    EXPECT_NE(nbuIR::valToStr(f64Const).find("f64 CONST(2.25"), std::string::npos);

    nbuIR::Val i32Const(static_cast<int64_t>(42), nbuIR::Type::I32);
    EXPECT_EQ(nbuIR::valToStr(i32Const), "i32 CONST(42)");

    nbuIR::Val gloF32("cart", nbuIR::Val::Type::GLO, nbuIR::Type::F32);
    gloF32.f = 1.5;
    EXPECT_NE(nbuIR::valToStr(gloF32).find("1.5"), std::string::npos);

    nbuIR::Val locI32(static_cast<size_t>(8), nbuIR::Val::Type::LOC, nbuIR::Type::I32);
    locI32.i = 7;
    EXPECT_EQ(nbuIR::valToStr(locI32), "LOC[8]:i32 7");
}

TEST(IRTest, GlobalVariableInitialization) {
    const std::string src = R"(
        float32 cart = 13.5;
        int32 uninit;
        int64 promoted = 42;
        int32 main() {
            return 0;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.globals.size(), 3u);

    EXPECT_EQ(prog.globals[0].op, nbuIR::Op::STORE);
    EXPECT_EQ(prog.globals[0].dst.type, nbuIR::Val::Type::GLO);
    EXPECT_EQ(prog.globals[0].dst.name, "cart");
    EXPECT_EQ(prog.globals[0].lf.type, nbuIR::Val::Type::CONST);
    EXPECT_EQ(prog.globals[0].lf.valueType, nbuIR::Type::F32);
    EXPECT_NEAR(prog.globals[0].lf.f, 13.5, 1e-5);

    EXPECT_EQ(prog.globals[1].op, nbuIR::Op::STORE);
    EXPECT_EQ(prog.globals[1].dst.name, "uninit");
    EXPECT_EQ(prog.globals[1].lf.type, nbuIR::Val::Type::NONE);

    EXPECT_EQ(prog.globals[2].op, nbuIR::Op::STORE);
    EXPECT_EQ(prog.globals[2].dst.name, "promoted");
    EXPECT_EQ(prog.globals[2].lf.type, nbuIR::Val::Type::CONST);
    EXPECT_EQ(prog.globals[2].lf.valueType, nbuIR::Type::I64);
    EXPECT_EQ(prog.globals[2].lf.i, 42);
}

TEST(IRTest, LoadFromMemoryVsRegisterTemps) {
    const std::string src = R"(
        int32 g = 10;
        int32 main() {
            int32 x = 5;
            int32 y = x + g;
            x = y;
            return x;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& insts = prog.functions[0].blocks[0].instructions;
    ASSERT_GE(insts.size(), 7u);

    EXPECT_EQ(insts[0].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[0].dst.type, nbuIR::Val::Type::LOC);

    EXPECT_EQ(insts[1].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[1].dst.type, nbuIR::Val::Type::TEMP);
    EXPECT_EQ(insts[1].lf.type, nbuIR::Val::Type::LOC);

    EXPECT_EQ(insts[2].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[2].dst.type, nbuIR::Val::Type::TEMP);
    EXPECT_EQ(insts[2].lf.type, nbuIR::Val::Type::GLO);
    EXPECT_EQ(insts[2].lf.name, "g");

    EXPECT_EQ(insts[3].op, nbuIR::Op::ADD);
    EXPECT_EQ(insts[3].lf.type, nbuIR::Val::Type::TEMP);
    EXPECT_EQ(insts[3].rf.type, nbuIR::Val::Type::TEMP);

    EXPECT_EQ(insts[4].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[4].dst.type, nbuIR::Val::Type::LOC);

    EXPECT_EQ(insts[5].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[5].lf.type, nbuIR::Val::Type::LOC);

    EXPECT_EQ(insts[6].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[6].dst.type, nbuIR::Val::Type::LOC);
    EXPECT_EQ(insts[6].dst.offset, insts[0].dst.offset);
    EXPECT_EQ(insts[6].lf.type, nbuIR::Val::Type::TEMP);
}

TEST(IRTest, StructAccessReadAndWrite) {
    const std::string src = R"(
        struct Pair {
            uint32 first,
            uint32 second,
        }
        int32 main() {
            Pair p;
            p.second = 12;
            uint32 v = p.second;
            return 0;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& insts = prog.functions[0].blocks[0].instructions;
    ASSERT_GE(insts.size(), 6u);

    EXPECT_EQ(insts[0].op, nbuIR::Op::ADD);
    EXPECT_EQ(insts[0].lf.type, nbuIR::Val::Type::LOC);
    EXPECT_EQ(insts[0].rf.type, nbuIR::Val::Type::CONST);
    EXPECT_EQ(insts[0].rf.i, 4);

    EXPECT_EQ(insts[1].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[1].dst.type, nbuIR::Val::Type::TEMP);
    EXPECT_EQ(insts[1].dst.id, insts[0].dst.id);

    EXPECT_EQ(insts[2].op, nbuIR::Op::ADD);
    EXPECT_EQ(insts[2].lf.type, nbuIR::Val::Type::LOC);
    EXPECT_EQ(insts[2].rf.i, 4);

    EXPECT_EQ(insts[3].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[3].lf.type, nbuIR::Val::Type::TEMP);
    EXPECT_EQ(insts[3].lf.id, insts[2].dst.id);

    EXPECT_EQ(insts[4].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[4].dst.type, nbuIR::Val::Type::LOC);
}

TEST(IRTest, FunctionCallArgsAndControlFlowBlocks) {
    const std::string src = R"(
        enum Flags {
            A = 1
        }
        uint32 inc(uint32 v) {
            return v + 1;
        }
        int32 main() {
            int32 x = 3;
            x = inc(x);
            if (x == 4)
                x = 10;
            else if (x == 5)
                x = 20;
            return x;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 2u);

    const auto& mainBlocks = prog.functions[1].blocks;
    ASSERT_EQ(mainBlocks.size(), 6u);
    EXPECT_EQ(mainBlocks[0].label, "ENTRY");
    EXPECT_EQ(mainBlocks[1].label, "IF_0");
    EXPECT_EQ(mainBlocks[2].label, "ELSE_0");
    EXPECT_EQ(mainBlocks[3].label, "IF_1");
    EXPECT_EQ(mainBlocks[4].label, "ENDIF_1");
    EXPECT_EQ(mainBlocks[5].label, "ENDIF_0");

    const auto& entryInsts = mainBlocks[0].instructions;
    ASSERT_GE(entryInsts.size(), 4u);
    EXPECT_EQ(entryInsts[0].op, nbuIR::Op::STORE);
    EXPECT_EQ(entryInsts[1].op, nbuIR::Op::LOAD);
    EXPECT_EQ(entryInsts[1].lf.type, nbuIR::Val::Type::LOC);
    EXPECT_EQ(entryInsts[1].lf.offset, 0u);
    EXPECT_EQ(entryInsts[1].lf.valueType, nbuIR::Type::I32);
    EXPECT_EQ(entryInsts[2].op, nbuIR::Op::CAST);
    EXPECT_EQ(entryInsts[3].op, nbuIR::Op::CALL);
    EXPECT_EQ(entryInsts[3].args.size(), 1u);
}

TEST(IRTest, ShiftLeftAndShiftRightOperators) {
    const std::string src = R"(
        int32 main() {
            int32 a = 1 << 4;
            int32 b = a >> 2;
            return b;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& insts = prog.functions[0].blocks[0].instructions;
    ASSERT_GE(insts.size(), 5u);

    EXPECT_EQ(insts[0].op, nbuIR::Op::SHL);
    EXPECT_EQ(insts[0].lf.i, 1);
    EXPECT_EQ(insts[0].rf.i, 4);

    EXPECT_EQ(insts[1].op, nbuIR::Op::STORE);

    EXPECT_EQ(insts[2].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[3].op, nbuIR::Op::SHR);
    EXPECT_EQ(insts[3].rf.i, 2);
}

TEST(IRTest, WriteAndReadAddrSetIsAddrFlag) {
    const std::string src = R"(
        int32 main() {
            vaddr ptr = 123;
            write32(ptr, 32);
            int32 v = read32(ptr);
            return v;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& insts = prog.functions[0].blocks[0].instructions;
    ASSERT_GE(insts.size(), 7u);

    // vaddr ptr = 123; is stored directly as a u64 constant.
    EXPECT_EQ(insts[0].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[0].dst.type, nbuIR::Val::Type::LOC);
    EXPECT_EQ(insts[0].lf.valueType, nbuIR::Type::U64);

    // write32(ptr, 32): load ptr -> t0, then store [t0], 32
    EXPECT_EQ(insts[1].op, nbuIR::Op::LOAD);
    EXPECT_FALSE(insts[1].dst.isAddr);

    EXPECT_EQ(insts[2].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[2].dst.type, nbuIR::Val::Type::TEMP);
    EXPECT_TRUE(insts[2].dst.isAddr);
    EXPECT_NE(nbuIR::valToStr(insts[2].dst).find("[t"), std::string::npos);

    // read32(ptr): load ptr -> t1, then load t2, [t1]
    EXPECT_EQ(insts[3].op, nbuIR::Op::LOAD);
    EXPECT_FALSE(insts[3].lf.isAddr);

    EXPECT_EQ(insts[4].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[4].lf.type, nbuIR::Val::Type::TEMP);
    EXPECT_TRUE(insts[4].lf.isAddr);
}

TEST(IRTest, ForLoopGeneratesConditionBodyAndUpdateBlocks) {
    const std::string src = R"(
        int32 main() {
            int32 sum = 0;
            for (int32 i = 0; i < 3; i = i + 1) {
                sum = sum + i;
            }
            return sum;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& blocks = prog.functions[0].blocks;
    ASSERT_EQ(blocks.size(), 5u);
    EXPECT_EQ(blocks[0].label, "ENTRY");
    EXPECT_EQ(blocks[1].label, "LOOP_COND_0");
    EXPECT_EQ(blocks[2].label, "LOOP_BODY_0");
    EXPECT_EQ(blocks[3].label, "LOOP_UPDATE_0");
    EXPECT_EQ(blocks[4].label, "LOOP_END_0");

    ASSERT_FALSE(blocks[0].instructions.empty());
    EXPECT_EQ(blocks[0].instructions.back().op, nbuIR::Op::JMP);
    EXPECT_EQ(blocks[0].instructions.back().lf.name, "LOOP_COND_0");

    bool branchesToBody = false;
    bool branchesToEnd = false;
    for (const auto& inst : blocks[1].instructions) {
        if ((inst.op == nbuIR::Op::JNZ || inst.op == nbuIR::Op::JZ) &&
            inst.lf.name == "LOOP_BODY_0") {
            branchesToBody = true;
        }
        if (inst.op == nbuIR::Op::JMP && inst.lf.name == "LOOP_END_0") {
            branchesToEnd = true;
        }
    }
    EXPECT_TRUE(branchesToBody);
    EXPECT_TRUE(branchesToEnd);

    ASSERT_FALSE(blocks[2].instructions.empty());
    EXPECT_EQ(blocks[2].instructions.back().op, nbuIR::Op::JMP);
    EXPECT_EQ(blocks[2].instructions.back().lf.name, "LOOP_UPDATE_0");

    ASSERT_FALSE(blocks[3].instructions.empty());
    EXPECT_EQ(blocks[3].instructions.back().op, nbuIR::Op::JMP);
    EXPECT_EQ(blocks[3].instructions.back().lf.name, "LOOP_COND_0");
}

TEST(IRTest, InfiniteForLoopLoopsBackToBody) {
    const std::string src = R"(
        int32 main() {
            for (;;) {
            }
            return 0;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& blocks = prog.functions[0].blocks;
    ASSERT_EQ(blocks.size(), 3u);
    EXPECT_EQ(blocks[0].label, "ENTRY");
    EXPECT_EQ(blocks[1].label, "LOOP_BODY_0");
    EXPECT_EQ(blocks[2].label, "LOOP_END_0");

    ASSERT_FALSE(blocks[0].instructions.empty());
    EXPECT_EQ(blocks[0].instructions.back().op, nbuIR::Op::JMP);
    EXPECT_EQ(blocks[0].instructions.back().lf.name, "LOOP_BODY_0");
    ASSERT_FALSE(blocks[1].instructions.empty());
    EXPECT_EQ(blocks[1].instructions.back().op, nbuIR::Op::JMP);
    EXPECT_EQ(blocks[1].instructions.back().lf.name, "LOOP_BODY_0");
}

TEST(IRTest, InfiniteForLoopWithUpdateLoopsThroughUpdate) {
    const std::string src = R"(
        int32 main() {
            int32 i = 0;
            for (;; i = i + 1) {
            }
            return 0;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& blocks = prog.functions[0].blocks;
    ASSERT_EQ(blocks.size(), 4u);
    EXPECT_EQ(blocks[0].label, "ENTRY");
    EXPECT_EQ(blocks[1].label, "LOOP_BODY_0");
    EXPECT_EQ(blocks[2].label, "LOOP_UPDATE_0");
    EXPECT_EQ(blocks[3].label, "LOOP_END_0");

    ASSERT_FALSE(blocks[0].instructions.empty());
    EXPECT_EQ(blocks[0].instructions.back().op, nbuIR::Op::JMP);
    EXPECT_EQ(blocks[0].instructions.back().lf.name, "LOOP_BODY_0");
    ASSERT_FALSE(blocks[1].instructions.empty());
    EXPECT_EQ(blocks[1].instructions.back().op, nbuIR::Op::JMP);
    EXPECT_EQ(blocks[1].instructions.back().lf.name, "LOOP_UPDATE_0");
    ASSERT_FALSE(blocks[2].instructions.empty());
    EXPECT_EQ(blocks[2].instructions.back().op, nbuIR::Op::JMP);
    EXPECT_EQ(blocks[2].instructions.back().lf.name, "LOOP_BODY_0");
}


TEST(IRTest, LiteralPrecisionIsContextual) {
    const std::string src = R"(
        int64 a = 42;
        float64 b = 1.5;
        int32 main() {
            int64 c = 1 + 2;
            float64 d = 1.5 + 2.5;
            return 0;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.globals.size(), 2u);
    EXPECT_EQ(prog.globals[0].lf.valueType, nbuIR::Type::I64);
    EXPECT_EQ(prog.globals[1].lf.valueType, nbuIR::Type::F64);

    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& insts = prog.functions[0].blocks[0].instructions;
    ASSERT_GE(insts.size(), 5u);

    EXPECT_EQ(insts[0].op, nbuIR::Op::ADD);
    EXPECT_EQ(insts[0].dst.valueType, nbuIR::Type::I64);
    EXPECT_EQ(insts[0].lf.valueType, nbuIR::Type::I64);
    EXPECT_EQ(insts[0].lf.i, 1);
    EXPECT_EQ(insts[0].rf.valueType, nbuIR::Type::I64);
    EXPECT_EQ(insts[0].rf.i, 2);

    EXPECT_EQ(insts[2].op, nbuIR::Op::ADD);
    EXPECT_EQ(insts[2].dst.valueType, nbuIR::Type::F64);
    EXPECT_EQ(insts[2].lf.valueType, nbuIR::Type::F64);
    EXPECT_DOUBLE_EQ(insts[2].lf.f, 1.5);
    EXPECT_EQ(insts[2].rf.valueType, nbuIR::Type::F64);
    EXPECT_DOUBLE_EQ(insts[2].rf.f, 2.5);
}

TEST(IRTest, PointerDereferenceLoadsThroughAddress) {
    const std::string src = R"(
        int32 main() {
            int32* p;
            int32 v = *p;
            *p = 5;
            return v;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& insts = prog.functions[0].blocks[0].instructions;
    ASSERT_GE(insts.size(), 6u);

    EXPECT_EQ(insts[0].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[0].dst.valueType, nbuIR::Type::U64);
    EXPECT_EQ(insts[0].lf.type, nbuIR::Val::Type::LOC);
    EXPECT_FALSE(insts[0].lf.isAddr);

    EXPECT_EQ(insts[1].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[1].dst.valueType, nbuIR::Type::I32);
    EXPECT_EQ(insts[1].lf.type, nbuIR::Val::Type::TEMP);
    EXPECT_TRUE(insts[1].lf.isAddr);

    EXPECT_EQ(insts[2].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[2].dst.type, nbuIR::Val::Type::LOC);
    EXPECT_EQ(insts[2].dst.offset, 8u);

    EXPECT_EQ(insts[3].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[3].dst.valueType, nbuIR::Type::U64);
    EXPECT_EQ(insts[3].lf.type, nbuIR::Val::Type::LOC);
    EXPECT_FALSE(insts[3].lf.isAddr);

    EXPECT_EQ(insts[4].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[4].dst.type, nbuIR::Val::Type::TEMP);
    EXPECT_TRUE(insts[4].dst.isAddr);
    EXPECT_EQ(insts[4].dst.valueType, nbuIR::Type::I32);
    EXPECT_EQ(insts[4].lf.i, 5);
}


TEST(IRTest, ArrayAccessComputesBasePlusIndexTimesElementSize) {
    const std::string src = R"(
        int32[4] global;
        int32 main() {
            int32[3] local;
            local[2] = 7;
            int32 v = local[1];
            return v;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.globals.size(), 1u);
    EXPECT_EQ(prog.globals[0].dst.size, 16u);
    EXPECT_EQ(prog.globals[0].dst.valueType, nbuIR::Type::I32);

    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& insts = prog.functions[0].blocks[0].instructions;
    ASSERT_GE(insts.size(), 8u);

    EXPECT_EQ(insts[0].op, nbuIR::Op::MUL);
    EXPECT_EQ(insts[0].dst.valueType, nbuIR::Type::U64);
    EXPECT_EQ(insts[0].lf.i, 2);
    EXPECT_EQ(insts[0].rf.i, 4);
    EXPECT_EQ(insts[0].rf.valueType, nbuIR::Type::U64);

    EXPECT_EQ(insts[1].op, nbuIR::Op::ADD);
    EXPECT_EQ(insts[1].dst.valueType, nbuIR::Type::U64);
    EXPECT_EQ(insts[1].lf.type, nbuIR::Val::Type::LOC);
    EXPECT_EQ(insts[1].lf.offset, 0u);
    EXPECT_EQ(insts[1].rf.id, insts[0].dst.id);

    EXPECT_EQ(insts[2].op, nbuIR::Op::STORE);
    EXPECT_EQ(insts[2].dst.type, nbuIR::Val::Type::TEMP);
    EXPECT_TRUE(insts[2].dst.isAddr);
    EXPECT_EQ(insts[2].dst.valueType, nbuIR::Type::I32);
    EXPECT_EQ(insts[2].lf.i, 7);

    EXPECT_EQ(insts[3].op, nbuIR::Op::MUL);
    EXPECT_EQ(insts[3].lf.i, 1);
    EXPECT_EQ(insts[3].rf.i, 4);

    EXPECT_EQ(insts[4].op, nbuIR::Op::ADD);
    EXPECT_EQ(insts[4].lf.type, nbuIR::Val::Type::LOC);
    EXPECT_EQ(insts[4].rf.id, insts[3].dst.id);

    EXPECT_EQ(insts[5].op, nbuIR::Op::LOAD);
    EXPECT_EQ(insts[5].dst.valueType, nbuIR::Type::I32);
    EXPECT_EQ(insts[5].lf.type, nbuIR::Val::Type::TEMP);
    EXPECT_TRUE(insts[5].lf.isAddr);
    EXPECT_EQ(insts[5].lf.id, insts[4].dst.id);
}

TEST(IRTest, AsmBlockEmitsAsmInstructionWithUsedVarsAndClobbers) {
    const std::string src = R"(
        int32 main() {
            int32 x = 7;
            asm {
                mov rax, %x
                mov cr3, rax
            }(rax, cr3)
            return 0;
        }
    )";
    auto prog = compileToIR(src);
    ASSERT_EQ(prog.functions.size(), 1u);
    const auto& insts = prog.functions[0].blocks[0].instructions;
    ASSERT_GE(insts.size(), 3u);

    EXPECT_EQ(insts[1].op, nbuIR::Op::ASM);
    ASSERT_EQ(insts[1].clobbers.size(), 2u);
    EXPECT_EQ(insts[1].clobbers[0], "rax");
    EXPECT_EQ(insts[1].clobbers[1], "cr3");
    ASSERT_EQ(insts[1].args.size(), 1u);
    EXPECT_EQ(insts[1].args[0].type, nbuIR::Val::Type::LOC);
    EXPECT_EQ(insts[1].args[0].offset, 0u);
}
