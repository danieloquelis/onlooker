#include "json.hpp"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <locale.h>
#if defined(__APPLE__)
#include <xlocale.h>
#endif

namespace onlooker::json {

namespace {

// strtod_l with the C locale: floating-point std::from_chars is missing from
// the C++ libraries this has to build with (Apple before macOS 26, NDK r27c).
locale_t c_locale() {
    static locale_t c = newlocale(LC_ALL_MASK, "C", static_cast<locale_t>(nullptr));
    return c;
}

class Parser {
public:
    explicit Parser(std::string_view text) : s_(text) {}

    bool document(Value& out) {
        if (!value(out, 0)) return false;
        space();
        return i_ == s_.size();
    }

private:
    static constexpr int kMaxDepth = 64;

    void space() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r')) i_++;
    }

    bool literal(std::string_view word) {
        if (s_.substr(i_, word.size()) != word) return false;
        i_ += word.size();
        return true;
    }

    bool value(Value& out, int depth) {
        if (depth > kMaxDepth) return false;
        space();
        if (i_ >= s_.size()) return false;
        char c = s_[i_];
        if (c == '{') return object(out, depth);
        if (c == '[') return array(out, depth);
        if (c == '"') {
            out.type = Value::Type::String;
            return string(out.string);
        }
        if (literal("true")) {
            out.type = Value::Type::Bool;
            out.boolean = true;
            return true;
        }
        if (literal("false")) {
            out.type = Value::Type::Bool;
            out.boolean = false;
            return true;
        }
        if (literal("null")) {
            out.type = Value::Type::Null;
            return true;
        }
        return number(out);
    }

    bool number(Value& out) {
        size_t start = i_;
        if (i_ < s_.size() && s_[i_] == '-') i_++;
        auto digits = [&] {
            size_t from = i_;
            while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') i_++;
            return i_ > from;
        };
        if (!digits()) return false;
        if (i_ < s_.size() && s_[i_] == '.') {
            i_++;
            if (!digits()) return false;
        }
        if (i_ < s_.size() && (s_[i_] == 'e' || s_[i_] == 'E')) {
            i_++;
            if (i_ < s_.size() && (s_[i_] == '+' || s_[i_] == '-')) i_++;
            if (!digits()) return false;
        }
        out.type = Value::Type::Number;
        return parse_number(s_.substr(start, i_ - start), out.number);
    }

    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool hex4(unsigned& cp) {
        if (i_ + 4 > s_.size()) return false;
        cp = 0;
        for (int k = 0; k < 4; k++) {
            char h = s_[i_++];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned>(h - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool string(std::string& out) {
        out.clear();
        i_++;   // the opening quote
        while (i_ < s_.size()) {
            char c = s_[i_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i_ >= s_.size()) return false;
            char e = s_[i_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned cp;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00) {   // a surrogate pair
                        unsigned low;
                        if (!literal("\\u") || !hex4(low) || low < 0xDC00 || low >= 0xE000) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else if (cp >= 0xDC00 && cp < 0xE000) {
                        return false;
                    }
                    utf8(out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    bool array(Value& out, int depth) {
        out.type = Value::Type::Array;
        i_++;
        space();
        if (i_ < s_.size() && s_[i_] == ']') {
            i_++;
            return true;
        }
        for (;;) {
            out.array.emplace_back();
            if (!value(out.array.back(), depth + 1)) return false;
            space();
            if (i_ >= s_.size()) return false;
            char c = s_[i_++];
            if (c == ']') return true;
            if (c != ',') return false;
        }
    }

    bool object(Value& out, int depth) {
        out.type = Value::Type::Object;
        i_++;
        space();
        if (i_ < s_.size() && s_[i_] == '}') {
            i_++;
            return true;
        }
        for (;;) {
            space();
            if (i_ >= s_.size() || s_[i_] != '"') return false;
            std::string key;
            if (!string(key)) return false;
            space();
            if (i_ >= s_.size() || s_[i_++] != ':') return false;
            Value v;
            if (!value(v, depth + 1)) return false;
            out.object[std::move(key)] = std::move(v);   // a repeated key: the last wins
            space();
            if (i_ >= s_.size()) return false;
            char c = s_[i_++];
            if (c == '}') return true;
            if (c != ',') return false;
        }
    }

    std::string_view s_;
    size_t i_ = 0;
};

}  // namespace

const Value* Value::find(std::string_view key) const {
    if (type != Type::Object) return nullptr;
    auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

bool parse(std::string_view text, Value& out) {
    out = Value{};
    return Parser(text).document(out);
}

bool parse_number(std::string_view text, double& out) {
    char buffer[64];
    if (text.empty() || text.size() >= sizeof buffer) return false;
    text.copy(buffer, text.size());
    buffer[text.size()] = 0;
    char* end = nullptr;
    out = strtod_l(buffer, &end, c_locale());
    return end == buffer + text.size() && std::isfinite(out);
}

void append_number(std::string& out, double v, int decimals) {
    if (!std::isfinite(v)) {
        out += "null";   // JSON has no infinity or NaN
        return;
    }
    char buffer[400];
    std::to_chars_result r = decimals < 0 ? std::to_chars(buffer, buffer + sizeof buffer, v)
                                          : std::to_chars(buffer, buffer + sizeof buffer, v,
                                                          std::chars_format::fixed, decimals);
    out.append(buffer, r.ptr);
}

void append_string(std::string& out, std::string_view s) {
    static const char* hex = "0123456789abcdef";
    out += '"';
    for (char c : s) {
        unsigned char u = static_cast<unsigned char>(c);
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (u < 0x20) {
            out += "\\u00";
            out += hex[u >> 4];
            out += hex[u & 15];
        } else out += c;
    }
    out += '"';
}

}  // namespace onlooker::json
