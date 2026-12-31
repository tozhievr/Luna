export module light.lexer.rules.number;
import std;
import light.lexer.types;
import light.lexer.rules.common;
import light.lexer.rules.unicode;

export namespace light::lexer
{
    namespace rules_detail
    {
        constexpr bool number_start(std::string_view s) noexcept
        {
            return digit(at(s, 0)) || (at(s, 0) == '.' && digit(at(s, 1)));
        }

        // A maximal candidate follows C++ lexical adjacency, but is validated
        // immediately: there is no preprocessing-token type or preprocessing
        // stage.
        inline std::size_t number_extent(
            std::string_view        s,
            LexerRuleOptions const& options
        )
        {
            std::size_t p = 0;
            while (p < s.size())
            {
                char c = s[p];
                if (digit(c) || ascii_id(c) || c == '.' || c == '\''
                    || (c == '$' && options.dollar_identifiers))
                {
                    ++p;
                    continue;
                }
                if ((c == '+' || c == '-') && p > 0
                    && std::string_view("eEpP").find(s[p - 1])
                           != std::string_view::npos)
                {
                    ++p;
                    continue;
                }
                if (static_cast<unsigned char>(c) >= 128 || ucn_start(s, p))
                {
                    auto u = source_character(s, p);
                    if (ucn_start(s, p) && u.code != Code::Unknown)
                    {
                        p += u.length;
                        continue;
                    }
                    if (u.code == Code::Unknown
                        && identifier_continue(
                            u.value,
                            options.dollar_identifiers
                        ))
                    {
                        p += u.length;
                        continue;
                    }
                }
                break;
            }
            return p;
        }

        constexpr bool integer_suffix(std::string_view s) noexcept
        {
            // [lex.icon]: unsigned, long, long long or size suffix, either
            // allowed order.
            if (s.empty())
            {
                return true;
            }
            auto u = [](char c)
            {
                return c == 'u' || c == 'U';
            };
            auto size = [](std::string_view x)
            {
                return x == "z" || x == "Z";
            };
            auto lng = [](std::string_view x)
            {
                return x == "l" || x == "L" || x == "ll" || x == "LL";
            };
            if (s.size() == 1 && u(s[0]))
            {
                return true;
            }
            if (size(s) || lng(s))
            {
                return true;
            }
            if (u(s.front()))
            {
                return size(s.substr(1)) || lng(s.substr(1));
            }
            if (u(s.back()))
            {
                return size(s.substr(0, s.size() - 1))
                       || lng(s.substr(0, s.size() - 1));
            }
            return false;
        }

        constexpr bool floating_suffix(std::string_view s) noexcept
        {
            constexpr std::string_view valid[] = {
                "",
                "f",
                "F",
                "l",
                "L",
                "f16",
                "F16",
                "f32",
                "F32",
                "f64",
                "F64",
                "f128",
                "F128",
                "bf16",
                "BF16"
            };
            return std::ranges::find(valid, s) != std::end(valid);
        }

