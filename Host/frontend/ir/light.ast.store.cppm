// Append-only green DAG. Readers pin the arena; no child owns another node.
export module light.ast.store;
import std;
export import light.ast.types;
import light.lexer.types;

export namespace light::ast
{
    enum class NodeState : std::uint8_t
    {
        Complete,
        Partial,
        Deferred,
        Error,
        Missing
    };
    enum class SubtreeStatus : std::uint8_t
    {
        Clean    = 0,
        Partial  = 1,
        Deferred = 2,
        Error    = 4,
        Missing  = 8
    };

    constexpr SubtreeStatus operator|(SubtreeStatus a, SubtreeStatus b) noexcept
    {
        return static_cast<SubtreeStatus>(
            static_cast<unsigned>(a) | static_cast<unsigned>(b)
        );
    }

    constexpr bool HasStatus(SubtreeStatus a, SubtreeStatus b) noexcept
    {
        return (static_cast<unsigned>(a) & static_cast<unsigned>(b)) != 0;
    }

    struct Edge
    {
        NodeId     child;
        ByteOffset offset;  // relative to parent; width comes from child
        Role       role = Role::Unspecified;
        friend constexpr bool operator==(Edge const&, Edge const&) = default;
    };

    static_assert(std::is_trivially_copyable_v<Edge>);

    struct StoreLimits
    {
        std::size_t   max_nodes = 5'000'000, max_edges = 20'000'000,
                      max_children     = 262'144;
        std::size_t   max_buffers      = 1'000'000;
        ByteOffset    max_pinned_bytes = 1ull << 34, max_width = 1ull << 32;
        std::uint32_t max_height = 4096;
        bool          intern     = true;
    };

    struct StoreStats
    {
        std::size_t   nodes = 0, edges = 0, buffers = 0;
        ByteOffset    pinned_bytes = 0;
        std::uint64_t intern_hits  = 0;
    };

    namespace store_detail
    {
        using identity_detail::next_id;

        struct GreenNode
        {
            NodeKind      kind   = NodeKind::Invalid;
            NodeState     state  = NodeState::Complete;
            SubtreeStatus status = SubtreeStatus::Clean;
            TokenKind     token =
                TokenKind::Invalid;  // meaningful for Token/MissingToken only
            std::uint32_t         height = 1;
            ByteOffset            width  = 0;
            std::uint64_t         hash   = 0;
            std::span<Edge const> edges{};
            std::string_view spelling{};  // storage pinned centrally by Store
        };

        constexpr std::uint64_t mix(std::uint64_t h, std::uint64_t x) noexcept
        {
            // Unsigned arithmetic intentionally wraps. Exact equality follows
            // every hash hit.
            return (h ^ x) * 1'099'511'628'211ull;
        }

        constexpr SubtreeStatus status(NodeState s) noexcept
        {
            switch (s)
            {
                case NodeState::Complete:
                    return SubtreeStatus::Clean;
                case NodeState::Partial:
                    return SubtreeStatus::Partial;
                case NodeState::Deferred:
                    return SubtreeStatus::Deferred;
                case NodeState::Error:
                    return SubtreeStatus::Error;
                case NodeState::Missing:
                    return SubtreeStatus::Missing;
            }
            return SubtreeStatus::Error;
        }

        inline bool equal(GreenNode const& a, GreenNode const& b) noexcept
        {
            return a.kind == b.kind && a.state == b.state && a.token == b.token
                   && a.width == b.width && a.spelling == b.spelling
                   && std::ranges::equal(a.edges, b.edges);
        }

        inline std::uint64_t hash(GreenNode const& n) noexcept
        {
            auto h =
                mix(14'695'981'039'346'656'037ull,
                    static_cast<unsigned>(n.kind));
            h = mix(h, static_cast<unsigned>(n.state));
            h = mix(h, static_cast<unsigned>(n.token));
            h = mix(h, n.width);
            for (auto& e : n.edges)
            {
                h = mix(h, e.child.slot);
                h = mix(h, e.offset);
                h = mix(h, static_cast<unsigned>(e.role));
            }
            for (unsigned char c : n.spelling)
            {
                h = mix(h, c);
            }
            return h;
        }
    }  // namespace store_detail
    class Store;

