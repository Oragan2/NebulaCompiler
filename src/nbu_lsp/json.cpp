#include "json.h"

#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>

namespace nbuLSP {

namespace {

void escapeString(std::string& Out, const std::string& S) {
    Out.push_back('"');
    for (unsigned char const C : S) {
        switch (C) {
            case '"': Out += "\\\""; break;
            case '\\': Out += "\\\\"; break;
            case '\b': Out += "\\b"; break;
            case '\f': Out += "\\f"; break;
            case '\n': Out += "\\n"; break;
            case '\r': Out += "\\r"; break;
            case '\t': Out += "\\t"; break;
            default:
                if (C < 0x20) {
                    char *Buf{};
                    std::snprintf(Buf, sizeof(Buf), "\\u%04x", C);
                    Out += Buf;
                } else {
                    Out.push_back(static_cast<char>(C));
                }
        }
    }
    Out.push_back('"');
}

void dumpTo(std::string& Out, const Json& J) {
    if (J.isNull()) {
        Out += "null";
    } else if (J.isBool()) {
        Out += (J.asBool() ? "true" : "false");
    } else if (J.isInt()) {
        Out += std::to_string(J.asInt());
    } else if (J.isDouble()) {
        Out += std::to_string(J.asDouble());
    } else if (J.isString()) {
        escapeString(Out, J.asString());
    } else if (J.isArray()) {
        Out.push_back('[');
        const auto& Arr = J.asArray();
        for (size_t I = 0; I < Arr.size(); ++I) {
            if (I > 0) { Out.push_back(',');
}
            dumpTo(Out, Arr[I]);
        }
        Out.push_back(']');
    } else if (J.isObject()) {
        Out.push_back('{');
        const auto& Obj = J.asObject();
        bool First = true;
        for (const auto& [K, V] : Obj) {
            if (!First) { Out.push_back(',');
}
            First = false;
            escapeString(Out, K);
            Out.push_back(':');
            dumpTo(Out, V);
        }
        Out.push_back('}');
    }
}

class Parser {
public:
    explicit Parser(const std::string& S) : Src(S) {}

    auto parseValue() -> Json {
        skipWs();
        if (Pos >= Src.size()) { throw std::runtime_error("Unexpected end of JSON");
}
        char const C = Src[Pos];
        if (C == 'n') { return parseNull();
}
        if (C == 't' || C == 'f') { return parseBool();
}
        if (C == '"') { return {parseString()};
}
        if (C == '[') { return parseArray();
}
        if (C == '{') { return parseObject();
}
        if (C == '-' || (std::isdigit(static_cast<unsigned char>(C)) != 0)) { return parseNumber();
}
        throw std::runtime_error("Invalid JSON character");
    }

private:
    const std::string& Src;
    size_t Pos{0};

    void skipWs() {
        while (Pos < Src.size() && (std::isspace(static_cast<unsigned char>(Src[Pos])) != 0)) { ++Pos;
}
    }

    auto parseNull() -> Json {
        if (Src.compare(Pos, 4, "null") == 0) {
            Pos += 4;
            return {nullptr};
        }
        throw std::runtime_error("Invalid null");
    }

    auto parseBool() -> Json {
        if (Src.compare(Pos, 4, "true") == 0) {
            Pos += 4;
            return {true};
        }
        if (Src.compare(Pos, 5, "false") == 0) {
            Pos += 5;
            return {false};
        }
        throw std::runtime_error("Invalid bool");
    }

