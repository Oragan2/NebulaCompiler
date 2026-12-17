#include "ir.h"
#include "lexer.h"
#include "parser.h"
#include "type.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include "irTranslator.h"

#include <ranges>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace {
template <class... Ts>
struct Overloads : Ts... // NOLINT(misc-multiple-inheritance)
{
    using Ts::operator()...;
};

template <class... Ts> Overloads(Ts...) -> Overloads<Ts...>;
} // namespace

namespace nbuIR
{
    IRTranslator::IRTranslator(const std::vector<nbuFrontend::ASTNode>& Nodes,
                               std::unordered_map<std::string, nbuFrontend::EnumVariantInfo>& Enums,
                               std::unordered_map<std::string, nbuFrontend::SymboleInfo>& GlobalVar) : nodes{Nodes},
        enums{Enums},
        globals{GlobalVar}
    {
    }

    auto IRTranslator::Translate() -> IRProgram
    {
        // First pass: emit global declarations from the actual AST nodes
        // so initialisers are preserved
        for (const auto& N : nodes)
        {
            std::visit(Overloads{
                [&](const nbuFrontend::VariableDeclareNode& Node) -> void {
                    Val Dst = Val(Node.name, Val::Type::GLO, toIRType(Node.type));
                    Dst.size = Node.vInfo.size;
                    if (Node.info != nullptr) {
                        Val const Init = translateGlobalInit(*Node.info);
                        emitGlobalDeclaration(Dst, Init);
                    } else {
                        emitGlobalDeclaration(Dst);
                    }
                },
                [&](const auto&) -> auto {},
            }, N);
        }
        // Second pass: translate functions and other statements
        for (const auto& N : nodes)
        {
            // Skip global variable declarations (already handled above)
            if (std::holds_alternative<nbuFrontend::VariableDeclareNode>(N)) {
                continue;
}
            TranslateStmt(N);
        }
        return prog;
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::ASTNode& N)
    {
        std::visit(Overloads{
                       [&](const nbuFrontend::FuncStmtNode& Node) -> void { TranslateStmt(Node); },
                       [&](const nbuFrontend::BlockStmtNode& Node) -> void { TranslateStmt(Node); },
                       [&](const nbuFrontend::ReturnStmtNode& Node) -> void { TranslateStmt(Node); },
                       [&](const nbuFrontend::IfStmtNode& Node) -> void { TranslateStmt(Node); },
                       [&](const nbuFrontend::LoopNode& Node) -> void { TranslateStmt(Node); },
                       [&](const nbuFrontend::writeAddrNode& Node) -> void { TranslateStmt(Node); },
                       [&](const nbuFrontend::VariableDeclareNode& Node) -> void { TranslateStmt(Node); },
                       [&](const nbuFrontend::EnumDeclNode&) -> void {},
                       [&](const nbuFrontend::StructDeclNode&) -> void {},
                       [&](const nbuFrontend::asmNode& Node) -> void {
                           IRInst Inst;
                           Inst.op = Op::ASM;
                           Inst.rawAsm = Node.rawAsm;
                           Inst.clobbers = Node.clobbers;
                           for (const auto& [Name, Info] : Node.usedVars) {
                               if (Info.isGlobal) {
                                   Inst.args.emplace_back(Info.name, Val::Type::GLO, toIRType(Info.type));
                               } else {
                                   Inst.args.emplace_back(Info.stackOffset, Val::Type::LOC, toIRType(Info.type));
}
                           }
                           if (currentBlock != nullptr) {
                               currentBlock->instructions.push_back(std::move(Inst));
                           }
                       },
                       [&](const auto& Node) -> auto { TranslateExpr(Node); },
                   }, N);
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::FuncStmtNode& N)
    {
        prog.functions.emplace_back();
        IRFunction& Func = prog.functions.back();
        Func.id = N.id;
        Func.name = N.name;
        Func.retType = toIRType(N.retType);
        Func.frameSize = 0;
        currentFunc = &Func;
        Func.blocks.emplace_back();
        Func.blocks.back().label = "ENTRY";
        currentBlock = &Func.blocks.back();

        unsigned int IntArg = 0;
        unsigned int FloatArg = 0;
        for (const nbuFrontend::ASTNode* ParameterNode : N.parameters)
        {
            std::visit(Overloads{
                [&](const nbuFrontend::VariableDeclareNode& Param) -> void {
                    const Type ParamType = toIRType(Param.type);
                    currentFunc->frameSize = std::max(
                        currentFunc->frameSize,
                        Param.vInfo.stackOffset + Param.vInfo.size);
                    Val const Dst(Param.vInfo.stackOffset, Val::Type::LOC, ParamType);
                    Val Src;
                    Src.type = Val::Type::ARG;
                    Src.valueType = ParamType;
                    const bool IsFloat = ParamType == Type::F32 || ParamType == Type::F64;
                    Src.id = IsFloat ? FloatArg++ : IntArg++;
                    currentBlock->instructions.push_back(IRInst{.op=Op::STORE, .dst=Dst, .lf=Src});
                },
                [&](const auto&) -> auto {},
            }, *ParameterNode);
        }

        if (N.code != nullptr) {
            TranslateStmt(*N.code);
}
        currentBlock = nullptr;
        currentFunc = nullptr;
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::LoopNode &N) {
        const unsigned int CurrentCounter = blockCounter++;
        const std::string ConditionLabel = "LOOP_COND_" + std::to_string(CurrentCounter);
        const std::string BodyLabel = "LOOP_BODY_" + std::to_string(CurrentCounter);
        const std::string UpdateLabel = "LOOP_UPDATE_" + std::to_string(CurrentCounter);
        const std::string EndLabel = "LOOP_END_" + std::to_string(CurrentCounter);

        if (N.initField != nullptr) {
            TranslateStmt(*N.initField);
}

        if (N.condition != nullptr) {
            emitJMP(makeBLable(ConditionLabel));

            IRBlock& ConditionBlock = currentFunc->blocks.emplace_back();
            ConditionBlock.label = ConditionLabel;
            currentBlock = &ConditionBlock;

            Val const Condition = TranslateExpr(*N.condition);
            bool const PlainCondition = currentBlock->instructions.empty() ||
                                  currentBlock->instructions.back().op != Op::CMP;
            if (PlainCondition) {
                Val const Tmp = makeTemp(Type::I32);
                emitBinary(nbuFrontend::TokenType::EQUALEQUAL, Tmp, Condition,
                           Val(static_cast<int64_t>(0), Type::I32));
            }
            if (PlainCondition) {
                emitJNZ(makeBLable(BodyLabel));
            } else {
                emitJE(makeBLable(BodyLabel));
}
            emitJMP(makeBLable(EndLabel));
        }
        else {
            emitJMP(makeBLable(BodyLabel));
        }

        IRBlock& BodyBlock = currentFunc->blocks.emplace_back();
        BodyBlock.label = BodyLabel;
        currentBlock = &BodyBlock;
        if (N.body != nullptr) {
            TranslateStmt(*N.body);
}
        std::string NextLabel = BodyLabel;
        if (N.EndLoopLine != nullptr) {
            NextLabel = UpdateLabel;
        } else if (N.condition != nullptr) {
            NextLabel = ConditionLabel;
        }
        emitJMP(makeBLable(NextLabel));

        if (N.EndLoopLine != nullptr) {
            IRBlock& UpdateBlock = currentFunc->blocks.emplace_back();
            UpdateBlock.label = UpdateLabel;
            currentBlock = &UpdateBlock;
            TranslateStmt(*N.EndLoopLine);
            emitJMP(makeBLable(N.condition != nullptr ? ConditionLabel : BodyLabel));
        }

        IRBlock& EndBlock = currentFunc->blocks.emplace_back();
        EndBlock.label = EndLabel;
        currentBlock = &EndBlock;
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::IfStmtNode& N)
    {
        const unsigned int CurrentCounter = blockCounter++;
        Val const Condition = TranslateExpr(*N.condition);
        bool const PlainCondition = currentBlock->instructions.empty() ||
                              currentBlock->instructions.back().op != Op::CMP;
        if (PlainCondition)
        {
            Val const Tmp = makeTemp(Type::I32);
            emitBinary(nbuFrontend::TokenType::EQUALEQUAL, Tmp, Condition,
                       Val(static_cast<int64_t>(0), Type::I32));
        }
        if (PlainCondition) {
            emitJNZ(makeBLable("IF_" + std::to_string(CurrentCounter)));
        } else {
            emitJE(makeBLable("IF_" + std::to_string(CurrentCounter)));
}
        if (N.elseNode != nullptr) {
            emitJMP(makeBLable("ELSE_" + std::to_string(CurrentCounter)));
        } else {
            emitJMP(makeBLable("ENDIF_" + std::to_string(CurrentCounter)));
}
        IRBlock& IfBlock = currentFunc->blocks.emplace_back();
        IfBlock.label = "IF_" + std::to_string(CurrentCounter);
        currentBlock = &IfBlock;
        TranslateStmt(*N.ifNode);
        emitJMP(makeBLable("ENDIF_" + std::to_string(CurrentCounter)));
        if (N.elseNode != nullptr)
        {
            IRBlock& ElseBlock = currentFunc->blocks.emplace_back();
            ElseBlock.label = "ELSE_" + std::to_string(CurrentCounter);
            currentBlock = &ElseBlock;
            TranslateStmt(*N.elseNode);
            emitJMP(makeBLable("ENDIF_" + std::to_string(CurrentCounter)));
        }
        IRBlock& EndBlock = currentFunc->blocks.emplace_back();
        EndBlock.label = "ENDIF_" + std::to_string(CurrentCounter);
        currentBlock = &EndBlock;
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::BlockStmtNode& N)
    {
        for (const auto& Node : N.codes)
        {
            TranslateStmt(*Node);
        }
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::ReturnStmtNode& N)
    {
        if (N.expression != nullptr) {
            emitReturn(TranslateExpr(*N.expression));
        } else {
            emitReturn(Val{});
}
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::writeAddrNode& N)
    {
        Val Dst = TranslateExpr(*N.addr);
        nbuFrontend::Type StoreType;
        switch (N.quantity)
        {
        case 1:
            StoreType = nbuFrontend::Type{.kind=nbuFrontend::Type::Kind::UINT8};
            break;
        case 2:
            StoreType = nbuFrontend::Type{.kind=nbuFrontend::Type::Kind::UINT16};
            break;
        case 4:
            StoreType = nbuFrontend::Type{.kind=nbuFrontend::Type::Kind::UINT32};
            break;
        default:
            StoreType = nbuFrontend::Type{.kind=nbuFrontend::Type::Kind::UINT64};
            break;
        }
        Dst.valueType = toIRType(StoreType);
        Val const Lf = TranslateExpr(*N.value);
        emitWrite(Dst, Lf);
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::VariableDeclareNode& N)
    {
        if (currentFunc != nullptr && !N.vInfo.isGlobal)
        {
            currentFunc->frameSize = std::max(
                currentFunc->frameSize,
                N.vInfo.stackOffset + N.vInfo.size);
        }
        Val Dst;
        Dst = Val(N.vInfo.stackOffset, Val::Type::LOC, toIRType(N.type));
        if (N.info != nullptr && currentBlock != nullptr && !N.vInfo.isGlobal)
        {
            Val const Lf = TranslateExpr(*N.info);
            emitLocalDeclaration(Dst, Lf);
        }
    }

