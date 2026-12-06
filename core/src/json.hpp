// A small JSON reader and the number formatting for the writers.
//
// Enough for the control messages and the session logs: objects, arrays,
// strings, numbers, true, false, null. Numbers are read and written without
// the C locale getting in the way, so a decimal comma never appears.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace onlooker::json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<Value> array;
    std::map<std::string, Value, std::less<>> object;

    // The member called `key`, or nullptr. For anything but an object, nullptr.
    const Value* find(std::string_view key) const;
    bool is_number() const { return type == Type::Number; }
    bool is_string() const { return type == Type::String; }
    bool is_array() const { return type == Type::Array; }
};

// Parses one JSON value that fills the whole text (white space aside).
bool parse(std::string_view text, Value& out);

// Reads a number in JSON's format, independent of the C locale.
bool parse_number(std::string_view text, double& out);

// Appends v with `decimals` places after the point, or, with decimals < 0,
// the shortest form that reads back as the same double.
void append_number(std::string& out, double v, int decimals = -1);

// Appends s as a quoted JSON string.
void append_string(std::string& out, std::string_view s);

}  // namespace onlooker::json
