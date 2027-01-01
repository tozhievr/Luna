// LunaLint: JSON value, parser, writer and the TOML subset used by lint.toml.
// No dependency on the compiler frontend (RFC-0001 §20.1: src/report,
// src/config).
export module LunaLint.Json;

import std;

export namespace lunalint::json
{
    class Value;
    using Array = std::vector<Value>;

    // Objects keep insertion order; the canonical writer sorts nothing, callers
    // that need canonical order insert keys in canonical order.
    class Value final
    {
      public:

        enum class Kind : std::uint8_t
        {
            Null,
            Bool,
            Int,
            Real,
            String,
            Array,
            Object
        };

        Value() = default;

        Value(std::nullptr_t)
        {}

        Value(bool b)
            : kind_(Kind::Bool)
            , int_(b ? 1 : 0)
        {}

        Value(int i)
            : kind_(Kind::Int)
            , int_(i)
        {}

        Value(unsigned i)
            : kind_(Kind::Int)
            , int_(i)
        {}

        Value(std::int64_t i)
            : kind_(Kind::Int)
            , int_(i)
        {}

        Value(std::uint64_t i)
            : kind_(Kind::Int)
            , int_(static_cast<std::int64_t>(i))
        {}

        Value(double d)
            : kind_(Kind::Real)
            , real_(d)
        {}

        Value(char const* s)
            : kind_(Kind::String)
            , str_(s)
        {}

        Value(std::string s)
            : kind_(Kind::String)
            , str_(std::move(s))
        {}

        Value(std::string_view s)
            : kind_(Kind::String)
            , str_(s)
        {}

        [[nodiscard]] static Value array()
        {
            Value v;
            v.kind_ = Kind::Array;
            return v;
        }

        [[nodiscard]] static Value object()
        {
            Value v;
            v.kind_ = Kind::Object;
            return v;
        }

        [[nodiscard]] Kind kind() const noexcept
        {
            return kind_;
        }

        [[nodiscard]] bool is_null() const noexcept
        {
            return kind_ == Kind::Null;
        }

        [[nodiscard]] bool is_bool() const noexcept
        {
            return kind_ == Kind::Bool;
        }

        [[nodiscard]] bool is_int() const noexcept
        {
            return kind_ == Kind::Int;
        }

        [[nodiscard]] bool is_string() const noexcept
        {
            return kind_ == Kind::String;
        }

        [[nodiscard]] bool is_array() const noexcept
        {
            return kind_ == Kind::Array;
        }

        [[nodiscard]] bool is_object() const noexcept
        {
            return kind_ == Kind::Object;
        }

        [[nodiscard]] bool as_bool(bool dflt = false) const noexcept
        {
            return kind_ == Kind::Bool ? int_ != 0 : dflt;
        }

        [[nodiscard]] std::int64_t as_int(std::int64_t dflt = 0) const noexcept
        {
            return kind_ == Kind::Int ? int_ : dflt;
        }

        [[nodiscard]] std::string const& as_string() const noexcept
        {
            return str_;
        }

        [[nodiscard]] std::string str_or(std::string dflt) const
        {
            return kind_ == Kind::String ? str_ : dflt;
        }

        [[nodiscard]] std::vector<Value> const& items() const noexcept
        {
            return items_;
        }

        [[nodiscard]] std::vector<Value>& items() noexcept
        {
            return items_;
        }

        [[nodiscard]] std::vector<std::string> const& keys() const noexcept
        {
            return keys_;
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return items_.size();
        }

        // Array append.
        Value& push(Value v)
        {
            items_.push_back(std::move(v));
            return items_.back();
        }

        // Object set: replaces an existing key, otherwise appends.
        Value& set(std::string key, Value v)
        {
            for (std::size_t i = 0; i < keys_.size(); ++i)
            {
                if (keys_[i] == key)
                {
                    items_[i] = std::move(v);
                    return items_[i];
                }
            }
            keys_.push_back(std::move(key));
            items_.push_back(std::move(v));
            return items_.back();
        }

        [[nodiscard]] Value const* find(std::string_view key) const noexcept
        {
            if (kind_ != Kind::Object)
            {
                return nullptr;
            }
            for (std::size_t i = 0; i < keys_.size(); ++i)
            {
                if (keys_[i] == key)
                {
                    return &items_[i];
                }
            }
            return nullptr;
        }

        [[nodiscard]] Value* find(std::string_view key) noexcept
        {
            return const_cast<Value*>(std::as_const(*this).find(key));
        }

