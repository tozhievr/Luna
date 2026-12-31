export module light.lexer.rules.literal;
import std;
import light.lexer.types;
import light.lexer.rules.common;
import light.lexer.rules.unicode;

export namespace light::lexer
{
    namespace rules_detail
    {
        enum class Encoding : std::uint8_t
        {
            Ordinary,
            Utf8,
            Utf16,
            Utf32,
            Wide
        };

        struct LiteralHead
        {
            std::size_t size     = 0;
            Encoding    encoding = Encoding::Ordinary;
            bool        raw      = false;
            char        quote    = 0;
        };

        constexpr LiteralHead literal_head(std::string_view s) noexcept
        {
            std::size_t p   = 0;
            Encoding    enc = Encoding::Ordinary;
            if (s.starts_with("u8"))
            {
                p   = 2;
                enc = Encoding::Utf8;
            }
            else if (at(s, 0) == 'u')
            {
                p   = 1;
                enc = Encoding::Utf16;
            }
            else if (at(s, 0) == 'U')
            {
                p   = 1;
                enc = Encoding::Utf32;
            }
            else if (at(s, 0) == 'L')
            {
                p   = 1;
                enc = Encoding::Wide;
            }
            bool const raw = at(s, p) == 'R';
            if (raw)
            {
                ++p;
            }
            char const quote = at(s, p);
            if (quote == '"' || (!raw && quote == '\''))
            {
                return {p + 1, enc, raw, quote};
            }
            return {};
        }

        constexpr TT literal_type(LiteralHead h) noexcept
        {
            auto const enc = static_cast<std::uint16_t>(h.encoding);
            return static_cast<TT>(
                static_cast<std::uint16_t>(
                    h.quote == '\'' ? TT::CharacterLiteral
                    : h.raw         ? TT::RawStringLiteral
                                    : TT::StringLiteral
                )
                + enc
            );
        }

        constexpr unsigned encoding_bits(
            Encoding                e,
            LexerRuleOptions const& o
        ) noexcept
        {
            switch (e)
            {
                case Encoding::Ordinary:
                case Encoding::Utf8:
                    return 8;
                case Encoding::Utf16:
                    return 16;
                case Encoding::Utf32:
                    return 32;
                case Encoding::Wide:
                    return o.wchar_bits == 16 ? 16 : 32;
            }
            return 32;
        }

        constexpr std::uint32_t max_unit(unsigned bits) noexcept
        {
            return bits == 32 ? 0xffffffffu : (std::uint32_t{1} << bits) - 1;
        }

        constexpr unsigned unit_count(char32_t c, unsigned bits) noexcept
        {
            if (bits == 8)
            {
                return c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
            }
            if (bits == 16)
            {
                return c < 0x10000 ? 1 : 2;
            }
            return 1;
        }

        struct Escape
        {
            std::size_t      length  = 0;
            std::uint32_t    value   = 0;
            bool             numeric = false;
            Code             code    = Code::Unknown;
            std::string_view arg{};
        };

        inline Escape read_escape(
            std::string_view        s,
            std::size_t             p,
            LexerRuleOptions const& options
        )
        {
            auto const start = p;
            if (p + 1 >= s.size() || newline(s[p + 1]))
            {
                return {1, 0, false, Code::LexerInvalidEscape, s.substr(p, 1)};
            }
            char const kind = s[p + 1];
            p += 2;
            if (ucn_start(s, start))
            {
                auto u = read_ucn(s, start);
                return {
                    u.length,
                    static_cast<std::uint32_t>(u.value),
                    false,
                    u.code,
                    u.argument
                };
            }
            switch (kind)
            {
                case '\'':
                    return {2, '\''};
                case '"':
                    return {2, '"'};
                case '?':
                    return {2, '?'};
                case '\\':
                    return {2, '\\'};
                case 'a':
                    return {2, 7};
                case 'b':
                    return {2, 8};
                case 'f':
                    return {2, 12};
                case 'n':
                    return {2, 10};
                case 'r':
                    return {2, 13};
                case 't':
                    return {2, 9};
                case 'v':
                    return {2, 11};
                default:
                    break;
            }
            if (kind == 'x' || kind == 'o' || in_base(kind, 8))
            {
                unsigned const base         = kind == 'x' ? 16 : 8;
                bool const     legacy_octal = in_base(kind, 8);
                bool           delimited    = !legacy_octal && at(s, p) == '{';
                if (kind == 'o' && !delimited)
                {
                    return {
                        2,
                        0,
                        false,
                        Code::LexerInvalidEscape,
                        s.substr(start, 2)
                    };
                }
                if (legacy_octal)
                {
                    --p;
                }
                else if (delimited)
                {
                    ++p;
                }
                auto          digit_start = p;
                std::uint32_t value       = 0;
                bool          overflow    = false;
                while (p < s.size() && in_base(s[p], base)
                       && (!legacy_octal || p - digit_start < 3))
                {
                    auto d = static_cast<unsigned>(digit_value(s[p++]));
                    if (value > (0xffffffffu - d) / base)
                    {
                        overflow = true;
                    }
                    else if (!overflow)
                    {
                        value = value * base + d;
                    }
                }
                bool any = p != digit_start;
                if (delimited)
                {
                    if (at(s, p) != '}')
                    {
                        return {
                            p - start,
                            0,
                            true,
                            Code::LexerInvalidEscape,
                            s.substr(start, p - start)
                        };
                    }
                    ++p;
                }
                if (!any)
                {
                    return {
                        p - start,
                        0,
                        true,
                        Code::LexerInvalidEscape,
                        s.substr(start, p - start)
                    };
                }
                return {
                    p - start,
                    value,
                    true,
                    overflow ? Code::LexerEscapeOutOfRange : Code::Unknown,
                    {}
                };
            }
            // Conditional escapes are explicitly implementation-defined for
            // Light.
            if (options.allow_conditional_escapes && kind >= 0x21
                && kind <= 0x7e && !digit(kind))
            {
                return {2, static_cast<unsigned char>(kind)};
            }
            return {2, 0, false, Code::LexerInvalidEscape, s.substr(start, 2)};
        }

