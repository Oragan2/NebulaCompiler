#include "diagnostics.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>

namespace nbuFrontend {
    namespace {
        constexpr const char* RED = "\033[1;31m";
        constexpr const char* YELLOW = "\033[1;33m";
        constexpr const char* BLUE = "\033[1;34m";
        constexpr const char* CYAN = "\033[1;36m";
        constexpr const char* RESET = "\033[0m";

        unsigned int digits(unsigned int value) {
            unsigned int count = 1;
            while (value >= 10) {
                value /= 10;
                ++count;
            }
            return count;
        }
    }

    DiagnosticEngine::DiagnosticEngine(std::string filename, std::string source)
        : filename{std::move(filename)} {
        std::istringstream stream(source);
        std::string line;
        while (std::getline(stream, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            lines.push_back(line);
        }

        const char* noColor = std::getenv("NO_COLOR");
        const char* term = std::getenv("TERM");
        color = noColor == nullptr && (term == nullptr || std::string(term) != "dumb") &&
                isatty(STDERR_FILENO) != 0;
    }

    std::string DiagnosticEngine::paint(const char* code, const std::string& text) const {
        if (!color) {
            return text;
        }
        return std::string(code) + text + RESET;
    }

    void DiagnosticEngine::error(const SourceLocation& location, const std::string& message) {
        report(Level::ERROR, location, message);
    }

    void DiagnosticEngine::warning(const SourceLocation& location, const std::string& message) {
        report(Level::WARNING, location, message);
    }

    void DiagnosticEngine::report(Level level, const SourceLocation& location, const std::string& message) {
        const bool isError = level == Level::ERROR;
        if (isError) {
            ++errors;
        } else {
            ++warnings;
        }

        std::cerr << paint(isError ? RED : YELLOW, isError ? "error:" : "warning:") << " "
                  << message << "\n";

        if (location.line == 0) {
            std::cerr << "\n";
            return;
        }

        const unsigned int lineWidth = std::max(2u, digits(location.line));
        std::cerr << std::string(lineWidth, ' ') << paint(BLUE, "-->") << " " << filename
                  << ":" << location.line << ":" << location.column << "\n";

        if (location.line <= lines.size()) {
            const std::string& line = lines[location.line - 1];
            const std::string lineNumber = std::to_string(location.line);
            std::cerr << std::string(lineWidth - lineNumber.size(), ' ')
                      << paint(CYAN, lineNumber) << " " << paint(BLUE, "|") << " " << line << "\n";

            const unsigned int start = location.column > 0 ? location.column - 1 : 0;
            unsigned int length = std::max(1u, location.length);
            if (start < line.size()) {
                length = std::min(length, static_cast<unsigned int>(line.size()) - start);
            } else {
                length = 1;
            }

            std::cerr << std::string(lineWidth, ' ') << paint(BLUE, "|") << " "
                      << std::string(start, ' ')
                      << paint(isError ? RED : YELLOW, std::string(length, '^')) << "\n";
        }

        std::cerr << "\n";
    }

    void DiagnosticEngine::printSummary() const {
        if (warnings != 0) {
            std::cerr << paint(YELLOW, "warning:") << " " << warnings << " warning"
                      << (warnings == 1 ? "" : "s") << " emitted\n";
        }
        if (errors != 0) {
            std::cerr << paint(RED, "error:") << " could not compile `" << filename
                      << "` due to " << errors << " previous error"
                      << (errors == 1 ? "" : "s") << "\n";
        }
    }
}