    class NodeView final
    {
        friend class Store;
        std::shared_ptr<Store const>   owner_;
        NodeId                         id_;
        store_detail::GreenNode const* n_;

        NodeView(
            std::shared_ptr<Store const>   s,
            NodeId                         id,
            store_detail::GreenNode const* n
        )
            : owner_(std::move(s))
            , id_(id)
            , n_(n)
        {}

      public:

        NodeView(NodeView const&) noexcept            = default;
        NodeView& operator=(NodeView const&) noexcept = default;

        // Keep moved-from views valid, like shared immutable handles.
        NodeView(NodeView&& o) noexcept
            : NodeView(static_cast<NodeView const&>(o))
        {}

        NodeView& operator=(NodeView&& o) noexcept
        {
            return *this = static_cast<NodeView const&>(o);
        }

        [[nodiscard]] NodeId id() const noexcept
        {
            return id_;
        }

        [[nodiscard]] NodeKind kind() const noexcept
        {
            return n_->kind;
        }

        [[nodiscard]] NodeState state() const noexcept
        {
            return n_->state;
        }

        [[nodiscard]] SubtreeStatus status() const noexcept
        {
            return n_->status;
        }

        [[nodiscard]] bool complete() const noexcept
        {
            return status() == SubtreeStatus::Clean;
        }

        [[nodiscard]] ByteOffset width() const noexcept
        {
            return n_->width;
        }

        [[nodiscard]] std::uint32_t height() const noexcept
        {
            return n_->height;
        }

        [[nodiscard]] std::uint64_t local_hash() const noexcept
        {
            return n_->hash;
        }

        [[nodiscard]] TokenKind token_kind() const noexcept
        {
            return n_->token;
        }

        [[nodiscard]] std::span<Edge const> edges() const& noexcept
        {
            return n_->edges;
        }

        std::span<Edge const> edges() const&& = delete;

        [[nodiscard]] std::string_view spelling() const& noexcept
        {
            return n_->spelling;
        }

        std::string_view spelling() const&& = delete;

        [[nodiscard]] std::optional<Edge> first(Role role) const noexcept
        {
            for (auto e : n_->edges)
            {
                if (e.role == role)
                {
                    return e;
                }
            }
            return std::nullopt;
        }

        [[nodiscard]] auto owner() const noexcept
        {
            return owner_;
        }
    };

    template <NodeKind K>
        requires(IsKnownNodeKind(K))
    class TypedNode final
    {
        NodeView v_;

      public:

        explicit TypedNode(NodeView v)
            : v_(std::move(v))
        {
            if (v_.kind() != K)
            {
                throw std::invalid_argument("Light AST: typed node mismatch");
            }
        }

        static constexpr auto kind = K;

        [[nodiscard]] NodeView const& view() const& noexcept
        {
            return v_;
        }

        NodeView const& view() const&& = delete;

        [[nodiscard]] NodeId id() const noexcept
        {
            return v_.id();
        }
    };

    template <NodeState S>
        requires(S == NodeState::Partial || S == NodeState::Deferred)
    class PendingNode final
    {
        NodeView v_;

      public:

        explicit PendingNode(NodeView v)
            : v_(std::move(v))
        {
            if (v_.state() != S)
            {
                throw std::invalid_argument(
                    "Light AST: pending state mismatch"
                );
            }
        }

        [[nodiscard]] NodeView const& view() const& noexcept
        {
            return v_;
        }

        NodeView const& view() const&& = delete;

        [[nodiscard]] NodeId id() const noexcept
        {
            return v_.id();
        }

        [[nodiscard]] NodeKind expected_kind() const noexcept
        {
            return v_.kind();
        }
    };

    using SnapshotPartialNode  = PendingNode<NodeState::Partial>;
    using SnapshotDeferredNode = PendingNode<NodeState::Deferred>;

    class Store final : public std::enable_shared_from_this<Store>
    {
        using Green                   = store_detail::GreenNode;
        std::uint64_t const       id_ = identity_detail::allocate_store();
        LanguageProfile const     profile_;
        StoreLimits const         limits_;
        mutable std::shared_mutex mutex_;
        // Blocks never move. Edges are allocated contiguously from an arena,
        // not one heap object per edge. Pin custom resource before the arena,
        // so the upstream outlives all slabs.
        std::shared_ptr<std::pmr::memory_resource> const      upstream_;
        std::pmr::monotonic_buffer_resource                   edge_arena_;
        std::deque<Green>                                     nodes_;
        std::unordered_multimap<std::uint64_t, std::uint64_t> index_;
        std::unordered_map<
            std::string const*,
            std::shared_ptr<std::string const>>
                   buffers_;
        StoreStats stats_;

