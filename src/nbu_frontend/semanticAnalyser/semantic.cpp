#include "semantic.h"
#include "diagnostics.h"
#include "type.h"
#include "lexer.h"
#include "parser.h"
#include <algorithm>
#include <cstddef>
#include <ranges>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#include <iostream>
#include <string>

namespace {
template<class... Ts> struct Overloads : Ts... { using Ts::operator()...; }; // NOLINT(misc-multiple-inheritance)
template<class... Ts> Overloads(Ts...) -> Overloads<Ts...>;
} // namespace

namespace nbuFrontend {
    namespace {
    auto getCompOp() -> const std::unordered_set<TokenType>& {
        static const std::unordered_set<TokenType> KCompOp = {
            TokenType::EQUALEQUAL,
            TokenType::MT,
            TokenType::MTE,
            TokenType::LT,
            TokenType::LTE,
            TokenType::DIFFERENT,
        };
        return KCompOp;
    }
    } // namespace

    Semantic::Semantic(std::vector<ASTNode>& Nodes) : nodes{Nodes}, currentFunc() {}
    Semantic::Semantic(std::vector<ASTNode>& Nodes, DiagnosticEngine& Diagnostics) : nodes{Nodes}, currentFunc(), diagnostics{&Diagnostics} {}

    auto Semantic::getNodes() -> std::vector<ASTNode>& {
        return nodes;
    }

