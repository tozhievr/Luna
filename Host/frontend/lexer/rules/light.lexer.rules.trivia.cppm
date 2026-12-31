export module light.lexer.rules.trivia;
import std;
import light.lexer.types;
import light.lexer.rules.common;
import light.lexer.rules.unicode;

export namespace light::lexer
{
    class WhitespaceRule final : public rules_detail::RuleBase<WhitespaceRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            auto s = rules_detail::remaining(ctx);
            return !s.empty()
                   && (rules_detail::horizontal(s.front())
                       || rules_detail::line_splice_length(s) > 0
                       || (ctx.current_pos == 0
                           && s.starts_with("\xEF\xBB\xBF")));
        }

        rules_detail::Scan scan(
            LightLexerContext const& ctx,
            bool
        ) const noexcept
        {
            using namespace rules_detail;
            auto s = remaining(ctx);
            Scan r{.type = TT::Whitespace};
            if (ctx.current_pos == 0 && s.starts_with("\xEF\xBB\xBF"))
            {
                r.length = 3;
            }
            while (r.length < s.size())
            {
                if (horizontal(s[r.length]))
                {
                    ++r.length;
                }
                else if (auto n = line_splice_length(s, r.length))
                {
                    r.length += n;
                }
                else
                {
                    break;
                }
            }
            return r;
        }
    };

    class NewLineRule final : public rules_detail::RuleBase<NewLineRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            auto s = rules_detail::remaining(ctx);
            return !s.empty() && rules_detail::newline(s.front());
        }

        rules_detail::Scan scan(
            LightLexerContext const& ctx,
            bool
        ) const noexcept
        {
            auto s = rules_detail::remaining(ctx);
            return {
                .length = s.starts_with("\r\n") ? 2u : 1u,
                .type   = TokenType::NewLine
            };
        }
    };

    namespace rules_detail
    {
        inline void validate_trivia(
            Scan&                   r,
            std::string_view        s,
            LexerRuleOptions const& options
        )
        {
            for (std::size_t i = 0; i < r.length;)
            {
                auto c = decode(s, i);
                if (!c.valid)
                {
                    r.diagnostic(Code::LexerInvalidUtf8);
                    i += c.length;
                    continue;
                }
                if (options.warn_bidi_controls && bidi_control(c.value))
                {
                    r.diagnostic(Code::LexerBidirectionalControl);
                }
                if (c.value == 0)
                {
                    r.diagnostic(Code::LexerNullCharacter);
                }
                i += c.length;
            }
        }
    }  // namespace rules_detail

    class LineCommentRule final : public rules_detail::RuleBase<LineCommentRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            return rules_detail::remaining(ctx).starts_with("//");
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool build) const
        {
            using namespace rules_detail;
            auto        s = remaining(ctx);
            std::size_t n = 2;
            while (n < s.size())
            {
                if (auto splice = line_splice_length(s, n))
                {
                    n += splice;
                    continue;
                }
                if (newline(s[n]))
                {
                    break;
                }
                ++n;
            }
            Scan r{.length = n, .type = TT::LineComment};
            if (build)
            {
                validate_trivia(r, s, options_);
            }
            return r;
        }
    };

    class BlockCommentRule final
        : public rules_detail::RuleBase<BlockCommentRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            return rules_detail::remaining(ctx).starts_with("/*");
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool build) const
        {
            using namespace rules_detail;
            auto s   = remaining(ctx);
            auto end = s.find("*/", 2);
            Scan r{
                .length = end == std::string_view::npos ? s.size() : end + 2,
                .type   = TT::BlockComment
            };
            if (end == std::string_view::npos)
            {
                r.diagnostic(Code::LexerUnterminatedComment);
            }
            if (build)
            {
                validate_trivia(r, s, options_);
            }
            return r;
        }
    };
}  // namespace light::lexer