        constexpr bool raw_delimiter_char(char c) noexcept
        {
            return c >= 0x21 && c <= 0x7e && c != '(' && c != ')' && c != '\\';
        }

        inline void scan_suffix(
            Scan&                   r,
            std::string_view        s,
            LexerRuleOptions const& opts,
            bool                    build,
            bool                    character
        )
        {
            auto suffix = s.substr(r.length);
            if (!identifier_candidate(suffix, opts))
            {
                return;
            }
            auto id = scan_identifier(suffix, opts, build);
            if (!id.length)
            {
                return;
            }
            r.length += id.length;
            if (id.code != Code::Unknown)
            {
                r.diagnostic(id.code, id.argument);
            }
            r.type = character ? TT::UserDefinedCharacterLiteral
                               : TT::UserDefinedStringLiteral;
        }

        inline Scan scan_raw(
            std::string_view        s,
            LiteralHead             h,
            LexerRuleOptions const& opts,
            bool                    build
        )
        {
            Scan        r{.type = literal_type(h)};
            std::size_t p = h.size;
            while (p < s.size() && raw_delimiter_char(s[p]))
            {
                ++p;
            }
            auto const delimiter = s.substr(h.size, p - h.size);
            if (at(s, p) != '(' || delimiter.size() > 16)
            {
                r.diagnostic(
                    delimiter.size() > 16 ? Code::LexerRawDelimiterTooLong
                                          : Code::LexerInvalidRawDelimiter
                );
                // Stop at next quote or line break; do not eat the whole
                // translation unit.
                auto end = s.find_first_of("\"\r\n", h.size);
                r.length = end == std::string_view::npos
                               ? s.size()
                               : end + (s[end] == '"');
                r.length = std::max(r.length, h.size);
                return r;
            }
            auto const  body  = ++p;
            std::size_t close = std::string_view::npos;
            while ((p = s.find(')', p)) != std::string_view::npos)
            {
                if (s.substr(p + 1).starts_with(delimiter)
                    && at(s, p + 1 + delimiter.size()) == '"')
                {
                    close = p;
                    break;
                }
                ++p;
            }
            if (close == std::string_view::npos)
            {
                r.length = s.size();
                r.diagnostic(Code::LexerUnterminatedRawString);
                return r;
            }
            r.length = close + delimiter.size() + 2;
            if (build)
            {
                std::string value;
                value.reserve(close - body);
                for (auto i = body; i < close;)
                {
                    auto c = decode(s, i);
                    if (!c.valid)
                    {
                        r.diagnostic(Code::LexerInvalidUtf8);
                        i += c.length;
                        continue;
                    }
                    if (opts.warn_bidi_controls && bidi_control(c.value))
                    {
                        r.diagnostic(Code::LexerBidirectionalControl);
                    }
                    if (c.value == '\r')
                    {
                        value += '\n';
                        i += c.length;
                        if (i < close && s[i] == '\n')
                        {
                            ++i;
                        }
                        continue;
                    }
                    value.append(s.substr(i, c.length));
                    i += c.length;
                }
                r.value = std::move(value);
            }
            scan_suffix(r, s, opts, build, false);
            return r;
        }

