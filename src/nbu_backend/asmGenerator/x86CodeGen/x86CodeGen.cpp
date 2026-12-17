//
// Created by Oragan on 03/12/2026.
//

#include "x86CodeGen.h"
#include "ir.h"
#include "TargetConfig.h"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <ios>
#include <map>
#include <ranges>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace nbuBackend {
namespace {

using nbuIR::IRFunction;
using nbuIR::IRInst;
using nbuIR::IRProgram;

auto irSize(nbuIR::Type Type) -> int {
    switch (Type) {
        case nbuIR::Type::I8:
        case nbuIR::Type::U8:
            return 1;
        case nbuIR::Type::I16:
        case nbuIR::Type::U16:
            return 2;
        case nbuIR::Type::I32:
        case nbuIR::Type::U32:
        case nbuIR::Type::F32:
            return 4;
        case nbuIR::Type::I64:
        case nbuIR::Type::U64:
        case nbuIR::Type::F64:
        case nbuIR::Type::V:
            return 8;
    }
    return 8;
}

auto irSigned(nbuIR::Type Type) -> bool {
    return Type == nbuIR::Type::I8 || Type == nbuIR::Type::I16 ||
           Type == nbuIR::Type::I32 || Type == nbuIR::Type::I64;
}

auto irFloat(nbuIR::Type Type) -> bool {
    return Type == nbuIR::Type::F32 || Type == nbuIR::Type::F64;
}

auto isComparison(nbuIR::Op Op) -> bool {
    return Op == nbuIR::Op::CMP || Op == nbuIR::Op::NE ||
           Op == nbuIR::Op::LT || Op == nbuIR::Op::LTE ||
           Op == nbuIR::Op::GT || Op == nbuIR::Op::GTE;
}

std::string_view memSize(int Bytes) {
    switch (Bytes) {
        case 1: return "byte";
        case 2: return "word";
        case 4: return "dword";
        default: return "qword";
    }
}

std::string_view dataDirective(int Bytes) {
    switch (Bytes) {
        case 1: return "db";
        case 2: return "dw";
        case 4: return "dd";
        default: return "dq";
    }
}

std::string_view resDirective(int Bytes) {
    switch (Bytes) {
        case 1: return "resb";
        case 2: return "resw";
        case 4: return "resd";
        default: return "resq";
    }
}

struct RegForms {
    const char* B;
    const char* W;
    const char* D;
    const char* Q;
};

auto regForms() -> const std::map<std::string, RegForms>& {
    static const std::map<std::string, RegForms> Forms{
        {"rax", RegForms{.B="al", .W="ax", .D="eax", .Q="rax"}},
        {"rdx", RegForms{.B="dl", .W="dx", .D="edx", .Q="rdx"}},
        {"rcx", RegForms{.B="cl", .W="cx", .D="ecx", .Q="rcx"}},
        {"rbx", RegForms{.B="bl", .W="bx", .D="ebx", .Q="rbx"}},
        {"r10", RegForms{.B="r10b", .W="r10w", .D="r10d", .Q="r10"}},
        {"r11", RegForms{.B="r11b", .W="r11w", .D="r11d", .Q="r11"}},
        {"r12", RegForms{.B="r12b", .W="r12w", .D="r12d", .Q="r12"}},
        {"r13", RegForms{.B="r13b", .W="r13w", .D="r13d", .Q="r13"}},
        {"r14", RegForms{.B="r14b", .W="r14w", .D="r14d", .Q="r14"}},
        {"r15", RegForms{.B="r15b", .W="r15w", .D="r15d", .Q="r15"}},
    };
    return Forms;
}

auto regFor(const std::string& Base, int Bytes) -> std::string {
    const auto& Forms = regForms();
    const auto It = Forms.find(Base);
    if (It == Forms.end()) {
        return Base;
    }
    switch (Bytes) {
        case 1: return It->second.B;
        case 2: return It->second.W;
        case 4: return It->second.D;
        default: return It->second.Q;
    }
}

auto floatBits(const nbuIR::Val& Value) -> uint64_t {
    if (Value.valueType == nbuIR::Type::F32) {
        auto const F = static_cast<float>(Value.f);
        return std::bit_cast<uint32_t>(F);
    }
    double const D = Value.f;
    return std::bit_cast<uint64_t>(D);
}

auto hexValue(uint64_t Value) -> std::string {
    std::ostringstream Out;
    Out << "0x" << std::hex << Value;
    return Out.str();
}

auto initializer(const nbuIR::Val& Value, nbuIR::Type Type) -> std::string {
    if (irFloat(Type)) {
        if (Type == nbuIR::Type::F32) {
            const bool SourceFloat = Value.valueType == nbuIR::Type::F32 ||
                                     Value.valueType == nbuIR::Type::F64;
            float const F = SourceFloat ? static_cast<float>(Value.f)
                                  : static_cast<float>(Value.i);
            return hexValue(std::bit_cast<uint32_t>(F));
        }
        const bool SourceFloat = Value.valueType == nbuIR::Type::F32 ||
                                 Value.valueType == nbuIR::Type::F64;
        double const D = SourceFloat ? Value.f : static_cast<double>(Value.i);
        return hexValue(std::bit_cast<uint64_t>(D));
    }

    if (Value.valueType == nbuIR::Type::F32 || Value.valueType == nbuIR::Type::F64) {
        return std::to_string(static_cast<int64_t>(Value.f));
    }
    return std::to_string(Value.i);
}

class FunctionEmitter {
public:
    FunctionEmitter(const IRFunction& Function, const IRProgram& Program, const TargetConfig& Config)
        : Fn{Function}, Prog{Program}, Cfg{Config} {
        analyze();
        const size_t MaxLocal = maxLocalEnd();
        FrameSize = (std::max(Fn.frameSize, MaxLocal) + 15) & ~static_cast<size_t>(15);
        RetLabel = ".Lret_" + std::to_string(Fn.id);
    }

