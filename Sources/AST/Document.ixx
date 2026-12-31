/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import AST.Store;

export namespace luna::ast
{
    struct PathEntry
    {
        Cursor cursor;
        unsigned next = 0;
    };

    template <class Visitor>
    auto Walk(const Tree& tree, slice<PathEntry> path, Visitor& visitor) -> Status
    {
        if (tree.status != Status::Ok || tree.root.id >= tree.nodes.size()) return Status::Invalid;
        if (path.empty()) return Status::Scratch;
        path[0].cursor = tree.root;
        path[0].next = 0;
        unsigned depth = 1;
        while (depth)
        {
            auto& frame = path[depth - 1];
            auto c = frame.cursor;
            const auto& n = tree.nodes[c.id];
            if (!frame.next)
            {
                if (c.begin > tree.source.size() || n.width > tree.source.size() - c.begin
                    || n.first > tree.edges.size() || n.count > tree.edges.size() - n.first) return Status::Invalid;
                visitor.Enter(c, n);
            }
            if (frame.next == n.count)
            {
                visitor.Leave(c, n);
                --depth;
                continue;
            }
            if (depth == path.size()) return Status::Scratch;
            const auto& edge = tree.edges[n.first + frame.next];
            if (edge.child >= c.id || edge.offset > n.width
                || tree.nodes[edge.child].width > n.width - edge.offset) return Status::Invalid;
            auto& child = path[depth++];
            child.cursor = tree.Child(c, frame.next++);
            child.next = 0;
        }
        return Status::Ok;
    }

    enum class Commit : unsigned { Published, Stale, Invalid };

    struct Document
    {
        Tree current;
        std::uint64_t revision = 0;

        auto Publish(std::uint64_t expected, const Tree& candidate) noexcept -> Commit
        {
            if (expected != revision) return Commit::Stale;
            if (candidate.status != Status::Ok || candidate.root.id >= candidate.nodes.size()
                || candidate.root.begin > candidate.source.size()
                || candidate.nodes[candidate.root.id].width > candidate.source.size() - candidate.root.begin)
                return Commit::Invalid;
            current = candidate;
            ++revision;
            return Commit::Published;
        }
    };
}
