#pragma once

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace mhbox {

/**
 * 轻量 Header-Only UTF-8 JSON DOM（支持完整转义、\uXXXX、UTF-16 代理对与美化输出）。
 * 使用 std::vector<pair> 存储对象或 std::map 均可，这里用 std::vector<pair> 保持键插入顺序，
 * 让生成的 sing-box config.json 与 state.json 结构清晰可读。
 */
class JsonValue {
public:
    enum class Type {
        Null,
        Bool,
        Int,
        Double,
        String,
        Array,
        Object
    };

    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;

    JsonValue() : type_(Type::Null) {}
    JsonValue(std::nullptr_t) : type_(Type::Null) {}
    JsonValue(bool b) : type_(Type::Bool), boolVal_(b) {}
    JsonValue(int i) : type_(Type::Int), intVal_(i) {}
    JsonValue(int64_t i) : type_(Type::Int), intVal_(i) {}
    JsonValue(double d) : type_(Type::Double), doubleVal_(d) {}
    JsonValue(const char* s) : type_(Type::String), strVal_(s ? s : "") {}
    JsonValue(std::string s) : type_(Type::String), strVal_(std::move(s)) {}
    JsonValue(Array arr) : type_(Type::Array), arrVal_(std::move(arr)) {}
    JsonValue(Object obj) : type_(Type::Object), objVal_(std::move(obj)) {}

    static JsonValue makeObject() {
        JsonValue v;
        v.type_ = Type::Object;
        return v;
    }

    static JsonValue makeArray() {
        JsonValue v;
        v.type_ = Type::Array;
        return v;
    }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isInt() const { return type_ == Type::Int; }
    bool isDouble() const { return type_ == Type::Double; }
    bool isNumber() const { return type_ == Type::Int || type_ == Type::Double; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool(bool fallback = false) const {
        return type_ == Type::Bool ? boolVal_ : fallback;
    }

    int64_t asInt64(int64_t fallback = 0) const {
        if (type_ == Type::Int) return intVal_;
        if (type_ == Type::Double) return static_cast<int64_t>(doubleVal_);
        if (type_ == Type::String) {
            char* end = nullptr;
            long long v = std::strtoll(strVal_.c_str(), &end, 10);
            if (end != strVal_.c_str()) return v;
        }
        return fallback;
    }

    int asInt(int fallback = 0) const {
        return static_cast<int>(asInt64(fallback));
    }

    double asDouble(double fallback = 0.0) const {
        if (type_ == Type::Double) return doubleVal_;
        if (type_ == Type::Int) return static_cast<double>(intVal_);
        return fallback;
    }

    std::string asString(const std::string& fallback = "") const {
        if (type_ == Type::String) return strVal_;
        if (type_ == Type::Int) return std::to_string(intVal_);
        if (type_ == Type::Bool) return boolVal_ ? "true" : "false";
        return fallback;
    }

    const Array& asArray() const { return arrVal_; }
    Array& asArray() { return arrVal_; }
    const Object& asObject() const { return objVal_; }
    Object& asObject() { return objVal_; }

    void push_back(JsonValue v) {
        if (type_ != Type::Array) {
            type_ = Type::Array;
            arrVal_.clear();
        }
        arrVal_.push_back(std::move(v));
    }

    bool has(const std::string& key) const {
        if (type_ != Type::Object) return false;
        for (const auto& kv : objVal_) {
            if (kv.first == key) return true;
        }
        return false;
    }

    const JsonValue& at(const std::string& key) const {
        static const JsonValue kNull;
        if (type_ != Type::Object) return kNull;
        for (const auto& kv : objVal_) {
            if (kv.first == key) return kv.second;
        }
        return kNull;
    }

    JsonValue& operator[](const std::string& key) {
        if (type_ != Type::Object) {
            type_ = Type::Object;
            objVal_.clear();
        }
        for (auto& kv : objVal_) {
            if (kv.first == key) return kv.second;
        }
        objVal_.emplace_back(key, JsonValue());
        return objVal_.back().second;
    }

    std::string dump(int indent = 2) const {
        std::string out;
        out.reserve(256);
        dumpInternal(out, indent, 0);
        return out;
    }

    static bool parse(const std::string& text, JsonValue& out, std::string* err = nullptr) {
        Parser p(text);
        p.skipWs();
        // 兼容可能存在的 UTF-8 BOM
        if (p.pos + 3 <= text.size() &&
            static_cast<unsigned char>(text[p.pos]) == 0xEF &&
            static_cast<unsigned char>(text[p.pos + 1]) == 0xBB &&
            static_cast<unsigned char>(text[p.pos + 2]) == 0xBF) {
            p.pos += 3;
            p.skipWs();
        }
        if (!p.parseValue(out)) {
            if (err) *err = p.error;
            return false;
        }
        p.skipWs();
        if (p.pos != text.size()) {
            if (err) *err = "Unexpected trailing characters at pos " + std::to_string(p.pos);
            return false;
        }
        return true;
    }

private:
    Type type_ = Type::Null;
    bool boolVal_ = false;
    int64_t intVal_ = 0;
    double doubleVal_ = 0.0;
    std::string strVal_;
    Array arrVal_;
    Object objVal_;

    static void appendEscaped(std::string& out, const std::string& s) {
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
                break;
            }
        }
        out.push_back('"');
    }

    static void appendIndent(std::string& out, int indent, int level) {
        if (indent <= 0) return;
        out.append(static_cast<size_t>(indent * level), ' ');
    }

    void dumpInternal(std::string& out, int indent, int level) const {
        switch (type_) {
        case Type::Null:
            out += "null";
            break;
        case Type::Bool:
            out += boolVal_ ? "true" : "false";
            break;
        case Type::Int:
            out += std::to_string(intVal_);
            break;
        case Type::Double:
            if (!std::isfinite(doubleVal_)) {
                out += "null";
            } else {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "%.15g", doubleVal_);
                out += buf;
            }
            break;
        case Type::String:
            appendEscaped(out, strVal_);
            break;
        case Type::Array:
            if (arrVal_.empty()) {
                out += "[]";
                break;
            }
            out.push_back('[');
            if (indent > 0) out.push_back('\n');
            for (size_t i = 0; i < arrVal_.size(); ++i) {
                appendIndent(out, indent, level + 1);
                arrVal_[i].dumpInternal(out, indent, level + 1);
                if (i + 1 < arrVal_.size()) out.push_back(',');
                if (indent > 0) out.push_back('\n');
            }
            appendIndent(out, indent, level);
            out.push_back(']');
            break;
        case Type::Object:
            if (objVal_.empty()) {
                out += "{}";
                break;
            }
            out.push_back('{');
            if (indent > 0) out.push_back('\n');
            for (size_t i = 0; i < objVal_.size(); ++i) {
                appendIndent(out, indent, level + 1);
                appendEscaped(out, objVal_[i].first);
                out += (indent > 0) ? ": " : ":";
                objVal_[i].second.dumpInternal(out, indent, level + 1);
                if (i + 1 < objVal_.size()) out.push_back(',');
                if (indent > 0) out.push_back('\n');
            }
            appendIndent(out, indent, level);
            out.push_back('}');
            break;
        }
    }

    struct Parser {
        const std::string& s;
        size_t pos = 0;
        std::string error;

        explicit Parser(const std::string& str) : s(str) {}

        void skipWs() {
            while (pos < s.size()) {
                char c = s[pos];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                    ++pos;
                } else {
                    break;
                }
            }
        }

        bool fail(const std::string& msg) {
            error = msg + " at pos " + std::to_string(pos);
            return false;
        }

        bool parseHex4(uint32_t& out) {
            if (pos + 4 > s.size()) return fail("Incomplete \\u escape");
            out = 0;
            for (int i = 0; i < 4; ++i) {
                char c = s[pos++];
                out <<= 4;
                if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
                else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(10 + c - 'a');
                else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(10 + c - 'A');
                else return fail("Invalid hex digit");
            }
            return true;
        }

        static void appendUtf8(std::string& out, uint32_t cp) {
            if (cp <= 0x7F) {
                out.push_back(static_cast<char>(cp));
            } else if (cp <= 0x7FF) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp <= 0xFFFF) {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }

        bool parseString(std::string& out) {
            if (pos >= s.size() || s[pos] != '"') return fail("Expected '\"'");
            ++pos;
            out.clear();
            while (pos < s.size()) {
                char c = s[pos++];
                if (c == '"') return true;
                if (c == '\\') {
                    if (pos >= s.size()) return fail("Unexpected EOF after '\\'");
                    char e = s[pos++];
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
                        uint32_t code = 0;
                        if (!parseHex4(code)) return false;
                        if (code >= 0xD800 && code <= 0xDBFF) {
                            if (pos + 2 <= s.size() && s[pos] == '\\' && s[pos + 1] == 'u') {
                                pos += 2;
                                uint32_t low = 0;
                                if (!parseHex4(low)) return false;
                                if (low >= 0xDC00 && low <= 0xDFFF) {
                                    code = 0x10000 + (((code - 0xD800) << 10) | (low - 0xDC00));
                                }
                            }
                        }
                        appendUtf8(out, code);
                        break;
                    }
                    default:
                        return fail("Invalid escape character");
                    }
                } else {
                    out.push_back(c);
                }
            }
            return fail("Unterminated string");
        }

        bool parseNumber(JsonValue& out) {
            size_t start = pos;
            bool isFloat = false;
            if (pos < s.size() && s[pos] == '-') ++pos;
            if (pos >= s.size()) return fail("Invalid number");
            if (s[pos] == '0') {
                ++pos;
            } else if (std::isdigit(static_cast<unsigned char>(s[pos]))) {
                while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
            } else {
                return fail("Invalid number");
            }
            if (pos < s.size() && s[pos] == '.') {
                isFloat = true;
                ++pos;
                if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) {
                    return fail("Invalid fractional number");
                }
                while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
            }
            if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
                isFloat = true;
                ++pos;
                if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
                if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) {
                    return fail("Invalid exponent");
                }
                while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
            }
            std::string numStr = s.substr(start, pos - start);
            if (isFloat) {
                out = JsonValue(std::strtod(numStr.c_str(), nullptr));
            } else {
                out = JsonValue(static_cast<int64_t>(std::strtoll(numStr.c_str(), nullptr, 10)));
            }
            return true;
        }

        bool parseValue(JsonValue& out) {
            skipWs();
            if (pos >= s.size()) return fail("Unexpected EOF");
            char c = s[pos];
            if (c == '"') {
                std::string str;
                if (!parseString(str)) return false;
                out = JsonValue(std::move(str));
                return true;
            }
            if (c == '{') {
                ++pos;
                out = JsonValue::makeObject();
                skipWs();
                if (pos < s.size() && s[pos] == '}') {
                    ++pos;
                    return true;
                }
                while (pos < s.size()) {
                    skipWs();
                    std::string key;
                    if (!parseString(key)) return false;
                    skipWs();
                    if (pos >= s.size() || s[pos] != ':') return fail("Expected ':'");
                    ++pos;
                    JsonValue val;
                    if (!parseValue(val)) return false;
                    out[key] = std::move(val);
                    skipWs();
                    if (pos < s.size() && s[pos] == ',') {
                        ++pos;
                        continue;
                    }
                    if (pos < s.size() && s[pos] == '}') {
                        ++pos;
                        return true;
                    }
                    return fail("Expected ',' or '}'");
                }
                return fail("Unterminated object");
            }
            if (c == '[') {
                ++pos;
                out = JsonValue::makeArray();
                skipWs();
                if (pos < s.size() && s[pos] == ']') {
                    ++pos;
                    return true;
                }
                while (pos < s.size()) {
                    JsonValue val;
                    if (!parseValue(val)) return false;
                    out.push_back(std::move(val));
                    skipWs();
                    if (pos < s.size() && s[pos] == ',') {
                        ++pos;
                        continue;
                    }
                    if (pos < s.size() && s[pos] == ']') {
                        ++pos;
                        return true;
                    }
                    return fail("Expected ',' or ']'");
                }
                return fail("Unterminated array");
            }
            if (c == 't' && s.compare(pos, 4, "true") == 0) {
                pos += 4;
                out = JsonValue(true);
                return true;
            }
            if (c == 'f' && s.compare(pos, 5, "false") == 0) {
                pos += 5;
                out = JsonValue(false);
                return true;
            }
            if (c == 'n' && s.compare(pos, 4, "null") == 0) {
                pos += 4;
                out = JsonValue(nullptr);
                return true;
            }
            if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
                return parseNumber(out);
            }
            return fail("Unexpected token");
        }
    };
};

} // namespace mhbox
