// Wire-neutral, topologically ordered packet. No process-local NodeId in
// payload. Serialization/transport are intentionally outside the AST contract.
export module light.ast.packet;
import std;
export import light.ast.document;

export namespace light::ast
{
    struct PacketEdge
    {
        std::uint32_t child;  // zero-based index of an earlier PacketNode
        ByteOffset    offset;
        Role          role = Role::Unspecified;
    };

    struct PacketNode
    {
        NodeKind   kind         = NodeKind::Invalid;
        NodeState  state        = NodeState::Complete;
        ByteOffset width        = 0;
        TokenKind  token        = TokenKind::Invalid;
        ByteOffset token_offset = 0;  // relative to packet root; spelling
                                      // reconstructed from local snapshot
        std::vector<PacketEdge> edges;
    };

    struct NodePacket
    {
        std::uint32_t     schema = 1;
        SourceFingerprint source{};
        std::vector<PacketNode>
            nodes;  // root is last; all records must be reachable
    };

    struct PacketLimits
    {
        std::size_t max_nodes = 500'000, max_edges = 2'000'000,
                    max_occurrences = 2'000'000;
    };

    [[nodiscard]] inline NodePacket ExportPacket(
        RedNode      root,
        PacketLimits limits = {}
    )
    {
        struct Frame
        {
            RedNode     n;
            std::size_t next = 0;
        };

        std::vector<Frame>                                    stack;
        std::unordered_map<NodeId, std::uint32_t, NodeIdHash> known;
        NodePacket                                            out;
        out.source        = root.snapshot().source().fingerprint(root.range());
        auto        base  = root.range().begin;
        std::size_t edges = 0;
        stack.push_back({std::move(root)});
        while (!stack.empty())
        {
            auto& f = stack.back();
            auto  v = f.n.green();
            if (f.next < v.edges().size())
            {
                auto child = f.n.child(f.next++);
                if (!known.contains(child.id()))
                {
                    stack.push_back({std::move(child)});
                }
                continue;
            }
            if (out.nodes.size() >= limits.max_nodes
                || out.nodes.size() >= std::numeric_limits<std::uint32_t>::max()
                || v.edges().size() > limits.max_edges - edges)
            {
                throw std::length_error("Light AST: packet export budget");
            }
            PacketNode n{
                v.kind(),
                v.state(),
                v.width(),
                v.token_kind(),
                v.kind() == NodeKind::Token ? f.n.range().begin - base : 0,
                {}
            };
            n.edges.reserve(v.edges().size());
            for (auto& e : v.edges())
            {
                n.edges.push_back({known.at(e.child), e.offset, e.role});
            }
            edges += n.edges.size();
            known.emplace(v.id(), static_cast<std::uint32_t>(out.nodes.size()));
            out.nodes.push_back(std::move(n));
            stack.pop_back();
        }
        return out;
    }

    [[nodiscard]] inline NodeId ImportPacket(
        Store&            store,
        NodePacket const& packet,
        SourceText const& source,
        ByteRange         target,
        PacketLimits      limits = {}
    )
    {
        auto& nodes = packet.nodes;
        if (packet.schema != 1 || nodes.empty()
            || nodes.size() > limits.max_nodes
            || nodes.size() > std::numeric_limits<std::uint32_t>::max()
            || !target.fits(source.size())
            || nodes.back().width != target.length
            || target.length > store.limits().max_width
            || packet.source != source.fingerprint(target))
        {
            throw std::invalid_argument("Light AST: bad packet envelope");
        }
        std::vector<std::uint8_t> reachable(nodes.size(), 0);
        reachable.back()        = 1;
        std::size_t total_edges = 0;
        for (std::size_t i = nodes.size(); i-- > 0;)
        {
            auto& n = nodes[i];
            if (!reachable[i] || !IsEnabled(n.kind, store.profile())
                || n.width > store.limits().max_width
                || n.edges.size() > store.limits().max_children
                || n.edges.size() > limits.max_edges - total_edges)
            {
                throw std::invalid_argument(
                    "Light AST: packet node budget/identity/reachability"
                );
            }
            total_edges += n.edges.size();
            bool physical = n.kind == NodeKind::Token,
                 missing  = n.kind == NodeKind::MissingToken;
            if (physical || missing)
            {
                if (!n.edges.empty()
                    || (physical
                        && (!ByteRange{n.token_offset, n.width}.fits(
                                target.length
                            )
                            || n.state
                                   != (n.token == TokenKind::Invalid
                                           ? NodeState::Error
                                           : NodeState::Complete)))
                    || (missing
                        && (n.width || n.token_offset
                            || n.state != NodeState::Missing)))
                {
                    throw std::invalid_argument(
                        "Light AST: invalid packet token"
                    );
                }
            }
            else if (
                n.token != TokenKind::Invalid || n.token_offset
                || n.state == NodeState::Missing
                || (n.state != NodeState::Complete
                    && n.state != NodeState::Partial
                    && n.state != NodeState::Deferred
                    && n.state != NodeState::Error)
                || (n.state == NodeState::Deferred && !n.edges.empty())
            )
            {
                throw std::invalid_argument("Light AST: invalid packet state");
            }
            ByteOffset end = 0;
            for (auto& e : n.edges)
            {
                if (e.child >= i || e.role >= Role::Count
                    || (n.kind == NodeKind::AmbiguousNode
                            ? (e.role != Role::Alternative || e.offset != 0
                               || nodes[e.child].width != n.width)
                            : (e.role == Role::Alternative || e.offset < end
                               || !ByteRange{e.offset, nodes[e.child].width}
                                       .fits(n.width))))
                {
                    throw std::invalid_argument(
                        "Light AST: packet cycle/forward edge/range"
                    );
                }
                end                = e.offset + nodes[e.child].width;
                reachable[e.child] = 1;
            }
        }
        // Full store checks (including TokenKind/feature gates, shape and
        // height) are still applied. Arena insertion is append-only: a rejected
        // batch can leave bounded unreachable records.
        std::vector<NodeId> ids;
        ids.reserve(nodes.size());
        std::vector<Edge> edges;
        for (auto& n : nodes)
        {
            if (n.kind == NodeKind::Token)
            {
                ids.push_back(store.token(
                    n.token,
                    source,
                    {target.begin + n.token_offset, n.width}
                ));
            }
            else if (n.kind == NodeKind::MissingToken)
            {
                ids.push_back(store.missing(n.token));
            }
            else
            {
                edges.clear();
                edges.reserve(n.edges.size());
                for (auto& e : n.edges)
                {
                    edges.push_back({ids[e.child], e.offset, e.role});
                }
                ids.push_back(store.make(n.kind, n.width, edges, n.state));
            }
        }
        VerifySubtree(
            store,
            ids.back(),
            source,
            target,
            limits.max_occurrences
        );
        return ids.back();
    }

    // Explicit epoch rotation: only reachable nodes are copied; backing bytes
    // stay shared. Old snapshots remain valid. The new Document and Store
    // intentionally get new identities.
    [[nodiscard]] inline std::shared_ptr<Document> ForkCompacted(
        Snapshot const& snapshot,
        PacketLimits    limits     = {},
        DocumentLimits  doc_limits = {}
    )
    {
        auto source = snapshot.source();
        auto old    = snapshot.store();
        auto store  = Store::create(old->profile(), old->limits());
        auto packet = ExportPacket(snapshot.root(), limits);
        auto root =
            ImportPacket(*store, packet, source, {0, source.size()}, limits);
        return Document::create(
            std::move(store),
            std::move(source),
            root,
            doc_limits
        );
    }
}  // namespace light::ast
