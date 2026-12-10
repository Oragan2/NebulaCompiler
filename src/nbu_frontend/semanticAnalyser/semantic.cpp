#include "semantic.h"
#include "type.h"
#include "lexer.h"
#include "parser.h"
#include <cstddef>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#include <iostream>
#include <string>
#include <algorithm>

template<class... Ts> struct overloads : Ts... { using Ts::operator()...; };
template<class... Ts> overloads(Ts...) -> overloads<Ts...>;

namespace nbuFrontend {
    std::unordered_set<TokenType> compOp = {
        TokenType::EQUALEQUAL,
        TokenType::MT,
        TokenType::MTE,
        TokenType::LT,
        TokenType::LTE,
        TokenType::DIFFERENT
    };

    Semantic::Semantic(std::vector<ASTNode>& nodes) : nodes{nodes}, currentFunc() {}
    Semantic::Semantic(std::vector<ASTNode>& nodes, DiagnosticEngine& diagnostics) : nodes{nodes}, currentFunc(), diagnostics{&diagnostics} {}

    std::vector<ASTNode>& Semantic::getNodes() {
        return nodes;
    }

    bool Semantic::isIntegerKind(Type::Kind kind) const {
        switch (kind) {
            case Type::Kind::INT8:
            case Type::Kind::UINT8:
            case Type::Kind::INT16:
            case Type::Kind::UINT16:
            case Type::Kind::INT32:
            case Type::Kind::UINT32:
            case Type::Kind::INT64:
            case Type::Kind::UINT64:
            case Type::Kind::VADDR:
            case Type::Kind::PADDR:
                return true;
            default:
                return false;
        }
    }

    bool Semantic::isFloatKind(Type::Kind kind) const {
        return kind == Type::Kind::FLOAT32 || kind == Type::Kind::FLOAT64;
    }

    bool Semantic::isNumericType(const Type& type) const {
        return type.pointerLevel == 0 &&
               (isIntegerKind(type.kind) || isFloatKind(type.kind));
    }

    std::pair<size_t, size_t> Semantic::sizeAndAlignment(const Type& type) const {
        if (type.pointerLevel > 0) {
            return {8, 8};
        }
        if (type.kind == Type::Kind::VOID) {
            return {0, 1};
        }
        if (type.kind == Type::Kind::STRUCT) {
            const auto found = globalStructRegistery.find(type.name);
            if (found != globalStructRegistery.end()) {
                return {found->second.size, found->second.alignment};
            }
            return {0, 1};
        }
        if (type.kind == Type::Kind::ENUM) {
            const auto found = globalEnumRegistry.find(type.name);
            if (found != globalEnumRegistry.end()) {
                const size_t size = typeSize[found->second.backing_type.kind];
                return {size, size == 0 ? 1 : size};
            }
            return {0, 1};
        }
        const size_t size = typeSize[type.kind];
        return {size, size == 0 ? 1 : size};
    }

    void Semantic::applyExpectedType(ASTNode& node, const Type& expected) {
        std::visit(overloads {
            [&](IntAST& n) {
                if (expected.pointerLevel > 0) {
                    if (n.value == 0)
                        n.precision = expected;
                }
                else if (isIntegerKind(expected.kind)) {
                    n.precision = expected;
                }
            },
            [&](FloatAST& n) {
                if (expected.pointerLevel == 0 && isFloatKind(expected.kind))
                    n.precision = expected;
            },
            [&](BinaryOpNode& n) {
                if (compOp.contains(n.op) || !isNumericType(expected))
                    return;
                applyExpectedType(*n.left, expected);
                applyExpectedType(*n.right, expected);
                n.precision = resolve_type(type_precision(*n.left), type_precision(*n.right));
            },
            [&](UnaryOpNode& n) {
                if (n.op != TokenType::MINUS || !isNumericType(expected))
                    return;
                applyExpectedType(*n.operand, expected);
                n.precision = type_precision(*n.operand);
            },
            [&](auto&) {}
        }, node);
    }

