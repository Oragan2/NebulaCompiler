//
// Created by antoi on 16/11/2026.
//

#include <algorithm>
#include <iostream>
#include <list>
#include <ostream>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#include "argument_parser.h"

namespace ArgumentParser
{
    namespace {
    auto getBaseValues() -> const std::unordered_map<ArgumentType, ArgumentValue>& {
        static const std::unordered_map<ArgumentType, ArgumentValue> KBaseValues = {
            {ArgumentType::BOOLEAN, false},
            {ArgumentType::INTEGER, 0},
            {ArgumentType::FLOAT, 0.0F},
            {ArgumentType::STRING, ""},
            {ArgumentType::HELP, ""},
        };
        return KBaseValues;
    }

    auto ifValueInList(std::list<ArgumentValue> List, const ArgumentValue& Value) -> bool
    {
        return std::ranges::find(List, Value) != List.end() || List.empty();
    }
    } // namespace

    ArgumentParserBuilder::ArgumentParserBuilder()
    {
        arguments.emplace_back("-h", "--help","Prints the help message",ArgumentType::HELP);
    }

    void ArgumentParserBuilder::addArgument(const std::string& ShortV, const std::string& LongV, const std::string& Description, ArgumentType Argument)
    {
        addArgument(ShortV, LongV, Description, Argument, getBaseValues().at(Argument), std::list<ArgumentValue>());
    }

    void ArgumentParserBuilder::addArgument(const std::string& ShortV, const std::string& LongV, const std::string& Description, const ArgumentType Argument, const ArgumentValue& DefaultValue)
    {
        addArgument(ShortV,LongV,Description,Argument,DefaultValue,std::list<ArgumentValue>());
    }

    void ArgumentParserBuilder::addArgument(const std::string& ShortV, const std::string& LongV, const std::string& Description, ArgumentType Argument, const std::list<ArgumentValue>& PossibleValues)
    {
        addArgument(ShortV,LongV,Description,Argument, getBaseValues().at(Argument),PossibleValues);
    }

    void ArgumentParserBuilder::addArgument(const std::string& ShortV, const std::string& LongV, const std::string& Description, ArgumentType Argument, const ArgumentValue& DefaultValue, const std::list<ArgumentValue>& PossibleValues)
    {
        arguments.emplace_back(ShortV, LongV, Description, Argument, false, DefaultValue, PossibleValues);
    }

    void ArgumentParserBuilder::addSimpleArgument(const std::string& Name, const std::string &Description, ArgumentType Argument) {
        if (std::ranges::any_of(arguments, [](const struct Argument& Arg) -> bool { return Arg.is_simple_value; })) {
            throw std::logic_error("Only one simple argument can be defined");
        }
        arguments.emplace_back(Name,"<"+Name+">",Description,Argument,true,getBaseValues().at(Argument),std::list<ArgumentValue>());
    }

    auto ArgumentParserBuilder::build() -> ArgumentParser
    {
        return ArgumentParser(arguments);
    }

    ArgumentParser::ArgumentParser(const std::vector<Argument>& Arguments) : Arguments(Arguments) {}

    auto ArgumentParser::parse(int Argc, std::span<char*> Argv) -> std::unordered_map<std::string, ArgumentValue>
    {
        std::unordered_map<std::string, ArgumentValue> Ret;

        const auto SimpleArgument = std::ranges::find_if(Arguments, [](const Argument& Arg) -> bool {
            return Arg.is_simple_value;
        });
        if (SimpleArgument != Arguments.end()) {
            Ret[SimpleArgument->shortV] = ArgumentList();
        }

        for (int I = 1; I < Argc; I++)
        {
            const std::string Arg(Argv[I]);

            if (!Arg.empty() && Arg[0] != '-')
            {
                if (SimpleArgument == Arguments.end()) { continue;
}

                ArgumentValue Value;
                switch (SimpleArgument->type)
                {
                    case ArgumentType::STRING:
                        Value = Arg;
                        break;
                    case ArgumentType::INTEGER:
                        Value = std::stoi(Arg);
                        break;
                    case ArgumentType::FLOAT:
                        Value = std::stof(Arg);
                        break;
                    case ArgumentType::BOOLEAN:
                        Value = Arg == "true" || Arg == "1";
                        break;
                    case ArgumentType::HELP:
                        break;
                }
                if (!ifValueInList(SimpleArgument->possibleValues, Value)) { throw std::logic_error("Value is not inside the possible values");
}
                std::get<ArgumentList>(Ret[SimpleArgument->shortV]).push_back(Value);
                continue;
            }

            auto const Itv = std::ranges::find_if(Arguments, [&](const Argument& Argument) {
                return Argument == Arg;
            });
            if (Itv == Arguments.end() || Itv->is_simple_value) { continue;
}
            if (Itv->type == ArgumentType::HELP)
            {
                for (Argument const& ArgHelp : Arguments)
                {
                    std::cout << ArgHelp.shortV << " " << ArgHelp.longV << "\t" << ArgHelp.description << '\n';
                }
                std::exit(EXIT_SUCCESS); // NOLINT(concurrency-mt-unsafe)
            }
            if (Itv->type != ArgumentType::BOOLEAN && I + 1 >= Argc) {
                throw std::runtime_error("Missing value for " + Itv->shortV);
            }
            switch (Itv->type)
            {
                case ArgumentType::BOOLEAN: {
                        Ret[Itv->shortV] = true;
                    }
                break;
                case ArgumentType::INTEGER: {
                        int V = std::stoi(std::string(Argv[++I]));
                        if (!ifValueInList(Itv->possibleValues, V)) { throw std::logic_error("Value is not inside the possible values");
}
                        Ret[Itv->shortV] = V;
                    }
                    break;
                case ArgumentType::FLOAT:
                    {
                        float V = std::stof(std::string(Argv[I]));
                        if (!ifValueInList(Itv->possibleValues, V)) { throw std::logic_error("Value is not inside the possible values");
}
                        Ret[Itv->shortV] = V;
                    }
                    break;
                case ArgumentType::STRING:
                    {
                        const std::string V = std::string(Argv[I]);
                        if (!ifValueInList(Itv->possibleValues, V)) { throw std::logic_error("Value is not inside the possible values");
}
                        Ret[Itv->shortV] = V;
                    }
                    break;
                case ArgumentType::HELP:
                    break;
            }
        }
        for (const auto& Arg : Arguments)
        {
            if (Arg.is_simple_value) { continue;
}
            if (!Ret.contains(Arg.shortV) && Arg.type != ArgumentType::HELP) { Ret[Arg.shortV] = Arg.defaultValue;
}
        }

        return Ret;
    }

    auto operator==(const Argument& Lhs, const std::string& Rhs) -> bool
    {
        return Lhs.shortV == Rhs || Lhs.longV == Rhs;
    }
}