    auto emit() -> std::string {
        const std::string Symbol = fnSymbol();

        Out << "global " << Symbol << "\n";
        Out << Symbol << ":\n";
        Out << "    push rbp\n";
        Out << "    mov rbp, rsp\n";
        if (FrameSize != 0) {
            Out << "    sub rsp, " << FrameSize << "\n";
        }
        for (const auto& Reg : CalleeSaved) {
            Out << "    push " << Reg << "\n";
        }
        const bool Pad = (CalleeSaved.size() % 2) != 0;
        if (Pad) {
            Out << "    sub rsp, 8\n";
        }

        Index = 0;
        for (const auto& Block : Fn.blocks) {
            Out << blockLabel(Block.label) << ":\n";
            for (const auto& Inst : Block.instructions) {
                emitInst(Inst);
                freeDead();
                ++Index;
            }
        }

        Out << RetLabel << ":\n";
        if (Pad) {
            Out << "    add rsp, 8\n";
        }
        for (const auto & It : std::views::reverse(CalleeSaved)) {
            Out << "    pop " << It << "\n";
        }
        if (FrameSize != 0) {
            Out << "    add rsp, " << FrameSize << "\n";
        }
        Out << "    pop rbp\n";
        Out << "    ret\n\n";

        return Out.str();
    }

private:
    const IRFunction& Fn;
    const IRProgram& Prog;
    const TargetConfig& Cfg;

    const std::vector<std::string> Pool{
        "rbx", "r12", "r13", "r14", "r15", "r10", "r11",};
    const std::vector<std::string> CalleeSaved{
        "rbx", "r12", "r13", "r14", "r15",};

    std::map<size_t, int> LastUse;
    std::map<size_t, std::string> RegOf;
    std::set<std::string> UsedRegs;

    std::ostringstream Out;
    size_t FrameSize = 0;
    size_t Index = 0;
    std::string RetLabel;

    void analyze() {
        int Cursor = 0;
        for (const auto& Block : Fn.blocks) {
            for (const auto& Inst : Block.instructions) {
                auto const Touch = [&](const nbuIR::Val& Value) -> void {
                    if (Value.type != nbuIR::Val::Type::TEMP) {
                        return;
                    }
                    auto const It = LastUse.find(Value.id);
                    if (It == LastUse.end()) {
                        LastUse[Value.id] = Cursor;
                    } else {
                        It->second = std::max(It->second, Cursor);
                    }
                };
                Touch(Inst.lf);
                Touch(Inst.rf);
                for (const auto& Arg : Inst.args) {
                    Touch(Arg);
                }
                if (Inst.op == nbuIR::Op::STORE && Inst.dst.type == nbuIR::Val::Type::TEMP) {
                    Touch(Inst.dst);
                }
                if (Inst.dst.type == nbuIR::Val::Type::TEMP) {
                    LastUse.emplace(Inst.dst.id, Cursor);
                }
                ++Cursor;
            }
        }
    }

    auto maxLocalEnd() const -> size_t {
        size_t Maximum = 0;
        auto const Scan = [&](const nbuIR::Val& Value) -> void {
            if (Value.type == nbuIR::Val::Type::LOC) {
                Maximum = std::max(Maximum, Value.offset + irSize(Value.valueType));
            }
        };
        for (const auto& Block : Fn.blocks) {
            for (const auto& Inst : Block.instructions) {
                Scan(Inst.dst);
                Scan(Inst.lf);
                Scan(Inst.rf);
                for (const auto& Arg : Inst.args) {
                    Scan(Arg);
                }
            }
        }
        return Maximum;
    }

    auto fnSymbol() const -> std::string {
        return Cfg.mangle(Fn.name.empty() ? "f" + std::to_string(Fn.id) : Fn.name);
    }

    auto calleeSymbol(size_t Id) const -> std::string {
        for (const auto& Function : Prog.functions) {
            if (Function.id == Id) {
                return Cfg.mangle(
                    Function.name.empty() ? "f" + std::to_string(Function.id) : Function.name);
            }
        }
        return Cfg.mangle("f" + std::to_string(Id));
    }