    std::pair<int, int> Semantic::semanticAnalyses() {
        for (ASTNode& node : nodes) {
            std::visit(overloads {
                [this](FuncStmtNode& n) {
                    currentFunc = FunctionInfo{.name = n.name, .retType = n.retType, .id = functionCounter++};
                    for (ASTNode*& parameterNode : n.parameters) {
                        std::visit(overloads {
                            [this](VariableDeclareNode& n) {
                                currentFunc.paramType.emplace_back(n.type);
                            },
                            [this](auto& n) {print_error(n.loc, "only variable declaration can be done in the function declaration"); }
                        },*parameterNode);
                    }
                    functions.emplace(currentFunc.name, currentFunc);      
                    n.id = currentFunc.id;   
                },
                [this](auto& n) {}
            }, node);
        }

        for (ASTNode& node : nodes) {
            std::visit(overloads {
                [this](VariableDeclareNode& n) {
                    auto [elementSize, alignment] = sizeAndAlignment(n.type);
                    const size_t size = n.length > 0 ? elementSize * n.length : elementSize;
                    SymboleInfo info{.type = n.type, .stackOffset = 0, .name = n.name, .isGlobal = true, .size = size, .length = n.length};
                    globalSymbolTable.emplace(n.name, info);
                    n.vInfo = info;
                    if (n.info != nullptr) {
                        codeSemanticAnalyses(*n.info);
                        applyExpectedType(*n.info, n.type);
                        Type retType = type_precision(*n.info);
                        if (retType != n.type) {
                            Type promote = tryPromote(retType, n.type);
                            if (promote == retType) {
                                print_error(n.loc, "The variable is a "+n.type+" but tried to declare it a "+promote);
                            } else {
                                warnImplicitConversion(retType, n.type, locationOf(*n.info));
                            }
                            n.info = arena.allocate<ASTNode>(PromotionNode{.topromote = promote, .was = retType, .info = n.info, .loc = locationOf(*n.info)});
                        }
                    }
                },
                [this](FuncStmtNode& n) {
                    currentFunc = functions[n.name];
                    scopeStack.emplace_back();
                    offset = 0;
                    for (ASTNode*& parameterNode : n.parameters) {
                        std::visit(overloads {
                            [&](VariableDeclareNode& param) {
                                if (param.type.kind == Type::Kind::ENUM && param.type.pointerLevel == 0)
                                    param.type = globalEnumRegistry[param.type.name].backing_type;
                                auto [elementSize, alignment] = sizeAndAlignment(param.type);
                                const size_t size = param.length > 0 ? elementSize * param.length : elementSize;
                                offset = (offset + alignment - 1) & ~(alignment - 1);
                                param.vInfo = SymboleInfo{param.type, offset, param.name, false, size, param.length};
                                scopeStack.back().emplace(param.name, param.vInfo);
                                offset += size;
                                if (param.info != nullptr) {
                                    codeSemanticAnalyses(*param.info);
                                    applyExpectedType(*param.info, param.type);
                                    Type retType = type_precision(*param.info);
                                    if (retType != param.type) {
                                        Type promote = tryPromote(retType, param.type);
                                        if (promote == retType) {
                                            print_error(param.loc, "The variable is a "+param.type+" but tryed to declare it a "+promote);
                                        } else {
                                            warnImplicitConversion(retType, param.type, locationOf(*param.info));
                                        }
                                        param.info = arena.allocate<ASTNode>(PromotionNode{.topromote = promote, .was = retType, .info = param.info, .loc = locationOf(*param.info)});
                                    }
                                }
                            },
                            [&](auto& n) {print_error(n.loc, "only variable declaration can be done in the function declaration"); }
                        },*parameterNode);
                    }
                    if (n.code != nullptr) {
                        codeSemanticAnalyses(*n.code);
                        bool hasreturn = hasReturn(*n.code);
                        if (n.retType != typeTable["void"] && !hasreturn) {
                            print_error(n.loc, "Function supposed to return a "+n.retType+" but doesn't return anything");
                        }
                    }
                    scopeStack.pop_back();
                    offset = 0;
                },
                [this](const EnumDeclNode& n) {
                    size_t max_value = 0;
                    for (const auto& member : n.members) {
                        if (static_cast<size_t>(member.second) > max_value) {
                            max_value = member.second;
                        }
                    }
                    globalEnumRegistry.emplace(n.name, EnumVariantInfo{.backing_type = max_value > 255 ? Type{Type::Kind::UINT16} : Type{Type::Kind::UINT8}});
                    for (const auto&[member,value] : n.members) {
                        globalEnumRegistry.emplace(n.name+"::"+member, EnumVariantInfo{value, max_value > 255 ? Type{Type::Kind::UINT16} : Type{Type::Kind::UINT8}});
                    }
                },
                [this](const StructDeclNode& n) {
                    StructTypeInfo info;
                    for (const auto& [name, type] : n.fields) {
                        info.fields.emplace_back(name, type);
                    }
                    structSize(info);
                    globalStructRegistery.emplace(n.structName, info);
                },
                [this](const auto& n) {
                    print_error(n.loc, "only variables and function declare at file root"); // fall back incase the parser didn't already took care of it
                }
            }, node);
        }

        return {errorNumber, warningNumber};
    }

