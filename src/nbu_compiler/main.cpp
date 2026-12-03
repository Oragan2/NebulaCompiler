#include "../../nbu_frontend/parser/parser.h"
#include "../../nbu_frontend/lexer/lexer.h"
#include "../../nbu_frontend/semanticAnalyser/semantic.h"
#include "ir.h"
#include "type.h"
#include "irTranslator.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <variant>

#include "../nbu_backend/TargetConfig.h"
#include "../nbu_backend/asmGenerator/x86CodeGen/x86CodeGen.h"

namespace {

std::string shellQuote(const std::string& value) {
    std::string result = "'";
    for (const char c : value) {
        if (c == '\'') {
            result += "'\\''";
        } else {
            result += c;
        }
    }
    result += "'";
    return result;
}

int run(const std::string& command) {
    return std::system(command.c_str());
}

std::string uniqueSuffix() {
    const auto now = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    return std::to_string(now);
}

void writeFile(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Could not open " + path.string() + " for writing");
    }
    file << contents;
}

std::string defaultCompiler() {
    if (const char* cc = std::getenv("CC")) {
        return cc;
    }
    return "cc";
}

} // namespace

int main(int argc, char** argv) {
    bool compileOnly = false;
    bool assemblyOnly = false;
    std::string inputPath;
    std::string outputPath;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-c") {
            compileOnly = true;
        } else if (arg == "-S") {
            assemblyOnly = true;
        } else if (arg == "-o") {
            if (i + 1 >= argc) {
                std::cerr << "Error: -o requires an argument" << std::endl;
                return EXIT_FAILURE;
            }
            outputPath = argv[++i];
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "Error: unknown option " << arg << std::endl;
            return EXIT_FAILURE;
        } else if (inputPath.empty()) {
            inputPath = arg;
        } else {
            std::cerr << "Error: only one input file is supported" << std::endl;
            return EXIT_FAILURE;
        }
    }

    if (inputPath.empty()) {
        std::cerr << "Usage: nbu <file.ne> [-c] [-S] [-o <output>]" << std::endl;
        return EXIT_FAILURE;
    }

    try {
        const std::filesystem::path input(inputPath);
        const std::string stem = input.stem().string();
        const std::filesystem::path current = std::filesystem::current_path();
        const TargetConfig target = TargetConfig::for_os(get_host_os());

        if (input.extension() == ".o") {
            if (compileOnly || assemblyOnly) {
                std::cerr << "Error: cannot compile an object file with -c or -S" << std::endl;
                return EXIT_FAILURE;
            }
            const std::filesystem::path executable =
                outputPath.empty() ? current / stem : std::filesystem::path(outputPath);
            const std::string command = defaultCompiler() + " " + shellQuote(input.string()) +
                                        " -o " + shellQuote(executable.string());
            if (run(command) != 0) {
                return EXIT_FAILURE;
            }
            return EXIT_SUCCESS;
        }

        std::ifstream inputFile(inputPath);
        if (!inputFile) {
            std::cerr << "Error: could not open " << inputPath << std::endl;
            return EXIT_FAILURE;
        }

        std::vector<nbuFrontend::Token> tokens = nbuFrontend::lexer(inputFile);
        nbuFrontend::Parser parser(tokens);
        std::vector<nbuFrontend::ASTNode> nodes = parser.parse();

        nbuFrontend::Semantic semantic(nodes);
        auto [errors, warnings] = semantic.semanticAnalyses();
        (void)warnings;

        if (errors != 0) {
            std::cerr << "Fix errors before recompiling" << std::endl;
            return EXIT_FAILURE;
        }

        nbuIR::IRTranslator irTranslator{
            semantic.getNodes(), semantic.getEnums(), semantic.getGlobals()};
        nbuIR::IRProgram intermediate = irTranslator.Translate();

        nbuBackend::x86CodeGen codeGen(intermediate, target);
        const std::string assembly = codeGen.compile();

        if (assemblyOnly) {
            const std::filesystem::path asmPath =
                outputPath.empty() ? current / (stem + ".asm")
                                   : std::filesystem::path(outputPath);
            writeFile(asmPath, assembly);
            return EXIT_SUCCESS;
        }

        const std::string suffix = uniqueSuffix();
        const std::filesystem::path tempAsm =
            std::filesystem::temp_directory_path() / ("nbu_" + stem + "_" + suffix + ".asm");

        std::filesystem::path objectPath;
        bool objectIsTemporary = false;
        if (compileOnly) {
            objectPath = outputPath.empty() ? current / (stem + ".o")
                                            : std::filesystem::path(outputPath);
        } else {
            objectPath =
                std::filesystem::temp_directory_path() / ("nbu_" + stem + "_" + suffix + ".o");
            objectIsTemporary = true;
        }

        writeFile(tempAsm, assembly);

        const std::string nasm = "nasm -f " + target.format + " " + shellQuote(tempAsm.string()) +
                                 " -o " + shellQuote(objectPath.string());
        if (run(nasm) != 0) {
            std::filesystem::remove(tempAsm);
            std::cerr << "Error: nasm failed" << std::endl;
            return EXIT_FAILURE;
        }
        std::filesystem::remove(tempAsm);

        if (!compileOnly) {
            const std::filesystem::path executable =
                outputPath.empty() ? current / stem : std::filesystem::path(outputPath);
            const std::string link = defaultCompiler() + " " + shellQuote(objectPath.string()) +
                                     " -o " + shellQuote(executable.string());
            if (run(link) != 0) {
                if (objectIsTemporary) {
                    std::filesystem::remove(objectPath);
                }
                std::cerr << "Error: linking failed" << std::endl;
                return EXIT_FAILURE;
            }
        }

        if (objectIsTemporary) {
            std::filesystem::remove(objectPath);
        }

        return EXIT_SUCCESS;
    } catch (const std::exception& exception) {
        std::cerr << "Error: " << exception.what() << std::endl;
        return EXIT_FAILURE;
    }
}
