// Shared contracts for standalone lexer rules. No virtual calls or
// preprocessing.
export module light.lexer.rules.common;
import std;
import light.lexer.types;
import light.diagnostics.broker;

export namespace light::lexer
{
    enum class LexerLanguageVersion : std::uint8_t
    {
        Cpp26,
        Cpp29Draft
    };

    struct LexerRuleOptions
    {
        LexerLanguageVersion version = LexerLanguageVersion::Cpp26;
        bool                 pattern_matching =
            false;  // P2688R6; contextual match stays Identifier
        bool implication_operator = false;  // P2971R3
        bool dollar_identifiers   = false;  // P4234R2
        bool unicode_operators    = false;  // P4345R0, frozen set
        bool backtick_operator    = false;  // P4307R1
        bool remove_digraphs      = false;  // P4235R1
        bool template_strings = false;  // P3951R2 experimental Light adapter
        bool warn_reserved_identifiers =
            false;  // scope-sensitive checks still belong to Sema
        bool warn_bidi_controls           = true;
        bool warn_multicharacter_literals = true;
        bool allow_conditional_escapes =
            false;  // explicit implementation-defined identity escape
        bool allow_ordinary_multicharacter = true;
        bool reject_source_nul =
            true;  // Light source policy, outside literals/comments
        // Only literal numeric escapes in wchar_t depend on this target
        // setting.
        std::uint8_t  wchar_bits              = 32;
        std::uint16_t max_interpolation_depth = 64;

        [[nodiscard]] constexpr bool explicit_octal() const noexcept
        {
            return version == LexerLanguageVersion::Cpp29Draft;
        }
    };

    namespace rules_detail
    {
        using Code    = diagnostics::ErrorCode;
        using Message = diagnostics::DiagnosticEngineMessageProps;
        using TT      = TokenType;

        constexpr bool digit(char c) noexcept
        {
            return c >= '0' && c <= '9';
        }

        constexpr bool alpha(char c) noexcept
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        }

        constexpr bool ascii_id(char c) noexcept
        {
            return alpha(c) || c == '_';
        }

        constexpr bool horizontal(char c) noexcept
        {
            return c == ' ' || c == '\t' || c == '\v' || c == '\f';
        }

        constexpr bool newline(char c) noexcept
        {
            return c == '\r' || c == '\n';
        }

        constexpr char at(std::string_view s, std::size_t i) noexcept
        {
            return i < s.size() ? s[i] : '\0';
        }

        constexpr int digit_value(char c) noexcept
        {
            if (digit(c))
            {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f')
            {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F')
            {
                return c - 'A' + 10;
            }
            return -1;
        }

        constexpr bool in_base(char c, unsigned base) noexcept
        {
            auto const d = digit_value(c);
            return d >= 0 && static_cast<unsigned>(d) < base;
        }

        constexpr std::string_view remaining(
            LightLexerContext const& ctx
        ) noexcept
        {
            return ctx.current_pos <= ctx.source.size()
                       ? ctx.source.substr(
                             static_cast<std::size_t>(ctx.current_pos)
                         )
                       : std::string_view{};
        }

        constexpr bool is_error(Code code) noexcept
        {
            if (auto const* d = diagnostics::FindDescriptor(code))
            {
                return diagnostics::IsError(d->default_severity);
            }
            return false;
        }

        // Scan owns no source; argument views are copied only by the winning
        // rule. Value is optional and never required for establishing a match
        // length.
        struct Scan
        {
            std::size_t      length  = 0;
            TT               type    = TT::Invalid;
            Code             code    = Code::Unknown;
            bool             promote = false;
            std::string_view arg0{}, arg1{};
            TokenValue       value{};

            void diagnostic(
                Code             c,
                std::string_view a           = {},
                std::string_view b           = {},
                bool             force_error = false
            ) noexcept
            {
                bool const error = is_error(c) || force_error;
                if (code == Code::Unknown
                    || (error && !is_error(code) && !promote))
                {
                    code    = c;
                    arg0    = a;
                    arg1    = b;
                    promote = force_error;
                }
            }

            [[nodiscard]] bool bad() const noexcept
            {
                return is_error(code) || promote;
            }

            [[nodiscard]] TT final_type() const noexcept
            {
                return bad() ? TT::Invalid : type;
            }
        };

        inline std::string preview(std::string_view s)
        {
            // Keep diagnostic argument size bounded. Never pass invalid UTF-8
            // to sinks.
            std::string    out;
            constexpr char hex[] = "0123456789ABCDEF";
            for (auto c : s.substr(0, 96))
            {
                auto b = static_cast<unsigned char>(c);
                if (b < 0x20 || b == 0x7f || b >= 0x80)
                {
                    out += "\\x";
                    out += hex[b >> 4];
                    out += hex[b & 15];
                }
                else
                {
                    out += c;
                }
            }
            if (s.size() > 96)
            {
                out += "...";
            }
            return out;
        }

        inline std::vector<std::string> arguments(
            Scan const&      r,
            std::string_view consumed
        )
        {
            auto const* d = diagnostics::FindDescriptor(r.code);
            if (!d || d->argument_count == 0)
            {
                return {};
            }
            std::vector<std::string> args;
            args.push_back(preview(r.arg0.empty() ? consumed : r.arg0));
            if (d->argument_count > 1)
            {
                args.push_back(preview(r.arg1));
            }
            return args;
        }

        // CRTP supplies the exact dispatcher contract, no mutable state during
        // probes. Only process() mutates the argument cache; the dispatcher
        // immediately copies it.
        template <class Derived>
        class RuleBase
        {
          public:

            explicit constexpr RuleBase(LexerRuleOptions options = {}) noexcept
                : options_(options)
            {}

            [[nodiscard]] bool handle(LightLexerContext& ctx) const
            {
                return self().starts(ctx);
            }

            [[nodiscard]] std::uint64_t match_length(
                LightLexerContext const& ctx
            ) const
            {
                if (!self().starts(ctx))
                {
                    return 0;
                }
                return self().scan(ctx, false).length;
            }

            [[nodiscard]] std::optional<Token> process(LightLexerContext& ctx)
            {
                if (!self().starts(ctx))
                {
                    return std::nullopt;
                }
                auto const raw    = remaining(ctx);
                auto       result = self().scan(ctx, true);
                if (!result.length)
                {
                    return std::nullopt;
                }
                if (result.length > raw.size())
                {
                    throw std::logic_error(
                        "Light lexer rule overconsumed input"
                    );
                }
                last_args_.clear();
                auto const language = ctx.msg.lang_id;
                ctx.msg             = {};
                ctx.msg.lang_id     = language;
                if (result.code != Code::Unknown)
                {
                    ctx.msg = Message::Make(
                        result.code,
                        ctx.msg.lang_id,
                        result.promote
                    );
                    last_args_ =
                        arguments(result, raw.substr(0, result.length));
                }
                ctx.current_pos += result.length;
                return Token{
                    result.final_type(),
                    {},
                    result.bad() ? TokenValue{} : std::move(result.value),
                    ctx.pos_rc
                };
            }

            [[nodiscard]] std::vector<std::string> diagnostic_arguments(
                LightLexerContext const&,
                std::string_view
            ) const
            {
                return last_args_;
            }

            [[nodiscard]] constexpr LexerRuleOptions const&
            options() const noexcept
            {
                return options_;
            }

          protected:

            LexerRuleOptions options_;

          private:

            Derived const& self() const noexcept
            {
                return static_cast<Derived const&>(*this);
            }

            std::vector<std::string> last_args_;
        };
    }  // namespace rules_detail
}  // namespace light::lexer
