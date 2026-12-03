#include "ir.h"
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
                       [&](const nbuFrontend::writeAddrNode& node) { TranslateStmt(node); },
                       [&](const nbuFrontend::VariableDeclareNode& node) { TranslateStmt(node); },
                       [&](const nbuFrontend::EnumDeclNode&) {},
                       [&](const nbuFrontend::StructDeclNode&) {},
                       [&](const auto& node) { TranslateExpr(node); }
                   }, n);
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::FuncStmtNode& n)
    {
        prog.functions.emplace_back();
        IRFunction& func = prog.functions.back();
        func.id = n.id;
        func.retType = toIRType(n.retType);
        currentFunc = &func;
        func.blocks.emplace_back();
        func.blocks.back().label = "ENTRY";
        currentBlock = &func.blocks.back();
        TranslateStmt(*n.code);
        currentBlock = nullptr;
        currentFunc = nullptr;
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::IfStmtNode& n)
    {
        const unsigned int currentCounter = blockCounter++;
        TranslateExpr(*n.condition);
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
        Val lf = TranslateExpr(*n.value);
        emitWrite(dst, lf);
    }

    void IRTranslator::TranslateStmt(const nbuFrontend::VariableDeclareNode& n)
    {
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
                              [&](const nbuFrontend::Int32LiteralNode& n)
                              {
                                  return Val(static_cast<int64_t>(n.value), Type::I32);
                              },
                              [&](const nbuFrontend::Float32LiteralNode& n)
                              {
                                  return Val(n.value, Type::F32);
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
                                  Val addr;
                                  if (n.info.isGlobal)
                                      addr = Val(n.info.name, Val::Type::GLO, toIRType(n.precision));
                                  else
                                      addr = Val(n.info.stackOffset, Val::Type::LOC, toIRType(n.precision));
                                  // Emit a LOAD from the memory location into a temp
                                  Val tmp = makeTemp(toIRType(n.precision));
                                  currentBlock->instructions.push_back(IRInst{Op::LOAD, tmp, addr});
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

                                  emitAssign(var, lf);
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
                if (va.info.isGlobal)
                    return Val(va.info.name, Val::Type::GLO, toIRType(va.precision));
                return Val(va.info.stackOffset, Val::Type::LOC, toIRType(va.precision));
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
            [&](const nbuFrontend::Int32LiteralNode& lit) -> Val {
                return Val(static_cast<int64_t>(lit.value), Type::I32);
            },
            [&](const nbuFrontend::Float32LiteralNode& lit) -> Val {
                return Val(static_cast<double>(lit.value), Type::F32);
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
}
