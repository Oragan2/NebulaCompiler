//
// Created by antoi on 16/11/2026.
//

#ifndef QUASAR_ARGUMENT_PARSER_H
#define QUASAR_ARGUMENT_PARSER_H
#include <list>
#include <span>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace ArgumentParser
{
    struct ArgumentValue;
    using ArgumentList = std::list<ArgumentValue>;

    struct ArgumentValue : std::variant<std::string, int, float, bool, ArgumentList>
    {
        using std::variant<std::string, int, float, bool, ArgumentList>::variant;
    };

    enum class ArgumentType
    {
        INTEGER,
        FLOAT,
        BOOLEAN,
        STRING,
        HELP
    };

    struct Argument
    {
        std::string shortV;
        std::string longV;
        std::string description;
        ArgumentType type;
        bool is_simple_value=false;
        ArgumentValue defaultValue;
        std::list<ArgumentValue> possibleValues;
        friend bool operator==(const Argument& lhs, const std::string& rhs);
        bool operator==(const Argument&) const = default;
    };
    bool operator==(const Argument& lhs, const std::string& rhs);

    class ArgumentParser
    {
    public:
        explicit ArgumentParser(const std::vector<Argument>& Arguments);
        std::unordered_map<std::string, ArgumentValue> parse(int Argc, std::span<char*> Argv);
        ArgumentParser() = delete;
    private:
        std::vector<Argument> Arguments;
    };

    class ArgumentParserBuilder
    {
        public:
        ArgumentParserBuilder();
        void addArgument(const std::string& shortV, const std::string& longV, const std::string& description, ArgumentType argument);
        void addArgument(const std::string& shortV, const std::string& longV, const std::string& description, ArgumentType argument, const std::list<ArgumentValue>& possibleValues);
        void addArgument(const std::string& shortV, const std::string& longV, const std::string& description, ArgumentType argument, const ArgumentValue& defaultValue);
        void addArgument(const std::string& shortV, const std::string& longV, const std::string& description, ArgumentType argument, const ArgumentValue& defaultValue, const std::list<ArgumentValue>& possibleValues);
        void addSimpleArgument(const std::string& name, const std::string& description, ArgumentType argument);
        ArgumentParser build();
        private:
        std::vector<Argument> arguments;
    };
}

#endif //QUASAR_ARGUMENT_PARSER_H