    auto parseString() -> std::string {
        ++Pos; // skip '"'
        std::string Out;
        while (Pos < Src.size()) {
            char const C = Src[Pos++];
            if (C == '"') { return Out;
}
            if (C == '\\') {
                if (Pos >= Src.size()) { throw std::runtime_error("Unterminated escape");
}
                char const E = Src[Pos++];
                switch (E) {
                    case '"': Out.push_back('"'); break;
                    case '\\': Out.push_back('\\'); break;
                    case '/': Out.push_back('/'); break;
                    case 'b': Out.push_back('\b'); break;
                    case 'f': Out.push_back('\f'); break;
                    case 'n': Out.push_back('\n'); break;
                    case 'r': Out.push_back('\r'); break;
                    case 't': Out.push_back('\t'); break;
                    case 'u': {
                        if (Pos + 4 > Src.size()) { throw std::runtime_error("Bad unicode escape");
}
                        unsigned int const Cp = std::stoul(Src.substr(Pos, 4), nullptr, 16);
                        Pos += 4;
                        if (Cp < 0x80) { Out.push_back(static_cast<char>(Cp));
                        } else { Out.push_back('?');
}
                        break;
                    }
                    default: Out.push_back(E); break;
                }
            } else {
                Out.push_back(C);
            }
        }
        throw std::runtime_error("Unterminated string");
    }

    auto parseNumber() -> Json {
        size_t const Start = Pos;
        if (Src[Pos] == '-') { ++Pos;
}
        while (Pos < Src.size() && (std::isdigit(static_cast<unsigned char>(Src[Pos])) != 0)) { ++Pos;
}
        bool IsFloat = false;
        if (Pos < Src.size() && Src[Pos] == '.') {
            IsFloat = true;
            ++Pos;
            while (Pos < Src.size() && (std::isdigit(static_cast<unsigned char>(Src[Pos])) != 0)) { ++Pos;
}
        }
        if (Pos < Src.size() && (Src[Pos] == 'e' || Src[Pos] == 'E')) {
            IsFloat = true;
            ++Pos;
            if (Pos < Src.size() && (Src[Pos] == '+' || Src[Pos] == '-')) { ++Pos;
}
            while (Pos < Src.size() && (std::isdigit(static_cast<unsigned char>(Src[Pos])) != 0)) { ++Pos;
}
        }
        std::string const NumStr = Src.substr(Start, Pos - Start);
        if (IsFloat) { return {std::stod(NumStr)};
}
        return {static_cast<int64_t>(std::stoll(NumStr))};
    }

    auto parseArray() -> Json {
        ++Pos; // '['
        JsonArray Arr;
        skipWs();
        if (Pos < Src.size() && Src[Pos] == ']') {
            ++Pos;
            return {std::move(Arr)};
        }
        while (true) {
            Arr.push_back(parseValue());
            skipWs();
            if (Pos >= Src.size()) { throw std::runtime_error("Unterminated array");
}
            if (Src[Pos] == ']') {
                ++Pos;
                return {std::move(Arr)};
            }
            if (Src[Pos] != ',') { throw std::runtime_error("Expected ',' in array");
}
            ++Pos;
        }
    }

    auto parseObject() -> Json {
        ++Pos; // '{'
        JsonObject Obj;
        skipWs();
        if (Pos < Src.size() && Src[Pos] == '}') {
            ++Pos;
            return {std::move(Obj)};
        }
        while (true) {
            skipWs();
            if (Pos >= Src.size() || Src[Pos] != '"') { throw std::runtime_error("Expected string key");
}
            std::string Key = parseString();
            skipWs();
            if (Pos >= Src.size() || Src[Pos] != ':') { throw std::runtime_error("Expected ':'");
}
            ++Pos;
            Obj[std::move(Key)] = parseValue();
            skipWs();
            if (Pos >= Src.size()) { throw std::runtime_error("Unterminated object");
}
            if (Src[Pos] == '}') {
                ++Pos;
                return {std::move(Obj)};
            }
            if (Src[Pos] != ',') { throw std::runtime_error("Expected ',' in object");
}
            ++Pos;
        }
    }
};

} // namespace

auto Json::dump() const -> std::string {
    std::string Out;
    dumpTo(Out, *this);
    return Out;
}

auto Json::parse(const std::string& Text) -> Json {
    Parser P(Text);
    return P.parseValue();
}

} // namespace nbuLSP
