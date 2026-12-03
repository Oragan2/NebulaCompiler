//
// Created by Oragan on 03/12/2026.
//

#include "x86CodeGen.h"
#include "../../TargetConfig.h"


#include <sstream>
namespace nbuBackend {
    x86CodeGen::x86CodeGen(const nbuIR::IRProgram &program, const TargetConfig &config) : program(program), config(config) {}

    std::string x86CodeGen::compile() const {
        std::stringstream rodata;
        std::stringstream data;
        std::stringstream bss;
        std::stringstream text;
        rodata << "section " << config.rodata_section << "\n";
        data << "section .data\n";
        bss << "section .bss\n";
        text << "section .text\n";

        return rodata.str()+data.str()+bss.str()+text.str();
    }
}