    auto IRTranslator::TranslateExpr(const nbuFrontend::ASTNode& N) -> Val
    {
        return std::visit(Overloads{
                              [&](const nbuFrontend::IntAST& N)
                              -> Val {
                                  return {N.value, toIRType(N.precision)};
                              },
                              [&](const nbuFrontend::FloatAST& N)
                              -> Val {
                                  return {N.value, toIRType(N.precision)};
                              },
                              [&](const nbuFrontend::BinaryOpNode& N)
                              -> Val {
                                  const Val Lf = TranslateExpr(*N.left);
                                  const Val Rf = TranslateExpr(*N.right);

                                  Val Tmp = makeTemp(toIRType(N.precision));
                                  emitBinary(N.op, Tmp, Lf, Rf);
                                  return Tmp;
                              },
                              [&](const nbuFrontend::VariableAccessNode& N)
                              -> Val {
                                  Val Current;
                                  if (N.info.isGlobal) {
                                      Current = Val(N.info.name, Val::Type::GLO, toIRType(N.info.type));
                                  } else {
                                      Current = Val(N.info.stackOffset, Val::Type::LOC, toIRType(N.info.type));
}

                                  const unsigned int Loads = N.derefLevel + 1;
                                  for (unsigned int I = 0; I < Loads; ++I) {
                                      const bool Last = I + 1 == Loads;
                                      Val const Tmp = makeTemp(Last ? toIRType(N.precision) : Type::U64);
                                      Val Src = Current;
                                      if (Src.type == Val::Type::TEMP) {
                                          Src.isAddr = true;
}
                                      currentBlock->instructions.push_back(IRInst{.op=Op::LOAD, .dst=Tmp, .lf=Src});
                                      Current = Tmp;
                                  }
                                  return Current;
                              },
                              [&](const nbuFrontend::ArrayAccessNode& N)
                              -> Val {
                                  Val const Addr = translateAddr(N);
                                  Val Tmp = makeTemp(toIRType(N.precision));
                                  emitRead(Tmp, Addr);
                                  return Tmp;
                              },
                              [&](const nbuFrontend::UnaryOpNode& N)
                              -> Val {
                                  Val const Lf = TranslateExpr(*N.operand);

                                  Val Tmp = makeTemp(toIRType(N.precision));
                                  emitUnary(N.op, Tmp, Lf);
                                  return Tmp;
                              },
                              [&](const nbuFrontend::FuncCallStmtNode& N)
                              -> Val {
                                  std::vector<Val> Params;
                                  if (!N.callParameters.empty())
                                  {
                                      for (const auto& Par : N.callParameters) {
                                          Params.push_back(TranslateExpr(*Par));
}
                                  }

                                  Val const Func = makeFLable(N.id);
                                  Val Ret = makeTemp(toIRType(N.retType));
                                  emitCall(Func, Ret, std::move(Params));
                                  return Ret;
                              },
                              [&](const nbuFrontend::VariableModNode& N)
                              -> Val {
                                  // Get the address to store into (not a loaded value)
                                  Val Var = translateAddr(*N.variable);
                                  Val const Lf = TranslateExpr(*N.info);
                                  if (N.op == nbuFrontend::TokenType::EQUAL) { {
                                    emitAssign(Var, Lf);
                                  } } else {
                                      emitBinary(N.op, Var, Var, Lf);
                                  }
                                  return Var;
                              },
                              [&](const nbuFrontend::PromotionNode& N)
                              -> Val {
                                  Val const Lf = TranslateExpr(*N.info); // will always have a type
                                  Val Tmp = makeTemp(toIRType(N.topromote));
                                  emitConv(Tmp, Lf);
                                  return Tmp;
                              },
                              [&](const nbuFrontend::readAddrNode& N)
                              -> Val {
                                  Val const Lf = TranslateExpr(*N.addr);
                                  nbuFrontend::Type T;
                                  switch (N.quantity)
                                  {
                                  case 1:
                                      T = nbuFrontend::Type{.kind=nbuFrontend::Type::Kind::UINT8};
                                      break;
                                  case 2:
                                      T = nbuFrontend::Type{.kind=nbuFrontend::Type::Kind::UINT16};
                                      break;
                                  case 4:
                                      T = nbuFrontend::Type{.kind=nbuFrontend::Type::Kind::UINT32};
                                      break;
                                  case 8:
                                      T = nbuFrontend::Type{.kind=nbuFrontend::Type::Kind::UINT64};
                                      break;
                                      default:
                                          T = nbuFrontend::Type{.kind=nbuFrontend::Type::Kind::INT32};
                                          break;
                                  }
                                  Val Tmp = makeTemp(toIRType(T));
                                  emitRead(Tmp, Lf);
                                  return Tmp;
                              },
                              [&](const nbuFrontend::asmNode&) -> Val { return makeTemp(Type::U32); },
                              // will find implementation later
                              [&](const nbuFrontend::EnumAccessNode& N)
                              -> Val {
                                  Val Val(static_cast<int64_t>(enums[N.enumName + "::" + N.enumMember].raw_value),
                                          toIRType(enums[N.enumName + "::" + N.enumMember].backing_type));
                                  return Val;
                              },
                              [&](const nbuFrontend::StructAccessNode& N)
                              -> Val {
                                  Val const Addr = translateAddr(N);
                                  Val Tmp = makeTemp(toIRType(N.finalType));
                                  emitRead(Tmp, Addr);
                                  return Tmp;
                              },
                              [&](const auto&) -> auto { return makeTemp(Type::I32); },
                          }, N);
    }

