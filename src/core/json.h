#pragma once

#include <string>
#include <vector>

// Just enough JSON to talk to the Idem server: read an answer, and write a
// string safely (a password may hold a quote or a backslash).
// All text is UTF-8.
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<JsonValue> items;   // of an array, or the values of an object
    std::vector<std::string> keys;  // of an object: keys[i] names items[i]

    // The member of an object; null when this is not an object or has no such key.
    const JsonValue* Find(const char* key) const;
    // The text of a string member; empty when it is missing or not a string.
    std::string String(const char* key) const;
    // A number member; "fallback" when it is missing or not a number.
    double Number(const char* key, double fallback) const;
};

// Returns false when the text is not valid JSON.
bool ParseJson(const std::string& text, JsonValue& value);

// The text between quotes, with everything JSON requires escaped.
std::string JsonQuote(const std::string& text);
