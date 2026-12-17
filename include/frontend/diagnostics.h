#ifndef NBU_DIAGNOSTICS_H
#define NBU_DIAGNOSTICS_H

#include <string>
#include <vector>

namespace nbuFrontend {
    struct SourceLocation {
        unsigned int line = 0;
        unsigned int column = 0;
        unsigned int length = 1;
    };

    class DiagnosticEngine {
        public:
        DiagnosticEngine(std::string filename, const std::string& source);

        void error(const SourceLocation& location, const std::string& message);
        void warning(const SourceLocation& location, const std::string& message);
        void printSummary() const;

        unsigned int errorCount() const { return errors; }
        unsigned int warningCount() const { return warnings; }

        private:
        enum class Level {
            ERROR,
            WARNING
        };

        void report(Level level, const SourceLocation& location, const std::string& message);
        std::string paint(const char* code, const std::string& text) const;

        std::string filename;
        std::vector<std::string> lines;
        bool color = false;
        unsigned int errors = 0;
        unsigned int warnings = 0;
    };
}

#endif //NBU_DIAGNOSTICS_H
