//
// Created by antoi on 16/11/2026.
//

#include <iostream>
#include <ostream>
#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <unordered_map>
#include "argument_parser.h"

namespace ArgumentParser
{
    static std::unordered_map<ArgumentType, ArgumentValue> baseValues = {
        {ArgumentType::BOOLEAN, false},
        {ArgumentType::INTEGER, 0},
        {ArgumentType::FLOAT, 0.0f},
        {ArgumentType::STRING, ""},
        {ArgumentType::HELP, ""},
    };

    static bool ifValueInList(std::list<ArgumentValue> list, const ArgumentValue& value)
    {
        return std::ranges::find(list, value) != list.end() || list.empty();
    }

    ArgumentParserBuilder::ArgumentParserBuilder()
    {
        arguments.emplace_back("-h", "--help","Prints the help message",ArgumentType::HELP);
    }

    void ArgumentParserBuilder::addArgument(const std::string& shortV, const std::string& longV, const std::string& description, ArgumentType argument)
    {
        addArgument(shortV, longV, description, argument, baseValues[argument], std::list<ArgumentValue>());
    }

    void ArgumentParserBuilder::addArgument(const std::string& shortV, const std::string& longV, const std::string& description, const ArgumentType argument, const ArgumentValue& defaultValue)
    {
        addArgument(shortV,longV,description,argument,defaultValue,std::list<ArgumentValue>());
    }

    void ArgumentParserBuilder::addArgument(const std::string& shortV, const std::string& longV, const std::string& description, ArgumentType argument, const std::list<ArgumentValue>& possibleValues)
    {
        addArgument(shortV,longV,description,argument, baseValues[argument],possibleValues);
    }

    void ArgumentParserBuilder::addArgument(std::string shortV, std::string longV, std::string description, ArgumentType argument, ArgumentValue defaultValue, std::list<ArgumentValue> possibleValues)
    {
        arguments.emplace_back(shortV, longV, description, argument, false, defaultValue, possibleValues);
    }

    void ArgumentParserBuilder::addSimpleArgument(const std::string& name, const std::string &description, ArgumentType argument) {
        if (std::ranges::any_of(arguments, [](const Argument& arg) { return arg.is_simple_value; })) {
            throw std::logic_error("Only one simple argument can be defined");
        }
        arguments.emplace_back(name,"<"+name+">",description,argument,true,baseValues[argument],std::list<ArgumentValue>());
    }

    ArgumentParser ArgumentParserBuilder::build()
    {
        return {arguments};
    }

    ArgumentParser::ArgumentParser(const std::vector<Argument>& arguments) : arguments(arguments) {}

    std::unordered_map<std::string, ArgumentValue> ArgumentParser::parse(int argc, char* argv[])
    {
        std::unordered_map<std::string, ArgumentValue> ret;

        const auto simpleArgument = std::ranges::find_if(arguments, [](const Argument& arg) {
            return arg.is_simple_value;
        });
        if (simpleArgument != arguments.end()) {
            ret[simpleArgument->shortV] = ArgumentList();
        }

        for (int i = 1; i < argc; i++)
        {
            const std::string arg = argv[i];

            if (!arg.empty() && arg[0] != '-')
            {
                if (simpleArgument == arguments.end()) continue;

                ArgumentValue value;
                switch (simpleArgument->type)
                {
                    case ArgumentType::STRING:
                        value = arg;
                        break;
                    case ArgumentType::INTEGER:
                        value = std::stoi(arg);
                        break;
                    case ArgumentType::FLOAT:
                        value = std::stof(arg);
                        break;
                    case ArgumentType::BOOLEAN:
                        value = arg == "true" || arg == "1";
                        break;
                    case ArgumentType::HELP:
                        break;
                }
                if (!ifValueInList(simpleArgument->possibleValues, value)) throw std::logic_error("Value is not inside the possible values");
                std::get<ArgumentList>(ret[simpleArgument->shortV]).push_back(value);
                continue;
            }

            auto itv = std::find(arguments.begin(), arguments.end(), arg);
            if (itv == arguments.end() || itv->is_simple_value) continue;
            if (itv->type == ArgumentType::HELP)
            {
                for (Argument& argHelp : arguments)
                {
                    std::cout << argHelp.shortV << " " << argHelp.longV << "\t" << argHelp.description << std::endl;
                }
                std::exit(EXIT_SUCCESS);
            }
            if (itv->type != ArgumentType::BOOLEAN && i + 1 >= argc) {
                throw std::runtime_error("Missing value for " + itv->shortV);
            }
            switch (itv->type)
            {
                case ArgumentType::BOOLEAN: {
                        ret[itv->shortV] = true;
                    }
                break;
                case ArgumentType::INTEGER: {
                        int v = std::stoi(argv[++i]);
                        if (!ifValueInList(itv->possibleValues, v)) throw std::logic_error("Value is not inside the possible values");
                        ret[itv->shortV] = v;
                    }
                    break;
                case ArgumentType::FLOAT:
                    {
                        float v = std::stof(argv[++i]);
                        if (!ifValueInList(itv->possibleValues, v)) throw std::logic_error("Value is not inside the possible values");
                        ret[itv->shortV] = v;
                    }
                    break;
                case ArgumentType::STRING:
                    {
                        std::string v = argv[++i];
                        if (!ifValueInList(itv->possibleValues, v)) throw std::logic_error("Value is not inside the possible values");
                        ret[itv->shortV] = v;
                    }
                    break;
                case ArgumentType::HELP:
                    break;
            }
        }
        for (auto arg : arguments)
        {
            if (arg.is_simple_value) continue;
            if (!ret.contains(arg.shortV) && arg.type != ArgumentType::HELP) ret[arg.shortV] = arg.defaultValue;
        }

        return ret;
    }

    bool Argument::operator==(const Argument& a) const
    {
        return shortV == a.shortV && longV == a.longV;
    }

    bool Argument::operator==(const std::string& s) const
    {
        return shortV == s || longV == s;
    }
}