    auto IRTranslator::translateAddr(const nbuFrontend::ASTNode& N) -> Val
    {
        return std::visit(Overloads{
            [&](const nbuFrontend::VariableAccessNode& Va) -> Val {
                Val Current;
                if (Va.info.isGlobal) {
                    Current = Val(Va.info.name, Val::Type::GLO, toIRType(Va.info.type));
                } else {
                    Current = Val(Va.info.stackOffset, Val::Type::LOC, toIRType(Va.info.type));
}

                for (unsigned int I = 0; I < Va.derefLevel; ++I) {
                    Val const Tmp = makeTemp(Type::U64);
                    Val Src = Current;
                    if (Src.type == Val::Type::TEMP) {
                        Src.isAddr = true;
}
                    currentBlock->instructions.push_back(IRInst{.op=Op::LOAD, .dst=Tmp, .lf=Src});
                    Current = Tmp;
                }
                if (Va.derefLevel > 0) {
                    Current.isAddr = true;
                    Current.valueType = toIRType(Va.precision);
                }
                return Current;
            },
            [&](const nbuFrontend::ArrayAccessNode& Aa) -> Val {
                Val Base;
                if (Aa.info.isGlobal) {
                    Base = Val(Aa.info.name, Val::Type::GLO, toIRType(Aa.info.type));
                } else {
                    Base = Val(Aa.info.stackOffset, Val::Type::LOC, toIRType(Aa.info.type));
}

                const size_t ElementSize = Aa.info.length > 0
                    ? Aa.info.size / Aa.info.length
                    : nbuFrontend::typeSizeOf(Aa.info.type);
                Val const Index = TranslateExpr(*Aa.index);
                Val const ScaledIndex = makeTemp(Type::U64);
                emitBinary(nbuFrontend::TokenType::STAR, ScaledIndex, Index,
                           Val(static_cast<int64_t>(ElementSize), Type::U64));
                Val Addr = makeTemp(Type::U64);
                emitBinary(nbuFrontend::TokenType::PLUS, Addr, Base, ScaledIndex);
                Addr.isAddr = true;
                Addr.valueType = toIRType(Aa.precision);
                return Addr;
            },
            [&](const nbuFrontend::StructAccessNode& Sa) -> Val {
                Val const Base = translateAddr(*Sa.firstPart);
                Val Addr = makeTemp(Type::U64);
                emitBinary(
                    nbuFrontend::TokenType::PLUS,
                    Addr,
                    Base,
                    Val(static_cast<int64_t>(Sa.info.offset), Type::I32)
                );
                Addr.isAddr = true;
                Addr.valueType = toIRType(Sa.finalType);
                return Addr;
            },
            [&](const auto&) -> Val {
                return TranslateExpr(N);
            },
        }, N);
    }

