/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Parser.Diagnostics;
using namespace luna;
using namespace luna::parse;

Column columns[32];
State states[1024];
Alternative edges[1024];

struct Sink
{
    auto operator()(const diag::Event& event, const diag::Request& request) const -> bool
    {
        if (request.code == lex::Code::LexerInvalidDigit) return request.primary.begin == 8;
        if (request.fixes.size() != 1 || request.fixes[0].edits.size() != 1) return false;
        const auto& edit = request.fixes[0].edits[0];
        return diag::EqualText(event.message, text("Expected a semicolon."))
            && edit.range.begin == 5 && edit.range.end == 5
            && diag::EqualText(edit.replacement, text(";"));
    }
};

auto main() -> int
{
    Storage storage{};
    storage.Bind(columns, states, edges);
    lex::Options profile{};
    diag::Broker broker{};
    Sink sink{};
    char scratch[128];
    auto source = text("int x // comment");
    auto result = ParseSource(source, storage, profile);
    if (Diagnose(result, source, text("a.cpp"), diag::Language::English, broker, buffer(scratch), sink)
        != diag::Delivery::Emitted) return 1;
    auto bad = text("int x = 0b102;");
    auto lexical = ParseSource(bad, storage, profile);
    if (Diagnose(lexical, bad, text("a.cpp"), diag::Language::English, broker, buffer(scratch), sink)
        != diag::Delivery::Emitted) return 2;
    return broker.stats.errors == 2 ? 0 : 3;
}
