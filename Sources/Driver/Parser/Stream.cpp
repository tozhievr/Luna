/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Parser.Units;
using namespace luna;
using namespace luna::parse;

extern "C" int getchar();
extern "C" int putchar(int c);

Column positions[32768];
State states[750000];
Alternative edges[750000];

void Emit(unsigned v)
{
    if (v >= 10) Emit(v / 10);
    putchar(48 + static_cast<int>(v % 10));
}

// Emit only productions reachable from the accepted root, independent
// of the order and representation of intermediate Earley items.
Index todo[750000];
unsigned char seen[750000];

void Enqueue(Index id, Index& count)
{
    if (id == none || seen[id]) return;
    seen[id] = 1;
    todo[count++] = id;
}

void Productions(const Forest& forest)
{
    Index count = 0;
    Enqueue(forest.root, count);
    for (Index i = 0; i < count; ++i)
    {
        Index id = todo[i];
        const auto& state = forest.states[id];
        for (Index e = state.first; e != none; e = forest.alternatives[e].next)
        {
            const auto& edge = forest.alternatives[e];
            Enqueue(edge.left, count);
            Enqueue(edge.right, count);
            if (state.Next() != none) continue;
            auto range = forest.GetRange(id);
            Emit(edge.rule);
            putchar(32);
            Emit(static_cast<unsigned>(range.begin));
            putchar(32);
            Emit(static_cast<unsigned>(range.end));
            putchar(32);
            Emit(tables::node_kind[edge.rule]);
            putchar(32);
            Emit(tables::predicate[edge.rule]);
            putchar(10);
        }
    }
}

struct Receiver
{
    unsigned error = 0;
    bool failed = false;
    auto GetRegion(Region, Range, const Forest&) -> void {}
    auto GetIssue(const Result& result) -> void
    {
        if (!failed) error = static_cast<unsigned>(result.token.begin);
        failed = true;
    }
};

auto main() -> int
{
    int mode = getchar();
    char name_bytes[128];
    unsigned n = 0;
    while (n < sizeof(name_bytes))
    {
        int c = getchar();
        if (c == 10 || c == -1) break;
        name_bytes[n++] = static_cast<char>(c);
    }
    auto root = Find(written(buffer(name_bytes), n));
    char bytes[1048576];
    n = 0;
    while (n < sizeof(bytes))
    {
        int c = getchar();
        if (c == -1) break;
        bytes[n++] = static_cast<char>(c);
    }
    lex::Options opts{};
    opts.cpp29 = mode != 54;
    opts.pattern_matching = mode == 120;
    opts.implication_operator = mode == 120;
    opts.unicode_operators = mode == 120;
    opts.backtick_operator = mode == 120;
    opts.template_strings = mode == 120;
    Storage storage{};
    storage.Bind(positions, states, edges);
    if (mode == 117)
    {
        Receiver receiver{};
        auto report = ParseUnits(written(buffer(bytes), n), storage, opts, receiver);
        Emit(report.status == Status::Accepted ? 1 : 0);
        putchar(32);
        Emit(receiver.failed ? receiver.error : n);
        putchar(32);
        Emit(report.peak_states);
        putchar(32);
        Emit(report.peak_edges);
        putchar(32);
        Emit(report.regions);
        putchar(32);
        Emit(report.errors);
        putchar(10);
        return 0;
    }
    auto result = ParseSource(written(buffer(bytes), n), storage, opts, root);
    Emit(result.Accepted() ? 1 : 0);
    putchar(32);
    Emit(static_cast<unsigned>(result.token.begin));
    putchar(32);
    Emit(result.stats.states);
    putchar(32);
    Emit(result.stats.alternatives);
    putchar(32);
    Emit(static_cast<unsigned>(result.resource));
    putchar(10);
    if (result.Accepted()) Productions(result.forest);
    return 0;
}