        inline Scan scan_quoted(
            std::string_view        s,
            LiteralHead             h,
            LexerRuleOptions const& opts,
            bool                    build
        )
        {
            Scan          r{.type = literal_type(h)};
            bool const    character = h.quote == '\'';
            auto const    bits      = encoding_bits(h.encoding, opts);
            std::size_t   p = h.size, count = 0;
            bool          closed = false, representable = true;
            std::uint32_t char_value = 0;
            std::string   value;
            auto          emit = [&](std::uint32_t v, bool numeric)
            {
                ++count;
                char_value = v;
                if (numeric)
                {
                    if (v > max_unit(bits))
                    {
                        r.diagnostic(Code::LexerEscapeOutOfRange);
                        return;
                    }
                    // For byte strings, a numeric escape inserts a code unit,
                    // not a Unicode scalar.
                    if (build && !character)
                    {
                        if (bits == 8)
                        {
                            value += static_cast<char>(v);
                        }
                        else if (scalar_value(v))
                        {
                            append_utf8(value, v);
                        }
                        else
                        {
                            representable = false;
                        }
                    }
                }
                else
                {
                    if (character && unit_count(v, bits) != 1)
                    {
                        r.diagnostic(Code::LexerUnencodableCharacter);
                    }
                    if (build && !character)
                    {
                        append_utf8(value, v);
                    }
                }
            };
            while (p < s.size())
            {
                char const c = s[p];
                if (c == h.quote)
                {
                    ++p;
                    closed = true;
                    break;
                }
                if (newline(c))
                {
                    break;  // No physical backslash-newline splicing in Light.
                }
                if (c == '\\')
                {
                    if (auto splice = line_splice_length(s, p))
                    {
                        p += splice;
                        continue;
                    }
                    auto e = read_escape(s, p, opts);
                    p += e.length;
                    if (e.code != Code::Unknown)
                    {
                        r.diagnostic(e.code, e.arg);
                        ++count;
                        continue;
                    }
                    emit(e.value, e.numeric);
                    continue;
                }
                auto u = decode(s, p);
                p += u.length;
                if (!u.valid)
                {
                    r.diagnostic(Code::LexerInvalidUtf8);
                    ++count;
                    continue;
                }
                if (opts.warn_bidi_controls && bidi_control(u.value))
                {
                    r.diagnostic(Code::LexerBidirectionalControl);
                }
                emit(u.value, false);
            }
            r.length = p;
            if (!closed)
            {
                r.diagnostic(
                    character ? Code::LexerUnterminatedCharacter
                              : Code::LexerUnterminatedString
                );
                return r;
            }
            if (character)
            {
                if (count == 0)
                {
                    r.diagnostic(Code::LexerEmptyCharacterLiteral);
                }
                else if (count > 1)
                {
                    if (h.encoding != Encoding::Ordinary
                        || !opts.allow_ordinary_multicharacter)
                    {
                        r.diagnostic(
                            Code::LexerMulticharacterLiteral,
                            {},
                            {},
                            true
                        );
                    }
                    else if (opts.warn_multicharacter_literals)
                    {
                        r.diagnostic(Code::LexerMulticharacterLiteral);
                    }
                }
                else if (build)
                {
                    r.value = static_cast<std::int64_t>(char_value);
                }
                // Multi-character ordinary values are target-defined; exact
                // spelling remains.
            }
            else if (build && representable)
            {
                r.value = std::move(value);
            }
            scan_suffix(r, s, opts, build, character);
            return r;
        }

        inline Scan scan_literal(
            std::string_view        s,
            LexerRuleOptions const& opts,
            bool                    build
        )
        {
            auto h = literal_head(s);
            if (!h.size)
            {
                return {};
            }
            return h.raw ? scan_raw(s, h, opts, build)
                         : scan_quoted(s, h, opts, build);
        }
    }  // namespace rules_detail

    class StringLiteralRule final
        : public rules_detail::RuleBase<StringLiteralRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            auto h = rules_detail::literal_head(rules_detail::remaining(ctx));
            return h.size && h.quote == '"' && !h.raw;
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool build) const
        {
            return rules_detail::scan_literal(
                rules_detail::remaining(ctx),
                options_,
                build
            );
        }
    };

    class RawStringLiteralRule final
        : public rules_detail::RuleBase<RawStringLiteralRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            return rules_detail::literal_head(rules_detail::remaining(ctx)).raw;
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool build) const
        {
            return rules_detail::scan_literal(
                rules_detail::remaining(ctx),
                options_,
                build
            );
        }
    };

    class CharacterLiteralRule final
        : public rules_detail::RuleBase<CharacterLiteralRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            return rules_detail::literal_head(rules_detail::remaining(ctx))
                       .quote
                   == '\'';
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool build) const
        {
            return rules_detail::scan_literal(
                rules_detail::remaining(ctx),
                options_,
                build
            );
        }
    };
}  // namespace light::lexer
