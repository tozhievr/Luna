export module light.lexer.rules.operators;
import std;
import light.lexer.types;
import light.lexer.rules.common;
import light.lexer.rules.unicode;

export namespace light::lexer
{
    namespace rules_detail
    {
        // Derive punctuation from the central mapping, never duplicate token
        // IDs.
        consteval std::size_t max_operator_length()
        {
            std::size_t n = 0;
            for (auto const& x : kTokenCatalog)
            {
                if (!x.spelling.empty() && !ascii_id(x.spelling[0]))
                {
                    n = std::max(n, x.spelling.size());
                }
            }
            for (auto const& x : kTokenSpellingAliases)
            {
                if (!x.spelling.empty() && !ascii_id(x.spelling[0]))
                {
                    n = std::max(n, x.spelling.size());
                }
            }
            return n;
        }

        inline constexpr auto kMaxOperatorLength = max_operator_length();

        inline Scan scan_operator(
            std::string_view        s,
            LexerRuleOptions const& opts
        )
        {
            if (s.empty())
            {
                return {};
            }
            // Standard lexical exceptions for digraph and reflection
            // delimiters.
            if (!opts.remove_digraphs && s.starts_with("<::") && at(s, 3) != ':'
                && at(s, 3) != '>')
            {
                return {.length = 1, .type = TT::Less};
            }
            if ((s.starts_with("[::") && at(s, 3) != ':')
                || (!opts.remove_digraphs && s.starts_with("[:>")))
            {
                return {.length = 1, .type = TT::LeftBracket};
            }
            if (static_cast<unsigned char>(s[0]) >= 128 || ucn_start(s))
            {
                if (!opts.unicode_operators)
                {
                    return {};
                }
                auto c = source_character(s);
                if (c.code == Code::Unknown && math_operator(c.value))
                {
                    return {
                        .length = c.length,
                        .type   = TT::ExperimentalUnicodeOperator,
                        .value  = static_cast<std::int64_t>(c.value)
                    };
                }
                return {};
            }
            if (ascii_id(s[0]) || digit(s[0]))
            {
                return {};
            }
            for (auto n = std::min(s.size(), kMaxOperatorLength); n > 0; --n)
            {
                auto type = LookupTokenType(
                    s.substr(0, n),
                    {.pattern_matching     = opts.pattern_matching,
                     .implication_operator = opts.implication_operator,
                     .backtick_operator    = opts.backtick_operator,
                     .remove_digraphs      = opts.remove_digraphs}
                );
                if (type)
                {
                    return {.length = n, .type = *type};
                }
            }
            return {};
        }
    }  // namespace rules_detail

    class OperatorRule final : public rules_detail::RuleBase<OperatorRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            using namespace rules_detail;
            auto s = remaining(ctx);
            if (s.empty())
            {
                return false;
            }
            return std::string_view("{}[]();:,.?+-*/%&|^~!=<>").find(s[0])
                       != std::string_view::npos
                   || (options_.backtick_operator && s[0] == '`')
                   || (options_.unicode_operators
                       && (static_cast<unsigned char>(s[0]) >= 128
                           || ucn_start(s)));
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool) const
        {
            return rules_detail::scan_operator(
                rules_detail::remaining(ctx),
                options_
            );
        }
    };

    // Last-resort rule with explicit error code, including malformed UTF-8.
    // Must appear last in Ordered mode. In MaximalMunch the other rules win
    // ties.
    class InvalidCharacterRule final
        : public rules_detail::RuleBase<InvalidCharacterRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            return !rules_detail::remaining(ctx).empty();
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool) const
        {
            using namespace rules_detail;
            auto s = remaining(ctx);
            auto c = decode(s);
            Scan r{.length = c.length, .type = TT::Invalid};
            if (!c.valid)
            {
                r.diagnostic(Code::LexerInvalidUtf8);
            }
            else if (c.value == 0 && options_.reject_source_nul)
            {
                r.diagnostic(Code::LexerNullCharacter, {}, {}, true);
            }
            else
            {
                r.diagnostic(Code::LexerInvalidCharacter);
            }
            return r;
        }
    };
}  // namespace light::lexer
