/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import AST.Packet;

export namespace luna::ast
{
    enum class Delivery : unsigned { Queued, Cancelled, Published, Stale, Rejected };

    // A single owner publishes immutable snapshots. A worker needs only
    // the source range and a packet, never write access to the active arena.
    struct Ticket
    {
        std::uint64_t revision = 0;
        Cursor expected;
        Delivery state = Delivery::Rejected;

        auto GetRequest(const Document& doc, Cursor at) noexcept -> bool
        {
            if (state == Delivery::Queued || at.id >= doc.current.nodes.size()
                || doc.current.nodes[at.id].state != State::Deferred) return false;
            revision = doc.revision;
            expected = at;
            state = Delivery::Queued;
            return true;
        }

        auto Cancel() noexcept -> bool
        {
            if (state != Delivery::Queued) return false;
            state = Delivery::Cancelled;
            return true;
        }

        auto Deliver(Document& doc, Store& store, const Packet& packet, slice<PathEntry> path,
                     slice<unsigned> map, slice<Edge> scratch) noexcept -> Delivery
        {
            if (state != Delivery::Queued) return state;
            state = Delivery::Stale;
            if (revision != doc.revision || expected.id >= doc.current.nodes.size()) return state;
            const auto& tree = doc.current;
            state = Delivery::Rejected;
            if (tree.root.id >= store.size || tree.nodes.size() > store.size
                || packet.source.size() != tree.nodes[expected.id].width
                || tree.source.size() != store.source.size()) return state;
            for (unsigned i = 0; i < tree.source.size(); ++i)
                if (tree.source[i] != store.source[i]) return state;
            Cursor c = tree.root;
            unsigned depth = 0;
            while (c.id != expected.id || c.begin != expected.begin)
            {
                if (depth == path.size()) return state;
                const auto& n = tree.nodes[c.id];
                unsigned i = 0;
                for (; i < n.count; ++i)
                {
                    auto child = tree.Child(c, i);
                    if (child.begin <= expected.begin && expected.begin - child.begin < tree.nodes[child.id].width)
                    {
                        path[depth].cursor = c;
                        path[depth++].next = i;
                        c = child;
                        break;
                    }
                }
                if (i == n.count) return state;
            }
            unsigned checkpoint = store.size;
            auto replacement = packet.Unpack(store, c.begin, map, scratch);
            if (replacement.status != Status::Ok) return state;
            Id id = replacement.root.id;
            if (store.nodes[id].flags)
            {
                store.Rollback(checkpoint);
                return state;
            }
            while (depth)
            {
                const auto& frame = path[--depth];
                Node parent = tree.nodes[frame.cursor.id];
                if (parent.count > scratch.size())
                {
                    store.Rollback(checkpoint);
                    return state;
                }
                for (unsigned j = 0; j < parent.count; ++j) scratch[j] = tree.edges[parent.first + j];
                scratch[frame.next].child = id;
                parent.begin = frame.cursor.begin;
                id = store.Insert(parent, scratch.sub(0, parent.count));
                if (id == invalid)
                {
                    store.Rollback(checkpoint);
                    return state;
                }
            }
            auto root = tree.root;
            root.id = id;
            auto updated = store.GetSnapshot(root);
            if (doc.Publish(revision, updated) == Commit::Published) state = Delivery::Published;
            else store.Rollback(checkpoint);
            return state;
        }
    };

    auto Placeholder(Store& store, parse::Range range, State reason) noexcept -> Tree
    {
        if (range.end < range.begin || range.end > store.source.size() || reason == State::Complete)
            return Tree{};
        Node n{};
        n.begin = static_cast<unsigned>(range.begin);
        n.width = static_cast<unsigned>(range.end - range.begin);
        n.state = reason;
        n.kind = NodeKind::ErrorNode;
        if (reason == State::Missing) n.kind = NodeKind::MissingToken;
        if (reason == State::Deferred) n.kind = NodeKind::AmbiguousNode;
        Cursor c{};
        c.begin = n.begin;
        store.status = Status::Ok;
        c.id = store.Insert(n, slice<Edge>{});
        auto result = store.GetSnapshot(c);
        result.status = store.status;
        return result;
    }
}
