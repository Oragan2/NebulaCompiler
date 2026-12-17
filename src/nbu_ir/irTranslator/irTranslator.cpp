#include "ir.h"
#include <algorithm>
#include <string>
#include "irTranslator.h"

#include <ranges>

template <class... Ts>
struct overloads : Ts...
{
    using Ts::operator()...;
};

template <class... Ts>
overloads(Ts...) -> overloads<Ts...>;

namespace nbuIR
{
    IRTranslator::IRTranslator(const std::vector<nbuFrontend::ASTNode>& nodes,
                               std::unordered_map<std::string, nbuFrontend::EnumVariantInfo>& enums,
                               std::unordered_map<std::string, nbuFrontend::SymboleInfo>& globalVar) : nodes{nodes},
        enums{enums},
        globals{globalVar}
    {
    }

    IRProgram IRTranslator::Translate()
    {
        // First pass: emit global declarations from the actual AST nodes
        // so initialisers are preserved
        for (const auto& n : nodes)
        {
            std::visit(overloads{
                [&](const nbuFrontend::VariableDeclareNode& node) {
                    Val dst = Val(node.name, Val::Type::GLO, toIRType(node.type));
                    dst.size = node.vInfo.size;
                    if (node.info != nullptr) {
                        Val init = translateGlobalInit(*node.info);
                        emitGlobalDeclaration(dst, init);
                    } else {
                        emitGlobalDeclaration(dst);
                    }
                },
                [&](const auto&) {}
            }, n);
        }
        // Second pass: translate functions and other statements
        for (const auto& n : nodes)
        {
            // Skip global variable declarations (already handled above)
            if (std::holds_alternative<nbuFrontend::VariableDeclareNode>(n))
                continue;
            TranslateStmt(n);
        }
        return prog;
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::ASTNode& n)
    {
        std::visit(overloads{
                       [&](const nbuFrontend::FuncStmtNode& node) { TranslateStmt(node); },
                       [&](const nbuFrontend::BlockStmtNode& node) { TranslateStmt(node); },
                       [&](const nbuFrontend::ReturnStmtNode& node) { TranslateStmt(node); },
                       [&](const nbuFrontend::IfStmtNode& node) { TranslateStmt(node); },
                       [&](const nbuFrontend::LoopNode& node) { TranslateStmt(node); },
                       [&](const nbuFrontend::writeAddrNode& node) { TranslateStmt(node); },
                       [&](const nbuFrontend::VariableDeclareNode& node) { TranslateStmt(node); },
                       [&](const nbuFrontend::EnumDeclNode&) {},
                       [&](const nbuFrontend::StructDeclNode&) {},
                       [&](const nbuFrontend::asmNode& node) {
                           IRInst inst;
                           inst.op = Op::ASM;
                           inst.rawAsm = node.rawAsm;
                           inst.clobbers = node.clobbers;
                           for (const auto& [name, info] : node.usedVars) {
                               if (info.isGlobal)
                                   inst.args.push_back(Val(info.name, Val::Type::GLO, toIRType(info.type)));
                               else
                                   inst.args.push_back(Val(info.stackOffset, Val::Type::LOC, toIRType(info.type)));
                           }
                           if (currentBlock != nullptr) {
                               currentBlock->instructions.push_back(std::move(inst));
                           }
                       },
                       [&](const auto& node) { TranslateExpr(node); }
                   }, n);
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::FuncStmtNode& n)
    {
        prog.functions.emplace_back();
        IRFunction& func = prog.functions.back();
        func.id = n.id;
        func.name = n.name;
        func.retType = toIRType(n.retType);
        func.frameSize = 0;
        currentFunc = &func;
        func.blocks.emplace_back();
        func.blocks.back().label = "ENTRY";
        currentBlock = &func.blocks.back();

        unsigned int intArg = 0;
        unsigned int floatArg = 0;
        for (const nbuFrontend::ASTNode* parameterNode : n.parameters)
        {
            std::visit(overloads{
                [&](const nbuFrontend::VariableDeclareNode& param) {
                    const Type paramType = toIRType(param.type);
                    currentFunc->frameSize = std::max(
                        currentFunc->frameSize,
                        param.vInfo.stackOffset + param.vInfo.size);
                    Val dst(param.vInfo.stackOffset, Val::Type::LOC, paramType);
                    Val src;
                    src.type = Val::Type::ARG;
                    src.valueType = paramType;
                    const bool isFloat = paramType == Type::F32 || paramType == Type::F64;
                    src.id = isFloat ? floatArg++ : intArg++;
                    currentBlock->instructions.push_back(IRInst{Op::STORE, dst, src});
                },
                [&](const auto&) {}
            }, *parameterNode);
        }

        if (n.code != nullptr)
            TranslateStmt(*n.code);
        currentBlock = nullptr;
        currentFunc = nullptr;
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::LoopNode &n) {
        const unsigned int currentCounter = blockCounter++;
        const std::string conditionLabel = "LOOP_COND_" + std::to_string(currentCounter);
        const std::string bodyLabel = "LOOP_BODY_" + std::to_string(currentCounter);
        const std::string updateLabel = "LOOP_UPDATE_" + std::to_string(currentCounter);
        const std::string endLabel = "LOOP_END_" + std::to_string(currentCounter);

        if (n.initField != nullptr)
            TranslateStmt(*n.initField);

        if (n.condition != nullptr) {
            emitJMP(makeBLable(conditionLabel));

            IRBlock& conditionBlock = currentFunc->blocks.emplace_back();
            conditionBlock.label = conditionLabel;
            currentBlock = &conditionBlock;

            Val condition = TranslateExpr(*n.condition);
            bool plainCondition = currentBlock->instructions.empty() ||
                                  currentBlock->instructions.back().op != Op::CMP;
            if (plainCondition) {
                Val tmp = makeTemp(Type::I32);
                emitBinary(nbuFrontend::TokenType::EQUALEQUAL, tmp, condition,
                           Val(static_cast<int64_t>(0), Type::I32));
            }
            if (plainCondition)
                emitJNZ(makeBLable(bodyLabel));
            else
                emitJE(makeBLable(bodyLabel));
            emitJMP(makeBLable(endLabel));
        }
        else {
            emitJMP(makeBLable(bodyLabel));
        }

        IRBlock& bodyBlock = currentFunc->blocks.emplace_back();
        bodyBlock.label = bodyLabel;
        currentBlock = &bodyBlock;
        if (n.body != nullptr)
            TranslateStmt(*n.body);
        emitJMP(makeBLable(n.EndLoopLine != nullptr ? updateLabel
                          : (n.condition != nullptr ? conditionLabel : bodyLabel)));

        if (n.EndLoopLine != nullptr) {
            IRBlock& updateBlock = currentFunc->blocks.emplace_back();
            updateBlock.label = updateLabel;
            currentBlock = &updateBlock;
            TranslateStmt(*n.EndLoopLine);
            emitJMP(makeBLable(n.condition != nullptr ? conditionLabel : bodyLabel));
        }

        IRBlock& endBlock = currentFunc->blocks.emplace_back();
        endBlock.label = endLabel;
        currentBlock = &endBlock;
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::IfStmtNode& n)
    {
        const unsigned int currentCounter = blockCounter++;
        Val condition = TranslateExpr(*n.condition);
        bool plainCondition = currentBlock->instructions.empty() ||
                              currentBlock->instructions.back().op != Op::CMP;
        if (plainCondition)
        {
            Val tmp = makeTemp(Type::I32);
            emitBinary(nbuFrontend::TokenType::EQUALEQUAL, tmp, condition,
                       Val(static_cast<int64_t>(0), Type::I32));
        }
        if (plainCondition)
            emitJNZ(makeBLable("IF_" + std::to_string(currentCounter)));
        else
            emitJE(makeBLable("IF_" + std::to_string(currentCounter)));
        if (n.elseNode != nullptr)
            emitJMP(makeBLable("ELSE_" + std::to_string(currentCounter)));
        else
            emitJMP(makeBLable("ENDIF_" + std::to_string(currentCounter)));
        IRBlock& ifBlock = currentFunc->blocks.emplace_back();
        ifBlock.label = "IF_" + std::to_string(currentCounter);
        currentBlock = &ifBlock;
        TranslateStmt(*n.ifNode);
        emitJMP(makeBLable("ENDIF_" + std::to_string(currentCounter)));
        if (n.elseNode != nullptr)
        {
            IRBlock& elseBlock = currentFunc->blocks.emplace_back();
            elseBlock.label = "ELSE_" + std::to_string(currentCounter);
            currentBlock = &elseBlock;
            TranslateStmt(*n.elseNode);
            emitJMP(makeBLable("ENDIF_" + std::to_string(currentCounter)));
        }
        IRBlock& endBlock = currentFunc->blocks.emplace_back();
        endBlock.label = "ENDIF_" + std::to_string(currentCounter);
        currentBlock = &endBlock;
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::BlockStmtNode& n)
    {
        for (const auto& node : n.codes)
        {
            TranslateStmt(*node);
        }
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::ReturnStmtNode& n)
    {
        if (n.expression != nullptr)
            emitReturn(TranslateExpr(*n.expression));
        else
            emitReturn(Val{});
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::writeAddrNode& n)
    {
        Val dst = TranslateExpr(*n.addr);
        nbuFrontend::Type storeType;
        switch (n.quantity)
        {
        case 1:
            storeType = nbuFrontend::Type{nbuFrontend::Type::Kind::UINT8};
            break;
        case 2:
            storeType = nbuFrontend::Type{nbuFrontend::Type::Kind::UINT16};
            break;
        case 4:
            storeType = nbuFrontend::Type{nbuFrontend::Type::Kind::UINT32};
            break;
        default:
            storeType = nbuFrontend::Type{nbuFrontend::Type::Kind::UINT64};
            break;
        }
        dst.valueType = toIRType(storeType);
        Val lf = TranslateExpr(*n.value);
        emitWrite(dst, lf);
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::VariableDeclareNode& n)
    {
        if (currentFunc != nullptr && !n.vInfo.isGlobal)
        {
            currentFunc->frameSize = std::max(
                currentFunc->frameSize,
                n.vInfo.stackOffset + n.vInfo.size);
        }
        Val dst;
        dst = Val(n.vInfo.stackOffset, Val::Type::LOC, toIRType(n.type));
        if (n.info != nullptr && currentBlock != nullptr && !n.vInfo.isGlobal)
        {
            Val lf = TranslateExpr(*n.info);
            emitLocalDeclaration(dst, lf);
        }
    }

