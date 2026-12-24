#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ts3ve::json {

// Zero-dependency RFC 8259 JSON DOM parser & pretty serializer.
// Includes strict nesting depth limits and full UTF-8 / \uXXXX surrogate support.
class Value {
public:
    using Array = std::vector<Value>;
    using Object = std::map<std::string, Value>;

    Value() = default;
    Value(std::nullptr_t) : data_(std::monostate{}) {}
    Value(bool b) : data_(b) {}
    Value(double d) : data_(d) {}
    Value(int i) : data_(static_cast<double>(i)) {}
    Value(std::string s) : data_(std::move(s)) {}
    Value(const char* s) : data_(std::string(s ? s : "")) {}
    Value(Array a) : data_(std::move(a)) {}
    Value(Object o) : data_(std::move(o)) {}

    bool IsNull() const noexcept { return std::holds_alternative<std::monostate>(data_); }
    bool IsBool() const noexcept { return std::holds_alternative<bool>(data_); }
    bool IsNumber() const noexcept { return std::holds_alternative<double>(data_); }
    bool IsString() const noexcept { return std::holds_alternative<std::string>(data_); }
    bool IsArray() const noexcept { return std::holds_alternative<Array>(data_); }
    bool IsObject() const noexcept { return std::holds_alternative<Object>(data_); }

    bool AsBool(bool fallback = false) const noexcept {
        return IsBool() ? std::get<bool>(data_) : fallback;
    }
    double AsNumber(double fallback = 0.0) const noexcept {
        return IsNumber() ? std::get<double>(data_) : fallback;
    }
    float AsFloat(float fallback = 0.0f) const noexcept {
        return IsNumber() ? static_cast<float>(std::get<double>(data_)) : fallback;
    }
    int AsInt(int fallback = 0) const noexcept {
        return IsNumber() ? static_cast<int>(std::get<double>(data_)) : fallback;
    }
    const std::string& AsString() const noexcept {
        static const std::string kEmpty;
        return IsString() ? std::get<std::string>(data_) : kEmpty;
    }
    const Array& AsArray() const noexcept {
        static const Array kEmpty;
        return IsArray() ? std::get<Array>(data_) : kEmpty;
    }
    const Object& AsObject() const noexcept {
        static const Object kEmpty;
        return IsObject() ? std::get<Object>(data_) : kEmpty;
    }

    const Value* Find(const std::string& key) const noexcept {
        if (!IsObject()) {
            return nullptr;
        }
        const auto& obj = std::get<Object>(data_);
        const auto it = obj.find(key);
        return (it != obj.end()) ? &it->second : nullptr;
    }

    static Value MakeObject() { return Value(Object{}); }
    static Value MakeArray() { return Value(Array{}); }

    Value& Set(const std::string& key, Value val) {
        if (!IsObject()) {
            data_ = Object{};
        }
        std::get<Object>(data_)[key] = std::move(val);
        return *this;
    }

private:
    std::variant<std::monostate, bool, double, std::string, Array, Object> data_;
};

struct ParseResult {
    bool ok = false;
    Value root;
    std::string error;
    std::size_t errorOffset = 0;
};

ParseResult Parse(std::string_view input, int maxDepth = 32);
std::string Stringify(const Value& value, int indentSpaces = 2);

} // namespace ts3ve::json
