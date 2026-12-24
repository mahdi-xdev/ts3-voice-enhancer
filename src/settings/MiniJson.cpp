#include "settings/MiniJson.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <system_error>

namespace ts3ve::json {

namespace {

void AppendUtf8(std::string& out, std::uint32_t codePoint) {
    if (codePoint <= 0x7Fu) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | ((codePoint >> 6) & 0x1Fu)));
        out.push_back(static_cast<char>(0x80u | (codePoint & 0x3Fu)));
    } else if (codePoint <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | ((codePoint >> 12) & 0x0Fu)));
        out.push_back(static_cast<char>(0x80u | ((codePoint >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (codePoint & 0x3Fu)));
    } else if (codePoint <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | ((codePoint >> 18) & 0x07u)));
        out.push_back(static_cast<char>(0x80u | ((codePoint >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((codePoint >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (codePoint & 0x3Fu)));
    }
}

class Parser {
public:
    Parser(std::string_view input, int maxDepth)
        : input_(input), maxDepth_(maxDepth > 0 ? maxDepth : 32) {}

    ParseResult Run() {
        SkipWhitespace();
        // Strip UTF-8 BOM if present.
        if (input_.size() >= 3
            && static_cast<unsigned char>(input_[0]) == 0xEF
            && static_cast<unsigned char>(input_[1]) == 0xBB
            && static_cast<unsigned char>(input_[2]) == 0xBF) {
            pos_ = 3;
            SkipWhitespace();
        }

        Value root;
        if (!ParseValue(root, 0)) {
            return {false, {}, error_, pos_};
        }
        SkipWhitespace();
        if (pos_ != input_.size()) {
            Fail("Unexpected trailing characters.");
            return {false, {}, error_, pos_};
        }
        return {true, std::move(root), {}, 0};
    }

private:
    bool Fail(std::string msg) {
        if (error_.empty()) {
            error_ = std::move(msg);
        }
        return false;
    }

    void SkipWhitespace() noexcept {
        while (pos_ < input_.size()) {
            const char c = input_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool Consume(char expected) noexcept {
        if (pos_ < input_.size() && input_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool MatchLiteral(std::string_view lit) noexcept {
        if (input_.substr(pos_, lit.size()) == lit) {
            pos_ += lit.size();
            return true;
        }
        return false;
    }

    bool ParseHex4(std::uint32_t& out) noexcept {
        if (pos_ + 4 > input_.size()) {
            return false;
        }
        std::uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = input_[pos_ + static_cast<std::size_t>(i)];
            val <<= 4;
            if (c >= '0' && c <= '9') {
                val |= static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                val |= static_cast<std::uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                val |= static_cast<std::uint32_t>(c - 'A' + 10);
            } else {
                return false;
            }
        }
        pos_ += 4;
        out = val;
        return true;
    }

    bool ParseString(std::string& out) {
        out.clear();
        if (!Consume('"')) {
            return Fail("Expected '\"' to start string.");
        }
        while (pos_ < input_.size()) {
            const unsigned char ch = static_cast<unsigned char>(input_[pos_++]);
            if (ch == '"') {
                return true;
            }
            if (ch < 0x20u) {
                return Fail("Unescaped control character in string.");
            }
            if (ch == '\\') {
                if (pos_ >= input_.size()) {
                    return Fail("Unterminated escape sequence.");
                }
                const char esc = input_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        std::uint32_t cp = 0;
                        if (!ParseHex4(cp)) {
                            return Fail("Invalid \\uXXXX escape.");
                        }
                        if (cp >= 0xD800u && cp <= 0xDBFFu) {
                            if (pos_ + 2 > input_.size() || input_[pos_] != '\\' || input_[pos_ + 1] != 'u') {
                                return Fail("Missing low surrogate after high surrogate.");
                            }
                            pos_ += 2;
                            std::uint32_t low = 0;
                            if (!ParseHex4(low) || low < 0xDC00u || low > 0xDFFFu) {
                                return Fail("Invalid low surrogate.");
                            }
                            cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                            return Fail("Unexpected unpaired low surrogate.");
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default:
                        return Fail("Unknown escape character.");
                }
            } else {
                out.push_back(static_cast<char>(ch));
            }
        }
        return Fail("Unterminated string literal.");
    }

    bool ParseNumber(Value& out) {
        const std::size_t start = pos_;
        if (pos_ < input_.size() && input_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= input_.size()) {
            return Fail("Incomplete number.");
        }
        if (input_[pos_] == '0') {
            ++pos_;
            if (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                return Fail("Leading zeros are not allowed in JSON numbers.");
            }
        } else if (input_[pos_] >= '1' && input_[pos_] <= '9') {
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                ++pos_;
            }
        } else {
            return Fail("Invalid number literal.");
        }

        if (pos_ < input_.size() && input_[pos_] == '.') {
            ++pos_;
            if (pos_ >= input_.size() || input_[pos_] < '0' || input_[pos_] > '9') {
                return Fail("Expected digits after decimal point.");
            }
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                ++pos_;
            }
        }

        if (pos_ < input_.size() && (input_[pos_] == 'e' || input_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= input_.size() || input_[pos_] < '0' || input_[pos_] > '9') {
                return Fail("Expected digits in exponent.");
            }
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                ++pos_;
            }
        }

        const char* first = input_.data() + start;
        const char* last = input_.data() + pos_;
        double num = 0.0;
        const auto fcRes = std::from_chars(first, last, num);
        if (fcRes.ec != std::errc{} || fcRes.ptr != last || !std::isfinite(num)) {
            return Fail("Number out of finite double range.");
        }
        out = Value(num);
        return true;
    }

    bool ParseArray(Value& out, int depth) {
        if (depth >= maxDepth_) {
            return Fail("Maximum JSON nesting depth exceeded.");
        }
        ++pos_; // skip '['
        Value::Array arr;
        SkipWhitespace();
        if (Consume(']')) {
            out = Value(std::move(arr));
            return true;
        }
        while (true) {
            SkipWhitespace();
            Value elem;
            if (!ParseValue(elem, depth + 1)) {
                return false;
            }
            arr.push_back(std::move(elem));
            SkipWhitespace();
            if (Consume(']')) {
                out = Value(std::move(arr));
                return true;
            }
            if (!Consume(',')) {
                return Fail("Expected ',' or ']' in array.");
            }
        }
    }

    bool ParseObject(Value& out, int depth) {
        if (depth >= maxDepth_) {
            return Fail("Maximum JSON nesting depth exceeded.");
        }
        ++pos_; // skip '{'
        Value::Object obj;
        SkipWhitespace();
        if (Consume('}')) {
            out = Value(std::move(obj));
            return true;
        }
        while (true) {
            SkipWhitespace();
            std::string key;
            if (!ParseString(key)) {
                return false;
            }
            SkipWhitespace();
            if (!Consume(':')) {
                return Fail("Expected ':' after object key.");
            }
            SkipWhitespace();
            Value val;
            if (!ParseValue(val, depth + 1)) {
                return false;
            }
            obj[std::move(key)] = std::move(val);
            SkipWhitespace();
            if (Consume('}')) {
                out = Value(std::move(obj));
                return true;
            }
            if (!Consume(',')) {
                return Fail("Expected ',' or '}' in object.");
            }
        }
    }

    bool ParseValue(Value& out, int depth) {
        SkipWhitespace();
        if (pos_ >= input_.size()) {
            return Fail("Unexpected end of JSON input.");
        }
        const char c = input_[pos_];
        if (c == '{') return ParseObject(out, depth);
        if (c == '[') return ParseArray(out, depth);
        if (c == '"') {
            std::string s;
            if (!ParseString(s)) {
                return false;
            }
            out = Value(std::move(s));
            return true;
        }
        if (c == 't') {
            if (!MatchLiteral("true")) return Fail("Invalid literal.");
            out = Value(true);
            return true;
        }
        if (c == 'f') {
            if (!MatchLiteral("false")) return Fail("Invalid literal.");
            out = Value(false);
            return true;
        }
        if (c == 'n') {
            if (!MatchLiteral("null")) return Fail("Invalid literal.");
            out = Value(nullptr);
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return ParseNumber(out);
        }
        return Fail("Unexpected character in JSON value.");
    }

    std::string_view input_;
    std::size_t pos_ = 0;
    int maxDepth_ = 32;
    std::string error_;
};

void WriteEscapedString(std::string& out, std::string_view s) {
    out.push_back('"');
    for (unsigned char ch : s) {
        switch (ch) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20u) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", ch);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    out.push_back('"');
}

void WriteIndent(std::string& out, int level, int indentSpaces) {
    if (indentSpaces > 0) {
        out.append(static_cast<std::size_t>(level * indentSpaces), ' ');
    }
}

void WriteValue(std::string& out, const Value& v, int level, int indentSpaces) {
    if (v.IsNull()) {
        out += "null";
    } else if (v.IsBool()) {
        out += v.AsBool() ? "true" : "false";
    } else if (v.IsNumber()) {
        const double d = v.AsNumber();
        if (!std::isfinite(d)) {
            out += "0";
        } else if (std::floor(d) == d && std::abs(d) < 9.0e15) {
            char buf[32];
            const auto res = std::to_chars(buf, buf + sizeof(buf), static_cast<long long>(d));
            if (res.ec == std::errc{}) {
                out.append(buf, static_cast<std::size_t>(res.ptr - buf));
            } else {
                out += "0";
            }
        } else {
            char buf[64];
            const auto res = std::to_chars(buf, buf + sizeof(buf), d, std::chars_format::general, 6);
            if (res.ec == std::errc{}) {
                out.append(buf, static_cast<std::size_t>(res.ptr - buf));
            } else {
                out += "0";
            }
        }
    } else if (v.IsString()) {
        WriteEscapedString(out, v.AsString());
    } else if (v.IsArray()) {
        const auto& arr = v.AsArray();
        if (arr.empty()) {
            out += "[]";
            return;
        }
        out.push_back('[');
        if (indentSpaces > 0) out.push_back('\n');
        for (std::size_t i = 0; i < arr.size(); ++i) {
            WriteIndent(out, level + 1, indentSpaces);
            WriteValue(out, arr[i], level + 1, indentSpaces);
            if (i + 1 < arr.size()) out.push_back(',');
            if (indentSpaces > 0) out.push_back('\n');
        }
        WriteIndent(out, level, indentSpaces);
        out.push_back(']');
    } else if (v.IsObject()) {
        const auto& obj = v.AsObject();
        if (obj.empty()) {
            out += "{}";
            return;
        }
        out.push_back('{');
        if (indentSpaces > 0) out.push_back('\n');
        std::size_t idx = 0;
        for (const auto& [k, val] : obj) {
            WriteIndent(out, level + 1, indentSpaces);
            WriteEscapedString(out, k);
            out += (indentSpaces > 0) ? ": " : ":";
            WriteValue(out, val, level + 1, indentSpaces);
            if (++idx < obj.size()) out.push_back(',');
            if (indentSpaces > 0) out.push_back('\n');
        }
        WriteIndent(out, level, indentSpaces);
        out.push_back('}');
    }
}

} // namespace

ParseResult Parse(std::string_view input, int maxDepth) {
    Parser parser(input, maxDepth);
    return parser.Run();
}

std::string Stringify(const Value& value, int indentSpaces) {
    std::string out;
    out.reserve(512);
    WriteValue(out, value, 0, indentSpaces);
    if (indentSpaces > 0) {
        out.push_back('\n');
    }
    return out;
}

} // namespace ts3ve::json
