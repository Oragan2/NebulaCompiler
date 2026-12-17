#include "ir.h"
#include "type.h"
#include <stdexcept>
#include <string>
#include <string_view>

namespace nbuIR {
    auto toIRType(const nbuFrontend::Type& FtType) -> Type
    {
        if (FtType.pointerLevel > 0) {
            return Type::U64;
}
        switch (FtType.kind)
        {
            case nbuFrontend::Type::Kind::INT8:    return Type::I8;
            case nbuFrontend::Type::Kind::INT16:   return Type::I16;
            case nbuFrontend::Type::Kind::INT32:   return Type::I32;
            case nbuFrontend::Type::Kind::INT64:   return Type::I64;

            case nbuFrontend::Type::Kind::UINT8:   return Type::U8;
            case nbuFrontend::Type::Kind::UINT16:  return Type::U16;
            case nbuFrontend::Type::Kind::UINT32:  return Type::U32;
            case nbuFrontend::Type::Kind::UINT64:  return Type::U64;

            case nbuFrontend::Type::Kind::FLOAT32: return Type::F32;
            case nbuFrontend::Type::Kind::FLOAT64: return Type::F64;

            case nbuFrontend::Type::Kind::VADDR:
            case nbuFrontend::Type::Kind::PADDR:   return Type::U64;

            case nbuFrontend::Type::Kind::VOID:    return Type::V;

            case nbuFrontend::Type::Kind::STRUCT: return Type::U64;

            default: 
                throw std::runtime_error("Unsupported type "+nbuFrontend::type_to_str(FtType));
        }
    }

    auto irProgramToStr(const IRProgram &Prog) -> std::string {
        std::string Ret = "===== Globals =====\n";
        for (const auto& Glob : Prog.globals)
        {
            Ret += irInstToStr(Glob)+"\n";
        }
        Ret += "===== Functions =====\n";
        for (const auto& Func : Prog.functions) { 
            Ret += irFunctionToStr(Func)+"\n";
}
        return Ret;
    }

    auto irFunctionToStr(const IRFunction &Func) -> std::string {
        std::string Ret;
        Ret += "f"+std::to_string(Func.id)+"\n";
        for (const auto& Block : Func.blocks) {
            Ret += irBlockToStr(Block)+"\n";
}
        return Ret;
    }

    auto irBlockToStr(const IRBlock &Block) -> std::string {
        std::string Ret;
        Ret += Block.label+":\n";
        for (const auto& Inst : Block.instructions) {
            Ret += "\t"+irInstToStr(Inst)+"\n";
}
        return Ret;
    }

    auto irInstToStr(const IRInst &Instruction) -> std::string {
        std::string Ret;
        Ret += opToStr(Instruction.op);
        Ret += ", "+valToStr(Instruction.dst);
        Ret += ", "+valToStr(Instruction.lf);
        Ret += ", "+valToStr(Instruction.rf);
        for (const auto & Argument : Instruction.args) {
            Ret += " "+valToStr(Argument);
        }
        return Ret;
    }

    auto opToStr(const Op &Op) -> std::string_view {
        switch (Op) {
            case Op::ADD:
                return "add";
            case Op::SUB:
                return "sub";
            case Op::MUL:
                return "mul";
            case Op::DIV:
                return "div";
            case Op::AND:
                return "and";
            case Op::OR:
                return "or";
            case Op::XOR:
                return "xor";
            case Op::NOT:
                return "not";
            case Op::SHL:
                return "shl";
            case Op::SHR:
                return "shr";
            case Op::MOV:
                return "mov";
            case Op::LOAD:
                return "load";
            case Op::STORE:
                return "store";
            case Op::CMP:
                return "cmp";
            case Op::NE:
                return "ne";
            case Op::LT:
                return "lt";
            case Op::LTE:
                return "lte";
            case Op::GT:
                return "gt";
            case Op::GTE:
                return "gte";
            case Op::JMP:
                return "jmp";
            case Op::JZ:
                return "jz";
            case Op::JNZ:
                return "jnz";
            case Op::CALL:
                return "call";
            case Op::RET:
                return "ret";
            case Op::CAST:
                return "cast";
            case Op::ASM:
                return "asm";
            default:
                return "you forgot";
        }
    }

    auto valToStr(const Val &Val) -> std::string {
        std::string Ret;
        switch (Val.type) {
            case Val::Type::NONE:
                return "";
            case Val::Type::LOC:
                Ret += "LOC["+std::to_string(Val.offset)+"]";
                Ret += std::string(":") + std::string(typeToStr(Val.valueType));
                Ret += ' ';
                if (Val.valueType != Type::F32 && Val.valueType != Type::F64) {
                    Ret += std::to_string(Val.i);
                } else {
                    Ret += std::to_string(Val.f);
}
                return Ret;
            case Val::Type::GLO:
                Ret += "GLO["+Val.name+"]";
                Ret += std::string(":") + std::string(typeToStr(Val.valueType));
                Ret += ' ';
                if (Val.valueType != Type::F32 && Val.valueType != Type::F64) {
                    Ret += std::to_string(Val.i);
                } else {
                    Ret += std::to_string(Val.f);
}
                return Ret;
            case Val::Type::CONST:
                Ret += typeToStr(Val.valueType);
                Ret += " CONST(";
                if (Val.valueType != Type::F32 && Val.valueType != Type::F64) {
                    Ret += std::to_string(Val.i);
                } else {
                    Ret += std::to_string(Val.f);
}
                return Ret+")";
            case Val::Type::TEMP:
                Ret += (Val.isAddr ? "[t" : "t") + std::to_string(Val.id) + (Val.isAddr ? "]" : "");
                Ret += std::string(":")+std::string(typeToStr(Val.valueType));
                Ret += ' ';
                if (Val.valueType != Type::F32 && Val.valueType != Type::F64) {
                    Ret += std::to_string(Val.i);
                } else {
                    Ret += std::to_string(Val.f);
}
                return Ret;
            case Val::Type::LABF:
                return "f"+std::to_string(Val.id);
            case Val::Type::LABB:
                return Val.name;
            case Val::Type::ARG:
                return "ARG["+std::to_string(Val.id)+std::string("]:")+std::string(typeToStr(Val.valueType));
            default:
                return "You forgot";
        }
    }

    std::string_view typeToStr(const Type &Type) {
        switch (Type) {
            case Type::I8:
                return "i8";
            case Type::I16:
                return "i16";
            case Type::I32:
                return "i32";
            case Type::I64:
                return "i64";
            case Type::U8:
                return "u8";
            case Type::U16:
                return "u16";
            case Type::U32:
                return "u32";
            case Type::U64:
                return "u64";
            case Type::F32:
                return "f32";
            case Type::F64:
                return "f64";
            case Type::V:
                return "void";
            default:
                return "you forgot";
        }
    }
}