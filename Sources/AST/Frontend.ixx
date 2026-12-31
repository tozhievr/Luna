/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import AST.Builder;
export import AST.Deferred;
export import Parser.Parser;

export namespace luna::ast
{
    struct Result
    {
        parse::Result syntax;
        parse::Decision decision;
        Tree tree;

        auto Complete() const noexcept -> bool
        {
            return tree.status == Status::Ok && tree.root.id < tree.nodes.size()
                && !tree.nodes[tree.root.id].flags && decision.state == parse::Resolution::Unique;
        }
    };

    struct Frontend
    {
        parse::Storage storage;
        parse::Solver solver;
        Builder builder;

        template <class Facts>
        auto Resolve(Result& result, Facts& facts) noexcept -> void
        {
            parse::KeepAmbiguous policy{};
            ResolveWith(result, facts, policy);
        }

        template <class Facts, class Policy>
        auto ResolveWith(Result& result, Facts& facts, Policy& policy) noexcept -> void
        {
            if (!result.syntax.Accepted()) return;
            const auto& forest = result.syntax.forest;
            result.decision = solver.ResolveWith(forest, facts, policy);
            auto resolution = result.decision.state;
            if (resolution == parse::Resolution::Pending || resolution == parse::Resolution::Ambiguous)
                result.tree = Placeholder(builder.store, forest.GetRange(forest.root), State::Deferred);
            else if (resolution == parse::Resolution::Rejected || resolution == parse::Resolution::Conflict)
                result.tree = Placeholder(builder.store, forest.GetRange(forest.root), State::Error);
            else result.tree = builder.Build(forest, result.decision, solver.work);
        }

        template <class Facts>
        auto Analyze(const lex::Options& options, Facts& facts,
                     unsigned start = parse::tables::translation_unit) noexcept -> Result
        {
            Result result{};
            result.syntax = parse::ParseSource(builder.store.source, storage, options, start);
            if (result.syntax.Accepted()) Resolve(result, facts);
            else if (result.syntax.status == parse::Status::Syntax || result.syntax.status == parse::Status::Lexical)
            {
                parse::Range range{};
                range.begin = result.syntax.token.begin;
                range.end = result.syntax.token.end;
                auto state = range.begin == range.end ? State::Missing : State::Error;
                result.tree = Placeholder(builder.store, range, state);
            }
            return result;
        }
    };
}