    void Semantic::structSize(StructTypeInfo& info) {
        size_t ret = 0;
        size_t maxAlignment = 1;
        for (auto& field : info.fields) {
            auto [size, alignment] = sizeAndAlignment(field.type);
            maxAlignment = std::max(maxAlignment, alignment);
            
            ret = (ret + alignment - 1) & ~(alignment - 1);
            field.offset = ret;
            ret += size;
        }

        ret = (ret + maxAlignment - 1) & ~(maxAlignment - 1);
        info.alignment = maxAlignment;
        info.size = ret;
    }
    
    bool Semantic::hasReturn(const ASTNode& n) {
        return std::visit(overloads{
            [this](const ReturnStmtNode& n) {
                return true;
            },
            [this](const BlockStmtNode& n) {
                for (const auto& node : n.codes) {
                    if (hasReturn(*node)) return true;
                }
                return false;
            },
            [this](const IfStmtNode& n) {
                if (hasReturn(*n.ifNode)) {
                    if (n.elseNode != nullptr && hasReturn(*n.elseNode)) return true;
                }
                return false;
            },
            [this](const auto& n) {
                return false;
            }
        },n);
    }

    void Semantic::codeSemanticAnalyses(ASTNode& node) {
        std::visit(overloads {
            [this](IntAST& n) {},
            [this](FloatAST& n) {},
            [this](ReturnStmtNode& n) {
                codeSemanticAnalyses(*n.expression);
                applyExpectedType(*n.expression, currentFunc.retType);
                Type retVal = type_precision(*n.expression);
                if (retVal != currentFunc.retType) {
                    Type promoted = tryPromote(retVal, currentFunc.retType);
                    if (promoted == retVal) {
                        print_error(n.loc, "function returned a different type from the announced value, returns : "+promoted+" instead of a "+currentFunc.retType);
                    } else {
                        warnImplicitConversion(retVal, currentFunc.retType, locationOf(*n.expression));
                    }
                    PromotionNode node{.topromote = promoted, .was = retVal, .info = n.expression, .loc = locationOf(*n.expression)};
                    n.expression = arena.allocate<ASTNode>(node);
                }
            },
            [this](BinaryOpNode& n) {
                codeSemanticAnalyses(*n.left);
                codeSemanticAnalyses(*n.right);
                if (compOp.contains(n.op)) {
                    Type left = type_precision(*n.left);
                    Type right = type_precision(*n.right);
                    if (left != right) {
                        Type promote = tryPromote(left,right);
                        if (promote != right) {
                            promote = tryPromote(right, left);
                            if (promote != left) {
                                print_error(n.loc, "Can't compare a "+left+" to a "+right);
                            }
                            n.right = arena.allocate<ASTNode>(PromotionNode{.topromote = promote, .was = right, .info = n.right, .loc = locationOf(*n.right)});
                        }
                        n.left = arena.allocate<ASTNode>(PromotionNode{.topromote = promote, .was = left, .info = n.left, .loc = locationOf(*n.left)});
                    }
                }
                else {
                    Type l = type_precision(*n.left);
                    Type r = type_precision(*n.right);
                    n.precision = resolve_type(l, r);
                }
            },
            [this](VariableDeclareNode& n) {
                if (scopeStack.back().contains(n.name)) {
                    print_error(n.loc, "Variable "+n.name+" was already declared somewhere else");
                }
                if (n.type.kind == Type::Kind::ENUM && n.type.pointerLevel == 0)
                    n.type = globalEnumRegistry[n.type.name].backing_type;
                auto [elementSize, alignment] = sizeAndAlignment(n.type);
                const size_t size = n.length > 0 ? elementSize * n.length : elementSize;
                offset = (offset + alignment - 1) & ~(alignment - 1);
                scopeStack.back().emplace(n.name, SymboleInfo{.type = n.type, .stackOffset = offset, .name = n.name, .isGlobal = false, .size = size, .length = n.length});
                offset += size;
                n.vInfo = scopeStack.back()[n.name];
                if (n.info != nullptr) {
                    codeSemanticAnalyses(*n.info);
                    applyExpectedType(*n.info, n.type);
                    Type retType = type_precision(*n.info);
                    if (retType != n.type) {
                        Type promote = tryPromote(retType, n.type);
                        if (promote == retType) {
                            print_error(n.loc, "The variable is a "+n.type+" but tried to declare it a "+promote);
                        } else {
                            warnImplicitConversion(retType, n.type, locationOf(*n.info));
                        }
                        n.info = arena.allocate<ASTNode>(PromotionNode{.topromote = promote, .was = retType, .info = n.info, .loc = locationOf(*n.info)});
                    }
                }
            },
            [this](VariableAccessNode& n) {
                SymboleInfo found{Type{.kind = Type::Kind::INT32}, 0};
                bool resolved = false;
                for (auto it = scopeStack.rbegin(); it != scopeStack.rend(); ++it) {
                    const auto scoped = it->find(n.name);
                    if (scoped != it->end()) {
                        found = scoped->second;
                        resolved = true;
                        break;
                    }
                }
                if (!resolved) {
                    const auto global = globalSymbolTable.find(n.name);
                    if (global != globalSymbolTable.end()) {
                        found = global->second;
                        resolved = true;
                    }
                }
                if (!resolved)
                    print_error(n.loc, "Variable "+n.name+" not declared inside this scope");

                n.info = found;
                n.precision = found.type;
                if (n.derefLevel > n.precision.pointerLevel) {
                    print_error(n.loc, "Cannot dereference "+type_to_str(found.type)+" "+std::to_string(n.derefLevel)+" time(s)");
                    n.precision.pointerLevel = 0;
                }
                else {
                    n.precision.pointerLevel -= n.derefLevel;
                }
            },
            [this](ArrayAccessNode& n) {
                SymboleInfo found{Type{.kind = Type::Kind::INT32}, 0};
                bool resolved = false;
                for (auto it = scopeStack.rbegin(); it != scopeStack.rend(); ++it) {
                    const auto scoped = it->find(n.name);
                    if (scoped != it->end()) {
                        found = scoped->second;
                        resolved = true;
                        break;
                    }
                }
                if (!resolved) {
                    const auto global = globalSymbolTable.find(n.name);
                    if (global != globalSymbolTable.end()) {
                        found = global->second;
                        resolved = true;
                    }
                }
                if (!resolved)
                    print_error(n.loc, "Variable "+n.name+" not declared inside this scope");

                n.info = found;
                n.precision = found.type;
                if (found.length == 0)
                    print_error(n.loc, "Variable "+n.name+" is not an array");

                codeSemanticAnalyses(*n.index);
                Type indexType = type_precision(*n.index);
                if (indexType.pointerLevel > 0 || !isIntegerKind(indexType.kind))
                    print_error(locationOf(*n.index), "Array index must be an integer");
            },
            [this](UnaryOpNode& n) {
                codeSemanticAnalyses(*n.operand);
                if (n.op == TokenType::EXCLAMATION) {
                    Type typePrecision = type_precision(*n.operand);
                    if (type_precision(*n.operand) != Type{.kind = Type::Kind::INT32}) {
                        Type promote = tryPromote(typePrecision, Type{.kind = Type::Kind::INT32});
                        if (promote == typePrecision)
                            print_error(n.loc, "Can't use a ! other then for boolean expression");
                        n.operand = arena.allocate<ASTNode>(PromotionNode{.topromote = promote, .was = typePrecision, .info = n.operand, .loc = locationOf(*n.operand)});
                    }
                }
                else
                    n.precision = type_precision(*n.operand);
            },
            [this](IfStmtNode& n) {
                codeSemanticAnalyses(*n.condition);
                Type condType = type_precision(*n.condition);
                if (condType != Type{.kind = Type::Kind::INT32}) {
                    Type promote = tryPromote(condType, Type{.kind = Type::Kind::INT32});
                    if (promote == condType) {
                        print_error(n.loc, "The value of the condition must be a boolean not a "+condType);
                    }
                    n.condition = arena.allocate<ASTNode>(PromotionNode{.topromote = promote, .was = condType, .info = n.condition, .loc = locationOf(*n.condition)});
                }
                scopeStack.emplace_back();
                codeSemanticAnalyses(*n.ifNode);
                scopeStack.pop_back();
                if (n.elseNode != nullptr) {
                    scopeStack.emplace_back();
                    codeSemanticAnalyses(*n.elseNode);
                    scopeStack.pop_back();
                }
            },
            [this](BlockStmtNode& n) {
                scopeStack.emplace_back();
                for (ASTNode*& blockNode : n.codes) {
                    codeSemanticAnalyses(*blockNode);
                }
                scopeStack.pop_back();
            },
            [this](FuncCallStmtNode& n) {
                if (!functions.contains(n.name)) {
                    print_error(n.loc, "Function "+n.name+" unknown");
                }
                FunctionInfo func = functions[n.name];
                if (n.callParameters.size() != func.paramType.size()) {
                    print_error(n.loc, "The function "+func.name+" only take "+std::to_string(func.paramType.size())+" arguments but "+std::to_string(n.callParameters.size())+" where given");
                }
                n.retType = func.retType;
                for (unsigned int i = 0; i < func.paramType.size() && i < n.callParameters.size(); ++i) {
                    codeSemanticAnalyses(*n.callParameters[i]);
                    Type& type = func.paramType[i];
                    applyExpectedType(*n.callParameters[i], type);
                    const ASTNode* param = n.callParameters[i];
                    Type paramType = type_precision(*param);
                    if (type != paramType) {
                        Type promote = tryPromote(paramType, type);
                        if (promote == paramType) {
                            print_error(locationOf(*param), "Expected argument type "+type+" but received a "+promote+" for parameter "+std::to_string(i));
                        } else {
                            warnImplicitConversion(paramType, type, locationOf(*param));
                        }
                        n.callParameters[i] = arena.allocate<ASTNode>(PromotionNode{.topromote = promote, .was = paramType, .info = n.callParameters[i], .loc = locationOf(*n.callParameters[i])});
                    } 
                }
                n.id = func.id;
            },
            [this](VariableModNode& n) {
                codeSemanticAnalyses(*n.variable);
                SymboleInfo var = resolveVariable(*n.variable);
                codeSemanticAnalyses(*n.info);
                applyExpectedType(*n.info, var.type);
                Type retType = type_precision(*n.info);
                if (retType != var.type) {
                    Type promote = tryPromote(retType, var.type);
                    if (promote == retType) {
                        print_error(n.loc, "The variable is a "+var.type+" but tryed to asigne a "+promote+" to it");
                    } else {
                        warnImplicitConversion(retType, var.type, locationOf(*n.info));
                    }
                    n.info = arena.allocate<ASTNode>(PromotionNode{.topromote = promote, .was = retType, .info = n.info, .loc = locationOf(*n.info)});
                }
                n.precision = var.type;
            },
            [this](readAddrNode& n) {
                codeSemanticAnalyses(*n.addr);
                Type addrType = type_precision(*n.addr);
                if (addrType != Type{.kind = Type::Kind::VADDR} && addrType != Type{.kind = Type::Kind::PADDR}) {
                    print_error(n.loc, "The read function can only take an addresse and not a "+addrType);
                }
            },
            [this](writeAddrNode& n) {
                codeSemanticAnalyses(*n.addr);
                codeSemanticAnalyses(*n.value);
                Type addrType = type_precision(*n.addr);
                if (addrType != Type{.kind = Type::Kind::VADDR} && addrType != Type{.kind = Type::Kind::PADDR}) {
                    print_error(n.loc, "The read function can only take an addresse and not a "+addrType);
                }
            },
            [this](EnumAccessNode& n) {
                std::string name = n.enumName+"::"+n.enumMember;
                if (!globalEnumRegistry.contains(name)) {
                    print_error(n.loc, "unknown enum member "+name);
                }
            },
            [this](StructAccessNode& n) {
                codeSemanticAnalyses(*n.firstPart);
                Type base = type_precision(*n.firstPart);
                if (base.pointerLevel > 0) {
                    print_error(n.loc, "Struct pointer "+type_to_str(base)+" must be dereferenced before accessing "+n.fieldName);
                }
                n.baseType = base;
                const StructTypeInfo& info = globalStructRegistery[base.name];
                auto it = std::find(
                    info.fields.begin(),
                    info.fields.end(),
                    StructField{n.fieldName}
                );
                if (it == info.fields.end()) {
                    print_error(n.loc, "Struct "+base.name+" doesn't have "+n.fieldName+" as a field");
                }
                n.info = *it;
                n.finalType = it->type;
            },
            [this](StructDeclNode& n) {
                print_error(n.loc, "Can't declare an enum inside a function"); // will maybe be changed later though probably not
            },
            [this](EnumDeclNode& n) {
                print_error(n.loc, "Can't declare an enum inside a function"); // will maybe be changed later though probably not
            },
            [this](asmNode& n) {
                std::unordered_set<std::string> clobberSet(n.clobbers.begin(), n.clobbers.end());
                std::unordered_set<std::string> warnedRegs;
                std::unordered_set<std::string> erroredRegs;

                auto isSpecialReg = [](const std::string& r) {
                    static const std::unordered_set<std::string> kSpecial = {
                        "cr0","cr2","cr3","cr4","cr8",
                        "dr0","dr1","dr2","dr3","dr6","dr7",
                        "gdtr","idtr","ldtr","tr","rflags","eflags","flags",
                        "cs","ds","es","fs","gs","ss"
                    };
                    return kSpecial.count(r) > 0;
                };

                for (auto& inst : n.instructions) {
                    for (auto& op : inst.operands) {
                        if (op.kind == AsmOperand::Kind::Var) {
                            bool found = false;
                            for (auto it = scopeStack.rbegin(); it != scopeStack.rend(); ++it) {
                                if (it->contains(op.varName)) {
                                    op.varInfo = it->at(op.varName);
                                    found = true;
                                    break;
                                }
                            }
                            if (!found && globalSymbolTable.contains(op.varName)) {
                                op.varInfo = globalSymbolTable.at(op.varName);
                                found = true;
                            }
                            if (!found) {
                                print_error(n.loc, "Variable " + op.varName + " not declared inside this scope");
                            } else {
                                bool already = false;
                                for (const auto& [name, _] : n.usedVars) {
                                    if (name == op.varName) { already = true; break; }
                                }
                                if (!already) {
                                    n.usedVars.emplace_back(op.varName, op.varInfo);
                                }
                            }
                        } else if (op.kind == AsmOperand::Kind::Reg) {
                            if (clobberSet.count(op.text) == 0) {
                                if (isSpecialReg(op.text)) {
                                    if (erroredRegs.insert(op.text).second) {
                                        print_error(n.loc, "Special/control register '" + op.text + "' used in asm block must be listed in clobber list (...)");
                                    }
                                } else {
                                    if (warnedRegs.insert(op.text).second) {
                                        print_warning(n.loc, "Register '" + op.text + "' used in asm block is not listed in clobber list (...)");
                                    }
                                }
                            }
                        }
                    }
                }
            },
            [this](PromotionNode& n) {
                codeSemanticAnalyses(*n.info);
            },
            [this](FuncStmtNode& n) {
                print_error(n.loc, "Function declaration impossible inside another function");
            },
            [this](LoopNode& n) {
                scopeStack.emplace_back();
                if (n.initField != nullptr)
                    codeSemanticAnalyses(*n.initField);
                if (n.condition != nullptr)
                    codeSemanticAnalyses(*n.condition);
                if (n.body != nullptr)
                    codeSemanticAnalyses(*n.body);
                if (n.EndLoopLine != nullptr)
                    codeSemanticAnalyses(*n.EndLoopLine);
                scopeStack.pop_back();
            }
        }, node);
    }

