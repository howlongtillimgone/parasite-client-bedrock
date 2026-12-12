#pragma once
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Minimal JSON value with parse/serialise, enough for config.json and signature files.
namespace pc::json {

struct Value;
using Object = std::map<std::string, Value>;
using Array = std::vector<Value>;

struct Value {
    std::variant<std::nullptr_t, bool, double, std::string, std::shared_ptr<Array>, std::shared_ptr<Object>> v{nullptr};

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : v(b) {}
    Value(double d) : v(d) {}
    Value(int i) : v((double)i) {}
    Value(std::string s) : v(std::move(s)) {}
    Value(const char* s) : v(std::string(s)) {}
    Value(Array a) : v(std::make_shared<Array>(std::move(a))) {}
    Value(Object o) : v(std::make_shared<Object>(std::move(o))) {}

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(v); }
    bool isBool() const { return std::holds_alternative<bool>(v); }
    bool isNumber() const { return std::holds_alternative<double>(v); }
    bool isString() const { return std::holds_alternative<std::string>(v); }
    bool isArray() const { return std::holds_alternative<std::shared_ptr<Array>>(v); }
    bool isObject() const { return std::holds_alternative<std::shared_ptr<Object>>(v); }

    bool asBool(bool def = false) const { return isBool() ? std::get<bool>(v) : def; }
    double asNumber(double def = 0) const { return isNumber() ? std::get<double>(v) : def; }
    std::string asString(std::string def = {}) const { return isString() ? std::get<std::string>(v) : def; }
    const Array* array() const { return isArray() ? std::get<std::shared_ptr<Array>>(v).get() : nullptr; }
    const Object* object() const { return isObject() ? std::get<std::shared_ptr<Object>>(v).get() : nullptr; }
    Object& objectMut();   // converts to object if needed
    Array& arrayMut();     // converts to array if needed

    const Value* find(std::string_view key) const;
};

std::optional<Value> parse(std::string_view text, std::string* error = nullptr);
std::string dump(const Value& v, int indent = 2);

} // namespace pc::json