    auto IRTranslator::translateGlobalInit(const nbuFrontend::ASTNode& N) -> Val
    {
        return std::visit(Overloads{
            [&](const nbuFrontend::IntAST& Lit) -> Val {
                return {Lit.value, toIRType(Lit.precision)};
            },
            [&](const nbuFrontend::FloatAST& Lit) -> Val {
                return {Lit.value, toIRType(Lit.precision)};
            },
            [&](const nbuFrontend::EnumAccessNode& En) -> Val {
                const auto& Info = enums[En.enumName + "::" + En.enumMember];
                return {static_cast<int64_t>(Info.raw_value), toIRType(Info.backing_type)};
            },
            [&](const nbuFrontend::PromotionNode& Prom) -> Val {
                Val Inner = translateGlobalInit(*Prom.info);
                Type const TargetType = toIRType(Prom.topromote);
                bool const WasFloat = (Inner.valueType == Type::F32 || Inner.valueType == Type::F64);
                bool const IsFloat = (TargetType == Type::F32 || TargetType == Type::F64);
                if (Inner.type == Val::Type::CONST) {
                    if (IsFloat && !WasFloat) {
                        return {static_cast<double>(Inner.i), TargetType};
                    }
                    if (!IsFloat && WasFloat) {
                        return {static_cast<int64_t>(Inner.f), TargetType};
                    }
                    Inner.valueType = TargetType;
                    return Inner;
                }
                return Inner;
            },
            [&](const auto&) -> Val {
                return Val{};
            },
        }, N);
    }

