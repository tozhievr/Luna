/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Parser.Parser;

using namespace luna;
using namespace luna::parse;

Column positions[256];
State states[65536];
Alternative edges[32768];

auto main() -> int
{
    Storage storage{};
    storage.Bind(positions, states, edges);
    lex::Options opts{};
    auto empty = ParseSource(text(""), storage, opts);
    if (!empty.Accepted()) return 1;
    auto simple = ParseSource(text("int x;"), storage, opts);
    if (!simple.Accepted()) return 2;
    auto input = text(" // f\nint f(int n) { return n + 1; } ");
    auto function = ParseSource(input, storage, opts);
    if (!function.Accepted()) return 3;
    auto range = function.forest.GetRange(function.forest.root);
    if (range.begin != 6 || range.end != input.size() - 1) return 4;
    auto shift = ParseSource(text("x >> 3"), storage, opts, tables::expression);
    if (!shift.Accepted()) return 5;
    auto nested = ParseSource(text("A<B<C>> value;"), storage, opts);
    if (!nested.Accepted()) return 6;
    auto bad = ParseSource(text("int x"), storage, opts);
    if (bad.code != lex::Code::ParserExpectedSemicolon) return 7;
    auto limit = ParseSource(text("int x;"), storage, opts, tables::translation_unit, 3);
    if (limit.status != Status::Limit || limit.resource != Resource::Steps) return 8;
    Chart chart(storage, opts);
    lex::Token forged{};
    forged.type = lex::Kind::Identifier;
    forged.end = 3;
    chart.Reset(tables::expression);
    if (chart.Push(forged, text("int")) || chart.status != Status::InvalidInput) return 9;
    State tiny[1];
    storage.Bind(positions, tiny, edges);
    auto full = ParseSource(text("int x;"), storage, opts);
    if (full.status != Status::Limit || full.resource != Resource::States) return 10;
    return 0;
}
