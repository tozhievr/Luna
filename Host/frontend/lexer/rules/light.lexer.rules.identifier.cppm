export module light.lexer.rules.identifier;
import std;
import light.lexer.types;
import light.lexer.rules.common;
import light.lexer.rules.unicode;

export namespace light::lexer
{
    class IdentifierRule final : public rules_detail::RuleBase<IdentifierRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const
        {
            using namespace rules_detail;
            auto s = remaining(ctx);
            if (!identifier_candidate(s, options_))
            {
                return false;
            }
            if (options_.unicode_operators && ucn_start(s))
            {
                auto c = source_character(s);
                if (c.code == Code::Unknown && math_operator(c.value))
                {
                    return false;
                }
            }
            return true;
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool build) const
        {
            using namespace rules_detail;
            auto s  = remaining(ctx);
            auto id = scan_identifier(s, options_, build);
            Scan r{.length = id.length, .type = TT::Identifier};
            if (id.code != Code::Unknown)
            {
                r.diagnostic(id.code, id.argument);
            }
            if (build && !r.bad())
            {
                r.type = ClassifyIdentifier(
                    id.decoded,
                    {.contextual_keywords  = false,
                     .pattern_matching     = options_.pattern_matching,
                     .implication_operator = options_.implication_operator}
                );
                if (r.type == TT::KwTrue)
                {
                    r.value = true;
                }
                else if (r.type == TT::KwFalse)
                {
                    r.value = false;
                }
                else if (r.type == TT::Identifier)
                {
                    // Reserved global-scope _lowercase is not diagnosed here:
                    // scope is unknown.
                    if (options_.warn_reserved_identifiers
                        && (id.decoded.find("__") != std::string::npos
                            || (id.decoded.size() > 1 && id.decoded[0] == '_'
                                && id.decoded[1] >= 'A'
                                && id.decoded[1] <= 'Z')))
                    {
                        r.diagnostic(Code::LexerReservedIdentifier);
                    }
                    r.value = std::move(id.decoded);
                }
            }
            return r;
        }
    };

    // Contextual keyword promotion is explicitly a parser action. No global
    // reclassification of ordinary identifiers like 'final' or 'match'.
    [[nodiscard]] inline TokenType ContextualTokenType(
        Token const&     t,
        LexerRuleOptions opts = {}
    )
    {
        if (t.type != TokenType::Identifier)
        {
            return t.type;
        }
        auto const* decoded = std::get_if<std::string>(&t.val);
        return ClassifyIdentifier(
            decoded ? std::string_view(*decoded) : std::string_view(t.lexeme),
            {.contextual_keywords  = true,
             .pattern_matching     = opts.pattern_matching,
             .implication_operator = opts.implication_operator}
        );
    }

    [[nodiscard]] inline bool IsContextualToken(
        Token const&     t,
        TokenType        expected,
        LexerRuleOptions opts = {}
    )
    {
        auto const n = static_cast<std::uint16_t>(expected);
        return ((n >= 0x0300 && n <= 0x03ff)
                || expected == TokenType::ExperimentalContextualMatch)
               && ContextualTokenType(t, opts) == expected;
    }
}  // namespace light::lexer