    Val IRTranslator::TranslateExpr(const nbuFrontend::ASTNode& n)
    {
        return std::visit(overloads{
                              [&](const nbuFrontend::IntAST& n)
                              {
                                  return Val(n.value, toIRType(n.precision));
                              },
                              [&](const nbuFrontend::FloatAST& n)
                              {
                                  return Val(n.value, toIRType(n.precision));
                              },
                              [&](const nbuFrontend::BinaryOpNode& n)
                              {
                                  const Val lf = TranslateExpr(*n.left);
                                  const Val rf = TranslateExpr(*n.right);

                                  Val tmp = makeTemp(toIRType(n.precision));
                                  emitBinary(n.op, tmp, lf, rf);
                                  return tmp;
                              },
                              [&](const nbuFrontend::VariableAccessNode& n)
                              {
                                  Val current;
                                  if (n.info.isGlobal)
                                      current = Val(n.info.name, Val::Type::GLO, toIRType(n.info.type));
                                  else
                                      current = Val(n.info.stackOffset, Val::Type::LOC, toIRType(n.info.type));

                                  const unsigned int loads = n.derefLevel + 1;
                                  for (unsigned int i = 0; i < loads; ++i) {
                                      const bool last = i + 1 == loads;
                                      Val tmp = makeTemp(last ? toIRType(n.precision) : Type::U64);
                                      Val src = current;
                                      if (src.type == Val::Type::TEMP)
                                          src.isAddr = true;
                                      currentBlock->instructions.push_back(IRInst{Op::LOAD, tmp, src});
                                      current = tmp;
                                  }
                                  return current;
                              },
                              [&](const nbuFrontend::ArrayAccessNode& n)
                              {
                                  Val addr = translateAddr(n);
                                  Val tmp = makeTemp(toIRType(n.precision));
                                  emitRead(tmp, addr);
                                  return tmp;
                              },
                              [&](const nbuFrontend::UnaryOpNode& n)
                              {
                                  Val lf = TranslateExpr(*n.operand);

                                  Val tmp = makeTemp(toIRType(n.precision));
                                  emitUnary(n.op, tmp, lf);
                                  return tmp;
                              },
                              [&](const nbuFrontend::FuncCallStmtNode& n)
                              {
                                  std::vector<Val> params;
                                  if (n.callParameters.size() != 0)
                                  {
                                      for (const auto& par : n.callParameters)
                                          params.push_back(TranslateExpr(*par));
                                  }

                                  Val func = makeFLable(n.id);
                                  Val ret = makeTemp(toIRType(n.retType));
                                  emitCall(func, ret, std::move(params));
                                  return ret;
                              },
                              [&](const nbuFrontend::VariableModNode& n)
                              {
                                  // Get the address to store into (not a loaded value)
                                  Val var = translateAddr(*n.variable);
                                  Val lf = TranslateExpr(*n.info);
                                  if (n.op == nbuFrontend::TokenType::EQUAL)
                                    emitAssign(var, lf);
                                  else {
                                      emitBinary(n.op, var, var, lf);
                                  }
                                  return var;
                              },
                              [&](const nbuFrontend::PromotionNode& n)
                              {
                                  Val lf = TranslateExpr(*n.info); // will always have a type
                                  Val tmp = makeTemp(toIRType(n.topromote));
                                  emitConv(tmp, lf);
                                  return tmp;
                              },
                              [&](const nbuFrontend::readAddrNode& n)
                              {
                                  Val lf = TranslateExpr(*n.addr);
                                  nbuFrontend::Type t;
                                  switch (n.quantity)
                                  {
                                  case 1:
                                      t = nbuFrontend::Type{nbuFrontend::Type::Kind::UINT8};
                                      break;
                                  case 2:
                                      t = nbuFrontend::Type{nbuFrontend::Type::Kind::UINT16};
                                      break;
                                  case 4:
                                      t = nbuFrontend::Type{nbuFrontend::Type::Kind::UINT32};
                                      break;
                                  case 8:
                                      t = nbuFrontend::Type{nbuFrontend::Type::Kind::UINT64};
                                      break;
                                  }
                                  Val tmp = makeTemp(toIRType(t));
                                  emitRead(tmp, lf);
                                  return tmp;
                              },
                              [&](const nbuFrontend::asmNode& n) { return makeTemp(Type::U32); },
                              // will find implementation later
                              [&](const nbuFrontend::EnumAccessNode& n)
                              {
                                  Val val(static_cast<int64_t>(enums[n.enumName + "::" + n.enumMember].raw_value),
                                          toIRType(enums[n.enumName + "::" + n.enumMember].backing_type));
                                  return val;
                              },
                              [&](const nbuFrontend::StructAccessNode& n)
                              {
                                  Val addr = translateAddr(n);
                                  Val tmp = makeTemp(toIRType(n.finalType));
                                  emitRead(tmp, addr);
                                  return tmp;
                              },
                              [&](const auto& n) { return makeTemp(Type::I32); }
                          }, n);
    }