        Store(
            LanguageProfile                            p,
            StoreLimits                                l,
            std::shared_ptr<std::pmr::memory_resource> upstream
        )
            : profile_(p)
            , limits_(l)
            , upstream_(std::move(upstream))
            , edge_arena_(
                  upstream_ ? upstream_.get() : std::pmr::new_delete_resource()
              )
        {
            if (!p.valid() || !l.max_nodes || !l.max_height || !l.max_children)
            {
                throw std::invalid_argument(
                    "Light AST: invalid limits/profile"
                );
            }
        }

        Green const& get_locked(NodeId id) const
        {
            if (id.store != id_ || !id.slot || id.slot > nodes_.size())
            {
                throw std::out_of_range("Light AST: invalid/foreign NodeId");
            }
            return nodes_[static_cast<std::size_t>(id.slot - 1)];
        }

        void validate_kind(NodeKind kind) const
        {
            if (!IsEnabled(kind, profile_))
            {
                throw std::invalid_argument(
                    "Light AST: invalid or disabled NodeKind"
                );
            }
        }

        void validate_token(TokenKind kind) const
        {
            if (light::lexer::TokenTypeName(kind).empty())
            {
                throw std::invalid_argument("Light AST: unknown TokenType");
            }
            using T = TokenKind;
            if (kind == T::IntegerLiteralOctalExplicit
                && profile_.version != LanguageVersion::Cpp29Draft)
            {
                throw std::invalid_argument(
                    "Light AST: C++29 octal token disabled"
                );
            }
            if (kind == T::ExperimentalContextualMatch
                && !profile_.enabled(Feature::PatternMatching))
            {
                throw std::invalid_argument("Light AST: match disabled");
            }
            if (kind == T::ExperimentalFatArrow
                && !profile_.enabled(Feature::PatternMatching)
                && !profile_.enabled(Feature::Implication))
            {
                throw std::invalid_argument("Light AST: fat arrow disabled");
            }
            if (kind == T::ExperimentalUnicodeOperator
                && !profile_.enabled(Feature::UnicodeOperators))
            {
                throw std::invalid_argument(
                    "Light AST: Unicode operator disabled"
                );
            }
            if (kind == T::ExperimentalBacktick
                && !profile_.enabled(Feature::Backtick))
            {
                throw std::invalid_argument("Light AST: backtick disabled");
            }
            if (kind >= T::ExperimentalTemplateStringBegin
                && !profile_.enabled(Feature::TemplateStrings))
            {
                throw std::invalid_argument(
                    "Light AST: template string disabled"
                );
            }
        }

        NodeId append_locked(
            Green                              n,
            std::shared_ptr<std::string const> owner = {}
        )
        {
            n.hash = store_detail::hash(n);
            if (limits_.intern)
            {
                auto [a, b] = index_.equal_range(n.hash);
                for (; a != b; ++a)
                {
                    if (store_detail::equal(
                            nodes_[static_cast<std::size_t>(a->second - 1)],
                            n
                        ))
                    {
                        if (stats_.intern_hits
                            != std::numeric_limits<std::uint64_t>::max())
                        {
                            ++stats_.intern_hits;
                        }
                        return {id_, a->second};
                    }
                }
            }
            if (nodes_.size() >= limits_.max_nodes
                || nodes_.size() == std::numeric_limits<std::uint64_t>::max()
                || n.edges.size() > limits_.max_edges - stats_.edges)
            {
                throw std::length_error("Light AST: arena budget");
            }
            bool pin = owner && !buffers_.contains(owner.get());
            if (pin
                && (buffers_.size() >= limits_.max_buffers
                    || owner->size()
                           > limits_.max_pinned_bytes - stats_.pinned_bytes))
            {
                throw std::length_error("Light AST: backing-buffer budget");
            }
            // All potentially throwing container operations before allocating
            // the edge slab.
            auto slot   = static_cast<std::uint64_t>(nodes_.size()) + 1;
            auto i      = index_.end();
            auto b      = buffers_.end();
            bool pushed = false;
            try
            {
                if (pin)
                {
                    b = buffers_.emplace(owner.get(), owner).first;
                }
                if (limits_.intern)
                {
                    i = index_.emplace(n.hash, slot);
                }
                nodes_.emplace_back(n);
                pushed = true;
                if (!n.edges.empty())
                {
                    std::pmr::polymorphic_allocator<Edge> a(&edge_arena_);
                    auto* dst = a.allocate(n.edges.size());
                    std::uninitialized_copy(
                        n.edges.begin(),
                        n.edges.end(),
                        dst
                    );
                    nodes_.back().edges = {dst, n.edges.size()};
                }
            }
            catch (...)
            {
                if (pushed)
                {
                    nodes_.pop_back();
                }
                if (i != index_.end())
                {
                    index_.erase(i);
                }
                if (b != buffers_.end())
                {
                    buffers_.erase(b);
                }
                throw;
            }
            stats_.nodes = nodes_.size();
            stats_.edges += n.edges.size();
            if (pin)
            {
                stats_.buffers = buffers_.size();
                stats_.pinned_bytes += owner->size();
            }
            return {id_, slot};
        }