    SymboleInfo Semantic::resolveVariable(const ASTNode& n) {
        return std::visit(overloads {
            [&](const VariableAccessNode& n) {
                SymboleInfo info{Type{Type::Kind::INT32}, 0};
                bool resolved = false;
                for (auto it = scopeStack.rbegin(); it != scopeStack.rend(); ++it) {
                    const auto found = it->find(n.name);
                    if (found != it->end()) {
                        info = found->second;
                        resolved = true;
                        break;
                    }
                }
                if (!resolved) {
                    const auto global = globalSymbolTable.find(n.name);
                    if (global != globalSymbolTable.end()) {
                        info = global->second;
                        resolved = true;
                    }
                }
                if (!resolved)
                    return info;

                if (n.derefLevel <= info.type.pointerLevel)
                    info.type.pointerLevel -= n.derefLevel;
                else
                    info.type.pointerLevel = 0;
                return info;
            },
            [&](const ArrayAccessNode& n) {
                if (!n.info.name.empty())
                    return n.info;

                SymboleInfo info{Type{Type::Kind::INT32}, 0};
                for (auto it = scopeStack.rbegin(); it != scopeStack.rend(); ++it) {
                    const auto found = it->find(n.name);
                    if (found != it->end())
                        return found->second;
                }
                const auto global = globalSymbolTable.find(n.name);
                if (global != globalSymbolTable.end())
                    return global->second;
                return info;
            },
            [&](const StructAccessNode& n) {
                SymboleInfo base = resolveVariable(*n.firstPart);
                if (base.type.pointerLevel > 0) {
                    print_error(n.loc, "Struct pointer "+type_to_str(base.type)+" must be dereferenced before assigning "+n.fieldName);
                }

                StructTypeInfo& info = globalStructRegistery.at(base.type.name);

                auto& field = *std::find(info.fields.begin(), info.fields.end(), StructField{n.fieldName});

                return SymboleInfo{
                    field.type,
                    0
                };
            },
            [&](const auto& n) {
                print_error(n.loc, "Expression is not assignable");
                return SymboleInfo{Type{Type::Kind::INT32}, 0};
            }
        }, n);
    }

