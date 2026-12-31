/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Parser.Grammar;

export namespace luna::parse
{
    enum class Status : unsigned { Ready, Accepted, Syntax, Lexical, Limit, InvalidInput };
    enum class Resource : unsigned { None, Columns, States, Alternatives, Steps };

    struct Column
    {
        Index first;
        Index limit;
        std::size_t previous_end;
        std::size_t next_begin;
        lex::Kind token;
        std::uint64_t predicted[(tables::nonterminals + 63) / 64];

        auto Contains(Symbol s) const noexcept -> bool
        {
            return (predicted[s / 64] & (1ull << (s % 64))) != 0;
        }
    };

    // A dotted prefix is an intermediate node. Completed rules with the
    // same left hand side and span share a single symbol node.
    struct State
    {
        Index rule;
        Index dot;
        Index origin;
        Index end;
        Index first;
        Index link;
        Index waiting;

        auto Next() const noexcept -> Symbol
        {
            auto p = tables::offset[rule] + dot;
            return p == tables::offset[rule + 1] ? none : tables::rhs[p];
        }
    };

    struct Alternative
    {
        Index rule;
        Index left;
        Index right;
        Index next;

        auto GetPredicate() const noexcept -> Predicate
        {
            return static_cast<Predicate>(tables::predicate[rule]);
        }
    };

    struct Storage
    {
        slice<Column> columns;
        slice<State> states;
        slice<Alternative> alternatives;

        template <class C, class S, class A>
        auto Bind(C& positions, S& items, A& edges) noexcept -> void
        {
            columns.bind(positions);
            states.bind(items);
            alternatives.bind(edges);
        }
    };

    struct Stats
    {
        Index columns = 0;
        Index states = 0;
        Index alternatives = 0;
        Index peak_column = 0;
        std::uint64_t steps = 0;
    };

    struct Range
    {
        std::size_t begin = 0;
        std::size_t end = 0;
    };

    struct Forest
    {
        Index root = none;
        slice<const Column> columns;
        slice<const State> states;
        slice<const Alternative> alternatives;

        auto GetRange(Index node) const noexcept -> Range
        {
            const auto& state = states[node];
            Range result{};
            result.begin = state.origin == state.end ? columns[state.origin].previous_end
                                                      : columns[state.origin].next_begin;
            result.end = state.origin == state.end ? result.begin : columns[state.end].previous_end;
            return result;
        }

        // The first edge of a production has no left prefix. An absent
        // right child denotes a terminal unless the production is empty.
        auto GetTerminal(Index node, Index edge) const noexcept -> Range
        {
            Range result{};
            const auto& alt = alternatives[edge];
            if (alt.right == none && tables::offset[alt.rule] != tables::offset[alt.rule + 1])
            {
                Index start = alt.left == none ? states[node].origin : states[alt.left].end;
                result.begin = columns[start].next_begin;
                result.end = columns[states[node].end].previous_end;
            }
            return result;
        }
    };
}
