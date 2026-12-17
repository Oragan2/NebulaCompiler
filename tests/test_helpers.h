#ifndef NBU_TEST_HELPERS_H
#define NBU_TEST_HELPERS_H

#include "ir.h"
#include "irTranslator.h"
#include "lexer.h"
#include "parser.h"
#include "semantic.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace nbuTest {

inline std::vector<nbuFrontend::Token> lexSource(const std::string& source) {
    static std::atomic<int> counter{0};
    auto const tmpPath = std::filesystem::temp_directory_path() /
                   ("nbu_test_" + std::to_string(counter.fetch_add(1)) + ".ne");
    {
        std::ofstream ofs(tmpPath);
        ofs << source;
    }
    std::ifstream ifs(tmpPath);
    auto tokens = nbuFrontend::lexer(ifs);
    ifs.close();
    std::filesystem::remove(tmpPath);
    return tokens;
}

inline std::vector<nbuFrontend::ASTNode> parseSource(const std::string& source) {
    auto const tokens = lexSource(source);
    nbuFrontend::Parser parser(tokens);
    return parser.parse();
}

} // namespace nbuTest

#endif
