/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Parser.Units;
using namespace luna;
using namespace luna::parse;

Column columns[128];
State states[2048];
Alternative edges[2048];

struct Receiver
{
    std::size_t last = 0;
    unsigned errors = 0;
    unsigned declarations = 0;
    int depth = 0;

    auto GetRegion(Region kind, Range span, const Forest& forest) -> void
    {
        if (kind == Region::OpenNamespace) ++depth;
        if (kind == Region::CloseNamespace) --depth;
        if (kind == Region::Declaration && forest.root != none && span.begin < span.end) ++declarations;
    }

    auto GetIssue(const Result& result) -> void { last = result.token.begin; ++errors; }
};

auto main() -> int
{
    Storage storage{};
    storage.Bind(columns, states, edges);
    lex::Options profile{};
    Receiver receiver{};
    auto input = text("module; int a; export module M; export namespace X { namespace Y { int f(); } int b; }");
    auto r = ParseUnits(input, storage, profile, receiver);
    if (r.status != Status::Accepted || receiver.errors) return 1;
    if (receiver.depth || receiver.declarations != 5 || r.regions != 9) return 2;
    auto broken = ParseUnits(text("int a = ; int b;"), storage, profile, receiver);
    if (broken.errors != 1 || receiver.declarations != 6) return 3;
    if (ParseUnits(text("module; int x;"), storage, profile, receiver).errors != 1) return 4;
    if (ParseUnits(text("namespace X { int y;"), storage, profile, receiver).errors != 1) return 5;
    auto misplaced = ParseUnits(text("int a; module B;"), storage, profile, receiver);
    if (misplaced.errors != 1 || receiver.last != 7) return 6;
    return 0;
}