    auto IRTranslator::makeTemp(const Type& T) -> Val
    {
        Val Ret;
        Ret.id = tempCounter++;
        Ret.type = Val::Type::TEMP;
        Ret.valueType = T;
        return Ret;
    }

    auto makeFLable(size_t Id) -> Val
    {
        Val Ret;
        Ret.id = Id;
        Ret.type = Val::Type::LABF;
        return Ret;
    }

    auto makeBLable(const std::string& Name) -> Val
    {
        Val Ret;
        Ret.name = Name;
        Ret.type = Val::Type::LABB;
        return Ret;
    }

    void IRTranslator::emitBinary(nbuFrontend::TokenType Op, const Val& Dst, const Val& Lf, const Val& Rf)
    {
        enum Op InstOp{};
        switch (Op)
        {
        case nbuFrontend::TokenType::PLUS:
            InstOp = Op::ADD;
            break;
        case nbuFrontend::TokenType::MINUS:
            InstOp = Op::SUB;
            break;
        case nbuFrontend::TokenType::PERCENT:
        case nbuFrontend::TokenType::SLASH:
            InstOp = Op::DIV;
            break;
        case nbuFrontend::TokenType::STAR:
            InstOp = Op::MUL;
            break;
        case nbuFrontend::TokenType::AND:
            InstOp = Op::AND;
            break;
        case nbuFrontend::TokenType::OR:
            InstOp = Op::OR;
            break;
        case nbuFrontend::TokenType::XOR:
            InstOp = Op::XOR;
            break;
        case nbuFrontend::TokenType::NOT:
            InstOp = Op::NOT;
            break;
        case nbuFrontend::TokenType::SHIFTL:
            InstOp = Op::SHL;
            break;
        case nbuFrontend::TokenType::SHIFTR:
            InstOp = Op::SHR;
            break;
        case nbuFrontend::TokenType::EQUALEQUAL:
            InstOp = Op::CMP;
            break;
        case nbuFrontend::TokenType::DIFFERENT:
            InstOp = Op::NE;
            break;
        case nbuFrontend::TokenType::LT:
            InstOp = Op::LT;
            break;
        case nbuFrontend::TokenType::LTE:
            InstOp = Op::LTE;
            break;
        case nbuFrontend::TokenType::MT:
            InstOp = Op::GT;
            break;
        case nbuFrontend::TokenType::MTE:
            InstOp = Op::GTE;
            break;
        case nbuFrontend::TokenType::PLUSEQUAL:
            InstOp = Op::ADD;
            break;
        case nbuFrontend::TokenType::MINUSEQUAL:
            InstOp = Op::SUB;
            break;
        case nbuFrontend::TokenType::STAREQUAL:
            InstOp = Op::MUL;
            break;
        case nbuFrontend::TokenType::DIVIDEEQUAL:
            InstOp = Op::DIV;
            break;
        default:
            InstOp = Op::ADD;
            break;
        }

        currentBlock->instructions.push_back(IRInst{.op=InstOp, .dst=Dst, .lf=Lf, .rf=Rf});
    }