    Val IRTranslator::translateAddr(const nbuFrontend::ASTNode& n)
    {
        return std::visit(overloads{
            [&](const nbuFrontend::VariableAccessNode& va) -> Val {
                Val current;
                if (va.info.isGlobal)
                    current = Val(va.info.name, Val::Type::GLO, toIRType(va.info.type));
                else
                    current = Val(va.info.stackOffset, Val::Type::LOC, toIRType(va.info.type));

                for (unsigned int i = 0; i < va.derefLevel; ++i) {
                    Val tmp = makeTemp(Type::U64);
                    Val src = current;
                    if (src.type == Val::Type::TEMP)
                        src.isAddr = true;
                    currentBlock->instructions.push_back(IRInst{Op::LOAD, tmp, src});
                    current = tmp;
                }
                if (va.derefLevel > 0) {
                    current.isAddr = true;
                    current.valueType = toIRType(va.precision);
                }
                return current;
            },
            [&](const nbuFrontend::ArrayAccessNode& aa) -> Val {
                Val base;
                if (aa.info.isGlobal)
                    base = Val(aa.info.name, Val::Type::GLO, toIRType(aa.info.type));
                else
                    base = Val(aa.info.stackOffset, Val::Type::LOC, toIRType(aa.info.type));

                const size_t elementSize = aa.info.length > 0
                    ? aa.info.size / aa.info.length
                    : nbuFrontend::typeSizeOf(aa.info.type);
                Val index = TranslateExpr(*aa.index);
                Val scaledIndex = makeTemp(Type::U64);
                emitBinary(nbuFrontend::TokenType::STAR, scaledIndex, index,
                           Val(static_cast<int64_t>(elementSize), Type::U64));
                Val addr = makeTemp(Type::U64);
                emitBinary(nbuFrontend::TokenType::PLUS, addr, base, scaledIndex);
                addr.isAddr = true;
                addr.valueType = toIRType(aa.precision);
                return addr;
            },
            [&](const nbuFrontend::StructAccessNode& sa) -> Val {
                Val base = translateAddr(*sa.firstPart);
                Val addr = makeTemp(Type::U64);
                emitBinary(
                    nbuFrontend::TokenType::PLUS,
                    addr,
                    base,
                    Val(static_cast<int64_t>(sa.info.offset), Type::I32)
                );
                addr.isAddr = true;
                addr.valueType = toIRType(sa.finalType);
                return addr;
            },
            [&](const auto&) -> Val {
                return TranslateExpr(n);
            }
        }, n);
    }