    Type Semantic::type_precision(const ASTNode& node) {
        return std::visit(overloads {
            [this](const IntAST& n) {return n.precision;},
            [this](const FloatAST& n) {return n.precision;},
            [this](const VariableAccessNode& n) {
                Type type = Type{.kind = Type::Kind::INT32};
                for (auto it = scopeStack.rbegin(); it != scopeStack.rend(); ++it) {
                    if (it->contains(n.name)) {
                        type = it->at(n.name).type;
                        break;
                    }
                }
                if (type.kind == Type::Kind::INT32 && type.pointerLevel == 0 &&
                    !n.info.name.empty()) {
                    type = n.info.type;
                }
                if (n.derefLevel <= type.pointerLevel)
                    type.pointerLevel -= n.derefLevel;
                else
                    type.pointerLevel = 0;
                return type;
            },
            [this](const ArrayAccessNode& n) {return n.precision;},
            [this](const BinaryOpNode& n) {return resolve_type(type_precision(*n.left), type_precision(*n.right));},
            [this](const UnaryOpNode& n) {return type_precision(*n.operand);},
            [this](const FuncCallStmtNode& n) {return functions.at(n.name).retType;},
            [this](const readAddrNode& n ) {
                if (n.quantity == 64) return Type{.kind = Type::Kind::UINT64};
                if (n.quantity == 32) return Type{.kind = Type::Kind::UINT32};
                if (n.quantity == 16) return Type{.kind = Type::Kind::UINT32}; // will change
                else return Type{.kind = Type::Kind::UINT32}; // will change
            },
            [this](const EnumAccessNode& n) {
                return globalEnumRegistry[n.enumName+"::"+n.enumMember].backing_type;
            },
            [this](const StructAccessNode& n) {
                Type base = type_precision(*n.firstPart);
                StructTypeInfo info = globalStructRegistery[base.name];
                return std::find(info.fields.begin(), info.fields.end(), StructField{n.fieldName})->type;
            },
            [this](const PromotionNode& n) {
                return n.topromote;
            },
            [this](const auto& n) {print_error(n.loc, "Uh?"); return Type{.kind = Type::Kind::INT32};}
        }, node);
    }

