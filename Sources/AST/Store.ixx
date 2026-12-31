/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import AST.Catalog;

export namespace luna::ast
{
    using Id = unsigned;
    constexpr Id invalid = parse::none;
    enum class Status : unsigned { Ok, Invalid, Pending, Nodes, Edges, Scratch, Depth };
    enum class State : unsigned { Complete = 0, Partial = 1, Deferred = 2, Error = 4, Missing = 8 };

    struct Edge
    {
        Id child = invalid;
        unsigned offset = 0;
        Role role = Role::Item;
    };

    struct Node
    {
        NodeKind kind = NodeKind::Invalid;
        State state = State::Complete;
        unsigned flags = 0;
        unsigned rule = invalid;
        unsigned symbol = invalid;
        unsigned begin = 0;
        unsigned width = 0;
        unsigned first = 0;
        unsigned count = 0;
        unsigned height = 1;
        Id previous = invalid;
        unsigned hash = 0;
    };

    struct Cursor
    {
        Id id = invalid;
        unsigned begin = 0;
    };

    struct Tree
    {
        Text source;
        slice<const Node> nodes;
        slice<const Edge> edges;
        Cursor root;
        Status status = Status::Invalid;

        auto Child(Cursor c, unsigned index) const noexcept -> Cursor
        {
            if (c.id >= nodes.size() || index >= nodes[c.id].count) return Cursor{};
            const auto& edge = edges[nodes[c.id].first + index];
            Cursor result{};
            result.id = edge.child;
            result.begin = c.begin + edge.offset;
            return result;
        }

        auto Spelling(Cursor c) const noexcept -> Text
        {
            if (c.id >= nodes.size() || c.begin > source.size()
                || nodes[c.id].width > source.size() - c.begin) return Text{};
            return source.sub(c.begin, nodes[c.id].width);
        }

        // Return the outermost requested production containing the
        // physical occurrence, even if the node was interned elsewhere.
        auto Locate(unsigned position, NodeKind requested = NodeKind::Invalid) const noexcept -> Cursor
        {
            Cursor current = root;
            if (current.id >= nodes.size() || position < current.begin
                || position - current.begin >= nodes[current.id].width) return Cursor{};
            for (;;)
            {
                const auto& node = nodes[current.id];
                if (requested != NodeKind::Invalid && node.kind == requested) return current;
                unsigned i = 0;
                for (; i < node.count; ++i)
                {
                    auto next = Child(current, i);
                    if (position >= next.begin && position - next.begin < nodes[next.id].width)
                    {
                        current = next;
                        break;
                    }
                }
                if (i == node.count) return requested == NodeKind::Invalid ? current : Cursor{};
            }
        }
    };

    struct Store
    {
        Text source;
        slice<Node> nodes;
        slice<Edge> edges;
        slice<Id> buckets;
        unsigned size = 0;
        unsigned used = 0;
        unsigned max_height = 4096;
        Status status = Status::Ok;

        template <class N, class E, class B>
        auto Bind(Text input, N& arena, E& links, B& index) noexcept -> void
        {
            source = input;
            nodes.bind(arena);
            edges.bind(links);
            buckets.bind(index);
            for (unsigned i = 0; i < buckets.size(); ++i) buckets[i] = invalid;
            size = 0;
            used = 0;
            status = input.size() >= invalid ? Status::Invalid : Status::Ok;
        }

        auto Rollback(unsigned checkpoint) noexcept -> void
        {
            while (size > checkpoint)
            {
                const auto& n = nodes[--size];
                buckets[n.hash % buckets.size()] = n.previous;
                used = n.first;
            }
        }

        auto Same(const Node& a, const Node& b, slice<Edge> children) const noexcept -> bool
        {
            if (a.hash != b.hash || a.kind != b.kind || a.state != b.state || a.rule != b.rule
                || a.symbol != b.symbol || a.width != b.width || a.count != b.count) return false;
            for (unsigned i = 0; i < a.count; ++i)
            {
                const auto& e = edges[a.first + i];
                if (e.child != children[i].child || e.role != children[i].role
                    || e.offset != children[i].offset) return false;
            }
            if (a.begin != b.begin)
                for (unsigned i = 0; i < a.width; ++i)
                    if (source[a.begin + i] != source[b.begin + i]) return false;
            return true;
        }

        auto Insert(Node n, slice<Edge> children) noexcept -> Id
        {
            if (status != Status::Ok) return invalid;
            status = Status::Invalid;
            if (n.begin > source.size() || n.width > source.size() - n.begin
                || n.kind == NodeKind::Invalid || children.size() >= invalid || buckets.empty()) return invalid;
            n.first = used;
            n.count = static_cast<unsigned>(children.size());
            n.flags = static_cast<unsigned>(n.state);
            n.height = 1;
            unsigned end = 0;
            unsigned h = static_cast<unsigned>(n.kind) * 16777619u + n.symbol;
            for (unsigned i = 0; i < n.count; ++i)
            {
                const auto& e = children[i];
                if (e.child >= size || e.offset < end || e.offset > n.width) return invalid;
                const auto& child = nodes[e.child];
                if (child.width > n.width - e.offset) return invalid;
                end = e.offset + child.width;
                if (child.height >= n.height) n.height = child.height + 1;
                n.flags |= child.flags;
                h = (h ^ e.child) * 16777619u + e.offset;
            }
            if (!n.count)
                for (unsigned i = 0; i < n.width; ++i)
                    h = (h ^ static_cast<unsigned>(source[n.begin + i])) * 16777619u;
            n.hash = h;
            auto slot = h % buckets.size();
            n.previous = buckets[slot];
            status = Status::Ok;
            for (Id id = n.previous; id != invalid; id = nodes[id].previous)
                if (Same(nodes[id], n, children)) return id;
            if (n.height > max_height) status = Status::Depth;
            else if (size >= nodes.size() || size == invalid) status = Status::Nodes;
            else if (n.count > edges.size() - used || n.count > invalid - used) status = Status::Edges;
            if (status != Status::Ok) return invalid;
            for (unsigned i = 0; i < n.count; ++i) edges[used++] = children[i];
            nodes[size] = n;
            buckets[slot] = size;
            return size++;
        }

        auto GetSnapshot(Cursor root) const noexcept -> Tree
        {
            Tree result{};
            if (root.id >= size || root.begin > source.size()
                || nodes[root.id].width > source.size() - root.begin) return result;
            result.source = source;
            result.nodes.prefix(nodes, size);
            result.edges.prefix(edges, used);
            result.root = root;
            result.status = Status::Ok;
            return result;
        }
    };
}