    Val IRTranslator::translateGlobalInit(const nbuFrontend::ASTNode& n)
    {
        return std::visit(overloads{
            [&](const nbuFrontend::IntAST& lit) -> Val {
                return Val(lit.value, toIRType(lit.precision));
            },
            [&](const nbuFrontend::FloatAST& lit) -> Val {
                return Val(lit.value, toIRType(lit.precision));
            },
            [&](const nbuFrontend::EnumAccessNode& en) -> Val {
                const auto& info = enums[en.enumName + "::" + en.enumMember];
                return Val(static_cast<int64_t>(info.raw_value), toIRType(info.backing_type));
            },
            [&](const nbuFrontend::PromotionNode& prom) -> Val {
                Val inner = translateGlobalInit(*prom.info);
                Type targetType = toIRType(prom.topromote);
                bool wasFloat = (inner.valueType == Type::F32 || inner.valueType == Type::F64);
                bool isFloat = (targetType == Type::F32 || targetType == Type::F64);
                if (inner.type == Val::Type::CONST) {
                    if (isFloat && !wasFloat) {
                        return Val(static_cast<double>(inner.i), targetType);
                    }
                    if (!isFloat && wasFloat) {
                        return Val(static_cast<int64_t>(inner.f), targetType);
                    }
                    inner.valueType = targetType;
                    return inner;
                }
                return inner;
            },
            [&](const auto&) -> Val {
                return Val{};
            }
        }, n);
    }