    Type Semantic::resolve_type(const Type left, const Type right) {
        if (left == right) return left;
        if (left.pointerLevel > 0 || right.pointerLevel > 0)
            return left.pointerLevel > 0 ? left : right;
        if (left == Type{.kind = Type::Kind::FLOAT64} || right == Type{.kind = Type::Kind::FLOAT64}) return Type{.kind = Type::Kind::FLOAT64}; 
        if (left == Type{.kind = Type::Kind::FLOAT32} || right == Type{.kind = Type::Kind::FLOAT32}) return Type{.kind = Type::Kind::FLOAT32}; 
        if (left == Type{.kind = Type::Kind::VADDR} || right == Type{.kind = Type::Kind::VADDR}) return Type{.kind = Type::Kind::VADDR};
        if (left == Type{.kind = Type::Kind::PADDR} || right == Type{.kind = Type::Kind::PADDR}) return Type{.kind = Type::Kind::PADDR};
        if (left == Type{.kind = Type::Kind::UINT64} || right == Type{.kind = Type::Kind::UINT64}) return Type{.kind = Type::Kind::UINT64}; 
        if (left == Type{.kind = Type::Kind::INT64} || right == Type{.kind = Type::Kind::INT64}) return Type{.kind = Type::Kind::INT64}; 
        if (left == Type{.kind = Type::Kind::UINT32} || right == Type{.kind = Type::Kind::UINT32}) return Type{.kind = Type::Kind::UINT32}; 
        return Type{.kind = Type::Kind::INT32};
    }

