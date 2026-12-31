/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Statements;
export import Semantics.Facts;

export namespace luna::sema
{
    // A trailing semicolon can either terminate a braced initializer or
    // form an empty declaration following a function definition.
    auto BraceChoice(const parse::Forest& forest, Id node) noexcept -> Id
    {
        const auto& state = forest.states[node];
        Id end = state.end;
        const auto& columns = forest.columns;
        auto lhs = parse::tables::lhs[state.rule];
        if (end < 4 || (lhs != parse::Find(text("declaration-seq")) && lhs != parse::Find(text("$+member-entry")))
            || columns[end].token != lex::Kind::Semicolon || columns[end - 1].token != lex::Kind::RightBrace
            || columns[end - 2].token != lex::Kind::LeftBrace) return none;
        auto before = columns[end - 3].token;
        if (before != lex::Kind::Identifier && before != lex::Kind::RightBracket && before != lex::Kind::RightParen) return none;
        Id whole = none;
        Id empty = none;
        for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
        {
            Id right = forest.alternatives[edge].right;
            if (right == none) return none;
            const auto& item = forest.states[right];
            if (item.origin == end - 1 && empty == none) empty = edge;
            else if (item.origin <= end - 4 && whole == none) whole = edge;
            else return none;
        }
        if (whole == none || empty == none) return none;
        return before == lex::Kind::RightParen ? empty : whole;
    }

