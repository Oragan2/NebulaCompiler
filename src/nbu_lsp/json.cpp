#include "json.h"
#include <cctype>
#include <cstdio>
#include <stdexcept>

namespace nbuLSP {

namespace {

void escapeString(std::string& out, const std::string& s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

void dumpTo(std::string& out, const Json& j) {
    if (j.isNull()) {
        out += "null";
    } else if (j.isBool()) {
        out += (j.asBool() ? "true" : "false");
    } else if (j.isInt()) {
        out += std::to_string(j.asInt());
    } else if (j.isDouble()) {
        out += std::to_string(j.asDouble());
    } else if (j.isString()) {
        escapeString(out, j.asString());
    } else if (j.isArray()) {
        out.push_back('[');
        const auto& arr = j.asArray();
        for (size_t i = 0; i < arr.size(); ++i) {
            if (i > 0) out.push_back(',');
            dumpTo(out, arr[i]);
        }
        out.push_back(']');
    } else if (j.isObject()) {
        out.push_back('{');
        const auto& obj = j.asObject();
        bool first = true;
        for (const auto& [k, v] : obj) {
            if (!first) out.push_back(',');
            first = false;
            escapeString(out, k);
            out.push_back(':');
            dumpTo(out, v);
        }
        out.push_back('}');
    }
}

class Parser {
public:
    explicit Parser(const std::string& s) : src(s), pos(0) {}

    Json parseValue() {
        skipWs();
        if (pos >= src.size()) throw std::runtime_error("Unexpected end of JSON");
        char c = src[pos];
        if (c == 'n') return parseNull();
        if (c == 't' || c == 'f') return parseBool();
        if (c == '"') return Json(parseString());
        if (c == '[') return parseArray();
        if (c == '{') return parseObject();
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parseNumber();
        throw std::runtime_error("Invalid JSON character");
    }

private:
    const std::string& src;
    size_t pos;

    void skipWs() {
        while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos]))) ++pos;
    }

    Json parseNull() {
        if (src.compare(pos, 4, "null") == 0) {
            pos += 4;
            return Json(nullptr);
        }
        throw std::runtime_error("Invalid null");
    }

    Json parseBool() {
        if (src.compare(pos, 4, "true") == 0) {
            pos += 4;
            return Json(true);
        }
        if (src.compare(pos, 5, "false") == 0) {
            pos += 5;
            return Json(false);
        }
        throw std::runtime_error("Invalid bool");
    }

    std::string parseString() {
        ++pos; // skip '"'
        std::string out;
        while (pos < src.size()) {
            char c = src[pos++];
            if (c == '"') return out;
            if (c == '\\') {
                if (pos >= src.size()) throw std::runtime_error("Unterminated escape");
                char e = src[pos++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos + 4 > src.size()) throw std::runtime_error("Bad unicode escape");
                        unsigned int cp = std::stoul(src.substr(pos, 4), nullptr, 16);
                        pos += 4;
                        if (cp < 0x80) out.push_back(static_cast<char>(cp));
                        else out.push_back('?');
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("Unterminated string");
    }

    Json parseNumber() {
        size_t start = pos;
        if (src[pos] == '-') ++pos;
        while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos]))) ++pos;
        bool isFloat = false;
        if (pos < src.size() && src[pos] == '.') {
            isFloat = true;
            ++pos;
            while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos]))) ++pos;
        }
        if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
            isFloat = true;
            ++pos;
            if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos;
            while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos]))) ++pos;
        }
        std::string numStr = src.substr(start, pos - start);
        if (isFloat) return Json(std::stod(numStr));
        return Json(static_cast<int64_t>(std::stoll(numStr)));
    }

    Json parseArray() {
        ++pos; // '['
        JsonArray arr;
        skipWs();
        if (pos < src.size() && src[pos] == ']') {
            ++pos;
            return Json(std::move(arr));
        }
        while (true) {
            arr.push_back(parseValue());
            skipWs();
            if (pos >= src.size()) throw std::runtime_error("Unterminated array");
            if (src[pos] == ']') {
                ++pos;
                return Json(std::move(arr));
            }
            if (src[pos] != ',') throw std::runtime_error("Expected ',' in array");
            ++pos;
        }
    }

    Json parseObject() {
        ++pos; // '{'
        JsonObject obj;
        skipWs();
        if (pos < src.size() && src[pos] == '}') {
            ++pos;
            return Json(std::move(obj));
        }
        while (true) {
            skipWs();
            if (pos >= src.size() || src[pos] != '"') throw std::runtime_error("Expected string key");
            std::string key = parseString();
            skipWs();
            if (pos >= src.size() || src[pos] != ':') throw std::runtime_error("Expected ':'");
            ++pos;
            obj[std::move(key)] = parseValue();
            skipWs();
            if (pos >= src.size()) throw std::runtime_error("Unterminated object");
            if (src[pos] == '}') {
                ++pos;
                return Json(std::move(obj));
            }
            if (src[pos] != ',') throw std::runtime_error("Expected ',' in object");
            ++pos;
        }
    }
};

} // namespace

std::string Json::dump() const {
    std::string out;
    dumpTo(out, *this);
    return out;
}

Json Json::parse(const std::string& text) {
    Parser p(text);
    return p.parseValue();
}

} // namespace nbuLSP
