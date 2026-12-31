// Public aggregate module and ready-to-use lexer. Individual rules may also
// be imported and installed in the original Lexer<Rules...> directly.
export module light.lexer.rules;
import std;
export import light.lexer.types;
export import light.lexer.dispatcher;
export import light.lexer.rules.common;
export import light.lexer.rules.trivia;
export import light.lexer.rules.identifier;
export import light.lexer.rules.number;
export import light.lexer.rules.literal;
export import light.lexer.rules.operators;
export import light.lexer.rules.template_string;

export namespace light::lexer
{
    // All actual rules have exact measured matches; fallback goes last.
    using DefaultLexer = Lexer<
        NewLineRule,
        WhitespaceRule,
        LineCommentRule,
        BlockCommentRule,
        TemplateStringRule,
        RawStringLiteralRule,
        StringLiteralRule,
        CharacterLiteralRule,
        NumericLiteralRule,
        IdentifierRule,
        OperatorRule,
        InvalidCharacterRule>;

    static_assert(DefaultLexer::kSupportsMaximalMunch);
    static_assert(std::default_initializable<IdentifierRule>);
    static_assert(std::default_initializable<NumericLiteralRule>);

    [[nodiscard]] inline auto MakeDefaultRules(LexerRuleOptions opts = {})
    {
        if (opts.version != LexerLanguageVersion::Cpp26
            && opts.version != LexerLanguageVersion::Cpp29Draft)
        {
            throw std::invalid_argument(
                "Light: invalid lexer language profile"
            );
        }
        if (opts.wchar_bits != 16 && opts.wchar_bits != 32)
        {
            throw std::invalid_argument("Light: wchar_bits must be 16 or 32");
        }
        if (!opts.max_interpolation_depth || opts.max_interpolation_depth > 256)
        {
            throw std::invalid_argument("Light: invalid interpolation depth");
        }
        return std::tuple{
            NewLineRule{opts},
            WhitespaceRule{opts},
            LineCommentRule{opts},
            BlockCommentRule{opts},
            TemplateStringRule{opts},
            RawStringLiteralRule{opts},
            StringLiteralRule{opts},
            CharacterLiteralRule{opts},
            NumericLiteralRule{opts},
            IdentifierRule{opts},
            OperatorRule{opts},
            InvalidCharacterRule{opts}
        };
    }

    // Guaranteed copy elision: the original dispatcher is non-movable.
    [[nodiscard]] inline DefaultLexer MakeDefaultLexer(
        LexerOptions     delivery = {},
        LexerRuleOptions rules    = {}
    )
    {
        return DefaultLexer(MakeDefaultRules(rules), std::move(delivery));
    }

    // Parser-facing facade. In lossless mode retain a t-string envelope as a
    // single physical token; in normal mode expand to P3951R2-inspired stream.
    class LightLexer final
    {
      public:

        explicit LightLexer(
            LexerOptions     delivery = {},
            LexerRuleOptions rules    = {}
        )
            : options_(rules)
            , preserve_trivia_(delivery.preserve_trivia)
            , lexer_(MakeDefaultRules(rules), std::move(delivery))
        {}

        LightLexer(LightLexer const&)            = delete;
        LightLexer& operator=(LightLexer const&) = delete;

        [[nodiscard]] std::generator<Token> process(std::string_view input) &
        {
            auto tokens = lexer_.process(input);
            for (auto&& t : tokens)
            {
                if (t.type == TokenType::ExperimentalTemplateStringBegin
                    && !preserve_trivia_)
                {
                    auto expanded = ExpandTemplateString(t, options_);
                    for (auto& e : expanded)
                    {
                        co_yield std::move(e);
                    }
                }
                else
                {
                    co_yield std::move(t);
                }
            }
        }

        std::generator<Token> process(std::string_view) && = delete;

        [[nodiscard]] std::generator<Token> process_owned(std::string input) &
        {
            auto tokens = process(input);
            for (auto&& t : tokens)
            {
                co_yield std::move(t);
            }
        }

        std::generator<Token> process_owned(std::string) && = delete;

      private:

        LexerRuleOptions options_;
        bool             preserve_trivia_;
        DefaultLexer     lexer_;
    };
}  // namespace light::lexer