        inline Scan scan_number(
            std::string_view        source,
            LexerRuleOptions const& options,
            bool                    build
        )
        {
            Scan r{
                .length = number_extent(source, options),
                .type   = TT::IntegerLiteralDecimal
            };
            if (!build || !r.length)
            {
                return r;
            }
            auto        s        = source.substr(0, r.length);
            std::size_t p        = 0;
            unsigned    base     = 10;
            bool        floating = false, explicit_octal = false;
            if (s.starts_with("0x") || s.starts_with("0X"))
            {
                base = 16;
                p    = 2;
            }
            else if (s.starts_with("0b") || s.starts_with("0B"))
            {
                base = 2;
                p    = 2;
            }
            else if (s.starts_with("0o") || s.starts_with("0O"))
            {
                base           = 8;
                p              = 2;
                explicit_octal = true;
                if (!options.explicit_octal())
                {
                    r.diagnostic(Code::LexerOctalPrefixRequiresCpp29);
                }
            }
            auto const digits_start = p;
            auto       digits       = [&](unsigned radix) -> std::size_t
            {
                std::size_t count = 0;
                bool        prev  = false;
                while (p < s.size())
                {
                    if (in_base(s[p], radix))
                    {
                        ++count;
                        ++p;
                        prev = true;
                        continue;
                    }
                    if (s[p] == '\'')
                    {
                        if (!prev || !in_base(at(s, p + 1), radix))
                        {
                            r.diagnostic(Code::LexerInvalidDigitSeparator);
                        }
                        ++p;
                        prev = false;
                        continue;
                    }
                    if (radix < 10 && digit(s[p]))
                    {
                        r.diagnostic(
                            radix == 8 ? Code::LexerInvalidOctalDigit
                                       : Code::LexerInvalidDigit,
                            s.substr(p, 1),
                            radix == 2 ? "2" : "8"
                        );
                        ++count;
                        ++p;
                        prev = true;
                        continue;
                    }
                    break;
                }
                return count;
            };
            auto count = digits(base);
            if ((base == 10 || base == 16) && at(s, p) == '.')
            {
                floating = true;
                ++p;
                count += digits(base);
            }
            if (!count)
            {
                r.diagnostic(
                    explicit_octal ? Code::LexerMissingOctalDigits
                                   : Code::LexerInvalidNumberLiteral
                );
            }
            auto const exponent = at(s, p);
            if ((base == 10 && (exponent == 'e' || exponent == 'E'))
                || (base == 16 && (exponent == 'p' || exponent == 'P')))
            {
                floating = true;
                ++p;
                if (at(s, p) == '+' || at(s, p) == '-')
                {
                    ++p;
                }
                if (!digits(10))
                {
                    r.diagnostic(Code::LexerMissingExponentDigits);
                }
            }
            else if (base == 16 && floating)
            {
                r.diagnostic(Code::LexerMissingHexExponent);
            }
            auto const core_end = p;
            // Leading zero selects octal only for an integer, not 012.3 or
            // 09e1.
            if (base == 10 && !floating && s[0] == '0')
            {
                base = 8;
                for (std::size_t i = digits_start; i < core_end; ++i)
                {
                    if (s[i] == '8' || s[i] == '9')
                    {
                        r.diagnostic(
                            Code::LexerInvalidOctalDigit,
                            s.substr(i, 1)
                        );
                        break;
                    }
                }
            }
            r.type = floating ? (base == 16 ? TT::FloatingLiteralHexadecimal
                                            : TT::FloatingLiteralDecimal)
                     : explicit_octal ? TT::IntegerLiteralOctalExplicit
                     : base == 16     ? TT::IntegerLiteralHexadecimal
                     : base == 8      ? TT::IntegerLiteralOctal
                     : base == 2      ? TT::IntegerLiteralBinary
                                      : TT::IntegerLiteralDecimal;
            auto const suffix = s.substr(p);
            bool       udl    = false;
            if (!(floating ? floating_suffix(suffix) : integer_suffix(suffix)))
            {
                auto id = scan_identifier(suffix, options, true);
                if (id.length == suffix.size() && id.length > 0)
                {
                    if (id.code != Code::Unknown)
                    {
                        r.diagnostic(id.code, id.argument);
                    }
                    else
                    {
                        udl    = true;
                        r.type = floating ? TT::UserDefinedFloatingLiteral
                                          : TT::UserDefinedIntegerLiteral;
                    }
                }
                else
                {
                    r.diagnostic(
                        floating ? Code::LexerInvalidFloatingSuffix
                                 : Code::LexerInvalidIntegerSuffix,
                        suffix
                    );
                }
            }
            if (r.bad() || udl)
            {
                return r;
            }
            // Target-independent best-effort cache only. The exact lexeme is
            // retained. No false overflow/underflow errors for 128-bit or
            // target-specific formats.
            std::string cleaned;
            cleaned.reserve(core_end);
            for (auto c : s.substr(
                     (base == 16 || base == 2 || explicit_octal) ? 2 : 0,
                     core_end
                         - ((base == 16 || base == 2 || explicit_octal) ? 2 : 0)
                 ))
            {
                if (c != '\'')
                {
                    cleaned += c;
                }
            }
            if (!floating)
            {
                std::int64_t value = 0;
                auto         res   = std::from_chars(
                    cleaned.data(),
                    cleaned.data() + cleaned.size(),
                    value,
                    base
                );
                if (res.ec == std::errc{}
                    && res.ptr == cleaned.data() + cleaned.size())
                {
                    r.value = value;
                }
            }
            else if (suffix.empty() || suffix == "f" || suffix == "F")
            {
                double value = 0;
                auto   res   = std::from_chars(
                    cleaned.data(),
                    cleaned.data() + cleaned.size(),
                    value,
                    base == 16 ? std::chars_format::hex
                               : std::chars_format::general
                );
                if (res.ec == std::errc{}
                    && res.ptr == cleaned.data() + cleaned.size())
                {
                    r.value = value;
                }
            }
            return r;
        }
    }  // namespace rules_detail

    class NumericLiteralRule final
        : public rules_detail::RuleBase<NumericLiteralRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            return rules_detail::number_start(rules_detail::remaining(ctx));
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool build) const
        {
            return rules_detail::scan_number(
                rules_detail::remaining(ctx),
                options_,
                build
            );
        }
    };
}  // namespace light::lexer