    Type Semantic::tryPromote(const Type currentType, const Type promoteTo) {
        if (currentType == promoteTo)
            return promoteTo;
        if (currentType.pointerLevel > 0 || promoteTo.pointerLevel > 0)
            return currentType;
        if (resolve_type(currentType, promoteTo) == promoteTo)
            return promoteTo;
        int currentSize = static_cast<int>(typeSizeOf(currentType));
        int targetSize = static_cast<int>(typeSizeOf(promoteTo));
        if (currentType.kind == Type::Kind::ENUM) {
            currentSize = static_cast<int>(typeSize[globalEnumRegistry[currentType.name].backing_type.kind]);
        }
        if (promoteTo.kind == Type::Kind::ENUM) {
            targetSize = static_cast<int>(typeSize[globalEnumRegistry[promoteTo.name].backing_type.kind]);
        }
        if (targetSize > currentSize) 
            return promoteTo; 
        if (currentSize == targetSize) 
            return promoteTo;
        return currentType;
    }

    bool Semantic::isLossyConversion(const Type& from, const Type& to) const {
        if (from == to) {
            return false;
        }
        if (from.pointerLevel > 0 || to.pointerLevel > 0) {
            return true;
        }

        Type source = from;
        Type target = to;
        if (source.kind == Type::Kind::ENUM) {
            auto it = globalEnumRegistry.find(source.name);
            if (it == globalEnumRegistry.end()) {
                return false;
            }
            source = it->second.backing_type;
        }
        if (target.kind == Type::Kind::ENUM) {
            auto it = globalEnumRegistry.find(target.name);
            if (it == globalEnumRegistry.end()) {
                return false;
            }
            target = it->second.backing_type;
        }

        auto sourceSize = typeSize.find(source.kind);
        auto targetSize = typeSize.find(target.kind);
        if (sourceSize == typeSize.end() || targetSize == typeSize.end()) {
            return false;
        }

        const int sourceBytes = static_cast<int>(sourceSize->second);
        const int targetBytes = static_cast<int>(targetSize->second);
        if (sourceBytes <= 0 || targetBytes <= 0) {
            return false;
        }

        const bool sourceFloat = source.kind == Type::Kind::FLOAT32 || source.kind == Type::Kind::FLOAT64;
        const bool targetFloat = target.kind == Type::Kind::FLOAT32 || target.kind == Type::Kind::FLOAT64;
        if (sourceFloat != targetFloat) {
            return true;
        }

        if (!sourceFloat) {
            const auto isSigned = [](Type::Kind kind) {
                return kind == Type::Kind::INT8 || kind == Type::Kind::INT16 ||
                       kind == Type::Kind::INT32 || kind == Type::Kind::INT64;
            };
            const auto isUnsigned = [](Type::Kind kind) {
                return kind == Type::Kind::UINT8 || kind == Type::Kind::UINT16 ||
                       kind == Type::Kind::UINT32 || kind == Type::Kind::UINT64;
            };
            if ((isSigned(source.kind) && isUnsigned(target.kind)) ||
                (isUnsigned(source.kind) && isSigned(target.kind))) {
                return true;
            }
        }

        return targetBytes < sourceBytes;
    }

    void Semantic::warnImplicitConversion(const Type& from, const Type& to, const SourceLocation& location) {
        if (!isLossyConversion(from, to)) {
            return;
        }
        print_warning(location, "implicit conversion from " + type_to_str(from) + " to " + type_to_str(to) + " may lose information");
    }

    void Semantic::print_error(const SourceLocation& location, const std::string& msg) {
        if (diagnostics != nullptr) {
            diagnostics->error(location, msg);
        } else {
            std::cerr << "Error : " << msg << " (" << location.line << ":" << location.column << ")" << std::endl;
        }
        ++errorNumber;
    }

    void Semantic::print_warning(const SourceLocation& location, const std::string& msg) {
        if (diagnostics != nullptr) {
            diagnostics->warning(location, msg);
        } else {
            std::cerr << "Warning : " << msg << " (" << location.line << ":" << location.column << ")" << std::endl;
        }
        ++warningNumber;
    }
}
