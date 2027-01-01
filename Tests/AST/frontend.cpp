/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import AST.Frontend;
using namespace luna;

parse::Column columns[128];
parse::State states[16384];
parse::Alternative alternatives[16384];
unsigned choices[16384];
unsigned queue[16384];
unsigned evidence[16384];
ast::Node nodes[1024];
ast::Edge edges[2048];
unsigned buckets[127];
ast::Frame frames[128];
ast::Edge pending[128];
ast::PathEntry path[128];

struct Facts
{
    parse::Evidence type = parse::Evidence::Unknown;

    auto operator()(parse::Predicate p, parse::Range) const noexcept -> parse::Evidence
    {
        if (p == parse::Predicate::TypeName) return type;
        return parse::Evidence::Refuted;
    }
};

struct Visitor
{
    unsigned depth = 0;
    unsigned tokens = 0;
    auto Enter(ast::Cursor, const ast::Node& n) -> void
    {
        ++depth;
        if (n.kind == ast::NodeKind::Token) ++tokens;
    }
    auto Leave(ast::Cursor, const ast::Node&) -> void { --depth; }
};

auto main() -> int
{
    ast::Frontend front{};
    front.storage.Bind(columns, states, alternatives);
    front.solver.Bind(choices, queue, evidence);
    front.builder.Bind(frames, pending);
    front.builder.store.Bind(text("T"), nodes, edges, buckets);
    lex::Options opts{};
    Facts facts{};
    auto name = front.Analyze(opts, facts, parse::Find(text("type-name")));
    if (name.Complete() || name.decision.state != parse::Resolution::Pending) return 1;
    auto previous = name.tree;
    facts.type = parse::Evidence::Proven;
    front.Resolve(name, facts);
    if (!name.Complete() || name.tree.root.id == previous.root.id) return 2;
    if (previous.nodes[previous.root.id].state != ast::State::Deferred) return 3;
    front.builder.store.Bind(text("int x"), nodes, edges, buckets);
    auto missing = front.Analyze(opts, facts);
    if (missing.Complete() || missing.tree.status != ast::Status::Ok) return 4;
    if (missing.tree.nodes[missing.tree.root.id].state != ast::State::Missing) return 5;
    front.builder.store.Bind(text("int x;"), nodes, edges, buckets);
    auto unit = front.Analyze(opts, facts);
    if (!unit.Complete()) return 6;
    slice<ast::PathEntry> stack;
    stack.bind(path);
    Visitor visitor{};
    if (ast::Walk(unit.tree, stack, visitor) != ast::Status::Ok) return 7;
    if (visitor.depth || visitor.tokens != 3) return 8;
    return 0;
}