    auto blockLabel(const std::string& Name) const -> std::string {
        return ".Lf" + std::to_string(Fn.id) + "_" + Name;
    }

    auto localAddr(size_t Offset) const -> std::string {
        const long Displacement = static_cast<long>(FrameSize) - static_cast<long>(Offset);
        if (Displacement > 0) {
            return "rbp - " + std::to_string(Displacement);
        }
        if (Displacement < 0) {
            return "rbp + " + std::to_string(-Displacement);
        }
        return "rbp";
    }

    auto localMem(size_t Offset, int Bytes) const -> std::string {
        return std::string(memSize(Bytes)) + " [" + localAddr(Offset) + "]";
    }

    auto allocReg() -> std::string {
        for (const auto& Reg : Pool) {
            if (!UsedRegs.contains(Reg)) {
                UsedRegs.insert(Reg);
                return Reg;
            }
        }
        throw std::runtime_error("x86 codegen: ran out of temporary registers");
    }

    auto tempReg(size_t Id) -> std::string {
        const auto It = RegOf.find(Id);
        if (It != RegOf.end()) {
            return It->second;
        }
        const std::string Reg = allocReg();
        RegOf[Id] = Reg;
        return Reg;
    }

    void freeDead() {
        for (auto It = RegOf.begin(); It != RegOf.end();) {
            const auto Use = LastUse.find(It->first);
            if (Use != LastUse.end() && std::cmp_less_equal(Use->second ,Index)) {
                UsedRegs.erase(It->second);
                It = RegOf.erase(It);
            } else {
                ++It;
            }
        }
    }

    auto operandReg(const nbuIR::Val& Value, const std::string& Scratch) -> std::string {
        switch (Value.type) {
            case nbuIR::Val::Type::TEMP:
                return tempReg(Value.id);
            case nbuIR::Val::Type::CONST: {
                if (irFloat(Value.valueType)) {
                    Out << "    mov " << Scratch << ", " << hexValue(floatBits(Value)) << "\n";
                } else {
                    Out << "    mov " << Scratch << ", " << Value.i << "\n";
                }
                return Scratch;
            }
            case nbuIR::Val::Type::LOC: {
                Out << "    lea " << Scratch << ", [" << localAddr(Value.offset) << "]\n";
                return Scratch;
            }
            case nbuIR::Val::Type::GLO: {
                Out << "    lea " << Scratch << ", [rel " << Cfg.mangle(Value.name) << "]\n";
                return Scratch;
            }
            case nbuIR::Val::Type::ARG: {
                if (irFloat(Value.valueType)) {
                    if (Value.id >= Cfg.float_arg_regs.size()) {
                        throw std::runtime_error("x86 codegen: too many floating point arguments");
                    }
                    const int Bytes = irSize(Value.valueType);
                    Out << "    " << (Bytes == 4 ? "movd" : "movq") << " " << Scratch
                        << ", " << Cfg.float_arg_regs[Value.id] << "\n";
                } else {
                    if (Value.id >= Cfg.int_arg_regs.size()) {
                        throw std::runtime_error("x86 codegen: too many integer arguments");
                    }
                    Out << "    mov " << Scratch << ", " << Cfg.int_arg_regs[Value.id] << "\n";
                }
                return Scratch;
            }
            default:
                return Scratch;
        }
    }

    void loadMem(const std::string& Dst, const std::string& Addr, nbuIR::Type Type) {
        const int Bytes = irSize(Type);
        if (irFloat(Type)) {
            Out << "    mov " << regFor(Dst, Bytes) << ", " << memSize(Bytes) << " " << Addr << "\n";
            return;
        }
        if (Type == nbuIR::Type::V) {
            return;
        }
        if (Bytes == 8) {
            Out << "    mov " << Dst << ", qword " << Addr << "\n";
        } else if (irSigned(Type)) {
            if (Bytes == 4) {
                Out << "    movsxd " << Dst << ", dword " << Addr << "\n";
            } else {
                Out << "    movsx " << Dst << ", " << memSize(Bytes) << " " << Addr << "\n";
            }
        } else {
            if (Bytes == 4) {
                Out << "    mov " << regFor(Dst, 4) << ", dword " << Addr << "\n";
            } else {
                Out << "    movzx " << Dst << ", " << memSize(Bytes) << " " << Addr << "\n";
            }
        }
    }

    void emitStore(const nbuIR::Val& Dst, const nbuIR::Val& Src) {
        const int Bytes = irSize(Dst.valueType);
        if (Dst.type == nbuIR::Val::Type::LOC) {
            const std::string SrcReg = operandReg(Src, "rax");
            Out << "    mov " << localMem(Dst.offset, Bytes) << ", "
                << regFor(SrcReg, Bytes) << "\n";
        } else if (Dst.type == nbuIR::Val::Type::GLO) {
            const std::string SrcReg = operandReg(Src, "rax");
            Out << "    mov " << memSize(Bytes) << " [rel " << Cfg.mangle(Dst.name) << "], "
                << regFor(SrcReg, Bytes) << "\n";
        } else if (Dst.type == nbuIR::Val::Type::TEMP) {
            const std::string AddrReg = tempReg(Dst.id);
            const std::string SrcReg = operandReg(Src, "rax");
            if (Dst.isAddr) {
                Out << "    mov " << memSize(Bytes) << " [" << AddrReg << "], "
                    << regFor(SrcReg, Bytes) << "\n";
            } else {
                Out << "    mov " << regFor(AddrReg, 8) << ", " << regFor(SrcReg, 8) << "\n";
            }
        }
    }