        friend bool operator==(Value const&, Value const&) = default;

      private:

        Kind                     kind_ = Kind::Null;
        std::int64_t             int_  = 0;
        double                   real_ = 0;
        std::string              str_;
        std::vector<Value>       items_;
        std::vector<std::string> keys_;
    };

    inline void escape_into(std::string& out, std::string_view s)
    {
        out.push_back('"');
        for (unsigned char c : s)
        {
            switch (c)
            {
                case '"':
                    out += "\\\"";
                    break;
                case '\\':
                    out += "\\\\";
                    break;
                case '\n':
                    out += "\\n";
                    break;
                case '\r':
                    out += "\\r";
                    break;
                case '\t':
                    out += "\\t";
                    break;
                default:
                    if (c < 0x20)
                    {
                        out +=
                            std::format("\\u{:04x}", static_cast<unsigned>(c));
                    }
                    else
                    {
                        out.push_back(static_cast<char>(c));
                    }
            }
        }
        out.push_back('"');
    }

    inline void write_into(
        std::string& out,
        Value const& v,
        int          indent,
        int          depth
    )
    {
        auto nl = [&](int d)
        {
            if (indent < 0)
            {
                return;
            }
            out.push_back('\n');
            out.append(static_cast<std::size_t>(d * indent), ' ');
        };
        switch (v.kind())
        {
            case Value::Kind::Null:
                out += "null";
                break;
            case Value::Kind::Bool:
                out += v.as_bool() ? "true" : "false";
                break;
            case Value::Kind::Int:
                out += std::to_string(v.as_int());
                break;
            case Value::Kind::Real:
                out += "0";
                break;
            case Value::Kind::String:
                escape_into(out, v.as_string());
                break;
            case Value::Kind::Array:
            {
                if (v.size() == 0)
                {
                    out += "[]";
                    break;
                }
                // Arrays of scalars stay on one line to keep spans readable.
                bool scalar = std::ranges::all_of(
                    v.items(),
                    [](Value const& x)
                    {
                        return !x.is_array() && !x.is_object();
                    }
                );
                out.push_back('[');
                for (std::size_t i = 0; i < v.size(); ++i)
                {
                    if (i)
                    {
                        out += scalar && indent >= 0 ? ", " : ",";
                    }
                    if (!scalar)
                    {
                        nl(depth + 1);
                    }
                    write_into(out, v.items()[i], indent, depth + 1);
                }
                if (!scalar)
                {
                    nl(depth);
                }
                out.push_back(']');
                break;
            }
            case Value::Kind::Object:
            {
                if (v.size() == 0)
                {
                    out += "{}";
                    break;
                }
                out.push_back('{');
                for (std::size_t i = 0; i < v.size(); ++i)
                {
                    if (i)
                    {
                        out.push_back(',');
                    }
                    nl(depth + 1);
                    escape_into(out, v.keys()[i]);
                    out += indent >= 0 ? ": " : ":";
                    write_into(out, v.items()[i], indent, depth + 1);
                }
                nl(depth);
                out.push_back('}');
                break;
            }
        }
    }

    // indent < 0 → compact.
    [[nodiscard]] inline std::string write(Value const& v, int indent = 2)
    {
        std::string out;
        write_into(out, v, indent, 0);
        return out;
    }

    struct ParseError
    {
        std::string message;
        std::size_t offset = 0;
    };

    template <class T>
    struct Parsed
    {
        std::optional<T> value;
        ParseError       error;

        explicit operator bool() const noexcept
        {
            return value.has_value();
        }
    };

    class Parser final
    {
      public:

        explicit Parser(std::string_view s)
            : s_(s)
        {}

        [[nodiscard]] Parsed<Value> run()
        {
            skip();
            auto v = parse_value(0);
            if (!v)
            {
                return {std::nullopt, err_};
            }
            skip();
            if (p_ != s_.size())
            {
                return {
                    std::nullopt,
                    {"trailing characters after JSON document", p_}
                };
            }
            return {std::move(v), {}};
        }

      private:

        std::string_view s_;
        std::size_t      p_ = 0;
        ParseError       err_;

        void skip()
        {
            while (p_ < s_.size()
                   && (s_[p_] == ' ' || s_[p_] == '\t' || s_[p_] == '\n'
                       || s_[p_] == '\r'))
            {
                ++p_;
            }
        }

