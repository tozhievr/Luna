// RFC-0001 §11.1: JSON for the LSP wire format. Strict RFC 8259 (no comments,
// no trailing commas, no duplicate keys), depth- and size-limited, objects keep
// insertion order so responses are deterministic.
export module cppls.json;

import std;

export namespace cppls::json
{

    struct Number
    {
        std::string raw;  // exact lexeme: ids round-trip bit-for-bit
        bool        is_float = false;

        [[nodiscard]] std::optional<std::int64_t> as_i64() const noexcept
        {
            if (is_float)
            {
                return std::nullopt;
            }
            std::int64_t v{};
            auto r = std::from_chars(raw.data(), raw.data() + raw.size(), v);
            if (r.ec != std::errc{} || r.ptr != raw.data() + raw.size())
            {
                return std::nullopt;
            }
            return v;
        }

        [[nodiscard]] std::optional<double> as_f64() const noexcept
        {
            double v{};
            auto   r = std::from_chars(raw.data(), raw.data() + raw.size(), v);
            if (r.ec != std::errc{} || r.ptr != raw.data() + raw.size())
            {
                return std::nullopt;
            }
            return v;
        }
    };

    class Value;
    using Array  = std::vector<Value>;
    using Member = std::pair<std::string, Value>;
    using Object = std::vector<Member>;

    class Value
    {
      public:

        Value() = default;

        Value(std::nullptr_t)
        {}

        Value(bool b)
            : v_(b)
        {}

        template <std::integral I>
            requires(!std::same_as<I, bool>)
        Value(I i)
            : v_(Number{std::to_string(i), false})
        {}

        Value(Number n)
            : v_(std::move(n))
        {}

        Value(std::string s)
            : v_(std::move(s))
        {}

        Value(std::string_view s)
            : v_(std::string(s))
        {}

        Value(char const* s)
            : v_(std::string(s))
        {}

        Value(Array a)
            : v_(std::move(a))
        {}

        Value(Object o)
            : v_(std::move(o))
        {}

        static Value array()
        {
            return Value(Array{});
        }

        static Value object()
        {
            return Value(Object{});
        }

        [[nodiscard]] bool is_null() const noexcept
        {
            return std::holds_alternative<std::monostate>(v_);
        }

        [[nodiscard]] bool is_bool() const noexcept
        {
            return std::holds_alternative<bool>(v_);
        }

        [[nodiscard]] bool is_number() const noexcept
        {
            return std::holds_alternative<Number>(v_);
        }

        [[nodiscard]] bool is_string() const noexcept
        {
            return std::holds_alternative<std::string>(v_);
        }

        [[nodiscard]] bool is_array() const noexcept
        {
            return std::holds_alternative<Array>(v_);
        }

        [[nodiscard]] bool is_object() const noexcept
        {
            return std::holds_alternative<Object>(v_);
        }

        [[nodiscard]] std::optional<bool> as_bool() const noexcept
        {
            if (auto const* p = std::get_if<bool>(&v_))
            {
                return *p;
            }
            return std::nullopt;
        }

        [[nodiscard]] Number const* as_number() const noexcept
        {
            return std::get_if<Number>(&v_);
        }

        [[nodiscard]] std::optional<std::int64_t> as_i64() const noexcept
        {
            if (auto const* n = as_number())
            {
                return n->as_i64();
            }
            return std::nullopt;
        }

        [[nodiscard]] std::string const* as_string() const noexcept
        {
            return std::get_if<std::string>(&v_);
        }

        [[nodiscard]] Array const* as_array() const noexcept
        {
            return std::get_if<Array>(&v_);
        }

        [[nodiscard]] Object const* as_object() const noexcept
        {
            return std::get_if<Object>(&v_);
        }

        void push_back(Value v)
        {
            if (auto* a = std::get_if<Array>(&v_))
            {
                a->push_back(std::move(v));
            }
        }

        // Replaces an existing key, otherwise appends (keeps insertion order).
        void set(std::string key, Value val)
        {
            auto* o = std::get_if<Object>(&v_);
            if (!o)
            {
                return;
            }
            for (auto& [k, v] : *o)
            {
                if (k == key)
                {
                    v = std::move(val);
                    return;
                }
            }
            o->emplace_back(std::move(key), std::move(val));
        }

