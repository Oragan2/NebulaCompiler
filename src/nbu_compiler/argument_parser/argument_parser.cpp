//
// Created by antoi on 16/11/2026.
//

#include "argument_parser.h"

#include <iostream>
#include <ostream>
#include <algorithm>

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

        for (int i = 0; i < argc; i++)
        {
            std::string arg = argv[i];
            auto itv = std::find(arguments.begin(), arguments.end(), arg);
            if (itv == arguments.end()) continue;
            if (itv->type == ArgumentType::HELP)
            {
                for (Argument& argHelp : arguments)
                {
                    std::cout << argHelp.shortV << " " << argHelp.longV << "\t" << argHelp.description << std::endl;
                }
                std::exit(EXIT_SUCCESS);
            }
            if (itv->is_simple_value) {
                ret[itv->shortV] = arg;
                continue;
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
        if (s[0] != '-' && longV[0] == '<') {
            return true;
        }
        return shortV == s || longV == s;
    }
}