        std::optional<Value> fail(std::string m)
        {
            err_ = {std::move(m), p_};
            return std::nullopt;
        }

        static void put_utf8(std::string& o, char32_t c)
        {
            if (c < 0x80)
            {
                o.push_back(static_cast<char>(c));
            }
            else if (c < 0x800)
            {
                o.push_back(static_cast<char>(0xC0 | (c >> 6)));
                o.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
            else if (c < 0x10000)
            {
                o.push_back(static_cast<char>(0xE0 | (c >> 12)));
                o.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
                o.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
            else
            {
                o.push_back(static_cast<char>(0xF0 | (c >> 18)));
                o.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
                o.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
                o.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
        }

        std::optional<unsigned> hex4()
        {
            if (p_ + 4 > s_.size())
            {
                return std::nullopt;
            }
            unsigned v = 0;
            for (int i = 0; i < 4; ++i)
            {
                char c = s_[p_++];
                v <<= 4;
                if (c >= '0' && c <= '9')
                {
                    v |= static_cast<unsigned>(c - '0');
                }
                else if (c >= 'a' && c <= 'f')
                {
                    v |= static_cast<unsigned>(c - 'a' + 10);
                }
                else if (c >= 'A' && c <= 'F')
                {
                    v |= static_cast<unsigned>(c - 'A' + 10);
                }
                else
                {
                    return std::nullopt;
                }
            }
            return v;
        }

        std::optional<std::string> parse_string()
        {
            ++p_;  // opening quote
            std::string out;
            while (p_ < s_.size())
            {
                unsigned char c = static_cast<unsigned char>(s_[p_++]);
                if (c == '"')
                {
                    return out;
                }
                if (c < 0x20)
                {
                    err_ = {"control character in string", p_ - 1};
                    return std::nullopt;
                }
                if (c != '\\')
                {
                    out.push_back(static_cast<char>(c));
                    continue;
                }
                if (p_ >= s_.size())
                {
                    break;
                }
                char e = s_[p_++];
                switch (e)
                {
                    case '"':
                        out.push_back('"');
                        break;
                    case '\\':
                        out.push_back('\\');
                        break;
                    case '/':
                        out.push_back('/');
                        break;
                    case 'b':
                        out.push_back('\b');
                        break;
                    case 'f':
                        out.push_back('\f');
                        break;
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    case 'u':
                    {
                        auto h = hex4();
                        if (!h)
                        {
                            err_ = {"bad \\u escape", p_};
                            return std::nullopt;
                        }
                        char32_t cp = *h;
                        if (cp >= 0xD800 && cp < 0xDC00)
                        {
                            if (p_ + 1 < s_.size() && s_[p_] == '\\'
                                && s_[p_ + 1] == 'u')
                            {
                                p_ += 2;
                                auto lo = hex4();
                                if (!lo || *lo < 0xDC00 || *lo > 0xDFFF)
                                {
                                    err_ = {"bad surrogate pair", p_};
                                    return std::nullopt;
                                }
                                cp = 0x10000 + ((cp - 0xD800) << 10)
                                     + (*lo - 0xDC00);
                            }
                            else
                            {
                                err_ = {"lone surrogate", p_};
                                return std::nullopt;
                            }
                        }
                        put_utf8(out, cp);
                        break;
                    }
                    default:
                        err_ = {"bad escape", p_ - 1};
                        return std::nullopt;
                }
            }
            err_ = {"unterminated string", p_};
            return std::nullopt;
        }

        std::optional<Value> parse_value(int depth)
        {
            if (depth > 256)
            {
                return fail("nesting too deep");
            }
            if (p_ >= s_.size())
            {
                return fail("unexpected end of input");
            }
            char c = s_[p_];
            if (c == '{')
            {
                ++p_;
                auto obj = Value::object();
                skip();
                if (p_ < s_.size() && s_[p_] == '}')
                {
                    ++p_;
                    return obj;
                }
                for (;;)
                {
                    skip();
                    if (p_ >= s_.size() || s_[p_] != '"')
                    {
                        return fail("object key expected");
                    }
                    auto k = parse_string();
                    if (!k)
                    {
                        return std::nullopt;
                    }
                    if (obj.find(*k))
                    {
                        return fail("duplicate object key '" + *k + "'");
                    }
                    skip();
                    if (p_ >= s_.size() || s_[p_] != ':')
                    {
                        return fail("':' expected");
                    }
                    ++p_;
                    skip();
                    auto v = parse_value(depth + 1);
                    if (!v)
                    {
                        return std::nullopt;
                    }
                    obj.set(std::move(*k), std::move(*v));
                    skip();
                    if (p_ < s_.size() && s_[p_] == ',')
                    {
                        ++p_;
                        continue;
                    }
                    if (p_ < s_.size() && s_[p_] == '}')
                    {
                        ++p_;
                        return obj;
                    }
                    return fail("',' or '}' expected");
                }
            }
            if (c == '[')
            {
                ++p_;
                auto arr = Value::array();
                skip();
                if (p_ < s_.size() && s_[p_] == ']')
                {
                    ++p_;
                    return arr;
                }
                for (;;)
                {
                    skip();
                    auto v = parse_value(depth + 1);
                    if (!v)
                    {
                        return std::nullopt;
                    }
                    arr.push(std::move(*v));
                    skip();
                    if (p_ < s_.size() && s_[p_] == ',')
                    {
                        ++p_;
                        continue;
                    }
                    if (p_ < s_.size() && s_[p_] == ']')
                    {
                        ++p_;
                        return arr;
                    }
                    return fail("',' or ']' expected");
                }
            }
            if (c == '"')
            {
                auto s = parse_string();
                if (!s)
                {
                    return std::nullopt;
                }
                return Value(std::move(*s));
            }
            if (s_.substr(p_, 4) == "true")
            {
                p_ += 4;
                return Value(true);
            }
            if (s_.substr(p_, 5) == "false")
            {
                p_ += 5;
                return Value(false);
            }
            if (s_.substr(p_, 4) == "null")
            {
                p_ += 4;
                return Value(nullptr);
            }
            if (c == '-' || (c >= '0' && c <= '9'))
            {
                std::size_t b = p_;
                if (s_[p_] == '-')
                {
                    ++p_;
                }
                while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9')
                {
                    ++p_;
                }
                if (p_ < s_.size()
                    && (s_[p_] == '.' || s_[p_] == 'e' || s_[p_] == 'E'))
                {
                    return fail(
                        "non-integer numbers are not used by LunaLint schemas"
                    );
                }
                std::int64_t v = 0;
                auto [ptr, ec] =
                    std::from_chars(s_.data() + b, s_.data() + p_, v);
                if (ec != std::errc{} || ptr != s_.data() + p_)
                {
                    return fail("bad integer");
                }
                return Value(v);
            }
            return fail("unexpected character");
        }
    };

    [[nodiscard]] inline Parsed<Value> parse(std::string_view text)
    {
        if (text.starts_with("\xEF\xBB\xBF"))
        {
            text.remove_prefix(
                3
            );  // tolerate a UTF-8 BOM in documents (never in sources)
        }
        return Parser(text).run();
    }

    // ───────────────────────── TOML subset ─────────────────────────
    // Supported: comments, `key = value`, quoted/bare/dotted keys, [table],
    // [[array.of.tables]], basic and literal strings, integers, booleans,
    // (nested, multi-line) arrays. Not supported: inline tables, dates, floats,
    // multi-line strings. They are rejected with a precise message instead of
    // being misread.

    class TomlParser final
    {
      public:

        explicit TomlParser(std::string_view s)
            : s_(s)
        {}

        [[nodiscard]] Parsed<Value> run()
        {
            Value  root  = Value::object();
            Value* table = &root;
            while (p_ < s_.size())
            {
                skip_blank();
                if (p_ >= s_.size())
                {
                    break;
                }
                if (s_[p_] == '[')
                {
                    bool arr = p_ + 1 < s_.size() && s_[p_ + 1] == '[';
                    p_ += arr ? 2 : 1;
                    auto path = parse_key_path(arr ? "]]" : "]");
                    if (!path)
                    {
                        return {std::nullopt, err_};
                    }
                    skip_inline_ws();
                    if (!expect_line_end())
                    {
                        return {std::nullopt, err_};
                    }
                    table = open_table(root, *path, arr);
                    if (!table)
                    {
                        return {std::nullopt, err_};
                    }
                    continue;
                }
                auto path = parse_key_path("=");
                if (!path)
                {
                    return {std::nullopt, err_};
                }
                skip_inline_ws();
                auto v = parse_value(0);
                if (!v)
                {
                    return {std::nullopt, err_};
                }
                if (!expect_line_end())
                {
                    return {std::nullopt, err_};
                }
                Value* t = table;
                for (std::size_t i = 0; i + 1 < path->size(); ++i)
                {
                    Value* n = t->find((*path)[i]);
                    if (!n)
                    {
                        n = &t->set((*path)[i], Value::object());
                    }
                    if (!n->is_object())
                    {
                        fail("key path crosses a non-table value");
                        return {std::nullopt, err_};
                    }
                    t = n;
                }
                if (t->find(path->back()))
                {
                    fail("duplicate key '" + path->back() + "'");
                    return {std::nullopt, err_};
                }
                t->set(path->back(), std::move(*v));
            }
            return {std::move(root), {}};
        }

      private:

        std::string_view s_;
        std::size_t      p_ = 0;
        ParseError       err_;

        bool fail(std::string m)
        {
            err_ = {std::move(m), p_};
            return false;
        }

        void skip_inline_ws()
        {
            while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\t'))
            {
                ++p_;
            }
        }

        void skip_comment()
        {
            if (p_ < s_.size() && s_[p_] == '#')
            {
                while (p_ < s_.size() && s_[p_] != '\n')
                {
                    ++p_;
                }
            }
        }

        void skip_blank()
        {
            for (;;)
            {
                skip_inline_ws();
                skip_comment();
                if (p_ < s_.size() && (s_[p_] == '\n' || s_[p_] == '\r'))
                {
                    ++p_;
                    continue;
                }
                break;
            }
        }

        bool expect_line_end()
        {
            skip_inline_ws();
            skip_comment();
            if (p_ >= s_.size())
            {
                return true;
            }
            if (s_[p_] == '\r')
            {
                ++p_;
            }
            if (p_ < s_.size() && s_[p_] == '\n')
            {
                ++p_;
                return true;
            }
            if (p_ >= s_.size())
            {
                return true;
            }
            return fail("end of line expected");
        }

        static bool bare(char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                   || (c >= '0' && c <= '9') || c == '_' || c == '-';
        }

        std::optional<std::string> parse_basic_string()
        {
            ++p_;
            std::string out;
            while (p_ < s_.size() && s_[p_] != '\n')
            {
                char c = s_[p_++];
                if (c == '"')
                {
                    return out;
                }
                if (c != '\\')
                {
                    out.push_back(c);
                    continue;
                }
                if (p_ >= s_.size())
                {
                    break;
                }
                char e = s_[p_++];
                switch (e)
                {
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case '"':
                        out.push_back('"');
                        break;
                    case '\\':
                        out.push_back('\\');
                        break;
                    default:
                        fail("unsupported string escape");
                        return std::nullopt;
                }
            }
            fail("unterminated string");
            return std::nullopt;
        }

        std::optional<std::string> parse_literal_string()
        {
            ++p_;
            std::string out;
            while (p_ < s_.size() && s_[p_] != '\n')
            {
                char c = s_[p_++];
                if (c == '\'')
                {
                    return out;
                }
                out.push_back(c);
            }
            fail("unterminated literal string");
            return std::nullopt;
        }

        std::optional<std::vector<std::string>> parse_key_path(
            std::string_view terminator
        )
        {
            std::vector<std::string> path;
            for (;;)
            {
                skip_inline_ws();
                if (p_ >= s_.size())
                {
                    fail("key expected");
                    return std::nullopt;
                }
                if (s_[p_] == '"')
                {
                    auto k = parse_basic_string();
                    if (!k)
                    {
                        return std::nullopt;
                    }
                    path.push_back(std::move(*k));
                }
                else if (s_[p_] == '\'')
                {
                    auto k = parse_literal_string();
                    if (!k)
                    {
                        return std::nullopt;
                    }
                    path.push_back(std::move(*k));
                }
                else
                {
                    std::size_t b = p_;
                    while (p_ < s_.size() && bare(s_[p_]))
                    {
                        ++p_;
                    }
                    if (b == p_)
                    {
                        fail("key expected");
                        return std::nullopt;
                    }
                    path.emplace_back(s_.substr(b, p_ - b));
                }
                skip_inline_ws();
                if (p_ < s_.size() && s_[p_] == '.')
                {
                    ++p_;
                    continue;
                }
                if (s_.substr(p_, terminator.size()) == terminator)
                {
                    p_ += terminator.size();
                    return path;
                }
                fail("'" + std::string(terminator) + "' expected after key");
                return std::nullopt;
            }
        }

        std::optional<Value> parse_value(int depth)
        {
            if (depth > 32)
            {
                fail("nesting too deep");
                return std::nullopt;
            }
            if (p_ >= s_.size())
            {
                fail("value expected");
                return std::nullopt;
            }
            char c = s_[p_];
            if (c == '"')
            {
                if (s_.substr(p_, 3) == "\"\"\"")
                {
                    fail("multi-line strings are not supported");
                    return std::nullopt;
                }
                auto v = parse_basic_string();
                if (!v)
                {
                    return std::nullopt;
                }
                return Value(std::move(*v));
            }
            if (c == '\'')
            {
                auto v = parse_literal_string();
                if (!v)
                {
                    return std::nullopt;
                }
                return Value(std::move(*v));
            }
            if (c == '[')
            {
                ++p_;
                auto arr = Value::array();
                for (;;)
                {
                    skip_blank();
                    if (p_ < s_.size() && s_[p_] == ']')
                    {
                        ++p_;
                        return arr;
                    }
                    auto v = parse_value(depth + 1);
                    if (!v)
                    {
                        return std::nullopt;
                    }
                    arr.push(std::move(*v));
                    skip_blank();
                    if (p_ < s_.size() && s_[p_] == ',')
                    {
                        ++p_;
                        continue;
                    }
                    if (p_ < s_.size() && s_[p_] == ']')
                    {
                        ++p_;
                        return arr;
                    }
                    fail("',' or ']' expected");
                    return std::nullopt;
                }
            }
            if (c == '{')
            {
                fail("inline tables are not supported");
                return std::nullopt;
            }
            if (s_.substr(p_, 4) == "true")
            {
                p_ += 4;
                return Value(true);
            }
            if (s_.substr(p_, 5) == "false")
            {
                p_ += 5;
                return Value(false);
            }
            if (c == '-' || c == '+' || (c >= '0' && c <= '9'))
            {
                std::size_t b = p_;
                if (s_[p_] == '+' || s_[p_] == '-')
                {
                    ++p_;
                }
                while (p_ < s_.size()
                       && ((s_[p_] >= '0' && s_[p_] <= '9') || s_[p_] == '_'))
                {
                    ++p_;
                }
                if (p_ < s_.size()
                    && (s_[p_] == '.' || s_[p_] == 'e' || s_[p_] == 'E'
                        || s_[p_] == ':' || s_[p_] == '-'))
                {
                    fail("floats and dates are not supported");
                    return std::nullopt;
                }
                std::string digits;
                for (std::size_t i = b; i < p_; ++i)
                {
                    if (s_[i] != '_' && s_[i] != '+')
                    {
                        digits.push_back(s_[i]);
                    }
                }
                std::int64_t v = 0;
                auto [ptr, ec] = std::from_chars(
                    digits.data(),
                    digits.data() + digits.size(),
                    v
                );
                if (ec != std::errc{} || ptr != digits.data() + digits.size())
                {
                    fail("bad integer");
                    return std::nullopt;
                }
                return Value(v);
            }
            fail("unsupported value");
            return std::nullopt;
        }

        Value* open_table(
            Value&                          root,
            std::vector<std::string> const& path,
            bool                            array
        )
        {
            Value* t = &root;
            for (std::size_t i = 0; i < path.size(); ++i)
            {
                bool   last = i + 1 == path.size();
                Value* n    = t->find(path[i]);
                if (!n)
                {
                    n = &t->set(
                        path[i],
                        (last && array) ? Value::array() : Value::object()
                    );
                }
                if (n->is_array())
                {
                    if (last && array)
                    {
                        n->push(Value::object());
                        return &n->items().back();
                    }
                    if (n->size() == 0 || !n->items().back().is_object())
                    {
                        fail("table path crosses a non-table array");
                        return nullptr;
                    }
                    n = &n->items().back();
                }
                else if (!n->is_object())
                {
                    fail("table path crosses a scalar value");
                    return nullptr;
                }
                else if (last && array)
                {
                    fail(
                        "'" + path[i] + "' is a table, not an array of tables"
                    );
                    return nullptr;
                }
                t = n;
                if (last && array)
                {
                }
            }
            // First element of a freshly created [[array]].
            if (array && t->is_array())
            {
                t->push(Value::object());
                return &t->items().back();
            }
            return t;
        }
    };

    [[nodiscard]] inline Parsed<Value> parse_toml(std::string_view text)
    {
        if (text.starts_with("\xEF\xBB\xBF"))
        {
            text.remove_prefix(3);
        }
        return TomlParser(text).run();
    }
}  // namespace lunalint::json
