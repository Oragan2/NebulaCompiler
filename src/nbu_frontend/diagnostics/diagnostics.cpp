#include "diagnostics.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <utility>

namespace nbuFrontend {
    namespace {
        constexpr const char* RED = "\033[1;31m";
        constexpr const char* YELLOW = "\033[1;33m";
        constexpr const char* BLUE = "\033[1;34m";
        constexpr const char* CYAN = "\033[1;36m";
        constexpr const char* RESET = "\033[0m";

        auto digits(unsigned int Value) -> unsigned int {
            unsigned int Count = 1;
            while (Value >= 10) {
                Value /= 10;
                ++Count;
            }
            return Count;
        }
    }

    DiagnosticEngine::DiagnosticEngine(std::string Filename, const std::string& Source)
        : filename{std::move(Filename)} {
        std::istringstream Stream(Source);
        std::string Line;
        while (std::getline(Stream, Line)) {
            if (!Line.empty() && Line.back() == '\r') {
                Line.pop_back();
            }
            lines.push_back(Line);
        }

        const char* NoColor = std::getenv("NO_COLOR"); // NOLINT(concurrency-mt-unsafe)
        const char* Term = std::getenv("TERM"); // NOLINT(concurrency-mt-unsafe)
        color = NoColor == nullptr && (Term == nullptr || std::string(Term) != "dumb") &&
                isatty(STDERR_FILENO) != 0;
    }

    auto DiagnosticEngine::paint(const char* Code, const std::string& Text) const -> std::string {
        if (!color) {
            return Text;
        }
        return std::string(Code) + Text + RESET;
    }

    void DiagnosticEngine::error(const SourceLocation& Location, const std::string& Message) {
        report(Level::ERROR, Location, Message);
    }

    void DiagnosticEngine::warning(const SourceLocation& Location, const std::string& Message) {
        report(Level::WARNING, Location, Message);
    }

    void DiagnosticEngine::report(Level Level, const SourceLocation& Location, const std::string& Message) {
        const bool IsError = Level == Level::ERROR;
        if (IsError) {
            ++errors;
        } else {
            ++warnings;
        }

        std::cerr << paint(IsError ? RED : YELLOW, IsError ? "error:" : "warning:") << " "
                  << Message << "\n";

        if (Location.line == 0) {
            std::cerr << "\n";
            return;
        }

        const unsigned int LineWidth = std::max(2U, digits(Location.line));
        std::cerr << std::string(LineWidth, ' ') << paint(BLUE, "-->") << " " << filename
                  << ":" << Location.line << ":" << Location.column << "\n";

        if (Location.line <= lines.size()) {
            const std::string& Line = lines[Location.line - 1];
            const std::string LineNumber = std::to_string(Location.line);
            std::cerr << std::string(LineWidth - LineNumber.size(), ' ')
                      << paint(CYAN, LineNumber) << " " << paint(BLUE, "|") << " " << Line << "\n";

            const unsigned int Start = Location.column > 0 ? Location.column - 1 : 0;
            unsigned int Length = std::max(1U, Location.length);
            if (Start < Line.size()) {
                Length = std::min(Length, static_cast<unsigned int>(Line.size()) - Start);
            } else {
                Length = 1;
            }

            std::cerr << std::string(LineWidth, ' ') << paint(BLUE, "|") << " "
                      << std::string(Start, ' ')
                      << paint(IsError ? RED : YELLOW, std::string(Length, '^')) << "\n";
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
