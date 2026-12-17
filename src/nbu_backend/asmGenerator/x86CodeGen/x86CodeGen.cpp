//
// Created by Oragan on 03/12/2026.
//

#include "x86CodeGen.h"
#include "ir.h"
#include "TargetConfig.h"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace nbuBackend {
namespace {

using nbuIR::IRFunction;
using nbuIR::IRInst;
using nbuIR::IRProgram;

int irSize(nbuIR::Type type) {
    switch (type) {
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

bool irSigned(nbuIR::Type type) {
    return type == nbuIR::Type::I8 || type == nbuIR::Type::I16 ||
           type == nbuIR::Type::I32 || type == nbuIR::Type::I64;
}

bool irFloat(nbuIR::Type type) {
    return type == nbuIR::Type::F32 || type == nbuIR::Type::F64;
}

bool isComparison(nbuIR::Op op) {
    return op == nbuIR::Op::CMP || op == nbuIR::Op::NE ||
           op == nbuIR::Op::LT || op == nbuIR::Op::LTE ||
           op == nbuIR::Op::GT || op == nbuIR::Op::GTE;
}

std::string memSize(int bytes) {
    switch (bytes) {
        case 1: return "byte";
        case 2: return "word";
        case 4: return "dword";
        default: return "qword";
    }
}

std::string dataDirective(int bytes) {
    switch (bytes) {
        case 1: return "db";
        case 2: return "dw";
        case 4: return "dd";
        default: return "dq";
    }
}

std::string resDirective(int bytes) {
    switch (bytes) {
        case 1: return "resb";
        case 2: return "resw";
        case 4: return "resd";
        default: return "resq";
    }
}

struct RegForms {
    const char* b;
    const char* w;
    const char* d;
    const char* q;
};

const std::map<std::string, RegForms>& regForms() {
    static const std::map<std::string, RegForms> forms{
        {"rax", {"al", "ax", "eax", "rax"}},
        {"rdx", {"dl", "dx", "edx", "rdx"}},
        {"rcx", {"cl", "cx", "ecx", "rcx"}},
        {"rbx", {"bl", "bx", "ebx", "rbx"}},
        {"r10", {"r10b", "r10w", "r10d", "r10"}},
        {"r11", {"r11b", "r11w", "r11d", "r11"}},
        {"r12", {"r12b", "r12w", "r12d", "r12"}},
        {"r13", {"r13b", "r13w", "r13d", "r13"}},
        {"r14", {"r14b", "r14w", "r14d", "r14"}},
        {"r15", {"r15b", "r15w", "r15d", "r15"}},
    };
    return forms;
}

std::string regFor(const std::string& base, int bytes) {
    const auto& forms = regForms();
    const auto it = forms.find(base);
    if (it == forms.end()) {
        return base;
    }
    switch (bytes) {
        case 1: return it->second.b;
        case 2: return it->second.w;
        case 4: return it->second.d;
        default: return it->second.q;
    }
}

uint64_t floatBits(const nbuIR::Val& value) {
    if (value.valueType == nbuIR::Type::F32) {
        float f = static_cast<float>(value.f);
        return std::bit_cast<uint32_t>(f);
    }
    double d = value.f;
    return std::bit_cast<uint64_t>(d);
}

std::string hexValue(uint64_t value) {
    std::ostringstream out;
    out << "0x" << std::hex << value;
    return out.str();
}

std::string initializer(const nbuIR::Val& value, nbuIR::Type type) {
    if (irFloat(type)) {
        if (type == nbuIR::Type::F32) {
            const bool sourceFloat = value.valueType == nbuIR::Type::F32 ||
                                     value.valueType == nbuIR::Type::F64;
            float f = sourceFloat ? static_cast<float>(value.f)
                                  : static_cast<float>(value.i);
            return hexValue(std::bit_cast<uint32_t>(f));
        }
        const bool sourceFloat = value.valueType == nbuIR::Type::F32 ||
                                 value.valueType == nbuIR::Type::F64;
        double d = sourceFloat ? value.f : static_cast<double>(value.i);
        return hexValue(std::bit_cast<uint64_t>(d));
    }

    if (value.valueType == nbuIR::Type::F32 || value.valueType == nbuIR::Type::F64) {
        return std::to_string(static_cast<int64_t>(value.f));
    }
    return std::to_string(value.i);
}

class FunctionEmitter {
public:
    FunctionEmitter(const IRFunction& function, const IRProgram& program, const TargetConfig& config)
        : fn{function}, prog{program}, cfg{config} {
        analyze();
        const size_t maxLocal = maxLocalEnd();
        frameSize = (std::max(fn.frameSize, maxLocal) + 15) & ~size_t(15);
        retLabel = ".Lret_" + std::to_string(fn.id);
    }

    std::string emit() {
        const std::string symbol = fnSymbol();

        out << "global " << symbol << "\n";
        out << symbol << ":\n";
        out << "    push rbp\n";
        out << "    mov rbp, rsp\n";
        if (frameSize != 0) {
            out << "    sub rsp, " << frameSize << "\n";
        }
        for (const auto& reg : calleeSaved) {
            out << "    push " << reg << "\n";
        }
        const bool pad = (calleeSaved.size() % 2) != 0;
        if (pad) {
            out << "    sub rsp, 8\n";
        }

        index = 0;
        for (const auto& block : fn.blocks) {
            out << blockLabel(block.label) << ":\n";
            for (const auto& inst : block.instructions) {
                emitInst(inst);
                freeDead();
                ++index;
            }
        }

        out << retLabel << ":\n";
        if (pad) {
            out << "    add rsp, 8\n";
        }
        for (auto it = calleeSaved.rbegin(); it != calleeSaved.rend(); ++it) {
            out << "    pop " << *it << "\n";
        }
        if (frameSize != 0) {
            out << "    add rsp, " << frameSize << "\n";
        }
        out << "    pop rbp\n";
        out << "    ret\n\n";

        return out.str();
    }

private:
    const IRFunction& fn;
    const IRProgram& prog;
    const TargetConfig& cfg;

    const std::vector<std::string> pool{
        "rbx", "r12", "r13", "r14", "r15", "r10", "r11"};
    const std::vector<std::string> calleeSaved{
        "rbx", "r12", "r13", "r14", "r15"};

    std::map<size_t, int> lastUse;
    std::map<size_t, std::string> regOf;
    std::set<std::string> usedRegs;

    std::ostringstream out;
    size_t frameSize = 0;
    size_t index = 0;
    std::string retLabel;

    void analyze() {
        int cursor = 0;
        for (const auto& block : fn.blocks) {
            for (const auto& inst : block.instructions) {
                auto touch = [&](const nbuIR::Val& value) {
                    if (value.type != nbuIR::Val::Type::TEMP) {
                        return;
                    }
                    auto it = lastUse.find(value.id);
                    if (it == lastUse.end()) {
                        lastUse[value.id] = cursor;
                    } else {
                        it->second = std::max(it->second, cursor);
                    }
                };
                touch(inst.lf);
                touch(inst.rf);
                for (const auto& arg : inst.args) {
                    touch(arg);
                }
                if (inst.op == nbuIR::Op::STORE && inst.dst.type == nbuIR::Val::Type::TEMP) {
                    touch(inst.dst);
                }
                if (inst.dst.type == nbuIR::Val::Type::TEMP) {
                    lastUse.emplace(inst.dst.id, cursor);
                }
                ++cursor;
            }
        }
    }

    size_t maxLocalEnd() const {
        size_t maximum = 0;
        auto scan = [&](const nbuIR::Val& value) {
            if (value.type == nbuIR::Val::Type::LOC) {
                maximum = std::max(maximum, value.offset + irSize(value.valueType));
            }
        };
        for (const auto& block : fn.blocks) {
            for (const auto& inst : block.instructions) {
                scan(inst.dst);
                scan(inst.lf);
                scan(inst.rf);
                for (const auto& arg : inst.args) {
                    scan(arg);
                }
            }
        }
        return maximum;
    }

    std::string fnSymbol() const {
        return cfg.mangle(fn.name.empty() ? "f" + std::to_string(fn.id) : fn.name);
    }

    std::string calleeSymbol(size_t id) const {
        for (const auto& function : prog.functions) {
            if (function.id == id) {
                return cfg.mangle(
                    function.name.empty() ? "f" + std::to_string(function.id) : function.name);
            }
        }
        return cfg.mangle("f" + std::to_string(id));
    }

    std::string blockLabel(const std::string& name) const {
        return ".Lf" + std::to_string(fn.id) + "_" + name;
    }

    std::string localAddr(size_t offset) const {
        const long displacement = static_cast<long>(frameSize) - static_cast<long>(offset);
        if (displacement > 0) {
            return "rbp - " + std::to_string(displacement);
        }
        if (displacement < 0) {
            return "rbp + " + std::to_string(-displacement);
        }
        return "rbp";
    }

    std::string localMem(size_t offset, int bytes) const {
        return memSize(bytes) + " [" + localAddr(offset) + "]";
    }

    std::string allocReg() {
        for (const auto& reg : pool) {
            if (!usedRegs.contains(reg)) {
                usedRegs.insert(reg);
                return reg;
            }
        }
        throw std::runtime_error("x86 codegen: ran out of temporary registers");
    }

    std::string tempReg(size_t id) {
        const auto it = regOf.find(id);
        if (it != regOf.end()) {
            return it->second;
        }
        const std::string reg = allocReg();
        regOf[id] = reg;
        return reg;
    }

    void freeDead() {
        for (auto it = regOf.begin(); it != regOf.end();) {
            const auto use = lastUse.find(it->first);
            if (use != lastUse.end() && use->second <= static_cast<int>(index)) {
                usedRegs.erase(it->second);
                it = regOf.erase(it);
            } else {
                ++it;
            }
        }
    }

    std::string operandReg(const nbuIR::Val& value, const std::string& scratch) {
        switch (value.type) {
            case nbuIR::Val::Type::TEMP:
                return tempReg(value.id);
            case nbuIR::Val::Type::CONST: {
                if (irFloat(value.valueType)) {
                    out << "    mov " << scratch << ", " << hexValue(floatBits(value)) << "\n";
                } else {
                    out << "    mov " << scratch << ", " << value.i << "\n";
                }
                return scratch;
            }
            case nbuIR::Val::Type::LOC: {
                out << "    lea " << scratch << ", [" << localAddr(value.offset) << "]\n";
                return scratch;
            }
            case nbuIR::Val::Type::GLO: {
                out << "    lea " << scratch << ", [rel " << cfg.mangle(value.name) << "]\n";
                return scratch;
            }
            case nbuIR::Val::Type::ARG: {
                if (irFloat(value.valueType)) {
                    if (value.id >= cfg.float_arg_regs.size()) {
                        throw std::runtime_error("x86 codegen: too many floating point arguments");
                    }
                    const int bytes = irSize(value.valueType);
                    out << "    " << (bytes == 4 ? "movd" : "movq") << " " << scratch
                        << ", " << cfg.float_arg_regs[value.id] << "\n";
                } else {
                    if (value.id >= cfg.int_arg_regs.size()) {
                        throw std::runtime_error("x86 codegen: too many integer arguments");
                    }
                    out << "    mov " << scratch << ", " << cfg.int_arg_regs[value.id] << "\n";
                }
                return scratch;
            }
            default:
                return scratch;
        }
    }

    void loadMem(const std::string& dst, const std::string& addr, nbuIR::Type type) {
        const int bytes = irSize(type);
        if (irFloat(type)) {
            out << "    mov " << regFor(dst, bytes) << ", " << memSize(bytes) << " " << addr << "\n";
            return;
        }
        if (type == nbuIR::Type::V) {
            return;
        }
        if (bytes == 8) {
            out << "    mov " << dst << ", qword " << addr << "\n";
        } else if (irSigned(type)) {
            if (bytes == 4) {
                out << "    movsxd " << dst << ", dword " << addr << "\n";
            } else {
                out << "    movsx " << dst << ", " << memSize(bytes) << " " << addr << "\n";
            }
        } else {
            if (bytes == 4) {
                out << "    mov " << regFor(dst, 4) << ", dword " << addr << "\n";
            } else {
                out << "    movzx " << dst << ", " << memSize(bytes) << " " << addr << "\n";
            }
        }
    }

    void emitStore(const nbuIR::Val& dst, const nbuIR::Val& src) {
        const int bytes = irSize(dst.valueType);
        if (dst.type == nbuIR::Val::Type::LOC) {
            const std::string srcReg = operandReg(src, "rax");
            out << "    mov " << localMem(dst.offset, bytes) << ", "
                << regFor(srcReg, bytes) << "\n";
        } else if (dst.type == nbuIR::Val::Type::GLO) {
            const std::string srcReg = operandReg(src, "rax");
            out << "    mov " << memSize(bytes) << " [rel " << cfg.mangle(dst.name) << "], "
                << regFor(srcReg, bytes) << "\n";
        } else if (dst.type == nbuIR::Val::Type::TEMP) {
            const std::string addrReg = tempReg(dst.id);
            const std::string srcReg = operandReg(src, "rax");
            if (dst.isAddr) {
                out << "    mov " << memSize(bytes) << " [" << addrReg << "], "
                    << regFor(srcReg, bytes) << "\n";
            } else {
                out << "    mov " << regFor(addrReg, 8) << ", " << regFor(srcReg, 8) << "\n";
            }
        }
    }

    void emitLoad(const IRInst& inst) {
        const std::string dst = tempReg(inst.dst.id);
        const nbuIR::Val& src = inst.lf;

        switch (src.type) {
            case nbuIR::Val::Type::TEMP:
                if (src.isAddr) {
                    loadMem(dst, "[" + tempReg(src.id) + "]", inst.dst.valueType);
                } else {
                    const std::string srcReg = tempReg(src.id);
                    out << "    mov " << regFor(dst, 8) << ", " << regFor(srcReg, 8) << "\n";
                }
                break;
            case nbuIR::Val::Type::LOC:
                loadMem(dst, "[" + localAddr(src.offset) + "]", inst.dst.valueType);
                break;
            case nbuIR::Val::Type::GLO:
                loadMem(dst, "[rel " + cfg.mangle(src.name) + "]", inst.dst.valueType);
                break;
            case nbuIR::Val::Type::CONST:
            case nbuIR::Val::Type::ARG: {
                const std::string srcReg = operandReg(src, "rax");
                out << "    mov " << regFor(dst, 8) << ", " << regFor(srcReg, 8) << "\n";
                break;
            }
            default:
                break;
        }
    }

    void emitComparison(const std::string& dst, const IRInst& inst) {
        const nbuIR::Type type =
            inst.lf.valueType != nbuIR::Type::V ? inst.lf.valueType : inst.rf.valueType;
        const std::string dst8 = regFor(dst, 1);

        if (irFloat(type)) {
            const int bytes = irSize(type);
            const std::string lf = operandReg(inst.lf, "rax");
            const std::string rf = operandReg(inst.rf, "rdx");
            out << "    xor " << regFor(dst, 4) << ", " << regFor(dst, 4) << "\n";
            out << "    " << (bytes == 4 ? "movd" : "movq") << " xmm0, " << regFor(lf, bytes) << "\n";
            out << "    " << (bytes == 4 ? "movd" : "movq") << " xmm1, " << regFor(rf, bytes) << "\n";
            out << "    " << (bytes == 4 ? "ucomiss" : "ucomisd") << " xmm0, xmm1\n";

            switch (inst.op) {
                case nbuIR::Op::CMP:
                    out << "    sete " << dst8 << "\n";
                    out << "    setnp cl\n";
                    out << "    and " << dst8 << ", cl\n";
                    break;
                case nbuIR::Op::NE:
                    out << "    setne " << dst8 << "\n";
                    out << "    setp cl\n";
                    out << "    or " << dst8 << ", cl\n";
                    break;
                case nbuIR::Op::LT:
                    out << "    setb " << dst8 << "\n";
                    out << "    setnp cl\n";
                    out << "    and " << dst8 << ", cl\n";
                    break;
                case nbuIR::Op::LTE:
                    out << "    setbe " << dst8 << "\n";
                    out << "    setnp cl\n";
                    out << "    and " << dst8 << ", cl\n";
                    break;
                case nbuIR::Op::GT:
                    out << "    seta " << dst8 << "\n";
                    break;
                case nbuIR::Op::GTE:
                    out << "    setae " << dst8 << "\n";
                    break;
                default:
                    break;
            }
            return;
        }

        const std::string lf = operandReg(inst.lf, "rax");
        const std::string rf = operandReg(inst.rf, "rdx");
        out << "    xor " << regFor(dst, 4) << ", " << regFor(dst, 4) << "\n";
        out << "    cmp " << regFor(lf, 8) << ", " << regFor(rf, 8) << "\n";

        const bool sign = irSigned(type);
        const char* setcc = "sete";
        switch (inst.op) {
            case nbuIR::Op::CMP: setcc = "sete"; break;
            case nbuIR::Op::NE: setcc = "setne"; break;
            case nbuIR::Op::LT: setcc = sign ? "setl" : "setb"; break;
            case nbuIR::Op::LTE: setcc = sign ? "setle" : "setbe"; break;
            case nbuIR::Op::GT: setcc = sign ? "setg" : "seta"; break;
            case nbuIR::Op::GTE: setcc = sign ? "setge" : "setae"; break;
            default: break;
        }
        out << "    " << setcc << " " << dst8 << "\n";
    }

    void emitDiv(const std::string& dst, const IRInst& inst) {
        const bool sign = irSigned(inst.dst.valueType);
        const std::string lf = operandReg(inst.lf, "rax");
        const std::string rf = operandReg(inst.rf, "rcx");
        if (lf != "rax") {
            out << "    mov rax, " << regFor(lf, 8) << "\n";
        }
        out << (sign ? "    cqo\n" : "    xor rdx, rdx\n");
        out << "    " << (sign ? "idiv" : "div") << " " << regFor(rf, 8) << "\n";
        out << "    mov " << dst << ", rax\n";
    }

    void emitFloatBinary(nbuIR::Op op, const std::string& dst, const IRInst& inst) {
        const int bytes = irSize(inst.dst.valueType);
        const std::string lf = operandReg(inst.lf, "rax");
        const std::string rf = operandReg(inst.rf, "rdx");
        const std::string mov = bytes == 4 ? "movd" : "movq";
        const std::string suffix = bytes == 4 ? "ss" : "sd";

        out << "    " << mov << " xmm0, " << regFor(lf, bytes) << "\n";
        out << "    " << mov << " xmm1, " << regFor(rf, bytes) << "\n";

        std::string mnemonic;
        switch (op) {
            case nbuIR::Op::ADD: mnemonic = "add" + suffix; break;
            case nbuIR::Op::SUB: mnemonic = "sub" + suffix; break;
            case nbuIR::Op::MUL: mnemonic = "mul" + suffix; break;
            case nbuIR::Op::DIV: mnemonic = "div" + suffix; break;
            default:
                throw std::runtime_error("x86 codegen: unsupported floating point operation");
        }
        out << "    " << mnemonic << " xmm0, xmm1\n";
        out << "    " << mov << " " << regFor(dst, bytes) << ", xmm0\n";
    }

    void emitBinary(const IRInst& inst) {
        const bool isMemDst = (inst.dst.type == nbuIR::Val::Type::LOC ||
                               inst.dst.type == nbuIR::Val::Type::GLO ||
                               (inst.dst.type == nbuIR::Val::Type::TEMP && inst.dst.isAddr));
        if (!isMemDst && inst.dst.type != nbuIR::Val::Type::TEMP) {
            return;
        }
        if (isMemDst) {
            const int bytes = irSize(inst.dst.valueType);
            if (inst.lf.type == nbuIR::Val::Type::LOC) {
                loadMem("rcx", "[" + localAddr(inst.lf.offset) + "]", inst.dst.valueType);
            } else if (inst.lf.type == nbuIR::Val::Type::GLO) {
                loadMem("rcx", "[rel " + cfg.mangle(inst.lf.name) + "]", inst.dst.valueType);
            } else if (inst.lf.type == nbuIR::Val::Type::TEMP && inst.lf.isAddr) {
                loadMem("rcx", "[" + tempReg(inst.lf.id) + "]", inst.dst.valueType);
            } else {
                const std::string lf = operandReg(inst.lf, "rcx");
                if (lf != "rcx") {
                    out << "    mov rcx, " << regFor(lf, 8) << "\n";
                }
            }

            if (irFloat(inst.dst.valueType)) {
                const std::string rf = operandReg(inst.rf, "rdx");
                const std::string mov = bytes == 4 ? "movd" : "movq";
                const std::string suffix = bytes == 4 ? "ss" : "sd";
                out << "    " << mov << " xmm0, " << regFor("rcx", bytes) << "\n";
                out << "    " << mov << " xmm1, " << regFor(rf, bytes) << "\n";
                std::string mnemonic = "add" + suffix;
                if (inst.op == nbuIR::Op::SUB) mnemonic = "sub" + suffix;
                else if (inst.op == nbuIR::Op::MUL) mnemonic = "mul" + suffix;
                else if (inst.op == nbuIR::Op::DIV) mnemonic = "div" + suffix;
                out << "    " << mnemonic << " xmm0, xmm1\n";
                out << "    " << mov << " " << regFor("rcx", bytes) << ", xmm0\n";
            } else {
                const std::string rf = operandReg(inst.rf, "rdx");
                switch (inst.op) {
                    case nbuIR::Op::ADD: out << "    add rcx, " << regFor(rf, 8) << "\n"; break;
                    case nbuIR::Op::SUB: out << "    sub rcx, " << regFor(rf, 8) << "\n"; break;
                    case nbuIR::Op::AND: out << "    and rcx, " << regFor(rf, 8) << "\n"; break;
                    case nbuIR::Op::OR:  out << "    or rcx, "  << regFor(rf, 8) << "\n"; break;
                    case nbuIR::Op::XOR: out << "    xor rcx, " << regFor(rf, 8) << "\n"; break;
                    case nbuIR::Op::MUL: out << "    imul rcx, " << regFor(rf, 8) << "\n"; break;
                    default:
                        throw std::runtime_error("x86 codegen: unsupported compound assignment op");
                }
            }

            if (inst.dst.type == nbuIR::Val::Type::LOC) {
                out << "    mov " << localMem(inst.dst.offset, bytes) << ", " << regFor("rcx", bytes) << "\n";
            } else if (inst.dst.type == nbuIR::Val::Type::GLO) {
                out << "    mov " << memSize(bytes) << " [rel " << cfg.mangle(inst.dst.name) << "], "
                    << regFor("rcx", bytes) << "\n";
            } else {
                out << "    mov " << memSize(bytes) << " [" << tempReg(inst.dst.id) << "], "
                    << regFor("rcx", bytes) << "\n";
            }
            return;
        }
        const std::string dst = tempReg(inst.dst.id);

        if (inst.rf.type == nbuIR::Val::Type::NONE) {
            const std::string lf = operandReg(inst.lf, "rax");
            if (irFloat(inst.dst.valueType)) {
                const int bytes = irSize(inst.dst.valueType);
                out << "    " << (bytes == 4 ? "movd" : "movq") << " xmm0, "
                    << regFor(lf, bytes) << "\n";
                const uint64_t signBit = bytes == 4 ? 0x80000000ull : 0x8000000000000000ull;
                out << "    mov rax, " << hexValue(signBit) << "\n";
                out << "    " << (bytes == 4 ? "movd" : "movq") << " xmm1, "
                    << (bytes == 4 ? "eax" : "rax") << "\n";
                out << "    xorps xmm0, xmm1\n";
                out << "    " << (bytes == 4 ? "movd" : "movq") << " "
                    << regFor(dst, bytes) << ", xmm0\n";
                return;
            }
            out << "    mov " << dst << ", " << regFor(lf, 8) << "\n";
            if (inst.op == nbuIR::Op::SUB) {
                out << "    neg " << dst << "\n";
            } else if (inst.op == nbuIR::Op::NOT) {
                out << "    not " << dst << "\n";
            }
            return;
        }

        if (isComparison(inst.op)) {
            emitComparison(dst, inst);
            return;
        }

        if (irFloat(inst.dst.valueType)) {
            emitFloatBinary(inst.op, dst, inst);
            return;
        }

        switch (inst.op) {
            case nbuIR::Op::ADD:
            case nbuIR::Op::SUB:
            case nbuIR::Op::AND:
            case nbuIR::Op::OR:
            case nbuIR::Op::XOR: {
                const std::string lf = operandReg(inst.lf, "rax");
                const std::string rf = operandReg(inst.rf, "rdx");
                const char* mnemonic = "add";
                switch (inst.op) {
                    case nbuIR::Op::ADD: mnemonic = "add"; break;
                    case nbuIR::Op::SUB: mnemonic = "sub"; break;
                    case nbuIR::Op::AND: mnemonic = "and"; break;
                    case nbuIR::Op::OR: mnemonic = "or"; break;
                    case nbuIR::Op::XOR: mnemonic = "xor"; break;
                    default: break;
                }
                out << "    mov " << dst << ", " << regFor(lf, 8) << "\n";
                out << "    " << mnemonic << " " << dst << ", " << regFor(rf, 8) << "\n";
                break;
            }
            case nbuIR::Op::MUL: {
                const std::string lf = operandReg(inst.lf, "rax");
                const std::string rf = operandReg(inst.rf, "rdx");
                out << "    mov " << dst << ", " << regFor(lf, 8) << "\n";
                out << "    imul " << dst << ", " << regFor(rf, 8) << "\n";
                break;
            }
            case nbuIR::Op::DIV:
                emitDiv(dst, inst);
                break;
            case nbuIR::Op::SHL:
            case nbuIR::Op::SHR: {
                const std::string lf = operandReg(inst.lf, "rax");
                const std::string rf = operandReg(inst.rf, "rdx");
                out << "    mov " << dst << ", " << regFor(lf, 8) << "\n";
                out << "    mov rcx, " << regFor(rf, 8) << "\n";
                if (inst.op == nbuIR::Op::SHL) {
                    out << "    shl " << dst << ", cl\n";
                } else {
                    out << "    " << (irSigned(inst.dst.valueType) ? "sar" : "shr")
                        << " " << dst << ", cl\n";
                }
                break;
            }
            case nbuIR::Op::NOT: {
                const std::string lf = operandReg(inst.lf, "rax");
                out << "    mov " << dst << ", " << regFor(lf, 8) << "\n";
                out << "    not " << dst << "\n";
                break;
            }
            case nbuIR::Op::MOV: {
                const std::string lf = operandReg(inst.lf, "rax");
                out << "    mov " << dst << ", " << regFor(lf, 8) << "\n";
                break;
            }
            default:
                break;
        }
    }

    void emitCast(const IRInst& inst) {
        const std::string dst = tempReg(inst.dst.id);
        const std::string lf = operandReg(inst.lf, "rax");
        const nbuIR::Type dstType = inst.dst.valueType;
        const nbuIR::Type srcType = inst.lf.valueType;
        const int dstBytes = irSize(dstType);
        const int srcBytes = irSize(srcType);

        if (irFloat(dstType) && irFloat(srcType)) {
            if (dstBytes == srcBytes) {
                out << "    mov " << regFor(dst, 8) << ", " << regFor(lf, 8) << "\n";
            } else {
                out << "    " << (srcBytes == 4 ? "movd" : "movq") << " xmm0, "
                    << regFor(lf, srcBytes) << "\n";
                out << "    cvt" << (srcBytes == 4 ? "ss" : "sd") << "2"
                    << (dstBytes == 4 ? "ss" : "sd") << " xmm0, xmm0\n";
                out << "    " << (dstBytes == 4 ? "movd" : "movq") << " "
                    << regFor(dst, dstBytes) << ", xmm0\n";
            }
            return;
        }

        if (!irFloat(dstType) && !irFloat(srcType)) {
            if (dstBytes >= srcBytes) {
                out << "    mov " << dst << ", " << regFor(lf, 8) << "\n";
            } else if (irSigned(dstType)) {
                out << "    movsx " << dst << ", " << regFor(lf, dstBytes) << "\n";
            } else if (dstBytes == 4) {
                out << "    mov " << regFor(dst, 4) << ", " << regFor(lf, 4) << "\n";
            } else {
                out << "    movzx " << dst << ", " << regFor(lf, dstBytes) << "\n";
            }
            return;
        }

        if (!irFloat(dstType) && irFloat(srcType)) {
            out << "    " << (srcBytes == 4 ? "movd" : "movq") << " xmm0, "
                << regFor(lf, srcBytes) << "\n";
            out << "    cvtt" << (srcBytes == 4 ? "ss" : "sd") << "2si " << dst << ", xmm0\n";
            return;
        }

        out << "    cvtsi2" << (dstBytes == 4 ? "ss" : "sd") << " xmm0, " << regFor(lf, 8) << "\n";
        out << "    " << (dstBytes == 4 ? "movd" : "movq") << " "
            << regFor(dst, dstBytes) << ", xmm0\n";
    }

    void emitCall(const IRInst& inst) {
        unsigned int intArg = 0;
        unsigned int floatArg = 0;

        for (const auto& arg : inst.args) {
            if (irFloat(arg.valueType)) {
                if (floatArg >= cfg.float_arg_regs.size()) {
                    throw std::runtime_error("x86 codegen: too many floating point arguments");
                }
                const std::string target = cfg.float_arg_regs[floatArg++];
                const std::string src = operandReg(arg, "rax");
                const int bytes = irSize(arg.valueType);
                out << "    " << (bytes == 4 ? "movd" : "movq") << " " << target
                    << ", " << regFor(src, bytes) << "\n";
            } else {
                if (intArg >= cfg.int_arg_regs.size()) {
                    throw std::runtime_error("x86 codegen: too many integer arguments");
                }
                const std::string target = cfg.int_arg_regs[intArg++];
                const std::string src = operandReg(arg, "rax");
                out << "    mov " << target << ", " << regFor(src, 8) << "\n";
            }
        }

        std::vector<std::string> live;
        for (const auto& [id, reg] : regOf) {
            if ((reg == "r10" || reg == "r11")) {
                const auto use = lastUse.find(id);
                if (use != lastUse.end() && use->second > static_cast<int>(index)) {
                    live.push_back(reg);
                }
            }
        }

        for (const auto& reg : live) {
            out << "    push " << reg << "\n";
        }
        const bool pad = (live.size() % 2) != 0;
        if (pad) {
            out << "    sub rsp, 8\n";
        }
        if (cfg.shadow_space_bytes != 0) {
            out << "    sub rsp, " << cfg.shadow_space_bytes << "\n";
        }

        out << "    call " << calleeSymbol(inst.lf.id) << "\n";

        if (cfg.shadow_space_bytes != 0) {
            out << "    add rsp, " << cfg.shadow_space_bytes << "\n";
        }
        if (pad) {
            out << "    add rsp, 8\n";
        }
        for (auto it = live.rbegin(); it != live.rend(); ++it) {
            out << "    pop " << *it << "\n";
        }

        freeDead();

        if (inst.dst.type == nbuIR::Val::Type::TEMP &&
            inst.dst.valueType != nbuIR::Type::V) {
            const std::string dst = tempReg(inst.dst.id);
            if (irFloat(inst.dst.valueType)) {
                const int bytes = irSize(inst.dst.valueType);
                out << "    " << (bytes == 4 ? "movd" : "movq") << " "
                    << regFor(dst, bytes) << ", xmm0\n";
            } else {
                out << "    mov " << dst << ", rax\n";
            }
        }
    }

    void emitRet(const IRInst& inst) {
        if (inst.lf.type != nbuIR::Val::Type::NONE) {
            if (irFloat(inst.lf.valueType)) {
                const int bytes = irSize(inst.lf.valueType);
                const std::string src = operandReg(inst.lf, "rax");
                out << "    " << (bytes == 4 ? "movd" : "movq") << " xmm0, "
                    << regFor(src, bytes) << "\n";
            } else {
                const std::string src = operandReg(inst.lf, "rax");
                if (src != "rax") {
                    out << "    mov rax, " << regFor(src, 8) << "\n";
                }
            }
        }
        out << "    jmp " << retLabel << "\n";
    }

    void emitInst(const IRInst& inst) {
        switch (inst.op) {
            case nbuIR::Op::STORE:
                emitStore(inst.dst, inst.lf);
                break;
            case nbuIR::Op::LOAD:
                emitLoad(inst);
                break;
            case nbuIR::Op::MOV:
                if (inst.dst.type == nbuIR::Val::Type::TEMP) {
                    const std::string dst = tempReg(inst.dst.id);
                    const std::string src = operandReg(inst.lf, "rax");
                    out << "    mov " << regFor(dst, 8) << ", " << regFor(src, 8) << "\n";
                } else {
                    emitStore(inst.dst, inst.lf);
                }
                break;
            case nbuIR::Op::CAST:
                emitCast(inst);
                break;
            case nbuIR::Op::CALL:
                emitCall(inst);
                break;
            case nbuIR::Op::RET:
                emitRet(inst);
                break;
            case nbuIR::Op::JMP:
                out << "    jmp " << blockLabel(inst.lf.name) << "\n";
                break;
            case nbuIR::Op::JZ:
                out << "    jz " << blockLabel(inst.lf.name) << "\n";
                break;
            case nbuIR::Op::JNZ:
                out << "    jnz " << blockLabel(inst.lf.name) << "\n";
                break;
            default:
                emitBinary(inst);
                break;
        }
    }
};

} // namespace

x86CodeGen::x86CodeGen(const nbuIR::IRProgram& program, const TargetConfig& config)
    : program(program), config(config) {}

std::string x86CodeGen::compile() const {
    std::ostringstream data;
    std::ostringstream bss;
    std::ostringstream text;

    for (const auto& global : program.globals) {
        if (global.op != nbuIR::Op::STORE || global.dst.type != nbuIR::Val::Type::GLO) {
            continue;
        }
        const int elementBytes = irSize(global.dst.valueType);
        const size_t totalBytes = global.dst.size != 0 ? global.dst.size : elementBytes;
        const std::string symbol = config.mangle(global.dst.name);
        const int alignment = std::min(elementBytes, 8);

        if (global.lf.type == nbuIR::Val::Type::NONE) {
            bss << "align " << alignment << "\n";
            bss << symbol << ": ";
            if (totalBytes == static_cast<size_t>(elementBytes)) {
                bss << resDirective(elementBytes) << " 1\n";
            } else {
                bss << "resb " << totalBytes << "\n";
            }
        } else {
            data << "align " << alignment << "\n";
            data << symbol << ":\n";
            data << "    " << dataDirective(elementBytes) << " "
                 << initializer(global.lf, global.dst.valueType) << "\n";
            if (totalBytes > static_cast<size_t>(elementBytes)) {
                data << "    times " << (totalBytes - elementBytes) << " db 0\n";
            }
        }
    }

    for (const auto& function : program.functions) {
        FunctionEmitter emitter(function, program, config);
        text << emitter.emit();
    }

    std::string result;
    result += "; Generated by NebulaCompiler\n";
    result += "BITS 64\n";
    result += "default rel\n\n";

    if (!data.str().empty()) {
        result += "section .data\n" + data.str() + "\n";
    }
    if (!bss.str().empty()) {
        result += "section .bss\n" + bss.str() + "\n";
    }
    result += "section .text\n";
    result += text.str();

    if (config.os == TargetOS::Linux) {
        result += "\nsection .note.GNU-stack noalloc noexec nowrite progbits\n";
    }

    return result;
}

} // namespace nbuBackend
