/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Parser.Chart;
export import Lexer.Lexer;

export namespace luna::parse
{
    struct Result
    {
        Status status = Status::InvalidInput;
        Resource resource = Resource::None;
        Stats stats;
        Forest forest;
        lex::Token token;
        lex::Code code = lex::Code::Unknown;
        Symbol expected = none;
        std::size_t insertion = 0;

        auto Accepted() const noexcept -> bool { return status == Status::Accepted; }
    };

    auto Describe(const Chart& chart, Result& result) noexcept -> void
    {
        result.status = chart.status;
        result.stats = chart.stats;
        result.resource = chart.resource;
        result.forest = chart.GetForest();
        if (chart.status == Status::Lexical) result.code = result.token.code;
        if (chart.status == Status::Syntax)
        {
            result.insertion = result.forest.columns[chart.failed_at].previous_end;
            bool eof = result.token.type == lex::Kind::EndOfFile;
            result.code = eof ? lex::Code::ParserUnexpectedEndOfFile : lex::Code::ParserExpectedToken;
            for (Symbol s = tables::nonterminals; s < tables::symbols; ++s)
            {
                if (!chart.Expects(s)) continue;
                if (result.expected == none) result.expected = s;
                auto kind = static_cast<lex::Kind>(tables::exact[s - tables::nonterminals]);
                if (kind == lex::Kind::Semicolon && (eof || result.token.type == lex::Kind::RightBrace))
                {
                    result.expected = s;
                    result.code = lex::Code::ParserExpectedSemicolon;
                    break;
                }
            }
        }
        if (chart.status == Status::Limit) result.code = lex::Code::InternalResourceExhausted;
    }

    auto ParseSource(Text source, const Storage& storage, const lex::Options& options,
                      Symbol start = tables::translation_unit, std::uint64_t steps = 10000000,
                      const Chart* prefix = nullptr, unsigned offset = 0, unsigned lines = 0) noexcept -> Result
    {
        Result result{};
        Chart chart(storage, options);
        // A chart owns its frontier but borrows the append-only forest.
        // Branching from the interface checkpoint leaves its indices valid
        // when the temporary columns of a function body are reclaimed.
        if (prefix) chart = *prefix;
        if (prefix || chart.Reset(start, steps))
        {
            auto profile = options;
            // Interpolation is a separate grammar. The CFG consumes an envelope.
            profile.preserve_trivia = true;
            lex::Lexer lexer(source, profile, offset, lines + 1);
            while (lexer.Next(result.token))
            {
                if (!chart.Push(result.token, source) || chart.status == Status::Accepted) break;
            }
        }
        Describe(chart, result);
        return result;
    }
}