    bool Semantic::isIntegerKind(Type::Kind Kind) {
        switch (Kind) {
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

    bool Semantic::isFloatKind(Type::Kind Kind) {
        return Kind == Type::Kind::FLOAT32 || Kind == Type::Kind::FLOAT64;
    }

    auto Semantic::isNumericType(const Type& Type) const -> bool { // NOLINT(readability-convert-member-functions-to-static)
        return Type.pointerLevel == 0 &&
               (isIntegerKind(Type.kind) || isFloatKind(Type.kind));
    }

    auto Semantic::sizeAndAlignment(const Type& Type) const -> std::pair<size_t, size_t> {
        if (Type.pointerLevel > 0) {
            return {8, 8};
        }
        if (Type.kind == Type::Kind::VOID) {
            return {0, 1};
        }
        if (Type.kind == Type::Kind::STRUCT) {
            const auto Found = globalStructRegistery.find(Type.name);
            if (Found != globalStructRegistery.end()) {
                return {Found->second.size, Found->second.alignment};
            }
            return {0, 1};
        }
        if (Type.kind == Type::Kind::ENUM) {
            const auto Found = globalEnumRegistry.find(Type.name);
            if (Found != globalEnumRegistry.end()) {
                const size_t Size = TypeSize.at(Found->second.backing_type.kind);
                return {Size, Size == 0 ? 1 : Size};
            }
            return {0, 1};
        }
        const size_t Size = TypeSize.at(Type.kind);
        return {Size, Size == 0 ? 1 : Size};
    }

    void Semantic::applyExpectedType(ASTNode& Node, const Type& Expected) {
        std::visit(Overloads {
            [&](IntAST& N) -> void {
                if (Expected.pointerLevel > 0) {
                    if (N.value == 0) {
                        N.precision = Expected;
}
                }
                else if (isIntegerKind(Expected.kind)) {
                    N.precision = Expected;
                }
            },
            [&](FloatAST& N) -> void {
                if (Expected.pointerLevel == 0 && isFloatKind(Expected.kind)) {
                    N.precision = Expected;
}
            },
            [&](BinaryOpNode& N) -> void {
                if (getCompOp().contains(N.op) || !isNumericType(Expected)) {
                    return;
}
                applyExpectedType(*N.left, Expected);
                applyExpectedType(*N.right, Expected);
                N.precision = resolve_type(type_precision(*N.left), type_precision(*N.right));
            },
            [&](UnaryOpNode& N) -> void {
                if (N.op != TokenType::MINUS || !isNumericType(Expected)) {
                    return;
}
                applyExpectedType(*N.operand, Expected);
                N.precision = type_precision(*N.operand);
            },
            [&](auto&) -> auto {},
        }, Node);
    }

    auto Semantic::semanticAnalyses() -> std::pair<int, int> {
        for (ASTNode& Node : nodes) {
            std::visit(Overloads {
                [this](FuncStmtNode& N) -> void {
                    currentFunc = FunctionInfo{.name = N.name, .retType = N.retType, .id = functionCounter++};
                    for (ASTNode*& ParameterNode : N.parameters) {
                        std::visit(Overloads {
                            [this](VariableDeclareNode& N) -> void {
                                currentFunc.paramType.emplace_back(N.type);
                            },
                            [this](auto& N) -> auto {print_error(N.loc, "only variable declaration can be done in the function declaration"); },
                        },*ParameterNode);
                    }
                    functions.emplace(currentFunc.name, currentFunc);      
                    N.id = currentFunc.id;   
                },
                [this](auto& N) -> auto {},
            }, Node);
        }

        for (ASTNode& Node : nodes) {
            std::visit(Overloads {
                [this](VariableDeclareNode& N) -> void {
                    auto [ElementSize, Alignment] = sizeAndAlignment(N.type);
                    const size_t Size = N.length > 0 ? ElementSize * N.length : ElementSize;
                    SymboleInfo Info{.type = N.type, .stackOffset = 0, .name = N.name, .isGlobal = true, .size = Size, .length = N.length};
                    globalSymbolTable.emplace(N.name, Info);
                    N.vInfo = std::move(Info);
                    if (N.info != nullptr) {
                        codeSemanticAnalyses(*N.info);
                        applyExpectedType(*N.info, N.type);
                        Type const RetType = type_precision(*N.info);
                        if (RetType != N.type) {
                            Type const Promote = tryPromote(RetType, N.type);
                            if (Promote == RetType) {
                                print_error(N.loc, "The variable is a "+N.type+" but tried to declare it a "+Promote);
                            } else {
                                warnImplicitConversion(RetType, N.type, locationOf(*N.info));
                            }
                            N.info = Arena.allocate<ASTNode>(PromotionNode{.topromote = Promote, .was = RetType, .info = N.info, .loc = locationOf(*N.info)});
                        }
                    }
                },
                [this](FuncStmtNode& N) -> void {
                    currentFunc = functions[N.name];
                    scopeStack.emplace_back();
                    offset = 0;
                    for (ASTNode*& ParameterNode : N.parameters) {
                        std::visit(Overloads {
                            [&](VariableDeclareNode& Param) -> void {
                                if (Param.type.kind == Type::Kind::ENUM && Param.type.pointerLevel == 0) {
                                    Param.type = globalEnumRegistry[Param.type.name].backing_type;
}
                                auto [ElementSize, Alignment] = sizeAndAlignment(Param.type);
                                const size_t Size = Param.length > 0 ? ElementSize * Param.length : ElementSize;
                                offset = (offset + Alignment - 1) & ~(Alignment - 1);
                                Param.vInfo = SymboleInfo{.type=Param.type, .stackOffset=offset, .name=Param.name, .isGlobal=false, .size=Size, .length=Param.length};
                                scopeStack.back().emplace(Param.name, Param.vInfo);
                                offset += Size;
                                if (Param.info != nullptr) {
                                    codeSemanticAnalyses(*Param.info);
                                    applyExpectedType(*Param.info, Param.type);
                                    Type const RetType = type_precision(*Param.info);
                                    if (RetType != Param.type) {
                                        Type const Promote = tryPromote(RetType, Param.type);
                                        if (Promote == RetType) {
                                            print_error(Param.loc, "The variable is a "+Param.type+" but tryed to declare it a "+Promote);
                                        } else {
                                            warnImplicitConversion(RetType, Param.type, locationOf(*Param.info));
                                        }
                                        Param.info = Arena.allocate<ASTNode>(PromotionNode{.topromote = Promote, .was = RetType, .info = Param.info, .loc = locationOf(*Param.info)});
                                    }
                                }
                            },
                            [&](auto& N) -> auto {print_error(N.loc, "only variable declaration can be done in the function declaration"); },
                        },*ParameterNode);
                    }
                    if (N.code != nullptr) {
                        codeSemanticAnalyses(*N.code);
                        bool const Hasreturn = hasReturn(*N.code);
                        if (N.retType != TypeTable["void"] && !Hasreturn) {
                            print_error(N.loc, "Function supposed to return a "+N.retType+" but doesn't return anything");
                        }
                    }
                    scopeStack.pop_back();
                    offset = 0;
                },
                [this](const EnumDeclNode& N) -> void {
                    size_t MaxValue = 0;
                    for (const auto& Member : N.members) {
                        if (std::cmp_greater(Member.second, MaxValue)) {
                            MaxValue = Member.second;
                        }
                    }
                    globalEnumRegistry.emplace(N.name, EnumVariantInfo{.backing_type = MaxValue > 255 ? Type{.kind=Type::Kind::UINT16} : Type{.kind=Type::Kind::UINT8}});
                    for (const auto&[Member,Value] : N.members) {
                        globalEnumRegistry.emplace(N.name+"::"+Member, EnumVariantInfo{.raw_value=Value, .backing_type=MaxValue > 255 ? Type{.kind=Type::Kind::UINT16} : Type{.kind=Type::Kind::UINT8}});
                    }
                },
                [this](const StructDeclNode& N) -> void {
                    StructTypeInfo Info;
                    for (const auto& [Name, Type] : N.fields) {
                        Info.fields.emplace_back(Name, Type);
                    }
                    structSize(Info);
                    globalStructRegistery.emplace(N.structName, Info);
                },
                [this](const auto& N) -> auto {
                    print_error(N.loc, "only variables and function declare at file root"); // fall back incase the parser didn't already took care of it
                },
            }, Node);
        }

        return {errorNumber, warningNumber};
    }

    void Semantic::structSize(StructTypeInfo& Info) {
        size_t Ret = 0;
        size_t MaxAlignment = 1;
        for (auto& Field : Info.fields) {
            auto [Size, Alignment] = sizeAndAlignment(Field.type);
            MaxAlignment = std::max(MaxAlignment, Alignment);
            
            Ret = (Ret + Alignment - 1) & ~(Alignment - 1);
            Field.offset = Ret;
            Ret += Size;
        }

        Ret = (Ret + MaxAlignment - 1) & ~(MaxAlignment - 1);
        Info.alignment = MaxAlignment;
        Info.size = Ret;
    }
    
    auto Semantic::hasReturn(const ASTNode& N) -> bool {
        return std::visit(Overloads{
            [this](const ReturnStmtNode&) -> bool {
                return true;
            },
            [this](const BlockStmtNode& N) -> bool {
                return std::ranges::any_of(N.codes, [this](const auto& Node) {
                    return hasReturn(*Node);
                });
            },
            [this](const IfStmtNode& N) -> bool {
                return hasReturn(*N.ifNode) && (N.elseNode != nullptr && hasReturn(*N.elseNode));
            },
            [this](const auto&) -> auto {
                return false;
            },
        },N);
    }

    void Semantic::codeSemanticAnalyses(ASTNode& Node) {
        std::visit(Overloads {
            [this](IntAST& N) -> void {},
            [this](FloatAST& N) -> void {},
            [this](ReturnStmtNode& N) -> void {
                codeSemanticAnalyses(*N.expression);
                applyExpectedType(*N.expression, currentFunc.retType);
                Type const RetVal = type_precision(*N.expression);
                if (RetVal != currentFunc.retType) {
                    Type const Promoted = tryPromote(RetVal, currentFunc.retType);
                    if (Promoted == RetVal) {
                        print_error(N.loc, "function returned a different type from the announced value, returns : "+Promoted+" instead of a "+currentFunc.retType);
                    } else {
                        warnImplicitConversion(RetVal, currentFunc.retType, locationOf(*N.expression));
                    }
                    PromotionNode Node{.topromote = Promoted, .was = RetVal, .info = N.expression, .loc = locationOf(*N.expression)};
                    N.expression = Arena.allocate<ASTNode>(Node);
                }
            },
            [this](BinaryOpNode& N) -> void {
                codeSemanticAnalyses(*N.left);
                codeSemanticAnalyses(*N.right);
                if (getCompOp().contains(N.op)) {
                    Type const Left = type_precision(*N.left);
                    Type const Right = type_precision(*N.right);
                    if (Left != Right) {
                        Type Promote = tryPromote(Left,Right);
                        if (Promote != Right) {
                            Promote = tryPromote(Right, Left);
                            if (Promote != Left) {
                                print_error(N.loc, "Can't compare a "+Left+" to a "+Right);
                            }
                            N.right = Arena.allocate<ASTNode>(PromotionNode{.topromote = Promote, .was = Right, .info = N.right, .loc = locationOf(*N.right)});
                        }
                        N.left = Arena.allocate<ASTNode>(PromotionNode{.topromote = Promote, .was = Left, .info = N.left, .loc = locationOf(*N.left)});
                    }
                }
                else {
                    Type const L = type_precision(*N.left);
                    Type const R = type_precision(*N.right);
                    N.precision = resolve_type(L, R);
                }
            },
            [this](VariableDeclareNode& N) -> void {
                if (scopeStack.back().contains(N.name)) {
                    print_error(N.loc, "Variable "+N.name+" was already declared somewhere else");
                }
                if (N.type.kind == Type::Kind::ENUM && N.type.pointerLevel == 0) {
                    N.type = globalEnumRegistry[N.type.name].backing_type;
}
                auto [ElementSize, Alignment] = sizeAndAlignment(N.type);
                const size_t Size = N.length > 0 ? ElementSize * N.length : ElementSize;
                offset = (offset + Alignment - 1) & ~(Alignment - 1);
                scopeStack.back().emplace(N.name, SymboleInfo{.type = N.type, .stackOffset = offset, .name = N.name, .isGlobal = false, .size = Size, .length = N.length});
                offset += Size;
                N.vInfo = scopeStack.back()[N.name];
                if (N.info != nullptr) {
                    codeSemanticAnalyses(*N.info);
                    applyExpectedType(*N.info, N.type);
                    Type const RetType = type_precision(*N.info);
                    if (RetType != N.type) {
                        Type const Promote = tryPromote(RetType, N.type);
                        if (Promote == RetType) {
                            print_error(N.loc, "The variable is a "+N.type+" but tried to declare it a "+Promote);
                        } else {
                            warnImplicitConversion(RetType, N.type, locationOf(*N.info));
                        }
                        N.info = Arena.allocate<ASTNode>(PromotionNode{.topromote = Promote, .was = RetType, .info = N.info, .loc = locationOf(*N.info)});
                    }
                }
            },
            [this](VariableAccessNode& N) -> void {
                SymboleInfo Found{.type=Type{.kind = Type::Kind::INT32}, .stackOffset=0};
                bool Resolved = false;
                for (const auto & It : std::views::reverse(scopeStack)) {
                    const auto Scoped = It.find(N.name);
                    if (Scoped != It.end()) {
                        Found = Scoped->second;
                        Resolved = true;
                        break;
                    }
                }
                if (!Resolved) {
                    const auto Global = globalSymbolTable.find(N.name);
                    if (Global != globalSymbolTable.end()) {
                        Found = Global->second;
                        Resolved = true;
                    }
                }
                if (!Resolved) {
                    print_error(N.loc, "Variable "+N.name+" not declared inside this scope");
}

                N.info = Found;
                N.precision = Found.type;
                if (N.derefLevel > N.precision.pointerLevel) {
                    print_error(N.loc, "Cannot dereference "+type_to_str(Found.type)+" "+std::to_string(N.derefLevel)+" time(s)");
                    N.precision.pointerLevel = 0;
                }
                else {
                    N.precision.pointerLevel -= N.derefLevel;
                }
            },
            [this](ArrayAccessNode& N) -> void {
                SymboleInfo Found{.type=Type{.kind = Type::Kind::INT32}, .stackOffset=0};
                bool Resolved = false;
                for (const auto & It : std::views::reverse(scopeStack)) {
                    const auto Scoped = It.find(N.name);
                    if (Scoped != It.end()) {
                        Found = Scoped->second;
                        Resolved = true;
                        break;
                    }
                }
                if (!Resolved) {
                    const auto Global = globalSymbolTable.find(N.name);
                    if (Global != globalSymbolTable.end()) {
                        Found = Global->second;
                        Resolved = true;
                    }
                }
                if (!Resolved) {
                    print_error(N.loc, "Variable "+N.name+" not declared inside this scope");
}

                N.info = Found;
                N.precision = Found.type;
                if (Found.length == 0) {
                    print_error(N.loc, "Variable "+N.name+" is not an array");
}

                codeSemanticAnalyses(*N.index);
                Type const IndexType = type_precision(*N.index);
                if (IndexType.pointerLevel > 0 || !isIntegerKind(IndexType.kind)) {
                    print_error(locationOf(*N.index), "Array index must be an integer");
}
            },
            [this](UnaryOpNode& N) -> void {
                codeSemanticAnalyses(*N.operand);
                if (N.op == TokenType::EXCLAMATION) {
                    Type const TypePrecision = type_precision(*N.operand);
                    if (type_precision(*N.operand) != Type{.kind = Type::Kind::INT32}) {
                        Type const Promote = tryPromote(TypePrecision, Type{.kind = Type::Kind::INT32});
                        if (Promote == TypePrecision) {
                            print_error(N.loc, "Can't use a ! other then for boolean expression");
}
                        N.operand = Arena.allocate<ASTNode>(PromotionNode{.topromote = Promote, .was = TypePrecision, .info = N.operand, .loc = locationOf(*N.operand)});
                    }
                }
                else { {
                    N.precision = type_precision(*N.operand);
}
}
            },
            [this](IfStmtNode& N) -> void {
                codeSemanticAnalyses(*N.condition);
                Type const CondType = type_precision(*N.condition);
                if (CondType != Type{.kind = Type::Kind::INT32}) {
                    Type const Promote = tryPromote(CondType, Type{.kind = Type::Kind::INT32});
                    if (Promote == CondType) {
                        print_error(N.loc, "The value of the condition must be a boolean not a "+CondType);
                    }
                    N.condition = Arena.allocate<ASTNode>(PromotionNode{.topromote = Promote, .was = CondType, .info = N.condition, .loc = locationOf(*N.condition)});
                }
                scopeStack.emplace_back();
                codeSemanticAnalyses(*N.ifNode);
                scopeStack.pop_back();
                if (N.elseNode != nullptr) {
                    scopeStack.emplace_back();
                    codeSemanticAnalyses(*N.elseNode);
                    scopeStack.pop_back();
                }
            },
            [this](BlockStmtNode& N) -> void {
                scopeStack.emplace_back();
                for (ASTNode*& BlockNode : N.codes) {
                    codeSemanticAnalyses(*BlockNode);
                }
                scopeStack.pop_back();
            },
            [this](FuncCallStmtNode& N) -> void {
                if (!functions.contains(N.name)) {
                    print_error(N.loc, "Function "+N.name+" unknown");
                }
                FunctionInfo Func = functions[N.name];
                if (N.callParameters.size() != Func.paramType.size()) {
                    print_error(N.loc, "The function "+Func.name+" only take "+std::to_string(Func.paramType.size())+" arguments but "+std::to_string(N.callParameters.size())+" where given");
                }
                N.retType = Func.retType;
                for (unsigned int I = 0; I < Func.paramType.size() && I < N.callParameters.size(); ++I) {
                    codeSemanticAnalyses(*N.callParameters[I]);
                    Type const& Type = Func.paramType[I];
                    applyExpectedType(*N.callParameters[I], Type);
                    const ASTNode* Param = N.callParameters[I];
                    const struct Type ParamType = type_precision(*Param);
                    if (Type != ParamType) {
                        const struct Type Promote = tryPromote(Type, ParamType);
                        if (Promote == ParamType) {
                            print_error(locationOf(*Param), "Expected argument type "+Type+" but received a "+Promote+" for parameter "+std::to_string(I));
                        } else {
                            warnImplicitConversion(ParamType, Type, locationOf(*Param));
                        }
                        N.callParameters[I] = Arena.allocate<ASTNode>(PromotionNode{.topromote = Promote, .was = ParamType, .info = N.callParameters[I], .loc = locationOf(*N.callParameters[I])});
                    } 
                }
                N.id = Func.id;
            },
            [this](VariableModNode& N) -> void {
                codeSemanticAnalyses(*N.variable);
                SymboleInfo const Var = resolveVariable(*N.variable);
                codeSemanticAnalyses(*N.info);
                applyExpectedType(*N.info, Var.type);
                Type const RetType = type_precision(*N.info);
                if (RetType != Var.type) {
                    Type const Promote = tryPromote(RetType, Var.type);
                    if (Promote == RetType) {
                        print_error(N.loc, "The variable is a "+Var.type+" but tryed to asigne a "+Promote+" to it");
                    } else {
                        warnImplicitConversion(RetType, Var.type, locationOf(*N.info));
                    }
                    N.info = Arena.allocate<ASTNode>(PromotionNode{.topromote = Promote, .was = RetType, .info = N.info, .loc = locationOf(*N.info)});
                }
                N.precision = Var.type;
            },
            [this](readAddrNode& N) -> void {
                codeSemanticAnalyses(*N.addr);
                Type const AddrType = type_precision(*N.addr);
                if (AddrType != Type{.kind = Type::Kind::VADDR} && AddrType != Type{.kind = Type::Kind::PADDR}) {
                    print_error(N.loc, "The read function can only take an addresse and not a "+AddrType);
                }
            },
            [this](writeAddrNode& N) -> void {
                codeSemanticAnalyses(*N.addr);
                codeSemanticAnalyses(*N.value);
                Type const AddrType = type_precision(*N.addr);
                if (AddrType != Type{.kind = Type::Kind::VADDR} && AddrType != Type{.kind = Type::Kind::PADDR}) {
                    print_error(N.loc, "The read function can only take an addresse and not a "+AddrType);
                }
            },
            [this](EnumAccessNode& N) -> void {
                std::string const Name = N.enumName+"::"+N.enumMember;
                if (!globalEnumRegistry.contains(Name)) {
                    print_error(N.loc, "unknown enum member "+Name);
                }
            },
            [this](StructAccessNode& N) -> void {
                codeSemanticAnalyses(*N.firstPart);
                Type const Base = type_precision(*N.firstPart);
                if (Base.pointerLevel > 0) {
                    print_error(N.loc, "Struct pointer "+type_to_str(Base)+" must be dereferenced before accessing "+N.fieldName);
                }
                N.baseType = Base;
                const StructTypeInfo& Info = globalStructRegistery[Base.name];
                auto const It = std::ranges::find(
                    Info.fields,
                    StructField{.name=N.fieldName}
                );
                if (It == Info.fields.end()) {
                    print_error(N.loc, "Struct "+Base.name+" doesn't have "+N.fieldName+" as a field");
                }
                N.info = *It;
                N.finalType = It->type;
            },
            [this](StructDeclNode& N) -> void {
                print_error(N.loc, "Can't declare an enum inside a function"); // will maybe be changed later though probably not
            },
            [this](EnumDeclNode& N) -> void {
                print_error(N.loc, "Can't declare an enum inside a function"); // will maybe be changed later though probably not
            },
            [this](asmNode& N) -> void {
                std::unordered_set<std::string> const ClobberSet(N.clobbers.begin(), N.clobbers.end());
                std::unordered_set<std::string> WarnedRegs;
                std::unordered_set<std::string> ErroredRegs;

                auto const IsSpecialReg = [](const std::string& R) -> bool {
                    static const std::unordered_set<std::string> KSpecial = {
                        "cr0","cr2","cr3","cr4","cr8",
                        "dr0","dr1","dr2","dr3","dr6","dr7",
                        "gdtr","idtr","ldtr","tr","rflags","eflags","flags",
                        "cs","ds","es","fs","gs","ss",
                    };
                    return KSpecial.contains(R);
                };

                for (auto& Inst : N.instructions) {
                    for (auto&[Kind, Text, VarName, VarInfo] : Inst.operands) {
                        if (Kind == AsmOperand::Kind::Var) {
                            bool Found = false;
                            for (auto & It : std::views::reverse(scopeStack)) {
                                if (It.contains(VarName)) {
                                    VarInfo = It.at(VarName);
                                    Found = true;
                                    break;
                                }
                            }
                            if (!Found && globalSymbolTable.contains(VarName)) {
                                VarInfo = globalSymbolTable.at(VarName);
                                Found = true;
                            }
                            if (!Found) {
                                print_error(N.loc, "Variable " + VarName + " not declared inside this scope");
                            } else {
                                bool Already = false;
                                for (const auto& [Name, _] : N.usedVars) {
                                    if (Name == VarName) { Already = true; break; }
                                }
                                if (!Already) {
                                    N.usedVars.emplace_back(VarName, VarInfo);
                                }
                            }
                        } else if ((Kind == AsmOperand::Kind::Reg) && (!ClobberSet.contains(Text)))
                            {
                                if (IsSpecialReg(Text)) {
                                    if (ErroredRegs.insert(Text).second) {
                                        print_error(N.loc, "Special/control register '" + Text + "' used in asm block must be listed in clobber list (...)");
                                    }
                                } else {
                                    if (WarnedRegs.insert(Text).second) {
                                        print_warning(N.loc, "Register '" + Text + "' used in asm block is not listed in clobber list (...)");
                                    }
                                }
                            }
                        
                    }
                }
            },
            [this](PromotionNode& N) -> void {
                codeSemanticAnalyses(*N.info);
            },
            [this](FuncStmtNode& N) -> void {
                print_error(N.loc, "Function declaration impossible inside another function");
            },
            [this](LoopNode& N) -> void {
                scopeStack.emplace_back();
                if (N.initField != nullptr) {
                    codeSemanticAnalyses(*N.initField);
}
                if (N.condition != nullptr) {
                    codeSemanticAnalyses(*N.condition);
}
                if (N.body != nullptr) {
                    codeSemanticAnalyses(*N.body);
}
                if (N.EndLoopLine != nullptr) {
                    codeSemanticAnalyses(*N.EndLoopLine);
}
                scopeStack.pop_back();
            },
        }, Node);
    }

    auto Semantic::resolveVariable(const ASTNode& N) -> SymboleInfo {
        return std::visit(Overloads {
            [&](const VariableAccessNode& N) -> SymboleInfo {
                SymboleInfo Info{.type=Type{.kind=Type::Kind::INT32}, .stackOffset=0};
                bool Resolved = false;
                for (auto & It : std::views::reverse(scopeStack)) {
                    const auto Found = It.find(N.name);
                    if (Found != It.end()) {
                        Info = Found->second;
                        Resolved = true;
                        break;
                    }
                }
                if (!Resolved) {
                    const auto Global = globalSymbolTable.find(N.name);
                    if (Global != globalSymbolTable.end()) {
                        Info = Global->second;
                        Resolved = true;
                    }
                }
                if (!Resolved) {
                    return Info;
}

                if (N.derefLevel <= Info.type.pointerLevel) {
                    Info.type.pointerLevel -= N.derefLevel;
                } else {
                    Info.type.pointerLevel = 0;
}
                return Info;
            },
            [&](const ArrayAccessNode& N) -> SymboleInfo {
                if (!N.info.name.empty()) {
                    return N.info;
}

                SymboleInfo Info{.type=Type{.kind=Type::Kind::INT32}, .stackOffset=0};
                for (auto & It : std::views::reverse(scopeStack)) {
                    const auto Found = It.find(N.name);
                    if (Found != It.end()) {
                        return Found->second;
}
                }
                const auto Global = globalSymbolTable.find(N.name);
                if (Global != globalSymbolTable.end()) {
                    return Global->second;
}
                return Info;
            },
            [&](const StructAccessNode& N) -> SymboleInfo {
                SymboleInfo const Base = resolveVariable(*N.firstPart);
                if (Base.type.pointerLevel > 0) {
                    print_error(N.loc, "Struct pointer "+type_to_str(Base.type)+" must be dereferenced before assigning "+N.fieldName);
                }

                StructTypeInfo& Info = globalStructRegistery.at(Base.type.name);

                auto const& Field = *std::ranges::find(Info.fields, StructField{.name=N.fieldName});

                return SymboleInfo{
                    .type=Field.type,
                    .stackOffset=0,
                };
            },
            [&](const auto& N) -> auto {
                print_error(N.loc, "Expression is not assignable");
                return SymboleInfo{.type=Type{.kind=Type::Kind::INT32}, .stackOffset=0};
            },
        }, N);
    }

    auto Semantic::type_precision(const ASTNode& Node) -> Type {
        return std::visit(Overloads {
            [this](const IntAST& N) -> Type {return N.precision;},
            [this](const FloatAST& N) -> Type {return N.precision;},
            [this](const VariableAccessNode& N) -> Type {
                Type VarType = Type{.kind = Type::Kind::INT32};
                for (auto & Map : std::views::reverse(scopeStack)) {
                    if (Map.contains(N.name)) {
                        VarType = Map.at(N.name).type;
                        break;
                    }
                }
                if (VarType.kind == Type::Kind::INT32 && VarType.pointerLevel == 0 &&
                    !N.info.name.empty()) {
                    VarType = N.info.type;
                }
                if (N.derefLevel <= VarType.pointerLevel) {
                    VarType.pointerLevel -= N.derefLevel;
                } else {
                    VarType.pointerLevel = 0;
}
                return VarType;
            },
            [this](const ArrayAccessNode& N) -> Type {return N.precision;},
            [this](const BinaryOpNode& N) -> Type {return resolve_type(type_precision(*N.left), type_precision(*N.right));},
            [this](const UnaryOpNode& N) -> Type {return type_precision(*N.operand);},
            [this](const FuncCallStmtNode& N) -> Type {return functions.at(N.name).retType;},
            [this](const readAddrNode& N ) -> Type {
                if (N.quantity == 64) { return Type{.kind = Type::Kind::UINT64};
}
                if (N.quantity == 32) { return Type{.kind = Type::Kind::UINT32};
}
                if (N.quantity == 16) { return Type{.kind = Type::Kind::UINT32}; // will change
                } return Type{.kind = Type::Kind::UINT32}; // will change
            },
            [this](const EnumAccessNode& N) -> Type {
                return globalEnumRegistry[N.enumName+"::"+N.enumMember].backing_type;
            },
            [this](const StructAccessNode& N) -> Type {
                Type const Base = type_precision(*N.firstPart);
                StructTypeInfo Info = globalStructRegistery[Base.name];
                return std::ranges::find(Info.fields, StructField{.name=N.fieldName})->type;
            },
            [this](const PromotionNode& N) -> Type {
                return N.topromote;
            },
            [this](const auto& N) -> auto {print_error(N.loc, "Uh?"); return Type{.kind = Type::Kind::INT32};},
        }, Node);
    }

    auto Semantic::resolve_type(const Type& Left, const Type& Right) -> Type {
        if (Left == Right) { return Left;
}
        if (Left.pointerLevel > 0 || Right.pointerLevel > 0) {
            return Left.pointerLevel > 0 ? Left : Right;
}
        if (Left == Type{.kind = Type::Kind::FLOAT64} || Right == Type{.kind = Type::Kind::FLOAT64}) { return Type{.kind = Type::Kind::FLOAT64}; 
}
        if (Left == Type{.kind = Type::Kind::FLOAT32} || Right == Type{.kind = Type::Kind::FLOAT32}) { return Type{.kind = Type::Kind::FLOAT32}; 
}
        if (Left == Type{.kind = Type::Kind::VADDR} || Right == Type{.kind = Type::Kind::VADDR}) { return Type{.kind = Type::Kind::VADDR};
}
        if (Left == Type{.kind = Type::Kind::PADDR} || Right == Type{.kind = Type::Kind::PADDR}) { return Type{.kind = Type::Kind::PADDR};
}
        if (Left == Type{.kind = Type::Kind::UINT64} || Right == Type{.kind = Type::Kind::UINT64}) { return Type{.kind = Type::Kind::UINT64}; 
}
        if (Left == Type{.kind = Type::Kind::INT64} || Right == Type{.kind = Type::Kind::INT64}) { return Type{.kind = Type::Kind::INT64}; 
}
        if (Left == Type{.kind = Type::Kind::UINT32} || Right == Type{.kind = Type::Kind::UINT32}) { return Type{.kind = Type::Kind::UINT32}; 
}
        return Type{.kind = Type::Kind::INT32};
    }

    auto Semantic::tryPromote(const Type& CurrentType, const Type& PromoteTo) -> Type {
        if (CurrentType == PromoteTo) {
            return PromoteTo;
}
        if (CurrentType.pointerLevel > 0 || PromoteTo.pointerLevel > 0) {
            return CurrentType;
}
        if (resolve_type(CurrentType, PromoteTo) == PromoteTo) {
            return PromoteTo;
}
        int CurrentSize = static_cast<int>(typeSizeOf(CurrentType));
        int TargetSize = static_cast<int>(typeSizeOf(PromoteTo));
        if (CurrentType.kind == Type::Kind::ENUM) {
            CurrentSize = static_cast<int>(TypeSize.at(globalEnumRegistry[CurrentType.name].backing_type.kind));
        }
        if (PromoteTo.kind == Type::Kind::ENUM) {
            TargetSize = static_cast<int>(TypeSize.at(globalEnumRegistry[PromoteTo.name].backing_type.kind));
        }
        if (TargetSize > CurrentSize) { 
            return PromoteTo; 
}
        if (CurrentSize == TargetSize) { 
            return PromoteTo;
}
        return CurrentType;
    }

    auto Semantic::isLossyConversion(const Type& From, const Type& To) const -> bool {
        if (From == To) {
            return false;
        }
        if (From.pointerLevel > 0 || To.pointerLevel > 0) {
            return true;
        }

        Type Source = From;
        Type Target = To;
        if (Source.kind == Type::Kind::ENUM) {
            auto const It = globalEnumRegistry.find(Source.name);
            if (It == globalEnumRegistry.end()) {
                return false;
            }
            Source = It->second.backing_type;
        }
        if (Target.kind == Type::Kind::ENUM) {
            auto const It = globalEnumRegistry.find(Target.name);
            if (It == globalEnumRegistry.end()) {
                return false;
            }
            Target = It->second.backing_type;
        }

        auto const SourceSize = TypeSize.find(Source.kind);
        auto const TargetSize = TypeSize.find(Target.kind);
        if (SourceSize == TypeSize.end() || TargetSize == TypeSize.end()) {
            return false;
        }

        const int SourceBytes = static_cast<int>(SourceSize->second);
        const int TargetBytes = static_cast<int>(TargetSize->second);
        if (SourceBytes <= 0 || TargetBytes <= 0) {
            return false;
        }

        const bool SourceFloat = Source.kind == Type::Kind::FLOAT32 || Source.kind == Type::Kind::FLOAT64;
        const bool TargetFloat = Target.kind == Type::Kind::FLOAT32 || Target.kind == Type::Kind::FLOAT64;
        if (SourceFloat != TargetFloat) {
            return true;
        }

        if (!SourceFloat) {
            const auto IsSigned = [](Type::Kind Kind) -> bool {
                return Kind == Type::Kind::INT8 || Kind == Type::Kind::INT16 ||
                       Kind == Type::Kind::INT32 || Kind == Type::Kind::INT64;
            };
            const auto IsUnsigned = [](Type::Kind Kind) -> bool {
                return Kind == Type::Kind::UINT8 || Kind == Type::Kind::UINT16 ||
                       Kind == Type::Kind::UINT32 || Kind == Type::Kind::UINT64;
            };
            if ((IsSigned(Source.kind) && IsUnsigned(Target.kind)) ||
                (IsUnsigned(Source.kind) && IsSigned(Target.kind))) {
                return true;
            }
        }

        return TargetBytes < SourceBytes;
    }

    void Semantic::warnImplicitConversion(const Type& From, const Type& To, const SourceLocation& Location) {
        if (!isLossyConversion(From, To)) {
            return;
        }
        print_warning(Location, "implicit conversion from " + type_to_str(From) + " to " + type_to_str(To) + " may lose information");
    }

    void Semantic::print_error(const SourceLocation& Location, const std::string& Msg) {
        if (diagnostics != nullptr) {
            diagnostics->error(Location, Msg);
        } else {
            std::cerr << "Error : " << Msg << " (" << Location.line << ":" << Location.column << ")" << '\n';
        }
        ++errorNumber;
    }

    void Semantic::print_warning(const SourceLocation& Location, const std::string& Msg) {
        if (diagnostics != nullptr) {
            diagnostics->warning(Location, Msg);
        } else {
            std::cerr << "Warning : " << Msg << " (" << Location.line << ":" << Location.column << ")" << '\n';
        }
        ++warningNumber;
    }
}
