#include "type.h"
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nbuFrontend {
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
        return TypeSize.at(Type.kind);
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

    auto operator+(const std::string& Str, const Type& Type) -> std::string {
        return Str+type_to_str(Type);
    }

    auto operator<<(std::ostream& Os, const Type& Type) -> std::ostream& {
        Os << type_to_str(Type);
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