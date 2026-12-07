//
// Created by Oragan on 03/12/2026.
//

#ifndef NEBULACOMPILER_TARGETCONFIG_H
#define NEBULACOMPILER_TARGETCONFIG_H
#include <string>
#include <vector>

enum class TargetOS {
    Linux,
    Windows,
    MacOS,
};

constexpr TargetOS get_host_os() noexcept {
    return HOST_OS_ENUM;
}


struct TargetConfig {
    TargetOS os;
    std::string format;
    std::string symbol_prefix;
    std::string rodata_section;
    std::vector<std::string> int_arg_regs;
    std::vector<std::string> float_arg_regs;
    int shadow_space_bytes;

    static TargetConfig for_os(TargetOS os) {
        switch (os) {
            case TargetOS::Linux:
                return {
                os, "elf64", "", ".rodata",
                {"rdi", "rsi", "rdx", "rcx", "r8", "r9"},
                {"xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7"},
                0
            };
            case TargetOS::Windows:
                return {
                os, "win64", "", ".rdata",
                {"rcx", "rdx", "r8", "r9"},
                {"xmm0", "xmm1", "xmm2", "xmm3"},
                32
            };
            case TargetOS::MacOS:
                return {
                os, "macho64", "_", "__TEXT,__const",
                {"rdi", "rsi", "rdx", "rcx", "r8", "r9"},
                {"xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7"},
                0
            };
        }
        return {};
    }

    std::string mangle(const std::string& symbol) const {
        return symbol_prefix + symbol;
    }
};

#endif //NEBULACOMPILER_TARGETCONFIG_H
