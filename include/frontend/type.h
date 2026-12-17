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

    std::ostream& operator<<(std::ostream& os, Type type); 
    std::string operator+(const std::string& str, Type type);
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

    inline bool operator==(StructField f1, StructField f2) {
        return f1.name == f2.name;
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
        T* allocate(Args&&... args) {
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
        std::vector<std::byte> page;
        size_t pointer = 0;
        size_t size;
        inline static bool exist = false;
    };

    extern ArenaAllocator arena;
    extern std::unordered_map<std::string, Type> typeTable;
    extern std::unordered_map<Type::Kind, size_t> typeSize;
}

#endif