    // If both parses survive, the declaration interpretation takes precedence
    // over a parenthesized expression initializer.
    auto DeclarationChoice(const parse::Forest& forest, Id node, const parse::Solver& solver, Facts& facts) noexcept -> Id
    {
        const auto& state = forest.states[node];
        auto lhs = parse::tables::lhs[state.rule];
        const auto& columns = forest.columns;
        if (lhs == parse::Find(text("statement")) && state.end > state.origin + 1)
        {
            parse::Range first{columns[state.origin].next_begin, columns[state.origin + 1].previous_end};
            if (facts(parse::Predicate::TypeName, first) == parse::Evidence::Proven)
                for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
                {
                    Id right = forest.alternatives[edge].right;
                    if (right != none && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("declaration-statement"))
                        && solver.Evaluate(forest, node, edge, facts) == parse::Evidence::Proven) return edge;
                }
        }
        // A class property can also be parsed as the name of a variable.
        if ((lhs == parse::Find(text("simple-declaration")) || lhs == parse::Find(text("declaration-seq")))
            && state.end >= state.origin + 6 && columns[state.end].token == lex::Kind::Semicolon)
        {
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                const auto& option = forest.alternatives[edge];
                Id first = state.origin;
                if (lhs == parse::Find(text("declaration-seq")))
                {
                    if (option.right == none) continue;
                    first = forest.states[option.right].origin;
                }
                else
                {
                    if (option.left == none) continue;
                    const auto& part = forest.states[option.left];
                    if (!part.dot || parse::tables::rhs[parse::tables::offset[part.rule] + part.dot - 1]
                        != parse::Find(text("standalone-type-declaration"))) continue;
                }
                if (first + 6 > state.end) continue;
                auto key = columns[first + 1].token;
                Id begin = columns[first + 2].next_begin;
                Id end = columns[first + 3].previous_end;
                if ((key == lex::Kind::KwStruct || key == lex::Kind::KwClass)
                    && columns[first + 4].token == lex::Kind::LeftBrace
                    && Equal(facts.source.sub(begin, end - begin), text("final"))) return edge;
            }
        }
        if ((lhs == parse::Find(text("member-declaration")) || lhs == parse::Find(text("name-declaration")))
            && state.end >= state.origin + 6 && columns[state.end - 4].token == lex::Kind::KwDelete)
        {
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                Id right = forest.alternatives[edge].right;
                if (right != none && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("function-definition")))
                    return edge;
            }
        }
        if (lhs == parse::Find(text("$+member-entry")) && state.end >= state.origin + 2
            && columns[state.end].token == lex::Kind::Semicolon
            && columns[state.end - 1].token == lex::Kind::RightBrace)
        {
            Id choice = BraceChoice(forest, node);
            if (choice != none) return choice;
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                Id right = forest.alternatives[edge].right;
                if (right != none && forest.states[right].origin == state.end - 1) return edge;
            }
        }
        if (lhs == parse::Find(text("postfix-expression")) && state.end >= state.origin + 3
            && columns[state.origin + 2].token == lex::Kind::LeftParen)
        {
            parse::Range name{columns[state.origin].next_begin, columns[state.origin + 1].previous_end};
            if (facts(parse::Predicate::TypeName, name) == parse::Evidence::Proven)
                for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
                {
                    Id right = forest.alternatives[edge].right;
                    if (right != none && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("type-conversion-expression")))
                        return edge;
                }
        }
        if (lhs == parse::Find(text("member-declaration")) && state.end >= state.origin + 3
            && columns[state.origin + 2].token == lex::Kind::LeftParen)
        {
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                Id right = forest.alternatives[edge].right;
                if (right != none && forest.states[right].origin == state.origin
                    && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("member-declarator-list"))) return edge;
            }
        }
        if (lhs == parse::Find(text("function-definition")) && state.end >= state.origin + 3
            && columns[state.origin + 2].token == lex::Kind::ScopeResolution)
        {
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                Id right = forest.alternatives[edge].right;
                if (right != none && forest.states[right].origin == state.origin
                    && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("declarator"))) return edge;
            }
        }
        if (lhs == parse::Find(text("relational-expression")) && state.end >= state.origin + 4)
        {
            // In ns::trait<T>::value the template name is trait. Asking
            // about ns instead leaves both relational parses alive.
            Id start = state.origin;
            if (columns[start + 1].token == lex::Kind::ScopeResolution) ++start;
            while (start + 3 < state.end && columns[start + 1].token == lex::Kind::Identifier
                   && columns[start + 2].token == lex::Kind::ScopeResolution) start += 2;
            parse::Range name{columns[start].next_begin, columns[start + 1].previous_end};
            if (columns[start + 2].token == lex::Kind::Less
                && facts(parse::Predicate::TemplateName, name) == parse::Evidence::Proven)
                for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
                {
                    Id right = forest.alternatives[edge].right;
                    if (right != none && forest.states[right].origin == state.origin
                        && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("compare-expression")))
                        return edge;
                }
        }
        if (lhs == parse::Find(text("template-argument")))
        {
            Id expression = none;
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                Id right = forest.alternatives[edge].right;
                if (right != none && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("type-id"))
                    && solver.Evaluate(forest, node, edge, facts) == parse::Evidence::Proven) return edge;
                if (right != none && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("constant-expression"))
                    && solver.Evaluate(forest, node, edge, facts) == parse::Evidence::Proven) expression = edge;
            }
            return expression;
        }
        if (lhs == parse::Find(text("mem-initializer-id")))
        {
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                Id right = forest.alternatives[edge].right;
                if (right != none && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("class-or-decltype")))
                    return edge;
            }
        }
        if (lhs == parse::Find(text("member-declarator")))
        {
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                Id right = forest.alternatives[edge].right;
                if (right == none) continue;
                const auto& part = forest.states[right];
                bool method = false;
                for (Id j = state.origin + 1; j <= part.origin; ++j)
                    if (forest.columns[j].token == lex::Kind::RightParen) method = true;
                if (method && parse::tables::lhs[part.rule] == parse::Find(text("$?pure-specifier"))) return edge;
                if (!method && parse::tables::lhs[part.rule] == parse::Find(text("brace-or-equal-initializer"))) return edge;
            }
        }
        if (parse::tables::lhs[state.rule] == parse::Find(text("static_assert-message")))
        {
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                Id right = forest.alternatives[edge].right;
                if (right != none && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("unevaluated-string")))
                    return edge;
            }
        }
        if (parse::tables::lhs[state.rule] == parse::Find(text("template-parameter"))
            && state.end >= state.origin + 2 && forest.columns[state.origin + 1].token == lex::Kind::KwClass)
        {
            for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
            {
                Id right = forest.alternatives[edge].right;
                if (right != none && parse::tables::lhs[forest.states[right].rule] == parse::Find(text("type-parameter")))
                    return edge;
            }
        }
        if (parse::tables::lhs[state.rule] != parse::Find(text("init-declarator")))
            return BraceChoice(forest, node);
        Id declaration = none;
        bool initializer = false;
        for (Id edge = state.first; edge != none; edge = forest.alternatives[edge].next)
        {
            if (solver.Evaluate(forest, node, edge, facts) != parse::Evidence::Proven) continue;
            Id right = forest.alternatives[edge].right;
            if (right == none) return none;
            const auto& part = forest.states[right];
            if (parse::tables::lhs[part.rule] == parse::Find(text("initializer"))) initializer = true;
            else if (part.origin == state.end && declaration == none) declaration = edge;
            else return none;
        }
        return initializer ? declaration : none;
    }

    struct DeclarationPolicy
    {
        auto Choose(const parse::Forest& forest, Id node, const parse::Solver& solver,
                    Facts& facts) const noexcept -> Id
        {
            return DeclarationChoice(forest, node, solver, facts);
        }
    };

    struct Analyzer
    {
        Expressions expressions;
        Facts facts;
        ast::Result syntax;

        auto Run(ast::Frontend& front, const lex::Options& options, Id budget = 1000000,
                 const parse::Chart* prefix = nullptr, unsigned offset = 0, unsigned lines = 0,
                 const Interface* retained = nullptr) noexcept -> Status
        {
            auto& store = expressions.store;
            store.Reset(budget);
            expressions.tree = ast::Tree{};
            syntax = ast::Result{};
            facts.visibility = store.visibility;
            facts.source = front.builder.store.source;
            syntax.syntax = parse::ParseSource(facts.source, front.storage, options, parse::tables::translation_unit, 10000000, prefix, offset, lines);
            if (!syntax.syntax.Accepted())
                return store.status = syntax.syntax.status == parse::Status::Limit ? Status::Limit : Status::Invalid;
            // A suffix parse has no class-head productions for imported
            // records. Seed the same type-name evidence before resolving it.
            Id imported = 0;
            if (retained)
            {
                if (retained->scopes > store.scopes.size() || retained->symbols > store.symbols.size())
                    return store.status = Status::Limit;
                for (Id i = 1; i < retained->scopes; ++i)
                {
                    Id owner = store.scopes[i].owner;
                    if (owner >= retained->symbols || imported >= facts.aliases.size())
                        return store.status = Status::Limit;
                    const auto& record = store.symbols[owner];
                    Id end = record.point + record.name.size();
                    Id until = facts.source.size();
                    facts.aliases[imported++] = Alias{record.point, end, end, until};
                }
            }
            if (!facts.Collect(syntax.syntax.forest, imported)) return store.status = Status::Limit;
            if (front.solver.selections.empty())
            {
                DeclarationPolicy policy{};
                front.ResolveWith(syntax, facts, policy);
            }
            else front.Resolve(syntax, facts);
            if (syntax.decision.state == parse::Resolution::Limit || syntax.tree.status == ast::Status::Nodes
                || syntax.tree.status == ast::Status::Edges || syntax.tree.status == ast::Status::Scratch
                || syntax.tree.status == ast::Status::Depth) return store.status = Status::Limit;
            if (syntax.decision.state == parse::Resolution::Conflict) return store.status = Status::Conflict;
            if (syntax.decision.state == parse::Resolution::Rejected)
            {
                // If a type is hidden, the parser may discard the only
                // declaration interpretation. Recover that tree solely for
                // diagnostics. Lookup still uses the real import graph.
                if (!store.visibility.scopes.empty())
                {
                    facts.visibility = Visibility{};
                    front.Resolve(syntax, facts);
                    facts.visibility = store.visibility;
                    if (syntax.Complete())
                    {
                        auto reason = Analyze(expressions, syntax.tree, budget, retained);
                        if (reason == Status::Invalid || reason == Status::Limit) return reason;
                    }
                }
                return store.status = Status::Unsupported;
            }
            return Analyze(expressions, syntax.tree, budget, retained);
        }
    };
}
