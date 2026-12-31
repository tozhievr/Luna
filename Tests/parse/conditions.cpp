/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Parser.Parser;
import Parser.Tree;
using namespace luna;
using namespace luna::parse;

Column columns[32];
State states[1024];
Alternative edges[1024];
Index selected[1024];
Index queue[1024];
unsigned values[1024];

struct Facts
{
    Evidence value = Evidence::Unknown;
    auto operator()(Predicate predicate, Range range) const noexcept -> Evidence
    {
        if (predicate != Predicate::TypeName || range.begin != 0 || range.end != 1)
            return Evidence::Conflict;
        return value;
    }
};

struct UnknownFacts
{
    auto operator()(Predicate, Range) const noexcept -> Evidence { return Evidence::Unknown; }
};

struct Visitor
{
    int depth = 0;
    unsigned tokens = 0;
    auto Enter(Index, unsigned, Range) -> void { ++depth; }
    auto Leave(Index) -> void { --depth; }
    auto GetToken(Symbol, Range r) -> void { if (r.end > r.begin) ++tokens; }
};

auto main() -> int
{
    Storage storage{};
    storage.Bind(columns, states, edges);
    lex::Options opts{};
    auto result = ParseSource(text("T"), storage, opts, Find(text("type-name")));
    if (!result.Accepted()) return 1;
    Facts facts{};
    Solver solver{};
    solver.Bind(selected, queue, values);
    if (solver.Resolve(result.forest, facts).state != Resolution::Pending) return 2;
    facts.value = Evidence::Refuted;
    if (solver.Resolve(result.forest, facts).state != Resolution::Rejected) return 3;
    facts.value = Evidence::Conflict;
    if (solver.Resolve(result.forest, facts).state != Resolution::Conflict) return 4;
    facts.value = Evidence::Proven;
    auto decision = solver.Resolve(result.forest, facts);
    if (decision.state != Resolution::Unique) return 5;
    Visitor visitor{};
    if (!Visit(result.forest, decision, solver.work, visitor)) return 6;
    if (visitor.depth || visitor.tokens != 1) return 7;
    auto expr = ParseSource(text("2 + 3 * 4"), storage, opts, tables::expression);
    if (!expr.Accepted()) return 8;
    auto resolved = solver.Resolve(expr.forest, facts);
    if (!Visit(expr.forest, resolved, solver.work, visitor)) return 9;
    if (visitor.depth || visitor.tokens != 6) return 10;
    UnknownFacts unknown{};
    auto statement = ParseSource(text("T(x);"), storage, opts, tables::statement);
    auto ambiguous = solver.Resolve(statement.forest, unknown);
    if (ambiguous.state != Resolution::Ambiguous) return 11;
    Selection picks[16];
    slice<Selection> all;
    all.bind(picks);
    Index count = 0;
    while (ambiguous.state == Resolution::Ambiguous)
    {
        if (count == all.size()) return 12;
        auto node = ambiguous.node;
        picks[count].node = node;
        solver.selections.prefix(all, count + 1);
        if (solver.Resolve(statement.forest, unknown).state != Resolution::Invalid) return 13;
        picks[count].edge = statement.forest.states[node].first;
        ++count;
        ambiguous = solver.Resolve(statement.forest, unknown);
    }
    if (ambiguous.state != Resolution::Unique && ambiguous.state != Resolution::Pending) return 14;
    return 0;
}