    void emitLoad(const IRInst& Inst) {
        const std::string Dst = tempReg(Inst.dst.id);
        const nbuIR::Val& Src = Inst.lf;

        switch (Src.type) {
            case nbuIR::Val::Type::TEMP:
                if (Src.isAddr) {
                    loadMem(Dst, "[" + tempReg(Src.id) + "]", Inst.dst.valueType);
                } else {
                    const std::string SrcReg = tempReg(Src.id);
                    Out << "    mov " << regFor(Dst, 8) << ", " << regFor(SrcReg, 8) << "\n";
                }
                break;
            case nbuIR::Val::Type::LOC:
                loadMem(Dst, "[" + localAddr(Src.offset) + "]", Inst.dst.valueType);
                break;
            case nbuIR::Val::Type::GLO:
                loadMem(Dst, "[rel " + Cfg.mangle(Src.name) + "]", Inst.dst.valueType);
                break;
            case nbuIR::Val::Type::CONST:
            case nbuIR::Val::Type::ARG: {
                const std::string SrcReg = operandReg(Src, "rax");
                Out << "    mov " << regFor(Dst, 8) << ", " << regFor(SrcReg, 8) << "\n";
                break;
            }
            default:
                break;
        }
    }

    void emitComparison(const std::string& Dst, const IRInst& Inst) {
        const nbuIR::Type Type =
            Inst.lf.valueType != nbuIR::Type::V ? Inst.lf.valueType : Inst.rf.valueType;
        const std::string Dst8 = regFor(Dst, 1);

        if (irFloat(Type)) {
            const int Bytes = irSize(Type);
            const std::string Lf = operandReg(Inst.lf, "rax");
            const std::string Rf = operandReg(Inst.rf, "rdx");
            Out << "    xor " << regFor(Dst, 4) << ", " << regFor(Dst, 4) << "\n";
            Out << "    " << (Bytes == 4 ? "movd" : "movq") << " xmm0, " << regFor(Lf, Bytes) << "\n";
            Out << "    " << (Bytes == 4 ? "movd" : "movq") << " xmm1, " << regFor(Rf, Bytes) << "\n";
            Out << "    " << (Bytes == 4 ? "ucomiss" : "ucomisd") << " xmm0, xmm1\n";

            switch (Inst.op) {
                case nbuIR::Op::CMP:
                    Out << "    sete " << Dst8 << "\n";
                    Out << "    setnp cl\n";
                    Out << "    and " << Dst8 << ", cl\n";
                    break;
                case nbuIR::Op::NE:
                    Out << "    setne " << Dst8 << "\n";
                    Out << "    setp cl\n";
                    Out << "    or " << Dst8 << ", cl\n";
                    break;
                case nbuIR::Op::LT:
                    Out << "    setb " << Dst8 << "\n";
                    Out << "    setnp cl\n";
                    Out << "    and " << Dst8 << ", cl\n";
                    break;
                case nbuIR::Op::LTE:
                    Out << "    setbe " << Dst8 << "\n";
                    Out << "    setnp cl\n";
                    Out << "    and " << Dst8 << ", cl\n";
                    break;
                case nbuIR::Op::GT:
                    Out << "    seta " << Dst8 << "\n";
                    break;
                case nbuIR::Op::GTE:
                    Out << "    setae " << Dst8 << "\n";
                    break;
                default:
                    break;
            }
            return;
        }

        const std::string Lf = operandReg(Inst.lf, "rax");
        const std::string Rf = operandReg(Inst.rf, "rdx");
        Out << "    xor " << regFor(Dst, 4) << ", " << regFor(Dst, 4) << "\n";
        Out << "    cmp " << regFor(Lf, 8) << ", " << regFor(Rf, 8) << "\n";

        const bool Sign = irSigned(Type);
        const char* Setcc = "sete";
        switch (Inst.op) {
            case nbuIR::Op::CMP: Setcc = "sete"; break;
            case nbuIR::Op::NE: Setcc = "setne"; break;
            case nbuIR::Op::LT: Setcc = Sign ? "setl" : "setb"; break;
            case nbuIR::Op::LTE: Setcc = Sign ? "setle" : "setbe"; break;
            case nbuIR::Op::GT: Setcc = Sign ? "setg" : "seta"; break;
            case nbuIR::Op::GTE: Setcc = Sign ? "setge" : "setae"; break;
            default: break;
        }
        Out << "    " << Setcc << " " << Dst8 << "\n";
    }

