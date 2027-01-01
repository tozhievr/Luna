/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import AST.Builder;
import Parser.Parser;
import Bridge.Expression;
import Skarn.Lower;

using namespace luna;
parse::Column columns[128];
parse::State states[8192];
parse::Alternative alternatives[8192];
unsigned choices[8192];
unsigned queue[8192];
unsigned values[8192];
ast::Node nodes[512];
ast::Edge edges[1024];
unsigned buckets[127];
ast::Frame frames[128];
ast::Edge pending[128];
unsigned ids[512];
skarn::Function f;
skarn::Machine machine;
skarn::LowerDriver lower;
char output[8192];

struct Facts
{
    auto operator()(parse::Predicate p, parse::Range) const noexcept -> parse::Evidence
    {
        if (p == parse::Predicate::ValueName) return parse::Evidence::Proven;
        return parse::Evidence::Refuted;
    }
};

auto main() -> int
{
    auto source = text("x + 3 * (x - 1)");
    parse::Storage storage{};
    storage.Bind(columns, states, alternatives);
    lex::Options options{};
    auto result = parse::ParseSource(source, storage, options, parse::tables::expression);
    parse::Solver solver{};
    solver.Bind(choices, queue, values);
    Facts facts{};
    auto decision = solver.Resolve(result.forest, facts);
    ast::Builder builder{};
    builder.store.Bind(source, nodes, edges, buckets);
    builder.Bind(frames, pending);
    auto tree = builder.Build(result.forest, decision, solver.work);
    if (tree.status != ast::Status::Ok) return 1;
    ast::Document document{};
    if (document.Publish(0, tree) != ast::Commit::Published) return 2;
    if (document.Publish(0, tree) != ast::Commit::Stale) return 3;
    bridge::Expression expression{};
    expression.ids.bind(ids);
    Text names[1];
    names[0] = text("x");
    slice<const Text> symbols;
    symbols.bind(names);
    if (expression.Lower(document.current, symbols, f) != skarn::Error::Ok) return 4;
    skarn::Word input[1];
    input[0] = 7;
    slice<skarn::Word> args;
    args.bind(input);
    if (machine.Run(f, args, slice<skarn::Word>{}) != skarn::Error::Ok || machine.result.bits != 25) return 5;
    skarn::Writer writer{};
    writer.bytes.bind(output);
    if (lower.Compile(f, skarn::Tier::T2, writer) != skarn::Error::Ok || !writer.size) return 6;
    return 0;
}
