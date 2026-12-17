#ifndef NBU_LSP_JSON_H
#define NBU_LSP_JSON_H

#include <cstdint>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace nbuLSP {

struct Json;
using JsonArray = std::vector<Json>;
using JsonObject = std::map<std::string, Json>;

struct Json {
    using Value = std::variant<std::nullptr_t, bool, int64_t, double, std::string, JsonArray, JsonObject>;
    Value data;

    Json() : data(nullptr) {}
    Json(std::nullptr_t) : data(nullptr) {}
    Json(bool b) : data(b) {}
    Json(int i) : data(static_cast<int64_t>(i)) {}
    Json(int64_t i) : data(i) {}
    Json(size_t i) : data(static_cast<int64_t>(i)) {}
    Json(double d) : data(d) {}
    Json(const char* s) : data(std::string(s)) {}
    Json(std::string s) : data(std::move(s)) {}
    Json(JsonArray arr) : data(std::move(arr)) {}
    Json(JsonObject obj) : data(std::move(obj)) {}

    static Json array() { return {JsonArray{}}; }
    static Json object() { return {JsonObject{}}; }

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool isBool() const { return std::holds_alternative<bool>(data); }
    bool isInt() const { return std::holds_alternative<int64_t>(data); }
    bool isDouble() const { return std::holds_alternative<double>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isArray() const { return std::holds_alternative<JsonArray>(data); }
    bool isObject() const { return std::holds_alternative<JsonObject>(data); }

    bool asBool(bool def = false) const { return isBool() ? std::get<bool>(data) : def; }
    int64_t asInt(int64_t def = 0) const {
        if (isInt()) { return std::get<int64_t>(data);
}
        if (isDouble()) { return static_cast<int64_t>(std::get<double>(data));
}
        return def;
    }
    double asDouble(double def = 0.0) const {
        if (isDouble()) { return std::get<double>(data);
}
        if (isInt()) { return static_cast<double>(std::get<int64_t>(data));
}
        return def;
    }
    const std::string& asString() const {
        static const std::string empty;
        return isString() ? std::get<std::string>(data) : empty;
    }
    const JsonArray& asArray() const {
        static const JsonArray empty;
        return isArray() ? std::get<JsonArray>(data) : empty;
    }
    JsonArray& asArrayMut() {
        if (!isArray()) { data = JsonArray{};
}
        return std::get<JsonArray>(data);
    }
    const JsonObject& asObject() const {
        static const JsonObject empty;
        return isObject() ? std::get<JsonObject>(data) : empty;
    }
    JsonObject& asObjectMut() {
        if (!isObject()) { data = JsonObject{};
}
        return std::get<JsonObject>(data);
    }

    bool contains(const std::string& key) const {
        if (!isObject()) { return false;
}
        const auto& obj = std::get<JsonObject>(data);
        return obj.contains(key);
    }

    const Json& operator[](const std::string& key) const {
        static const Json nullJson;
        if (!isObject()) { return nullJson;
}
        const auto& obj = std::get<JsonObject>(data);
        auto const it = obj.find(key);
        return it != obj.end() ? it->second : nullJson;
    }

    Json& operator[](const std::string& key) {
        return asObjectMut()[key];
    }

    void push_back(Json val) {
        asArrayMut().push_back(std::move(val));
    }

    std::string dump() const;
    static Json parse(const std::string& text);
};

} // namespace nbuLSP

#endif
