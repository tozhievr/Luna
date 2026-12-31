/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Parser.Parser;
import AST.Builder;
import AST.Deferred;

using namespace luna;

parse::Column columns[128];
parse::State states[8192];
parse::Alternative alternatives[8192];
unsigned choices[8192];
unsigned queue[8192];
unsigned values[8192];
ast::Node nodes[512];
ast::Edge edges[1024];
unsigned buckets[17];
ast::Frame frames[128];
ast::Edge pending[128];
ast::PathEntry path[128];
ast::Record records[512];
ast::Edge links[1024];

struct Facts
{
    auto operator()(parse::Predicate, parse::Range) const noexcept -> parse::Evidence
    {
        return parse::Evidence::Unknown;
    }
};

auto main() -> int
{
    auto source = text("  2 + 3 * 2");
    parse::Storage storage{};
    storage.Bind(columns, states, alternatives);
    lex::Options opts{};
    auto parsed = parse::ParseSource(source, storage, opts, parse::tables::expression);
    parse::Solver solver{};
    solver.Bind(choices, queue, values);
    Facts facts{};
    auto decision = solver.Resolve(parsed.forest, facts);
    ast::Builder builder{};
    builder.store.Bind(source, nodes, edges, buckets);
    builder.Bind(frames, pending);
    builder.store.max_height = 2;
    auto fail = builder.Build(parsed.forest, decision, solver.work);
    if (fail.status != ast::Status::Depth || builder.store.size || builder.store.used) return 1;
    builder.store.max_height = 128;
    auto tree = builder.Build(parsed.forest, decision, solver.work);
    if (tree.status != ast::Status::Ok || tree.root.begin != 2) return 2;
    if (tree.nodes[tree.root.id].kind != ast::NodeKind::Expression) return 3;
    auto a = tree.Locate(2);
    auto b = tree.Locate(10);
    if (a.id == ast::invalid || a.id != b.id || a.begin == b.begin) return 4;
    if (tree.Spelling(a).size() != 1 || tree.Spelling(a)[0] != '2') return 5;
    auto again = builder.Build(parsed.forest, decision, solver.work);
    if (again.nodes.size() != tree.nodes.size() || again.root.id != tree.root.id) return 6;
    auto second = parse::ParseSource(text("T(x);"), storage, opts, parse::tables::statement);
    auto ambiguous = solver.Resolve(second.forest, facts);
    if (builder.Build(second.forest, ambiguous, solver.work).status != ast::Status::Pending) return 7;
    if (tree.Spelling(tree.Locate(6))[0] != '3') return 8;
    ast::Packet packet{};
    packet.records.bind(records);
    packet.links.bind(links);
    if (packet.Pack(tree, tree.root, solver.work) != ast::Status::Ok || !packet.used) return 9;
    auto imported = packet.Unpack(builder.store, tree.root.begin, solver.work, builder.pending);
    if (imported.status != ast::Status::Ok || imported.root.id != tree.root.id) return 10;
    if (packet.Unpack(builder.store, 0, solver.work, builder.pending).status != ast::Status::Invalid) return 11;
    ast::Document doc{};
    parse::Range range{};
    range.begin = 2;
    range.end = source.size();
    auto waiting = ast::Placeholder(builder.store, range, ast::State::Deferred);
    if (doc.Publish(0, waiting) != ast::Commit::Published) return 13;
    ast::Ticket ticket{};
    if (!ticket.GetRequest(doc, waiting.root)) return 14;
    auto stale = ticket;
    slice<ast::PathEntry> route;
    route.bind(path);
    if (ticket.Deliver(doc, builder.store, packet, route, solver.work, builder.pending) != ast::Delivery::Published)
        return 15;
    if (doc.current.root.id != tree.root.id || doc.revision != 2) return 16;
    if (stale.Deliver(doc, builder.store, packet, route, solver.work, builder.pending) != ast::Delivery::Stale)
        return 17;
    links[0].child = packet.count - 1;
    if (packet.Unpack(builder.store, tree.root.begin, solver.work, builder.pending).status != ast::Status::Invalid) return 12;
    return 0;
}
