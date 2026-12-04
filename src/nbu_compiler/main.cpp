#include "../../nbu_frontend/diagnostics/diagnostics.h"
#include "../../nbu_frontend/parser/parser.h"
#include "../../nbu_frontend/lexer/lexer.h"
#include "../../nbu_frontend/semanticAnalyser/semantic.h"
#include "ir.h"
#include "irTranslator.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>
#include "argument_parser/argument_parser.h"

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

ArgumentParser::ArgumentParser argParser() {
    ArgumentParser::ArgumentParserBuilder builder;
    builder.addArgument("-S","--assembly","Set this flag when only wanting to get the resulted assembly output",ArgumentParser::ArgumentType::BOOLEAN);
    builder.addArgument("-c","--compile","Set this flag if you only want the compiled object file not linked",ArgumentParser::ArgumentType::BOOLEAN);
    builder.addArgument("-o","--output","Use this to output a linked executable of name <name>",ArgumentParser::ArgumentType::STRING);
    builder.addSimpleArgument("filename", "The file to compile", ArgumentParser::ArgumentType::STRING);
    return builder.build();
}

int main(int argc, char** argv) {
    try {
        auto cliParser = argParser();
        auto arg = cliParser.parse(argc, argv);
        const bool compileOnly = std::get<bool>(arg["-c"]);
        const bool assemblyOnly = std::get<bool>(arg["-S"]);
        const std::string outputPath = std::get<std::string>(arg["-o"]);
        const auto& filenames = std::get<ArgumentParser::ArgumentList>(arg["filename"]);

        if (filenames.empty()) {
            std::cerr << "Usage: nbu <file.ne> [-c] [-S] [-o <output>]" << std::endl;
            return EXIT_FAILURE;
        }
        if (filenames.size() > 1) {
            std::cerr << "Error: only one input file is supported" << std::endl;
            return EXIT_FAILURE;
        }

        const std::string inputPath = std::get<std::string>(filenames.front());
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
                outputPath.empty() ? current / "a.out" : std::filesystem::path(outputPath);
            const std::string command = defaultCompiler() + " " + shellQuote(input.string()) +
                                        " -o " + shellQuote(executable.string());
            if (run(command) != 0) {
                return EXIT_FAILURE;
            }
            return EXIT_SUCCESS;
        }

        std::ifstream inputFile(inputPath, std::ios::binary);
        if (!inputFile) {
            std::cerr << "Error: could not open " << inputPath << std::endl;
            return EXIT_FAILURE;
        }

        const std::string source{std::istreambuf_iterator<char>(inputFile),
                                 std::istreambuf_iterator<char>()};
        nbuFrontend::DiagnosticEngine diagnostics(inputPath, source);
        std::istringstream sourceStream(source);

        std::vector<nbuFrontend::Token> tokens = nbuFrontend::lexer(sourceStream);
        std::vector<nbuFrontend::ASTNode> nodes;
        try {
            nbuFrontend::Parser parser(tokens, diagnostics);
            nodes = parser.parse();
        } catch (const nbuFrontend::ParseAbort&) {
            diagnostics.printSummary();
            return EXIT_FAILURE;
        }

        nbuFrontend::Semantic semantic(nodes, diagnostics);
        auto [errors, warnings] = semantic.semanticAnalyses();

        if (errors != 0) {
            diagnostics.printSummary();
            return EXIT_FAILURE;
        }
        if (warnings != 0) {
            diagnostics.printSummary();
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
                outputPath.empty() ? current / "a.out" : std::filesystem::path(outputPath);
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
