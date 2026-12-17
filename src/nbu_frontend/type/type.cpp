#include "type.h"
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nbuFrontend {
    ArenaAllocator arena(static_cast<size_t>(4*1024*1204));

    
    std::unordered_map<std::string, Type> typeTable {
        {"int32", Type{.kind=Type::Kind::INT32}},
        {"uint32", Type{.kind=Type::Kind::UINT32}},
        {"int64", Type{.kind=Type::Kind::INT64}},
        {"uint64", Type{.kind=Type::Kind::UINT64}},
        {"int16", Type{.kind=Type::Kind::INT16}},
        {"uint16", Type{.kind=Type::Kind::UINT16}},
        {"int8", Type{.kind=Type::Kind::INT8}},
        {"uint8", Type{.kind=Type::Kind::UINT8}},
        {"float32", Type{.kind=Type::Kind::FLOAT32}},
        {"float64", Type{.kind=Type::Kind::FLOAT64}},
        {"vaddr", Type{.kind=Type::Kind::VADDR}},
        {"paddr", Type{.kind=Type::Kind::PADDR}},
        {"void", Type{.kind=Type::Kind::VOID}},
    };

    std::unordered_map<Type::Kind, size_t> typeSize {
        {Type::Kind::INT32, 4},
        {Type::Kind::UINT32, 4},
        {Type::Kind::INT64, 8},
        {Type::Kind::UINT64, 8},
        {Type::Kind::INT16, 2},
        {Type::Kind::UINT16, 2},
        {Type::Kind::INT8, 1},
        {Type::Kind::UINT8, 1},
        {Type::Kind::FLOAT32, 4},
        {Type::Kind::FLOAT64, 8},
        {Type::Kind::VADDR, 8},
        {Type::Kind::PADDR, 8},
        {Type::Kind::VOID, -1},
        {Type::Kind::ENUM, -2},
    };

    auto Type::operator!=(const Type& Other) const -> bool {
        return !(*this == Other);
    }
    
    auto Type::operator==(const Type& Other) const -> bool {
        return kind == Other.kind && pointerLevel == Other.pointerLevel;
    }

    auto typeSizeOf(const Type& Type) -> std::size_t {
        if (Type.pointerLevel > 0) {
            return 8;
        }
        return typeSize[Type.kind];
    }

    auto type_to_str(const Type& Type) -> std::string {
        std::string Base;
        switch(Type.kind) {
            case Type::Kind::INT32:
                Base = "int32";
                break;
            case Type::Kind::UINT32:
                Base = "uint32";
                break;
            case Type::Kind::INT16:
                Base = "int16";
                break;
            case Type::Kind::UINT16:
                Base = "uint16";
                break;
            case Type::Kind::INT8:
                Base = "int8";
                break;
            case Type::Kind::UINT8:
                Base = "uint8";
                break;
            case Type::Kind::INT64:
                Base = "int64";
                break;
            case Type::Kind::UINT64:
                Base = "uint64";
                break;
            case Type::Kind::FLOAT32:
                Base = "float32";
                break;
            case Type::Kind::FLOAT64:
                Base = "float64";
                break;
            case Type::Kind::VADDR:
                Base = "vaddr";
                break;
            case Type::Kind::PADDR:
                Base = "paddr";
                break;
            case Type::Kind::ENUM:
                Base = "enum "+Type.name;
                break;
            case Type::Kind::STRUCT:
                Base = "struct "+Type.name;
                break;
            case Type::Kind::VOID:
                Base = "void";
                break;
            default:
                Base = "Unknown Type";
                break;
        }
        Base.append(Type.pointerLevel, '*');
        return Base;
    }

    auto operator+(const std::string& Str, Type Type) -> std::string {
        return Str+type_to_str(std::move(Type));
    }

    auto operator<<(std::ostream& Os, Type Type) -> std::ostream& {
        Os << type_to_str(std::move(Type));
        return Os;
    }

    ArenaAllocator::ArenaAllocator(size_t Size) {
        if (exist) { throw std::runtime_error("Error, can't have more then one arena allocator exist at the same time");
}
        page = std::vector<std::byte>(Size);
        this->size = Size;
        exist = true;
    }

    ArenaAllocator::~ArenaAllocator() {
        exist = false;
    }
}