        [[nodiscard]] Value const* find(std::string_view key) const noexcept
        {
            auto const* o = std::get_if<Object>(&v_);
            if (!o)
            {
                return nullptr;
            }
            for (auto const& [k, v] : *o)
            {
                if (k == key)
                {
                    return &v;
                }
            }
            return nullptr;
        }

        // Walks nested objects: v.at_path({"a","b"}).
        [[nodiscard]] Value const* at_path(
            std::initializer_list<std::string_view> keys
        ) const noexcept
        {
            Value const* cur = this;
            for (auto k : keys)
            {
                if (!cur)
                {
                    return nullptr;
                }
                cur = cur->find(k);
            }
            return cur;
        }

      private:

        std::variant<std::monostate, bool, Number, std::string, Array, Object>
            v_;
    };

    // ── Serialization ────────────────────────────────────────────────────────

    inline void escape_into(std::string& out, std::string_view s)
    {
        out += '"';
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
                case '\b':
                    out += "\\b";
                    break;
                case '\f':
                    out += "\\f";
                    break;
                default:
                    if (c < 0x20)
                    {
                        out +=
                            std::format("\\u{:04x}", static_cast<unsigned>(c));
                    }
                    else
                    {
                        out += static_cast<char>(c);
                    }
            }
        }
        out += '"';
    }

    inline void encode_into(std::string& out, Value const& v)
    {
        if (v.is_null())
        {
            out += "null";
        }
        else if (auto b = v.as_bool())
        {
            out += *b ? "true" : "false";
        }
        else if (auto const* n = v.as_number())
        {
            out += n->raw;
        }
        else if (auto const* s = v.as_string())
        {
            escape_into(out, *s);
        }
        else if (auto const* a = v.as_array())
        {
            out += '[';
            bool first = true;
            for (auto const& e : *a)
            {
                if (!first)
                {
                    out += ',';
                }
                first = false;
                encode_into(out, e);
            }
            out += ']';
        }
        else if (auto const* o = v.as_object())
        {
            out += '{';
            bool first = true;
            for (auto const& [k, e] : *o)
            {
                if (!first)
                {
                    out += ',';
                }
                first = false;
                escape_into(out, k);
                out += ':';
                encode_into(out, e);
            }
            out += '}';
        }
    }

    [[nodiscard]] inline std::string encode(Value const& v)
    {
        std::string out;
        encode_into(out, v);
        return out;
    }

    // ── Parsing ──────────────────────────────────────────────────────────────

    struct ParseLimits
    {
        std::size_t max_depth = 256;
        std::size_t max_bytes = 64u * 1024 * 1024;
    };

    struct ParseError
    {
        std::string message;
        std::size_t offset = 0;
    };

    struct ParseResult
    {
        std::optional<Value> value;
        ParseError           error;

        explicit operator bool() const noexcept
        {
            return value.has_value();
        }
    };

    namespace detail
    {

        class Parser
        {
          public:

            Parser(std::string_view s, ParseLimits l)
                : s_(s)
                , lim_(l)
            {}

            ParseResult run()
            {
                ParseResult r;
                if (s_.size() > lim_.max_bytes)
                {
                    return fail("document too large");
                }
                ws();
                Value v;
                if (!value(v, 0))
                {
                    return fail(err_);
                }
                ws();
                if (pos_ != s_.size())
                {
                    return fail("trailing characters");
                }
                r.value = std::move(v);
                return r;
            }

          private:

            ParseResult fail(std::string m)
            {
                ParseResult r;
                r.error = {std::move(m), pos_};
                return r;
            }

            bool bad(char const* m)
            {
                if (err_.empty())
                {
                    err_ = m;
                }
                return false;
            }

            void ws()
            {
                while (pos_ < s_.size()
                       && (s_[pos_] == ' ' || s_[pos_] == '\t'
                           || s_[pos_] == '\n' || s_[pos_] == '\r'))
                {
                    ++pos_;
                }
            }

            bool lit(std::string_view w)
            {
                if (s_.substr(pos_, w.size()) != w)
                {
                    return false;
                }
                pos_ += w.size();
                return true;
            }

            bool hex4(std::uint32_t& out)
            {
                if (pos_ + 4 > s_.size())
                {
                    return false;
                }
                out = 0;
                for (int i = 0; i < 4; ++i)
                {
                    char c = s_[pos_++];
                    out <<= 4;
                    if (c >= '0' && c <= '9')
                    {
                        out |= static_cast<std::uint32_t>(c - '0');
                    }
                    else if (c >= 'a' && c <= 'f')
                    {
                        out |= static_cast<std::uint32_t>(c - 'a' + 10);
                    }
                    else if (c >= 'A' && c <= 'F')
                    {
                        out |= static_cast<std::uint32_t>(c - 'A' + 10);
                    }
                    else
                    {
                        return false;
                    }
                }
                return true;
            }

            static void put_utf8(std::string& o, std::uint32_t cp)
            {
                if (cp < 0x80)
                {
                    o += static_cast<char>(cp);
                }
                else if (cp < 0x800)
                {
                    o += static_cast<char>(0xC0 | (cp >> 6));
                    o += static_cast<char>(0x80 | (cp & 0x3F));
                }
                else if (cp < 0x10000)
                {
                    o += static_cast<char>(0xE0 | (cp >> 12));
                    o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                    o += static_cast<char>(0x80 | (cp & 0x3F));
                }
                else
                {
                    o += static_cast<char>(0xF0 | (cp >> 18));
                    o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                    o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                    o += static_cast<char>(0x80 | (cp & 0x3F));
                }
            }

            bool string(std::string& out)
            {
                ++pos_;  // opening quote
                for (;;)
                {
                    if (pos_ >= s_.size())
                    {
                        return bad("unterminated string");
                    }
                    unsigned char c = static_cast<unsigned char>(s_[pos_++]);
                    if (c == '"')
                    {
                        return true;
                    }
                    if (c < 0x20)
                    {
                        return bad("control character in string");
                    }
                    if (c != '\\')
                    {
                        out += static_cast<char>(c);
                        continue;
                    }
                    if (pos_ >= s_.size())
                    {
                        return bad("bad escape");
                    }
                    char e = s_[pos_++];
                    switch (e)
                    {
                        case '"':
                            out += '"';
                            break;
                        case '\\':
                            out += '\\';
                            break;
                        case '/':
                            out += '/';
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
                            std::uint32_t cp{};
                            if (!hex4(cp))
                            {
                                return bad("bad \\u escape");
                            }
                            if (cp >= 0xD800 && cp <= 0xDBFF)
                            {
                                std::uint32_t lo{};
                                if (!(lit("\\u") && hex4(lo) && lo >= 0xDC00
                                      && lo <= 0xDFFF))
                                {
                                    return bad("lone surrogate");
                                }
                                cp = 0x10000 + ((cp - 0xD800) << 10)
                                     + (lo - 0xDC00);
                            }
                            else if (cp >= 0xDC00 && cp <= 0xDFFF)
                            {
                                return bad("lone surrogate");
                            }
                            put_utf8(out, cp);
                            break;
                        }
                        default:
                            return bad("bad escape");
                    }
                }
            }

            bool number(Value& out)
            {
                std::size_t b  = pos_;
                bool        fl = false;
                if (pos_ < s_.size() && s_[pos_] == '-')
                {
                    ++pos_;
                }
                if (pos_ >= s_.size())
                {
                    return bad("bad number");
                }
                if (s_[pos_] == '0')
                {
                    ++pos_;
                }
                else if (s_[pos_] >= '1' && s_[pos_] <= '9')
                {
                    while (
                        pos_ < s_.size()
                        && std::isdigit(static_cast<unsigned char>(s_[pos_])))
                    {
                        ++pos_;
                    }
                }
                else
                {
                    return bad("bad number");
                }
                if (pos_ < s_.size() && s_[pos_] == '.')
                {
                    fl = true;
                    ++pos_;
                    if (pos_ >= s_.size()
                        || !std::isdigit(static_cast<unsigned char>(s_[pos_])))
                    {
                        return bad("bad fraction");
                    }
                    while (
                        pos_ < s_.size()
                        && std::isdigit(static_cast<unsigned char>(s_[pos_])))
                    {
                        ++pos_;
                    }
                }
                if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E'))
                {
                    fl = true;
                    ++pos_;
                    if (pos_ < s_.size()
                        && (s_[pos_] == '+' || s_[pos_] == '-'))
                    {
                        ++pos_;
                    }
                    if (pos_ >= s_.size()
                        || !std::isdigit(static_cast<unsigned char>(s_[pos_])))
                    {
                        return bad("bad exponent");
                    }
                    while (
                        pos_ < s_.size()
                        && std::isdigit(static_cast<unsigned char>(s_[pos_])))
                    {
                        ++pos_;
                    }
                }
                out = Value(Number{std::string(s_.substr(b, pos_ - b)), fl});
                return true;
            }

            bool value(Value& out, std::size_t depth)
            {
                if (depth > lim_.max_depth)
                {
                    return bad("nesting too deep");
                }
                if (pos_ >= s_.size())
                {
                    return bad("unexpected end");
                }
                char c = s_[pos_];
                if (c == '{')
                {
                    ++pos_;
                    Object o;
                    ws();
                    if (pos_ < s_.size() && s_[pos_] == '}')
                    {
                        ++pos_;
                        out = Value(std::move(o));
                        return true;
                    }
                    for (;;)
                    {
                        ws();
                        if (pos_ >= s_.size() || s_[pos_] != '"')
                        {
                            return bad("expected object key");
                        }
                        std::string k;
                        if (!string(k))
                        {
                            return false;
                        }
                        for (auto const& m : o)
                        {
                            if (m.first == k)
                            {
                                return bad("duplicate key");
                            }
                        }
                        ws();
                        if (pos_ >= s_.size() || s_[pos_] != ':')
                        {
                            return bad("expected ':'");
                        }
                        ++pos_;
                        ws();
                        Value v;
                        if (!value(v, depth + 1))
                        {
                            return false;
                        }
                        o.emplace_back(std::move(k), std::move(v));
                        ws();
                        if (pos_ < s_.size() && s_[pos_] == ',')
                        {
                            ++pos_;
                            continue;
                        }
                        if (pos_ < s_.size() && s_[pos_] == '}')
                        {
                            ++pos_;
                            break;
                        }
                        return bad("expected ',' or '}'");
                    }
                    out = Value(std::move(o));
                    return true;
                }
                if (c == '[')
                {
                    ++pos_;
                    Array a;
                    ws();
                    if (pos_ < s_.size() && s_[pos_] == ']')
                    {
                        ++pos_;
                        out = Value(std::move(a));
                        return true;
                    }
                    for (;;)
                    {
                        ws();
                        Value v;
                        if (!value(v, depth + 1))
                        {
                            return false;
                        }
                        a.push_back(std::move(v));
                        ws();
                        if (pos_ < s_.size() && s_[pos_] == ',')
                        {
                            ++pos_;
                            continue;
                        }
                        if (pos_ < s_.size() && s_[pos_] == ']')
                        {
                            ++pos_;
                            break;
                        }
                        return bad("expected ',' or ']'");
                    }
                    out = Value(std::move(a));
                    return true;
                }
                if (c == '"')
                {
                    std::string s;
                    if (!string(s))
                    {
                        return false;
                    }
                    out = Value(std::move(s));
                    return true;
                }
                if (lit("true"))
                {
                    out = Value(true);
                    return true;
                }
                if (lit("false"))
                {
                    out = Value(false);
                    return true;
                }
                if (lit("null"))
                {
                    out = Value(nullptr);
                    return true;
                }
                if (c == '-' || std::isdigit(static_cast<unsigned char>(c)))
                {
                    return number(out);
                }
                return bad("unexpected character");
            }

            std::string_view s_;
            ParseLimits      lim_;
            std::size_t      pos_ = 0;
            std::string      err_;
        };

    }  // namespace detail

    [[nodiscard]] inline ParseResult parse(
        std::string_view src,
        ParseLimits      lim = {}
    )
    {
        return detail::Parser(src, lim).run();
    }

}  // namespace cppls::json
