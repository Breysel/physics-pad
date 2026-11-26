#include "json.h"

#include <cstdlib>
#include <stdexcept>

namespace unsquare::json
{

const Value *Value::get(const std::string &key) const
{
    if (type != Type::Object)
        return nullptr;
    for (auto &kv : object)
        if (kv.first == key)
            return &kv.second;
    return nullptr;
}

double Value::numberOr(const std::string &key, double fallback) const
{
    auto v = get(key);
    return v && v->isNumber() ? v->number : fallback;
}

bool Value::boolOr(const std::string &key, bool fallback) const
{
    auto v = get(key);
    return v && v->isBool() ? v->boolean : fallback;
}

std::string Value::stringOr(const std::string &key, const std::string &fallback) const
{
    auto v = get(key);
    return v && v->isString() ? v->string : fallback;
}

namespace
{

struct Parser
{
    const std::string &t;
    size_t i = 0;

    [[noreturn]] void fail(const char *what) const
    {
        throw std::runtime_error(std::string("json: ") + what + " at byte " + std::to_string(i));
    }

    void space()
    {
        while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t'))
            ++i;
    }

    bool literal(const char *word)
    {
        size_t n = 0;
        while (word[n])
            ++n;
        if (t.compare(i, n, word) != 0)
            return false;
        i += n;
        return true;
    }

    static void utf8(std::string &out, unsigned cp)
    {
        if (cp < 0x80)
            out += char(cp);
        else if (cp < 0x800)
        {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
        else
        {
            out += char(0xF0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
    }

    unsigned hex4()
    {
        if (i + 4 > t.size())
            fail("short \\u escape");
        unsigned v = 0;
        for (int k = 0; k < 4; ++k)
        {
            char c = t[i++];
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= unsigned(c - 'A' + 10);
            else
                fail("bad \\u escape");
        }
        return v;
    }

    std::string str()
    {
        if (t[i] != '"')
            fail("expected a string");
        ++i;
        std::string out;
        while (true)
        {
            if (i >= t.size())
                fail("unterminated string");
            char c = t[i++];
            if (c == '"')
                return out;
            if (c != '\\')
            {
                out += c;
                continue;
            }
            if (i >= t.size())
                fail("unterminated escape");
            char e = t[i++];
            switch (e)
            {
            case '"':
            case '\\':
            case '/':
                out += e;
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u':
            {
                unsigned cp = hex4();
                if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < t.size() && t[i] == '\\' && t[i + 1] == 'u')
                {
                    i += 2;
                    unsigned lo = hex4();
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                utf8(out, cp);
                break;
            }
            default:
                fail("bad escape");
            }
        }
    }

    Value value(int depth)
    {
        if (depth > 64)
            fail("nested too deep");
        space();
        if (i >= t.size())
            fail("unexpected end");
        Value v;
        char c = t[i];
        if (c == '{')
        {
            v.type = Value::Type::Object;
            ++i;
            space();
            if (i < t.size() && t[i] == '}')
            {
                ++i;
                return v;
            }
            while (true)
            {
                space();
                auto key = str();
                space();
                if (i >= t.size() || t[i] != ':')
                    fail("expected ':'");
                ++i;
                v.object.emplace_back(std::move(key), value(depth + 1));
                space();
                if (i < t.size() && t[i] == ',')
                {
                    ++i;
                    continue;
                }
                if (i < t.size() && t[i] == '}')
                {
                    ++i;
                    return v;
                }
                fail("expected ',' or '}'");
            }
        }
        if (c == '[')
        {
            v.type = Value::Type::Array;
            ++i;
            space();
            if (i < t.size() && t[i] == ']')
            {
                ++i;
                return v;
            }
            while (true)
            {
                v.array.push_back(value(depth + 1));
                space();
                if (i < t.size() && t[i] == ',')
                {
                    ++i;
                    continue;
                }
                if (i < t.size() && t[i] == ']')
                {
                    ++i;
                    return v;
                }
                fail("expected ',' or ']'");
            }
        }
        if (c == '"')
        {
            v.type = Value::Type::String;
            v.string = str();
            return v;
        }
        if (literal("true"))
        {
            v.type = Value::Type::Bool;
            v.boolean = true;
            return v;
        }
        if (literal("false"))
        {
            v.type = Value::Type::Bool;
            return v;
        }
        if (literal("null"))
            return v;
        if (c == '-' || (c >= '0' && c <= '9'))
        {
            const char *start = t.c_str() + i;
            char *end = nullptr;
            v.number = std::strtod(start, &end);
            if (end == start)
                fail("bad number");
            i += size_t(end - start);
            v.type = Value::Type::Number;
            return v;
        }
        fail("unexpected character");
    }
};

} // namespace

Value parse(const std::string &text)
{
    Parser p{text};
    auto v = p.value(0);
    p.space();
    if (p.i != text.size())
        p.fail("trailing characters");
    return v;
}

} // namespace unsquare::json