      public:

        static std::shared_ptr<Store> create(
            LanguageProfile                            p        = {},
            StoreLimits                                l        = {},
            std::shared_ptr<std::pmr::memory_resource> upstream = {}
        )
        {
            return std::shared_ptr<Store>(new Store(p, l, std::move(upstream)));
        }

        Store(Store const&)            = delete;
        Store& operator=(Store const&) = delete;

        [[nodiscard]] std::uint64_t identity() const noexcept
        {
            return id_;
        }

        [[nodiscard]] LanguageProfile profile() const noexcept
        {
            return profile_;
        }

        [[nodiscard]] StoreLimits limits() const noexcept
        {
            return limits_;
        }

        [[nodiscard]] StoreStats stats() const
        {
            std::shared_lock lock(mutex_);
            return stats_;
        }

        [[nodiscard]] bool contains(NodeId id) const
        {
            std::shared_lock lock(mutex_);
            return id.store == id_ && id.slot && id.slot <= nodes_.size();
        }

        [[nodiscard]] NodeView view(NodeId id) const
        {
            std::shared_lock lock(mutex_);
            return NodeView(shared_from_this(), id, &get_locked(id));
        }

        template <NodeKind K>
        [[nodiscard]] TypedNode<K> as(NodeId id) const
        {
            return TypedNode<K>(view(id));
        }

        [[nodiscard]] NodeId token(
            TokenKind         kind,
            SourceText const& source,
            ByteRange         r
        )
        {
            validate_token(kind);
            if (!r.fits(source.size()) || r.length > limits_.max_width
                || ((kind == TokenKind::EndOfFile) != (r.length == 0)))
            {
                throw std::invalid_argument(
                    "Light AST: invalid physical token span"
                );
            }
            auto  slice = source.slice(r);
            Green n;
            n.kind     = NodeKind::Token;
            n.state    = kind == TokenKind::Invalid ? NodeState::Error
                                                    : NodeState::Complete;
            n.status   = store_detail::status(n.state);
            n.token    = kind;
            n.width    = r.length;
            n.spelling = slice.view();
            std::unique_lock lock(mutex_);
            return append_locked(n, slice.owner());
        }

        [[nodiscard]] NodeId missing(TokenKind expected)
        {
            validate_token(expected);
            if (expected == TokenKind::Invalid
                || expected == TokenKind::EndOfFile)
            {
                throw std::invalid_argument(
                    "Light AST: invalid missing token kind"
                );
            }
            Green n;
            n.kind   = NodeKind::MissingToken;
            n.state  = NodeState::Missing;
            n.status = SubtreeStatus::Missing;
            n.token  = expected;
            std::unique_lock lock(mutex_);
            return append_locked(n);
        }

