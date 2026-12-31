/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import AST.Document;

export namespace luna::ast
{
    struct Record
    {
        NodeKind kind;
        State state;
        unsigned rule;
        unsigned symbol;
        unsigned begin;
        unsigned width;
        unsigned first;
        unsigned count;
    };

    struct Packet
    {
        unsigned schema = 1;
        Text source;
        slice<Record> records;
        slice<Edge> links;
        unsigned count = 0;
        unsigned used = 0;

        auto Pack(const Tree& tree, Cursor root, slice<unsigned> map) noexcept -> Status
        {
            count = 0;
            used = 0;
            schema = 1;
            if (tree.status != Status::Ok || root.id >= tree.nodes.size()) return Status::Invalid;
            if (map.size() <= root.id) return Status::Scratch;
            source = tree.Spelling(root);
            if (source.size() != tree.nodes[root.id].width) return Status::Invalid;
            // Mark the reachable subgraph with one occurrence per node.
            for (Id i = 0; i <= root.id; ++i) map[i] = invalid;
            map[root.id] = 0;
            for (unsigned i = root.id + 1; i; --i)
            {
                auto base = map[i - 1];
                if (base == invalid) continue;
                const auto& n = tree.nodes[i - 1];
                for (unsigned j = 0; j < n.count; ++j)
                {
                    const auto& e = tree.edges[n.first + j];
                    map[e.child] = base + e.offset;
                }
            }
            unsigned total = 0;
            unsigned edges = 0;
            for (Id i = 0; i <= root.id; ++i)
            {
                if (map[i] == invalid) continue;
                if (total >= records.size()) return Status::Nodes;
                const auto& n = tree.nodes[i];
                if (n.count > links.size() - edges) return Status::Edges;
                auto& r = records[total];
                r.kind = n.kind;
                r.state = n.state;
                r.rule = n.rule;
                r.symbol = n.symbol;
                r.begin = map[i];
                r.width = n.width;
                r.first = edges;
                r.count = n.count;
                for (unsigned j = 0; j < n.count; ++j)
                {
                    const auto& e = tree.edges[n.first + j];
                    links[edges] = e;
                    links[edges++].child = map[e.child];
                }
                map[i] = total++;
            }
            count = total;
            used = edges;
            return Status::Ok;
        }

        auto Validate(Text input, unsigned base, slice<unsigned> reachable, unsigned budget) const noexcept -> bool
        {
            if (schema != 1 || !count || count > records.size() || used > links.size()
                || count > reachable.size() || base > input.size() || source.size() > input.size() - base
                || records[count - 1].width != source.size() || records[count - 1].begin) return false;
            for (unsigned i = 0; i < source.size(); ++i)
                if (input[base + i] != source[i]) return false;
            for (unsigned i = 0; i < count; ++i) reachable[i] = 0;
            reachable[count - 1] = 1;
            unsigned end = used;
            for (unsigned k = count; k; --k)
            {
                const auto& n = records[k - 1];
                if (!reachable[k - 1] || reachable[k - 1] > budget || n.first > end || n.count != end - n.first
                    || n.begin > source.size() || n.width > source.size() - n.begin) return false;
                budget -= reachable[k - 1];
                end = n.first;
                if (n.state != State::Complete && n.state != State::Deferred && n.state != State::Error
                    && n.state != State::Missing && n.state != State::Partial) return false;
                if (n.kind == NodeKind::Token)
                {
                    if (n.count || n.symbol < parse::tables::nonterminals || n.symbol >= parse::tables::symbols)
                        return false;
                }
                else if (n.rule != invalid)
                {
                    if (n.rule >= parse::tables::rules || parse::tables::lhs[n.rule] != n.symbol) return false;
                    auto kind = parse::tables::node_kind[n.rule];
                    if (n.kind != (kind ? static_cast<NodeKind>(kind) : NodeKind::SyntaxList)) return false;
                }
                else if (n.kind != NodeKind::MissingToken && n.kind != NodeKind::ErrorNode
                    && n.kind != NodeKind::AmbiguousNode && n.kind != NodeKind::SyntaxList) return false;
                unsigned previous = 0;
                for (unsigned j = 0; j < n.count; ++j)
                {
                    const auto& e = links[n.first + j];
                    if (e.child >= k - 1 || e.role >= Role::Count || e.offset < previous || e.offset > n.width
                        || reachable[e.child] > invalid - reachable[k - 1]) return false;
                    const auto& child = records[e.child];
                    if (child.width > n.width - e.offset || child.begin > source.size()
                        || child.width > source.size() - child.begin) return false;
                    if (child.begin != n.begin + e.offset)
                    {
                        if (child.width > budget) return false;
                        budget -= child.width;
                        for (unsigned x = 0; x < child.width; ++x)
                            if (source[child.begin + x] != source[n.begin + e.offset + x]) return false;
                    }
                    previous = e.offset + child.width;
                    reachable[e.child] += reachable[k - 1];
                }
            }
            return end == 0;
        }

        auto Unpack(Store& store, unsigned base, slice<unsigned> map, slice<Edge> scratch,
                    unsigned budget = 2000000) const noexcept -> Tree
        {
            Tree result{};
            if (!Validate(store.source, base, map, budget)) return result;
            auto checkpoint = store.size;
            store.status = Status::Ok;
            for (unsigned i = 0; i < count; ++i)
            {
                const auto& r = records[i];
                if (r.count > scratch.size())
                {
                    result.status = Status::Scratch;
                    store.Rollback(checkpoint);
                    return result;
                }
                Node node{};
                node.kind = r.kind;
                node.state = r.state;
                node.rule = r.rule;
                node.symbol = r.symbol;
                node.begin = base + r.begin;
                node.width = r.width;
                for (unsigned j = 0; j < r.count; ++j)
                {
                    const auto& e = links[r.first + j];
                    scratch[j] = e;
                    scratch[j].child = map[e.child];
                }
                map[i] = store.Insert(node, scratch.sub(0, r.count));
                if (map[i] == invalid)
                {
                    result.status = store.status;
                    store.Rollback(checkpoint);
                    return result;
                }
            }
            Cursor root{};
            root.id = map[count - 1];
            root.begin = base;
            return store.GetSnapshot(root);
        }
    };
}