    Val IRTranslator::makeTemp(const Type& t)
    {
        Val ret;
        ret.id = tempCounter++;
        ret.type = Val::Type::TEMP;
        ret.valueType = t;
        return ret;
    }

    Val makeFLable(size_t id)
    {
        Val ret;
        ret.id = id;
        ret.type = Val::Type::LABF;
        return ret;
    }

    Val makeBLable(const std::string& name)
    {
        Val ret;
        ret.name = name;
        ret.type = Val::Type::LABB;
        return ret;
    }

    void IRTranslator::emitBinary(nbuFrontend::TokenType op, const Val& dst, const Val& lf, const Val& rf)
    {
        Op instOp;
        switch (op)
        {
        case nbuFrontend::TokenType::PLUS:
            instOp = Op::ADD;
            break;
        case nbuFrontend::TokenType::MINUS:
            instOp = Op::SUB;
            break;
        case nbuFrontend::TokenType::PERCENT:
        case nbuFrontend::TokenType::SLASH:
            instOp = Op::DIV;
            break;
        case nbuFrontend::TokenType::STAR:
            instOp = Op::MUL;
            break;
        case nbuFrontend::TokenType::AND:
            instOp = Op::AND;
            break;
        case nbuFrontend::TokenType::OR:
            instOp = Op::OR;
            break;
        case nbuFrontend::TokenType::XOR:
            instOp = Op::XOR;
            break;
        case nbuFrontend::TokenType::NOT:
            instOp = Op::NOT;
            break;
        case nbuFrontend::TokenType::SHIFTL:
            instOp = Op::SHL;
            break;
        case nbuFrontend::TokenType::SHIFTR:
            instOp = Op::SHR;
            break;
        case nbuFrontend::TokenType::EQUALEQUAL:
            instOp = Op::CMP;
            break;
        case nbuFrontend::TokenType::DIFFERENT:
            instOp = Op::NE;
            break;
        case nbuFrontend::TokenType::LT:
            instOp = Op::LT;
            break;
        case nbuFrontend::TokenType::LTE:
            instOp = Op::LTE;
            break;
        case nbuFrontend::TokenType::MT:
            instOp = Op::GT;
            break;
        case nbuFrontend::TokenType::MTE:
            instOp = Op::GTE;
            break;
        case nbuFrontend::TokenType::PLUSEQUAL:
            instOp = Op::ADD;
            break;
        case nbuFrontend::TokenType::MINUSEQUAL:
            instOp = Op::SUB;
            break;
        case nbuFrontend::TokenType::STAREQUAL:
            instOp = Op::MUL;
            break;
        case nbuFrontend::TokenType::DIVIDEEQUAL:
            instOp = Op::DIV;
            break;
        default:
            instOp = Op::ADD;
            break;
        }

        currentBlock->instructions.push_back(IRInst{instOp, dst, lf, rf});
    }