    void emitDiv(const std::string& Dst, const IRInst& Inst) {
        const bool Sign = irSigned(Inst.dst.valueType);
        const std::string Lf = operandReg(Inst.lf, "rax");
        const std::string Rf = operandReg(Inst.rf, "rcx");
        if (Lf != "rax") {
            Out << "    mov rax, " << regFor(Lf, 8) << "\n";
        }
        Out << (Sign ? "    cqo\n" : "    xor rdx, rdx\n");
        Out << "    " << (Sign ? "idiv" : "div") << " " << regFor(Rf, 8) << "\n";
        Out << "    mov " << Dst << ", rax\n";
    }

    void emitFloatBinary(nbuIR::Op Op, const std::string& Dst, const IRInst& Inst) {
        const int Bytes = irSize(Inst.dst.valueType);
        const std::string Lf = operandReg(Inst.lf, "rax");
        const std::string Rf = operandReg(Inst.rf, "rdx");
        const std::string Mov = Bytes == 4 ? "movd" : "movq";
        const std::string Suffix = Bytes == 4 ? "ss" : "sd";

        Out << "    " << Mov << " xmm0, " << regFor(Lf, Bytes) << "\n";
        Out << "    " << Mov << " xmm1, " << regFor(Rf, Bytes) << "\n";

        std::string Mnemonic;
        switch (Op) {
            case nbuIR::Op::ADD: Mnemonic = "add" + Suffix; break;
            case nbuIR::Op::SUB: Mnemonic = "sub" + Suffix; break;
            case nbuIR::Op::MUL: Mnemonic = "mul" + Suffix; break;
            case nbuIR::Op::DIV: Mnemonic = "div" + Suffix; break;
            default:
                throw std::runtime_error("x86 codegen: unsupported floating point operation");
        }
        Out << "    " << Mnemonic << " xmm0, xmm1\n";
        Out << "    " << Mov << " " << regFor(Dst, Bytes) << ", xmm0\n";
    }

