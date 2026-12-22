#include "core/json.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

const int kMaxDepth = 32;

void AppendUtf8(std::string& out, unsigned long code) {
    if (code < 0x80) {
        out.push_back(static_cast<char>(code));
    } else if (code < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

class Parser {
public:
    explicit Parser(const std::string& text) : text_(text) {}

    bool Parse(JsonValue& value) {
        SkipSpace();
        if (!Value(value, 0)) {
            return false;
        }
        SkipSpace();
        return position_ == text_.size();
    }

private:
    bool AtEnd() const { return position_ >= text_.size(); }
    char Peek() const { return AtEnd() ? '\0' : text_[position_]; }

    void SkipSpace() {
        while (!AtEnd() && std::strchr(" \t\r\n", text_[position_])) {
            ++position_;
        }
    }

    bool Word(const char* word) {
        const std::size_t length = std::strlen(word);
        if (text_.compare(position_, length, word) != 0) {
            return false;
        }
        position_ += length;
        return true;
    }

    bool Hex4(unsigned long& code) {
        if (position_ + 4 > text_.size()) {
            return false;
        }
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[position_++];
            code <<= 4;
            if (c >= '0' && c <= '9') code |= static_cast<unsigned long>(c - '0');
            else if (c >= 'a' && c <= 'f') code |= static_cast<unsigned long>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') code |= static_cast<unsigned long>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool String(std::string& out) {
        if (Peek() != '"') {
            return false;
        }
        ++position_;
        while (!AtEnd()) {
            const char c = text_[position_++];
            if (c == '"') {
                return true;
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (AtEnd()) {
                return false;
            }
            switch (text_[position_++]) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    unsigned long code = 0;
                    if (!Hex4(code)) {
                        return false;
                    }
                    // A character outside the basic plane comes as two halves.
                    if (code >= 0xD800 && code < 0xDC00 && Word("\\u")) {
                        unsigned long low = 0;
                        if (!Hex4(low) || low < 0xDC00 || low > 0xDFFF) {
                            return false;
                        }
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                    }
                    AppendUtf8(out, code);
                    break;
                }
                default:
                    return false;
            }
        }
        return false;  // no closing quote
    }

    bool Number(JsonValue& value) {
        const char* start = text_.c_str() + position_;
        char* end = nullptr;
        value.number = std::strtod(start, &end);
        if (end == start) {
            return false;
        }
        value.type = JsonValue::Type::Number;
        position_ += static_cast<std::size_t>(end - start);
        return true;
    }

    bool Value(JsonValue& value, int depth) {
        if (depth > kMaxDepth) {
            return false;
        }
        switch (Peek()) {
            case '{': {
                ++position_;
                value.type = JsonValue::Type::Object;
                SkipSpace();
                if (Peek() == '}') {
                    ++position_;
                    return true;
                }
                while (true) {
                    SkipSpace();
                    std::string key;
                    if (!String(key)) {
                        return false;
                    }
                    SkipSpace();
                    if (Peek() != ':') {
                        return false;
                    }
                    ++position_;
                    SkipSpace();
                    JsonValue member;
                    if (!Value(member, depth + 1)) {
                        return false;
                    }
                    value.keys.push_back(std::move(key));
                    value.items.push_back(std::move(member));
                    SkipSpace();
                    if (Peek() == ',') {
                        ++position_;
                        continue;
                    }
                    if (Peek() == '}') {
                        ++position_;
                        return true;
                    }
                    return false;
                }
            }
            case '[': {
                ++position_;
                value.type = JsonValue::Type::Array;
                SkipSpace();
                if (Peek() == ']') {
                    ++position_;
                    return true;
                }
                while (true) {
                    SkipSpace();
                    JsonValue item;
                    if (!Value(item, depth + 1)) {
                        return false;
                    }
                    value.items.push_back(std::move(item));
                    SkipSpace();
                    if (Peek() == ',') {
                        ++position_;
                        continue;
                    }
                    if (Peek() == ']') {
                        ++position_;
                        return true;
                    }
                    return false;
                }
            }
            case '"':
                value.type = JsonValue::Type::String;
                return String(value.text);
            case 't':
                value.type = JsonValue::Type::Bool;
                value.boolean = true;
                return Word("true");
            case 'f':
                value.type = JsonValue::Type::Bool;
                value.boolean = false;
                return Word("false");
            case 'n':
                value.type = JsonValue::Type::Null;
                return Word("null");
            default:
                return Number(value);
        }
    }

    const std::string& text_;
    std::size_t position_ = 0;
};

}  // namespace

const JsonValue* JsonValue::Find(const char* key) const {
    if (type != Type::Object) {
        return nullptr;
    }
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] == key) {
            return &items[i];
        }
    }
    return nullptr;
}

std::string JsonValue::String(const char* key) const {
    const JsonValue* member = Find(key);
    return member && member->type == Type::String ? member->text : std::string();
}

double JsonValue::Number(const char* key, double fallback) const {
    const JsonValue* member = Find(key);
    return member && member->type == Type::Number ? member->number : fallback;
}

bool ParseJson(const std::string& text, JsonValue& value) {
    value = JsonValue();
    return Parser(text).Parse(value);
}

std::string JsonQuote(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char escaped[8];
                    std::snprintf(escaped, sizeof(escaped), "\\u%04x", c);
                    out += escaped;
                } else {
                    out.push_back(c);  // UTF-8 passes as it is
                }
        }
    }
    out.push_back('"');
    return out;
}