    void IRTranslator::emitUnary(nbuFrontend::TokenType op, const Val& dst, const Val& lf)
    {
        Op instOp;
        switch (op)
        {
        case nbuFrontend::TokenType::NOT:
        case nbuFrontend::TokenType::DIFFERENT:
            instOp = Op::NOT;
            break;
        case nbuFrontend::TokenType::MINUS:
            instOp = Op::SUB; // work by substracting the value * 2
            break;
        default: // The only three for now are handled above
            instOp = Op::NOT;
            break;
        }
        currentBlock->instructions.push_back(IRInst{instOp, dst, lf});
    }

    void IRTranslator::emitLocalDeclaration(const Val& dst, const Val& lf)
    {
        currentBlock->instructions.push_back(IRInst{Op::STORE, dst, lf});
    }

    void IRTranslator::emitGlobalDeclaration(const Val& dst, const Val& lf)
    {
        prog.globals.push_back(IRInst{Op::STORE, dst, lf});
    }

    void IRTranslator::emitCall(const Val& func, const Val& ret, std::vector<Val> params)
    {
        currentBlock->instructions.push_back(IRInst{.op = Op::CALL, .dst = ret, .lf = func, .args = std::move(params)});
        // dst is for the return value, lf is the function to call
    }

    void IRTranslator::emitAssign(const Val& var, const Val& lf)
    {
        currentBlock->instructions.push_back(IRInst{Op::STORE, var, lf});
    }

    void IRTranslator::emitConv(const Val& dst, const Val& lf)
    {
        currentBlock->instructions.push_back(IRInst{Op::CAST, dst, lf});
    }

    void IRTranslator::emitRead(const Val& dst, const Val& lf)
    {
        Val addr = lf;
        addr.isAddr = true;
        currentBlock->instructions.push_back(IRInst{Op::LOAD, dst, addr});
    }

    void IRTranslator::emitWrite(const Val& dst, const Val& lf)
    {
        Val addr = dst;
        addr.isAddr = true;
        currentBlock->instructions.push_back(IRInst{Op::STORE, addr, lf});
    }

    void IRTranslator::emitReturn(const Val& lf)
    {
        currentBlock->instructions.push_back(IRInst{Op::RET, Val{}, lf}); // tmp
    }

    void IRTranslator::emitJMP(const Val& lab)
    {
        currentBlock->instructions.push_back(IRInst{Op::JMP, Val{}, lab});
    }

    void IRTranslator::emitJE(const Val& lab)
    {
        currentBlock->instructions.push_back(IRInst{Op::JZ, Val{}, lab});
    }

    void IRTranslator::emitJNZ(const Val& lab)
    {
        currentBlock->instructions.push_back(IRInst{Op::JNZ, Val{}, lab});
    }
}
