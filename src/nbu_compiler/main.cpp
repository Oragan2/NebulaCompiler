#include "diagnostics.h"
#include "parser.h"
#include "lexer.h"
#include "semantic.h"
#include "ir.h"
#include "irTranslator.h"
#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "argument_parser.h"

#include "TargetConfig.h"
#include "x86CodeGen.h"

namespace {

auto shellQuote(const std::string& Value) -> std::string {
    std::string Result = "'";
    for (const char C : Value) {
        if (C == '\'') {
            Result += "'\\''";
        } else {
            Result += C;
        }
    }
    Result += '\'';
    return Result;
}

auto run(const std::string& Command) -> int {
    return std::system(Command.c_str()); // NOLINT(bugprone-command-processor,concurrency-mt-unsafe)
}

auto uniqueSuffix() -> std::string {
    const auto Now = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    return std::to_string(Now);
}

void writeFile(const std::filesystem::path& Path, const std::string& Contents) {
    std::ofstream File(Path, std::ios::binary);
    if (!File) {
        throw std::runtime_error("Could not open " + Path.string() + " for writing");
    }
    File << Contents;
}

auto defaultCompiler() -> std::string {
    if (const char* Cc = std::getenv("CC")) { // NOLINT(concurrency-mt-unsafe)
        return Cc;
    }
    return "cc";
}

} // namespace

namespace {
auto argParser() -> ArgumentParser::ArgumentParser {
    ArgumentParser::ArgumentParserBuilder Builder;
    Builder.addArgument("-S","--assembly","Set this flag when only wanting to get the resulted assembly output",ArgumentParser::ArgumentType::BOOLEAN);
    Builder.addArgument("-c","--compile","Set this flag if you only want the compiled object file not linked",ArgumentParser::ArgumentType::BOOLEAN);
    Builder.addArgument("-o","--output","Use this to output a linked executable of name <name>",ArgumentParser::ArgumentType::STRING);
    Builder.addSimpleArgument("filename", "The file to compile", ArgumentParser::ArgumentType::STRING);
    return Builder.build();
}
} // namespace

auto main(int argc, char** argv) -> int {
    try {
        auto CliParser = argParser();
        const std::span<char*> Args(argv, static_cast<size_t>(argc));
        auto Arg = CliParser.parse(argc, Args);
        const bool CompileOnly = std::get<bool>(Arg["-c"]);
        const bool AssemblyOnly = std::get<bool>(Arg["-S"]);
        const std::string OutputPath = std::get<std::string>(Arg["-o"]);
        const auto& Filenames = std::get<ArgumentParser::ArgumentList>(Arg["filename"]);

        if (Filenames.empty()) {
            std::cerr << "Usage: nbu <file.ne> [-c] [-S] [-o <output>]" << '\n';
            return EXIT_FAILURE;
        }
        if (Filenames.size() > 1) {
            std::cerr << "Error: only one input file is supported" << '\n';
            return EXIT_FAILURE;
        }

        const std::string InputPath = std::get<std::string>(Filenames.front());
        const std::filesystem::path Input(InputPath);
        const std::string Stem = Input.stem().string();
        const std::filesystem::path Current = std::filesystem::current_path();
        const TargetConfig Target = TargetConfig::for_os(get_host_os());

        if (Input.extension() == ".o") {
            if (CompileOnly || AssemblyOnly) {
                std::cerr << "Error: cannot compile an object file with -c or -S" << '\n';
                return EXIT_FAILURE;
            }
            const std::filesystem::path Executable =
                OutputPath.empty() ? Current / "a.out" : std::filesystem::path(OutputPath);
            const std::string Command = defaultCompiler() + " " + shellQuote(Input.string()) +
                                        " -o " + shellQuote(Executable.string());
            if (run(Command) != 0) {
                return EXIT_FAILURE;
            }
            return EXIT_SUCCESS;
        }

        std::ifstream InputFile(InputPath, std::ios::binary);
        if (!InputFile) {
            std::cerr << "Error: could not open " << InputPath << '\n';
            return EXIT_FAILURE;
        }

        const std::string Source{std::istreambuf_iterator<char>(InputFile),
                                 std::istreambuf_iterator<char>()};
        nbuFrontend::DiagnosticEngine Diagnostics(InputPath, Source);
        std::istringstream SourceStream(Source);

        std::vector<nbuFrontend::Token> const Tokens = nbuFrontend::lexer(SourceStream);
        std::vector<nbuFrontend::ASTNode> Nodes;
        try {
            nbuFrontend::Parser Parser(Tokens, Diagnostics);
            Nodes = Parser.parse();
        } catch (const nbuFrontend::ParseAbort&) {
            Diagnostics.printSummary();
            return EXIT_FAILURE;
        }

        nbuFrontend::Semantic Semantic(Nodes, Diagnostics);
        auto [Errors, Warnings] = Semantic.semanticAnalyses();

        if (Errors != 0) {
            Diagnostics.printSummary();
            return EXIT_FAILURE;
        }
        if (Warnings != 0) {
            Diagnostics.printSummary();
        }

        nbuIR::IRTranslator IrTranslator{
            Semantic.getNodes(), Semantic.getEnums(), Semantic.getGlobals()};
        nbuIR::IRProgram const Intermediate = IrTranslator.Translate();

        std::cout << irProgramToStr(Intermediate) << '\n';

        nbuBackend::x86CodeGen const CodeGen(Intermediate, Target);
        const std::string Assembly = CodeGen.compile();

        if (AssemblyOnly) {
            const std::filesystem::path AsmPath =
                OutputPath.empty() ? Current / (Stem + ".asm")
                                   : std::filesystem::path(OutputPath);
            writeFile(AsmPath, Assembly);
            return EXIT_SUCCESS;
        }

        const std::string Suffix = uniqueSuffix();
        const std::filesystem::path TempAsm =
            std::filesystem::temp_directory_path() / ("nbu_" + Stem + "_" + Suffix + ".asm");

        std::filesystem::path ObjectPath;
        bool ObjectIsTemporary = false;
        if (CompileOnly) {
            ObjectPath = OutputPath.empty() ? Current / (Stem + ".o")
                                            : std::filesystem::path(OutputPath);
        } else {
            ObjectPath =
                std::filesystem::temp_directory_path() / ("nbu_" + Stem + "_" + Suffix + ".o");
            ObjectIsTemporary = true;
        }

        writeFile(TempAsm, Assembly);

        const std::string Nasm = "nasm -f " + Target.format + " " + shellQuote(TempAsm.string()) +
                                 " -o " + shellQuote(ObjectPath.string());
        if (run(Nasm) != 0) {
            std::filesystem::remove(TempAsm);
            std::cerr << "Error: nasm failed" << '\n';
            return EXIT_FAILURE;
        }
        std::filesystem::remove(TempAsm);

        if (!CompileOnly) {
            const std::filesystem::path Executable =
                OutputPath.empty() ? Current / "a.out" : std::filesystem::path(OutputPath);
            const std::string Link = defaultCompiler() + " " + shellQuote(ObjectPath.string()) +
                                     " -o " + shellQuote(Executable.string());
            if (run(Link) != 0) {
                if (ObjectIsTemporary) {
                    std::filesystem::remove(ObjectPath);
                }
                std::cerr << "Error: linking failed" << '\n';
                return EXIT_FAILURE;
            }
        }

        if (ObjectIsTemporary) {
            std::filesystem::remove(ObjectPath);
        }

        return EXIT_SUCCESS;
    } catch (const std::exception& Exception) {
        std::cerr << "Error: " << Exception.what() << '\n';
        return EXIT_FAILURE;
    }
}