    void emitBinary(const IRInst& Inst) {
        const bool IsMemDst = (Inst.dst.type == nbuIR::Val::Type::LOC ||
                               Inst.dst.type == nbuIR::Val::Type::GLO ||
                               (Inst.dst.type == nbuIR::Val::Type::TEMP && Inst.dst.isAddr));
        if (!IsMemDst && Inst.dst.type != nbuIR::Val::Type::TEMP) {
            return;
        }
        if (IsMemDst) {
            const int Bytes = irSize(Inst.dst.valueType);
            if (Inst.lf.type == nbuIR::Val::Type::LOC) {
                loadMem("rcx", "[" + localAddr(Inst.lf.offset) + "]", Inst.dst.valueType);
            } else if (Inst.lf.type == nbuIR::Val::Type::GLO) {
                loadMem("rcx", "[rel " + Cfg.mangle(Inst.lf.name) + "]", Inst.dst.valueType);
            } else if (Inst.lf.type == nbuIR::Val::Type::TEMP && Inst.lf.isAddr) {
                loadMem("rcx", "[" + tempReg(Inst.lf.id) + "]", Inst.dst.valueType);
            } else {
                const std::string Lf = operandReg(Inst.lf, "rcx");
                if (Lf != "rcx") {
                    Out << "    mov rcx, " << regFor(Lf, 8) << "\n";
                }
            }

            if (irFloat(Inst.dst.valueType)) {
                const std::string Rf = operandReg(Inst.rf, "rdx");
                const std::string Mov = Bytes == 4 ? "movd" : "movq";
                const std::string Suffix = Bytes == 4 ? "ss" : "sd";
                Out << "    " << Mov << " xmm0, " << regFor("rcx", Bytes) << "\n";
                Out << "    " << Mov << " xmm1, " << regFor(Rf, Bytes) << "\n";
                std::string Mnemonic = "add" + Suffix;
                if (Inst.op == nbuIR::Op::SUB) { Mnemonic = "sub" + Suffix;
                } else if (Inst.op == nbuIR::Op::MUL) { Mnemonic = "mul" + Suffix;
                } else if (Inst.op == nbuIR::Op::DIV) { Mnemonic = "div" + Suffix;
}
                Out << "    " << Mnemonic << " xmm0, xmm1\n";
                Out << "    " << Mov << " " << regFor("rcx", Bytes) << ", xmm0\n";
            } else {
                const std::string Rf = operandReg(Inst.rf, "rdx");
                switch (Inst.op) {
                    case nbuIR::Op::ADD: Out << "    add rcx, " << regFor(Rf, 8) << "\n"; break;
                    case nbuIR::Op::SUB: Out << "    sub rcx, " << regFor(Rf, 8) << "\n"; break;
                    case nbuIR::Op::AND: Out << "    and rcx, " << regFor(Rf, 8) << "\n"; break;
                    case nbuIR::Op::OR:  Out << "    or rcx, "  << regFor(Rf, 8) << "\n"; break;
                    case nbuIR::Op::XOR: Out << "    xor rcx, " << regFor(Rf, 8) << "\n"; break;
                    case nbuIR::Op::MUL: Out << "    imul rcx, " << regFor(Rf, 8) << "\n"; break;
                    default:
                        throw std::runtime_error("x86 codegen: unsupported compound assignment op");
                }
            }

            if (Inst.dst.type == nbuIR::Val::Type::LOC) {
                Out << "    mov " << localMem(Inst.dst.offset, Bytes) << ", " << regFor("rcx", Bytes) << "\n";
            } else if (Inst.dst.type == nbuIR::Val::Type::GLO) {
                Out << "    mov " << memSize(Bytes) << " [rel " << Cfg.mangle(Inst.dst.name) << "], "
                    << regFor("rcx", Bytes) << "\n";
            } else {
                Out << "    mov " << memSize(Bytes) << " [" << tempReg(Inst.dst.id) << "], "
                    << regFor("rcx", Bytes) << "\n";
            }
            return;
        }
        const std::string Dst = tempReg(Inst.dst.id);

        if (Inst.rf.type == nbuIR::Val::Type::NONE) {
            const std::string Lf = operandReg(Inst.lf, "rax");
            if (irFloat(Inst.dst.valueType)) {
                const int Bytes = irSize(Inst.dst.valueType);
                Out << "    " << (Bytes == 4 ? "movd" : "movq") << " xmm0, "
                    << regFor(Lf, Bytes) << "\n";
                const uint64_t SignBit = Bytes == 4 ? 0x80000000ULL : 0x8000000000000000ULL;
                Out << "    mov rax, " << hexValue(SignBit) << "\n";
                Out << "    " << (Bytes == 4 ? "movd" : "movq") << " xmm1, "
                    << (Bytes == 4 ? "eax" : "rax") << "\n";
                Out << "    xorps xmm0, xmm1\n";
                Out << "    " << (Bytes == 4 ? "movd" : "movq") << " "
                    << regFor(Dst, Bytes) << ", xmm0\n";
                return;
            }
            Out << "    mov " << Dst << ", " << regFor(Lf, 8) << "\n";
            if (Inst.op == nbuIR::Op::SUB) {
                Out << "    neg " << Dst << "\n";
            } else if (Inst.op == nbuIR::Op::NOT) {
                Out << "    not " << Dst << "\n";
            }
            return;
        }

        if (isComparison(Inst.op)) {
            emitComparison(Dst, Inst);
            return;
        }

        if (irFloat(Inst.dst.valueType)) {
            emitFloatBinary(Inst.op, Dst, Inst);
            return;
        }

        switch (Inst.op) {
            case nbuIR::Op::ADD:
            case nbuIR::Op::SUB:
            case nbuIR::Op::AND:
            case nbuIR::Op::OR:
            case nbuIR::Op::XOR: {
                const std::string Lf = operandReg(Inst.lf, "rax");
                const std::string Rf = operandReg(Inst.rf, "rdx");
                const char* Mnemonic = "add";
                switch (Inst.op) {
                    case nbuIR::Op::ADD: Mnemonic = "add"; break;
                    case nbuIR::Op::SUB: Mnemonic = "sub"; break;
                    case nbuIR::Op::AND: Mnemonic = "and"; break;
                    case nbuIR::Op::OR: Mnemonic = "or"; break;
                    case nbuIR::Op::XOR: Mnemonic = "xor"; break;
                    default: break;
                }
                Out << "    mov " << Dst << ", " << regFor(Lf, 8) << "\n";
                Out << "    " << Mnemonic << " " << Dst << ", " << regFor(Rf, 8) << "\n";
                break;
            }
            case nbuIR::Op::MUL: {
                const std::string Lf = operandReg(Inst.lf, "rax");
                const std::string Rf = operandReg(Inst.rf, "rdx");
                Out << "    mov " << Dst << ", " << regFor(Lf, 8) << "\n";
                Out << "    imul " << Dst << ", " << regFor(Rf, 8) << "\n";
                break;
            }
            case nbuIR::Op::DIV:
                emitDiv(Dst, Inst);
                break;
            case nbuIR::Op::SHL:
            case nbuIR::Op::SHR: {
                const std::string Lf = operandReg(Inst.lf, "rax");
                const std::string Rf = operandReg(Inst.rf, "rdx");
                Out << "    mov " << Dst << ", " << regFor(Lf, 8) << "\n";
                Out << "    mov rcx, " << regFor(Rf, 8) << "\n";
                if (Inst.op == nbuIR::Op::SHL) {
                    Out << "    shl " << Dst << ", cl\n";
                } else {
                    Out << "    " << (irSigned(Inst.dst.valueType) ? "sar" : "shr")
                        << " " << Dst << ", cl\n";
                }
                break;
            }
            case nbuIR::Op::NOT: {
                const std::string Lf = operandReg(Inst.lf, "rax");
                Out << "    mov " << Dst << ", " << regFor(Lf, 8) << "\n";
                Out << "    not " << Dst << "\n";
                break;
            }
            case nbuIR::Op::MOV: {
                const std::string Lf = operandReg(Inst.lf, "rax");
                Out << "    mov " << Dst << ", " << regFor(Lf, 8) << "\n";
                break;
            }
            default:
                break;
        }
    }

