#ifndef TYPE_H
#define TYPE_H

#include <cstddef>
#include <iostream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nbuFrontend {
    struct Type {
        enum class Kind {
            FLOAT32, FLOAT64,
            INT32, INT64,
            UINT32, UINT64,
            INT16, UINT16,
            INT8, UINT8,
            VADDR, PADDR,
            ENUM, STRUCT,
            VOID
        };
        Kind kind;
        std::string name;
        unsigned int pointerLevel = 0;
        bool isPointer() const { return pointerLevel > 0; }
        bool operator!=(const Type& other) const;
        bool operator==(const Type& other) const;
    };

    std::ostream& operator<<(std::ostream& os, const Type& type);
    std::string operator+(const std::string& str, const Type& type);
    std::string type_to_str(const Type& type);
    std::size_t typeSizeOf(const Type& type);

    struct SymboleInfo {
        Type type;
        size_t stackOffset;
        std::string name;
        bool isGlobal;
        size_t size;
        size_t length = 0;
    };

    struct FunctionInfo {
        std::string name;
        Type retType;
        std::vector<Type> paramType;
        size_t id;
    };

    struct EnumVariantInfo {
        int raw_value;
        Type backing_type;
    };

    struct StructField {
        std::string name;
        Type type;
        size_t offset;
    };

    inline bool operator==(const StructField& F1, const StructField& F2) {
        return F1.name == F2.name;
    }

    struct StructTypeInfo {
        std::vector<StructField> fields;
        size_t size;
        size_t alignment;
    };

    class ArenaAllocator {
        public:

        ArenaAllocator(size_t size);
        
        template<typename T, typename... Args>
        T* allocate(Args&&... args) const {
            size_t bytes = sizeof(T);

            bytes = (bytes + 7) & ~7;

            if (pointer + bytes > size) {
                throw std::runtime_error("Not enough memory for allocation");
            }
            T* ptr = reinterpret_cast<T*>(&page[pointer]);
            pointer += bytes;
            new (static_cast<void*>(ptr)) T{std::forward<Args>(args)...};
            return ptr;
        }

        ~ArenaAllocator();

        private:
        mutable std::vector<std::byte> page;
        mutable size_t pointer = 0;
        size_t size;
        inline static bool exist = false;
    };

    inline extern const ArenaAllocator Arena(static_cast<size_t>(4*1024*1204));
    inline extern std::unordered_map<std::string, Type> TypeTable { // NOLINT(cppcoreguidelines-avoid-non-const-global-variables,bugprone-throwing-static-initialization)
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
    inline extern const std::unordered_map<Type::Kind, size_t> TypeSize {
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
}

#endif