    void IRTranslator::emitUnary(nbuFrontend::TokenType Op, const Val& Dst, const Val& Lf)
    {
        enum Op InstOp{};
        switch (Op)
        {
        case nbuFrontend::TokenType::NOT:
        case nbuFrontend::TokenType::DIFFERENT:
            InstOp = Op::NOT;
            break;
        case nbuFrontend::TokenType::MINUS:
            InstOp = Op::SUB; // work by substracting the value * 2
            break;
        default: // The only three for now are handled above
            InstOp = Op::NOT;
            break;
        }
        currentBlock->instructions.push_back(IRInst{.op=InstOp, .dst=Dst, .lf=Lf});
    }

    void IRTranslator::emitLocalDeclaration(const Val& Dst, const Val& Lf)
    {
        currentBlock->instructions.push_back(IRInst{.op=Op::STORE, .dst=Dst, .lf=Lf});
    }

    void IRTranslator::emitGlobalDeclaration(const Val& Dst, const Val& Lf)
    {
        prog.globals.push_back(IRInst{.op=Op::STORE, .dst=Dst, .lf=Lf});
    }

    void IRTranslator::emitCall(const Val& Func, const Val& Ret, std::vector<Val> Params)
    {
        currentBlock->instructions.push_back(IRInst{.op = Op::CALL, .dst = Ret, .lf = Func, .args = std::move(Params)});
        // dst is for the return value, lf is the function to call
    }

