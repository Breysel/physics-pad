#pragma once
// A small JSON reader for the sound format: objects, arrays, strings, numbers, true, false, null.
// Daniel's own code, no outside dependencies (shared/sampler/README.md says why).

#include <string>
#include <utility>
#include <vector>

namespace unsquare::json
{

struct Value
{
    enum class Type
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<Value> array;
    std::vector<std::pair<std::string, Value>> object; // keeps the file's order

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isNumber() const { return type == Type::Number; }
    bool isString() const { return type == Type::String; }
    bool isBool() const { return type == Type::Bool; }

    /** The member with this key, or nullptr (also when this is not an object). */
    const Value *get(const std::string &key) const;
    double numberOr(const std::string &key, double fallback) const;
    bool boolOr(const std::string &key, bool fallback) const;
    std::string stringOr(const std::string &key, const std::string &fallback) const;
};

/** Parses a whole document. Throws std::runtime_error naming the byte offset of a mistake. */
Value parse(const std::string &text);

} // namespace unsquare::json