    void emitCast(const IRInst& Inst) {
        const std::string Dst = tempReg(Inst.dst.id);
        const std::string Lf = operandReg(Inst.lf, "rax");
        const nbuIR::Type DstType = Inst.dst.valueType;
        const nbuIR::Type SrcType = Inst.lf.valueType;
        const int DstBytes = irSize(DstType);
        const int SrcBytes = irSize(SrcType);

        if (irFloat(DstType) && irFloat(SrcType)) {
            if (DstBytes == SrcBytes) {
                Out << "    mov " << regFor(Dst, 8) << ", " << regFor(Lf, 8) << "\n";
            } else {
                Out << "    " << (SrcBytes == 4 ? "movd" : "movq") << " xmm0, "
                    << regFor(Lf, SrcBytes) << "\n";
                Out << "    cvt" << (SrcBytes == 4 ? "ss" : "sd") << "2"
                    << (DstBytes == 4 ? "ss" : "sd") << " xmm0, xmm0\n";
                Out << "    " << (DstBytes == 4 ? "movd" : "movq") << " "
                    << regFor(Dst, DstBytes) << ", xmm0\n";
            }
            return;
        }

        if (!irFloat(DstType) && !irFloat(SrcType)) {
            if (DstBytes >= SrcBytes) {
                Out << "    mov " << Dst << ", " << regFor(Lf, 8) << "\n";
            } else if (irSigned(DstType)) {
                Out << "    movsx " << Dst << ", " << regFor(Lf, DstBytes) << "\n";
            } else if (DstBytes == 4) {
                Out << "    mov " << regFor(Dst, 4) << ", " << regFor(Lf, 4) << "\n";
            } else {
                Out << "    movzx " << Dst << ", " << regFor(Lf, DstBytes) << "\n";
            }
            return;
        }

        if (!irFloat(DstType) && irFloat(SrcType)) {
            Out << "    " << (SrcBytes == 4 ? "movd" : "movq") << " xmm0, "
                << regFor(Lf, SrcBytes) << "\n";
            Out << "    cvtt" << (SrcBytes == 4 ? "ss" : "sd") << "2si " << Dst << ", xmm0\n";
            return;
        }

        Out << "    cvtsi2" << (DstBytes == 4 ? "ss" : "sd") << " xmm0, " << regFor(Lf, 8) << "\n";
        Out << "    " << (DstBytes == 4 ? "movd" : "movq") << " "
            << regFor(Dst, DstBytes) << ", xmm0\n";
    }

    void emitCall(const IRInst& Inst) {
        unsigned int IntArg = 0;
        unsigned int FloatArg = 0;

        for (const auto& Arg : Inst.args) {
            if (irFloat(Arg.valueType)) {
                if (FloatArg >= Cfg.float_arg_regs.size()) {
                    throw std::runtime_error("x86 codegen: too many floating point arguments");
                }
                const std::string Target = Cfg.float_arg_regs[FloatArg++];
                const std::string Src = operandReg(Arg, "rax");
                const int Bytes = irSize(Arg.valueType);
                Out << "    " << (Bytes == 4 ? "movd" : "movq") << " " << Target
                    << ", " << regFor(Src, Bytes) << "\n";
            } else {
                if (IntArg >= Cfg.int_arg_regs.size()) {
                    throw std::runtime_error("x86 codegen: too many integer arguments");
                }
                const std::string Target = Cfg.int_arg_regs[IntArg++];
                const std::string Src = operandReg(Arg, "rax");
                Out << "    mov " << Target << ", " << regFor(Src, 8) << "\n";
            }
        }

        std::vector<std::string> Live;
        for (const auto& [Id, Reg] : RegOf) {
            if ((Reg == "r10" || Reg == "r11")) {
                const auto Use = LastUse.find(Id);
                if (Use != LastUse.end() && std::cmp_greater(Use->second ,Index)) {
                    Live.push_back(Reg);
                }
            }
        }

        for (const auto& Reg : Live) {
            Out << "    push " << Reg << "\n";
        }
        const bool Pad = (Live.size() % 2) != 0;
        if (Pad) {
            Out << "    sub rsp, 8\n";
        }
        if (Cfg.shadow_space_bytes != 0) {
            Out << "    sub rsp, " << Cfg.shadow_space_bytes << "\n";
        }

        Out << "    call " << calleeSymbol(Inst.lf.id) << "\n";

        if (Cfg.shadow_space_bytes != 0) {
            Out << "    add rsp, " << Cfg.shadow_space_bytes << "\n";
        }
        if (Pad) {
            Out << "    add rsp, 8\n";
        }
        for (const auto & It : std::views::reverse(Live)) {
            Out << "    pop " << It << "\n";
        }

        freeDead();

        if (Inst.dst.type == nbuIR::Val::Type::TEMP &&
            Inst.dst.valueType != nbuIR::Type::V) {
            const std::string Dst = tempReg(Inst.dst.id);
            if (irFloat(Inst.dst.valueType)) {
                const int Bytes = irSize(Inst.dst.valueType);
                Out << "    " << (Bytes == 4 ? "movd" : "movq") << " "
                    << regFor(Dst, Bytes) << ", xmm0\n";
            } else {
                Out << "    mov " << Dst << ", rax\n";
            }
        }
    }

