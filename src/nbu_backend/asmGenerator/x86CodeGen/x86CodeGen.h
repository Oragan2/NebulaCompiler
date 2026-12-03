//
// Created by Oragan on 03/12/2026.
//

#ifndef NEBULACOMPILER_X86CODEGEN_H
#define NEBULACOMPILER_X86CODEGEN_H
#include "../../TargetConfig.h"
#include "../../../nbu_ir/ir/ir.h"

namespace nbuBackend {
    class x86CodeGen {
    public:
        x86CodeGen(const nbuIR::IRProgram &program, const TargetConfig &config);
        std::string compile() const;
    private:
        nbuIR::IRProgram program;
        TargetConfig config;
    };
}


#endif //NEBULACOMPILER_X86CODEGEN_H
