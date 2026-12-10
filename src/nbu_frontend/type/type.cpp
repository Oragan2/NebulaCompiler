#include "type.h"
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace nbuFrontend {
    ArenaAllocator arena(4*1024*1204);

    
    std::unordered_map<std::string, Type> typeTable {
        {"int32", Type{Type::Kind::INT32}},
        {"uint32", Type{Type::Kind::UINT32}},
        {"int64", Type{Type::Kind::INT64}},
        {"uint64", Type{Type::Kind::UINT64}},
        {"int16", Type{Type::Kind::INT16}},
        {"uint16", Type{Type::Kind::UINT16}},
        {"int8", Type{Type::Kind::INT8}},
        {"uint8", Type{Type::Kind::UINT8}},
        {"float32", Type{Type::Kind::FLOAT32}},
        {"float64", Type{Type::Kind::FLOAT64}},
        {"vaddr", Type{Type::Kind::VADDR}},
        {"paddr", Type{Type::Kind::PADDR}},
        {"void", Type{Type::Kind::VOID}}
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

    bool Type::operator!=(const Type& other) const {
        return !(*this == other);
    }
    
    bool Type::operator==(const Type& other) const {
        return kind == other.kind && pointerLevel == other.pointerLevel;
    }

    std::size_t typeSizeOf(const Type& type) {
        if (type.pointerLevel > 0) {
            return 8;
        }
        return typeSize[type.kind];
    }

    std::string type_to_str(Type type) {
        std::string base;
        switch(type.kind) {
            case Type::Kind::INT32:
                base = "int32";
                break;
            case Type::Kind::UINT32:
                base = "uint32";
                break;
            case Type::Kind::INT16:
                base = "int16";
                break;
            case Type::Kind::UINT16:
                base = "uint16";
                break;
            case Type::Kind::INT8:
                base = "int8";
                break;
            case Type::Kind::UINT8:
                base = "uint8";
                break;
            case Type::Kind::INT64:
                base = "int64";
                break;
            case Type::Kind::UINT64:
                base = "uint64";
                break;
            case Type::Kind::FLOAT32:
                base = "float32";
                break;
            case Type::Kind::FLOAT64:
                base = "float64";
                break;
            case Type::Kind::VADDR:
                base = "vaddr";
                break;
            case Type::Kind::PADDR:
                base = "paddr";
                break;
            case Type::Kind::ENUM:
                base = "enum "+type.name;
                break;
            case Type::Kind::STRUCT:
                base = "struct "+type.name;
                break;
            case Type::Kind::VOID:
                base = "void";
                break;
            default:
                base = "Unknown Type";
                break;
        }
        base.append(type.pointerLevel, '*');
        return base;
    }

    std::string operator+(const std::string& str, Type type) {
        return str+type_to_str(type);
    }

    std::ostream& operator<<(std::ostream& os, Type type) {
        os << type_to_str(type);
        return os;
    }

    ArenaAllocator::ArenaAllocator(size_t size) {
        if (exist) throw std::runtime_error("Error, can't have more then one arena allocator exist at the same time");
        page = std::vector<std::byte>(size);
        this->size = size;
        exist = true;
    }

    ArenaAllocator::~ArenaAllocator() {
        exist = false;
    }
}