    void emitRet(const IRInst& Inst) {
        if (Inst.lf.type != nbuIR::Val::Type::NONE) {
            if (irFloat(Inst.lf.valueType)) {
                const int Bytes = irSize(Inst.lf.valueType);
                const std::string Src = operandReg(Inst.lf, "rax");
                Out << "    " << (Bytes == 4 ? "movd" : "movq") << " xmm0, "
                    << regFor(Src, Bytes) << "\n";
            } else {
                const std::string Src = operandReg(Inst.lf, "rax");
                if (Src != "rax") {
                    Out << "    mov rax, " << regFor(Src, 8) << "\n";
                }
            }
        }
        Out << "    jmp " << RetLabel << "\n";
    }

    void emitInst(const IRInst& Inst) {
        switch (Inst.op) {
            case nbuIR::Op::STORE:
                emitStore(Inst.dst, Inst.lf);
                break;
            case nbuIR::Op::LOAD:
                emitLoad(Inst);
                break;
            case nbuIR::Op::MOV:
                if (Inst.dst.type == nbuIR::Val::Type::TEMP) {
                    const std::string Dst = tempReg(Inst.dst.id);
                    const std::string Src = operandReg(Inst.lf, "rax");
                    Out << "    mov " << regFor(Dst, 8) << ", " << regFor(Src, 8) << "\n";
                } else {
                    emitStore(Inst.dst, Inst.lf);
                }
                break;
            case nbuIR::Op::CAST:
                emitCast(Inst);
                break;
            case nbuIR::Op::CALL:
                emitCall(Inst);
                break;
            case nbuIR::Op::RET:
                emitRet(Inst);
                break;
            case nbuIR::Op::JMP:
                Out << "    jmp " << blockLabel(Inst.lf.name) << "\n";
                break;
            case nbuIR::Op::JZ:
                Out << "    jz " << blockLabel(Inst.lf.name) << "\n";
                break;
            case nbuIR::Op::JNZ:
                Out << "    jnz " << blockLabel(Inst.lf.name) << "\n";
                break;
            default:
                emitBinary(Inst);
                break;
        }
    }
};

} // namespace

x86CodeGen::x86CodeGen(nbuIR::IRProgram  Program, TargetConfig  Config)
    : program(std::move(Program)), config(std::move(Config)) {}

auto x86CodeGen::compile() const -> std::string {
    std::ostringstream Data;
    std::ostringstream Bss;
    std::ostringstream Text;

    for (const auto& Global : program.globals) {
        if (Global.op != nbuIR::Op::STORE || Global.dst.type != nbuIR::Val::Type::GLO) {
            continue;
        }
        const int ElementBytes = irSize(Global.dst.valueType);
        const size_t TotalBytes = Global.dst.size != 0 ? Global.dst.size : ElementBytes;
        const std::string Symbol = config.mangle(Global.dst.name);
        const int Alignment = std::min(ElementBytes, 8);

        if (Global.lf.type == nbuIR::Val::Type::NONE) {
            Bss << "align " << Alignment << "\n";
            Bss << Symbol << ": ";
            if (std::cmp_equal(TotalBytes ,ElementBytes)) {
                Bss << resDirective(ElementBytes) << " 1\n";
            } else {
                Bss << "resb " << TotalBytes << "\n";
            }
        } else {
            Data << "align " << Alignment << "\n";
            Data << Symbol << ":\n";
            Data << "    " << dataDirective(ElementBytes) << " "
                 << initializer(Global.lf, Global.dst.valueType) << "\n";
            if (std::cmp_greater(TotalBytes ,ElementBytes)) {
                Data << "    times " << (TotalBytes - ElementBytes) << " db 0\n";
            }
        }
    }

    for (const auto& Function : program.functions) {
        FunctionEmitter Emitter(Function, program, config);
        Text << Emitter.emit();
    }

    std::string Result;
    Result += "; Generated by NebulaCompiler\n";
    Result += "BITS 64\n";
    Result += "default rel\n\n";

    if (!Data.str().empty()) {
        Result += "section .data\n" + Data.str() + "\n";
    }
    if (!Bss.str().empty()) {
        Result += "section .bss\n" + Bss.str() + "\n";
    }
    Result += "section .text\n";
    Result += Text.str();

    if (config.os == TargetOS::Linux) {
        Result += "\nsection .note.GNU-stack noalloc noexec nowrite progbits\n";
    }

    return Result;
}

} // namespace nbuBackend