        [[nodiscard]] NodeId make(
            NodeKind              kind,
            ByteOffset            width,
            std::span<Edge const> edges = {},
            NodeState             state = NodeState::Complete
        )
        {
            validate_kind(kind);
            if (kind == NodeKind::Token || kind == NodeKind::MissingToken
                || state == NodeState::Missing
                || (state != NodeState::Complete && state != NodeState::Partial
                    && state != NodeState::Deferred
                    && state != NodeState::Error))
            {
                throw std::invalid_argument(
                    "Light AST: illegal node state/kind"
                );
            }
            if ((kind == NodeKind::ErrorNode || kind == NodeKind::SkippedTokens
                 || kind == NodeKind::RecoveryRegion)
                && state != NodeState::Error)
            {
                throw std::invalid_argument(
                    "Light AST: recovery nodes require Error state"
                );
            }
            if (state == NodeState::Deferred && !edges.empty())
            {
                throw std::invalid_argument(
                    "Light AST: deferred node has children"
                );
            }
            bool const ambiguous = kind == NodeKind::AmbiguousNode;
            if (ambiguous
                && (state != NodeState::Partial || edges.size() < 2
                    || std::ranges::all_of(
                        edges,
                        [&](Edge const& e)
                        {
                            return e.child == edges.front().child;
                        }
                    )))
            {
                throw std::invalid_argument(
                    "Light AST: ambiguity requires distinct partial "
                    "alternatives"
                );
            }
            if (width > limits_.max_width
                || edges.size() > limits_.max_children)
            {
                throw std::length_error("Light AST: node budget");
            }
            Green n;
            n.kind   = kind;
            n.width  = width;
            n.state  = state;
            n.status = store_detail::status(state);
            n.edges  = edges;
            std::unique_lock lock(mutex_);
            ByteOffset       end = 0;
            for (auto& e : edges)
            {
                auto& c = get_locked(e.child);
                if (e.role >= Role::Count
                    || (ambiguous
                            ? (e.role != Role::Alternative || e.offset != 0
                               || c.width != width)
                            : (e.role == Role::Alternative || e.offset < end
                               || !ByteRange{e.offset, c.width}.fits(width))))
                {
                    throw std::invalid_argument(
                        "Light AST: invalid child range/order/role"
                    );
                }
                end      = e.offset + c.width;
                n.status = n.status | c.status;
                if (c.height >= limits_.max_height)
                {
                    throw std::length_error("Light AST: tree height budget");
                }
                n.height = std::max(n.height, c.height + 1);
            }
            if (state == NodeState::Complete)
            {
                for (auto role : RequiredRoles(kind))
                {
                    if (role != Role::Unspecified
                        && std::ranges::count(edges, role, &Edge::role) != 1)
                    {
                        throw std::invalid_argument(
                            "Light AST: missing or duplicate required role"
                        );
                    }
                }
            }
            return append_locked(n);
        }

        template <NodeKind K>
        [[nodiscard]] NodeId make(
            ByteOffset            width,
            std::span<Edge const> edges = {},
            NodeState             s     = NodeState::Complete
        )
        {
            static_assert(IsKnownNodeKind(K));
            return make(K, width, edges, s);
        }

        template <NodeKind K>
        [[nodiscard]] NodeId make(
            NodeTag<K>,
            ByteOffset            width,
            std::span<Edge const> edges = {},
            NodeState             s     = NodeState::Complete
        )
        {
            return make<K>(width, edges, s);
        }

        [[nodiscard]] NodeId partial(
            NodeKind              kind,
            ByteOffset            width,
            std::span<Edge const> known = {}
        )
        {
            return make(kind, width, known, NodeState::Partial);
        }

        [[nodiscard]] NodeId deferred(NodeKind kind, ByteOffset width)
        {
            return make(kind, width, {}, NodeState::Deferred);
        }

        [[nodiscard]] NodeId ambiguous(
            ByteOffset              width,
            std::span<NodeId const> alternatives
        )
        {
            if (alternatives.size() > limits_.max_children)
            {
                throw std::length_error("Light AST: alternative budget");
            }
            std::vector<Edge> edges;
            edges.reserve(alternatives.size());
            for (auto id : alternatives)
            {
                edges.push_back({id, 0, Role::Alternative});
            }
            return make(
                NodeKind::AmbiguousNode,
                width,
                edges,
                NodeState::Partial
            );
        }

        [[nodiscard]] NodeId error(
            ByteOffset            width,
            std::span<Edge const> recovered = {}
        )
        {
            return make(
                NodeKind::ErrorNode,
                width,
                recovered,
                NodeState::Error
            );
        }
    };
}  // namespace light::ast