    void IRTranslator::emitAssign(const Val& Var, const Val& Lf)
    {
        currentBlock->instructions.push_back(IRInst{.op=Op::STORE, .dst=Var, .lf=Lf});
    }

    void IRTranslator::emitConv(const Val& Dst, const Val& Lf)
    {
        currentBlock->instructions.push_back(IRInst{.op=Op::CAST, .dst=Dst, .lf=Lf});
    }

    void IRTranslator::emitRead(const Val& Dst, const Val& Lf)
    {
        Val Addr = Lf;
        Addr.isAddr = true;
        currentBlock->instructions.push_back(IRInst{.op=Op::LOAD, .dst=Dst, .lf=Addr});
    }

    void IRTranslator::emitWrite(const Val& Dst, const Val& Lf)
    {
        Val Addr = Dst;
        Addr.isAddr = true;
        currentBlock->instructions.push_back(IRInst{.op=Op::STORE, .dst=Addr, .lf=Lf});
    }

    void IRTranslator::emitReturn(const Val& Lf)
    {
        currentBlock->instructions.push_back(IRInst{.op=Op::RET, .dst=Val{}, .lf=Lf}); // tmp
    }

    void IRTranslator::emitJMP(const Val& Lab)
    {
        currentBlock->instructions.push_back(IRInst{.op=Op::JMP, .dst=Val{}, .lf=Lab});
    }

    void IRTranslator::emitJE(const Val& Lab)
    {
        currentBlock->instructions.push_back(IRInst{.op=Op::JZ, .dst=Val{}, .lf=Lab});
    }

    void IRTranslator::emitJNZ(const Val& Lab)
    {
        currentBlock->instructions.push_back(IRInst{.op=Op::JNZ, .dst=Val{}, .lf=Lab});
    }
}
