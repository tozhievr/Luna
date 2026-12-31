/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Parser.Parser;

export namespace luna::parse
{
    enum class Region : unsigned { Declaration, OpenNamespace, CloseNamespace };
    enum class Phase : unsigned { Start, Ordinary, Global, Module, Private };

    struct UnitResult
    {
        Status status = Status::Accepted;
        Index regions = 0;
        Index errors = 0;
        Index peak_states = 0;
        Index peak_edges = 0;
        std::uint64_t steps = 0;
    };

    struct ModuleOrder
    {
        Phase phase = Phase::Start;
        lex::Token marker;
        bool directive = false;
        bool exported = false;
        bool private_marker = false;
        Index tokens = 0;

        auto Observe(const lex::Token& t, Text source) noexcept -> void
        {
            if (tokens == 0) exported = t.type == lex::Kind::KwExport;
            if (tokens == 0 || (tokens == 1 && exported))
                directive = GetWord(t.type) && t.end - t.begin == 6
                    && lex::Starts(source, t.begin, text("module"));
            if (tokens == 0 || (tokens == 1 && exported)) marker = t;
            if (tokens == 2) private_marker = t.type == lex::Kind::KwPrivate;
            ++tokens;
        }

        auto GetCommit(unsigned depth) noexcept -> bool
        {
            bool ok = true;
            if (!directive)
            {
                if (phase == Phase::Start) phase = Phase::Ordinary;
            }
            else if (depth) ok = false;
            else if (tokens == 2)
            {
                ok = phase == Phase::Start;
                if (ok) phase = Phase::Global;
            }
            else if (private_marker)
            {
                ok = phase == Phase::Module;
                if (ok) phase = Phase::Private;
            }
            else
            {
                ok = phase == Phase::Start || phase == Phase::Global;
                if (ok) phase = Phase::Module;
            }
            tokens = 0;
            private_marker = false;
            return ok;
        }
    };

    // Region forests are borrowed only during the callback. Namespace bodies
    // reuse the same chart for each declaration, even for nested namespaces.
    template <class Receiver>
    auto ParseUnits(Text source, const Storage& storage, const lex::Options& options,
                     Receiver& receiver, std::uint64_t steps = 200000000) -> UnitResult
    {
        UnitResult summary{};
        ModuleOrder order{};
        auto profile = options;
        profile.preserve_trivia = true;
        lex::Lexer lexer(source, profile);
        Chart chart(storage, profile);
        auto body = Find(text("namespace-body"));
        unsigned depth = 0;
        bool active = false;
        bool skipping = false;
        unsigned braces = 0;
        Range span{};
        lex::Token t{};
        while (lexer.Next(t))
        {
            if (t.type != lex::Kind::Invalid && static_cast<unsigned>(t.type) >= 2
                && static_cast<unsigned>(t.type) <= 5) continue;
            bool eof = t.type == lex::Kind::EndOfFile;
            bool terminator = t.type == lex::Kind::Semicolon || t.type == lex::Kind::RightBrace;
            if (active && chart.Accepts() && t.type != lex::Kind::KwCatch)
            {
                if (!order.GetCommit(depth))
                {
                    Result error{};
                    error.token = order.marker;
                    error.status = Status::Syntax;
                    error.code = lex::Code::ParserExpectedDeclaration;
                    receiver.GetIssue(error);
                    ++summary.errors;
                }
                else
                {
                    receiver.GetRegion(Region::Declaration, span, chart.GetForest());
                    ++summary.regions;
                }
                active = false;
            }
            if (!braces && depth && t.type == lex::Kind::RightBrace)
            {
                if (active)
                {
                    Result error{};
                    error.token = t;
                    chart.Push(t, source);
                    Describe(chart, error);
                    receiver.GetIssue(error);
                    ++summary.errors;
                    active = false;
                }
                --depth;
                span.begin = t.begin;
                span.end = t.end;
                receiver.GetRegion(Region::CloseNamespace, span, Forest{});
                ++summary.regions;
                skipping = false;
                order.tokens = 0;
                order.private_marker = false;
                continue;
            }
            if (eof)
            {
                if (active)
                {
                    Result error{};
                    error.token = t;
                    chart.Push(t, source);
                    Describe(chart, error);
                    receiver.GetIssue(error);
                    ++summary.errors;
                }
                if (depth || order.phase == Phase::Global)
                {
                    Result error{};
                    error.token = t;
                    error.status = Status::Syntax;
                    error.code = depth ? lex::Code::ParserExpectedRightBrace : lex::Code::ParserExpectedDeclaration;
                    receiver.GetIssue(error);
                    ++summary.errors;
                }
                break;
            }
            if (t.type == lex::Kind::LeftBrace) ++braces;
            else if (braces && t.type == lex::Kind::RightBrace) --braces;
            if (skipping)
            {
                if (!braces && terminator) skipping = false;
                continue;
            }
            if (!active)
            {
                span.begin = t.begin;
                active = chart.Reset(depth ? tables::declaration : tables::unit_item, steps);
            }
            span.end = t.end;
            order.Observe(t, source);
            auto before = active && chart.stats.columns > 1 ? chart.stats.steps : 0;
            bool ok = active && chart.Push(t, source);
            auto delta = chart.stats.steps - before;
            summary.steps += delta;
            steps -= delta;
            if (chart.stats.states > summary.peak_states) summary.peak_states = chart.stats.states;
            if (chart.stats.alternatives > summary.peak_edges) summary.peak_edges = chart.stats.alternatives;
            if (!ok)
            {
                Result error{};
                error.token = t;
                Describe(chart, error);
                receiver.GetIssue(error);
                ++summary.errors;
                if (error.status == Status::Limit || error.status == Status::InvalidInput)
                {
                    summary.status = error.status;
                    return summary;
                }
                order.tokens = 0;
                order.private_marker = false;
                active = false;
                skipping = braces || !terminator;
            }
            else if (braces == 1 && t.type == lex::Kind::LeftBrace && chart.Expects(body))
            {
                order.GetCommit(depth);
                receiver.GetRegion(Region::OpenNamespace, span, Forest{});
                ++summary.regions;
                ++depth;
                braces = 0;
                active = false;
            }
        }
        if (summary.errors) summary.status = Status::Syntax;
        return summary;
    }
}
