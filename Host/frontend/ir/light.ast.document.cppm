// Immutable snapshots, red occurrences and optimistic incremental publication.
export module light.ast.document;
import std;
export import light.ast.store;

export namespace light::ast
{
    using NodePath =
        std::vector<std::uint32_t>;  // occurrence path, not identity of a
                                     // shared green node

    struct DocumentLimits
    {
        std::size_t max_verify_occurrences = 10'000'000;
    };

    namespace document_detail
    {
        inline std::atomic<std::uint64_t> next_document{1};

        struct Revision
        {
            std::shared_ptr<Store> store;
            SourceText             source;
            NodeId                 root;
            std::uint64_t          document, revision;
        };
    }  // namespace document_detail
    class Document;
    class RedNode;

    class Snapshot final
    {
        friend class Document;
        friend class RedNode;
        std::shared_ptr<document_detail::Revision const> r_;

        explicit Snapshot(std::shared_ptr<document_detail::Revision const> r)
            : r_(std::move(r))
        {}

      public:

        Snapshot(Snapshot const&) noexcept            = default;
        Snapshot& operator=(Snapshot const&) noexcept = default;

        Snapshot(Snapshot&& o) noexcept
            : r_(o.r_)
        {}

        Snapshot& operator=(Snapshot&& o) noexcept
        {
            r_ = o.r_;
            return *this;
        }

        [[nodiscard]] std::uint64_t document_id() const noexcept
        {
            return r_->document;
        }

        [[nodiscard]] std::uint64_t revision() const noexcept
        {
            return r_->revision;
        }

        [[nodiscard]] NodeId root_id() const noexcept
        {
            return r_->root;
        }

        [[nodiscard]] std::shared_ptr<Store> store() const noexcept
        {
            return r_->store;
        }

        [[nodiscard]] SourceText source() const noexcept
        {
            return r_->source;
        }

        [[nodiscard]] RedNode root() const;
        [[nodiscard]] RedNode at(std::span<std::uint32_t const> path) const;

        friend bool operator==(Snapshot const& a, Snapshot const& b) noexcept
        {
            return a.r_ == b.r_;
        }
    };

    class RedNode final
    {
        friend class Snapshot;
        Snapshot   snap_;
        NodeId     id_;
        ByteOffset offset_;

        RedNode(Snapshot s, NodeId id, ByteOffset off)
            : snap_(std::move(s))
            , id_(id)
            , offset_(off)
        {}

      public:

        [[nodiscard]] Snapshot snapshot() const noexcept
        {
            return snap_;
        }

        [[nodiscard]] NodeId id() const noexcept
        {
            return id_;
        }

        [[nodiscard]] NodeView green() const
        {
            return snap_.store()->view(id_);
        }

        [[nodiscard]] ByteRange range() const
        {
            return {offset_, green().width()};
        }

        [[nodiscard]] SourcePosition position() const
        {
            return snap_.source().position(offset_);
        }

        [[nodiscard]] RedNode child(std::size_t index) const
        {
            auto v = green();
            if (index >= v.edges().size())
            {
                throw std::out_of_range("Light AST: invalid occurrence path");
            }
            auto e = v.edges()[index];
            return RedNode(snap_, e.child, offset_ + e.offset);
        }

        [[nodiscard]] std::optional<RedNode> first(Role role) const
        {
            auto v = green();
            auto e = v.first(role);
            if (!e)
            {
                return std::nullopt;
            }
            return RedNode(snap_, e->child, offset_ + e->offset);
        }

        [[nodiscard]] SourceText::Slice text() const
        {
            return snap_.source().slice(range());
        }
    };

    inline RedNode Snapshot::root() const
    {
        return RedNode(*this, r_->root, 0);
    }

    inline RedNode Snapshot::at(std::span<std::uint32_t const> path) const
    {
        auto n = root();
        for (auto i : path)
        {
            n = n.child(i);
        }
        return n;
    }

    // Visit occurrences, NOT distinct green IDs: the same green node may appear
    // at several offsets. Keeps only O(depth) auxiliary memory and owns the
    // snapshot across suspension.
    [[nodiscard]] inline std::generator<RedNode> Walk(
        RedNode     root,
        std::size_t max_occurrences = 10'000'000
    )
    {
        struct Frame
        {
            RedNode     node;
            std::size_t next;
        };

        std::vector<Frame> stack;
        stack.push_back({std::move(root), 0});
        std::size_t visited = 0;
        while (!stack.empty())
        {
            auto& f = stack.back();
            auto  v = f.node.green();
            if (f.next == 0)
            {
                if (visited == max_occurrences)
                {
                    throw std::length_error("Light AST: occurrence budget");
                }
                ++visited;
                co_yield f.node;
            }
            if (f.next == v.edges().size())
            {
                stack.pop_back();
                continue;
            }
            auto child = f.node.child(f.next++);
            stack.push_back({std::move(child), 0});
        }
    }

    // Structural and physical spelling validation. Missing/deferred bytes are
    // intentionally unknown. Does not claim semantic or grammar conformance of
    // producer-generated nodes.
    inline void VerifySubtree(
        Store const&      store,
        NodeId            root,
        SourceText const& source,
        ByteRange         range,
        std::size_t       budget = 10'000'000
    )
    {
        auto r = store.view(root);
        if (!range.fits(source.size()) || r.width() != range.length)
        {
            throw std::invalid_argument(
                "Light AST: source/node width mismatch"
            );
        }

        struct Frame
        {
            NodeView    v;
            ByteOffset  off;
            std::size_t next = 0;
        };

        std::vector<Frame> stack;
        stack.push_back({std::move(r), range.begin});
        std::size_t visits = 0;
        while (!stack.empty())
        {
            auto& f = stack.back();
            if (f.next == 0)
            {
                if (visits == budget)
                {
                    throw std::length_error(
                        "Light AST: verification occurrence budget"
                    );
                }
                ++visits;
                if (f.v.kind() == NodeKind::Token
                    && !source.equals({f.off, f.v.width()}, f.v.spelling()))
                {
                    throw std::invalid_argument(
                        "Light AST: physical token does not match snapshot "
                        "bytes"
                    );
                }
            }
            if (f.next == f.v.edges().size())
            {
                stack.pop_back();
                continue;
            }
            auto e   = f.v.edges()[f.next++];
            auto off = f.off + e.offset;
            stack.push_back({store.view(e.child), off});
        }
    }

    // Optional stronger invariant for a physical token tree. Gaps and synthetic
    // non-EOF tokens fail validation; missing tokens are zero-width and
    // ignored.
    inline void VerifyLossless(
        RedNode     root,
        bool        require_eof = true,
        std::size_t budget      = 10'000'000
    )
    {
        auto whole  = root.range();
        auto cursor = whole.begin;
        bool eof    = false;
        for (auto&& item : Walk(std::move(root), budget))
        {
            auto v = item.green();
            if (v.kind() == NodeKind::AmbiguousNode)
            {
                throw std::invalid_argument(
                    "Light AST: resolve ambiguity before lossless traversal"
                );
            }
            if (v.kind() != NodeKind::Token)
            {
                continue;
            }
            auto r = item.range();
            if (eof || r.begin != cursor)
            {
                throw std::invalid_argument(
                    "Light AST: lossless token gap/overlap/after EOF"
                );
            }
            if (v.token_kind() == TokenKind::EndOfFile)
            {
                if (r.begin != whole.end())
                {
                    throw std::invalid_argument("Light AST: premature EOF");
                }
                eof = true;
            }
            cursor = r.end();
        }
        if (cursor != whole.end() || (require_eof && !eof))
        {
            throw std::invalid_argument(
                "Light AST: incomplete lossless token coverage"
            );
        }
    }
    enum class CommitStatus : std::uint8_t
    {
        Committed,
        Stale
    };

    struct CommitResult
    {
        CommitStatus            status;
        std::optional<Snapshot> snapshot;
    };

    class EditPlan final
    {
        friend class Document;
        Snapshot   base_;
        NodePath   path_;
        NodeId     target_;
        ByteRange  old_range_, new_range_, erased_;
        SourceText source_;

        EditPlan(
            Snapshot   b,
            NodePath   p,
            NodeId     t,
            ByteRange  old_r,
            ByteRange  new_r,
            ByteRange  erased,
            SourceText s
        )
            : base_(std::move(b))
            , path_(std::move(p))
            , target_(t)
            , old_range_(old_r)
            , new_range_(new_r)
            , erased_(erased)
            , source_(std::move(s))
        {}

      public:

        [[nodiscard]] Snapshot base() const noexcept
        {
            return base_;
        }

        [[nodiscard]] NodePath const& path() const& noexcept
        {
            return path_;
        }

        NodePath const& path() const&& = delete;

        [[nodiscard]] NodeId target() const noexcept
        {
            return target_;
        }

        [[nodiscard]] ByteRange old_range() const noexcept
        {
            return old_range_;
        }

        [[nodiscard]] ByteRange new_range() const noexcept
        {
            return new_range_;
        }

        [[nodiscard]] ByteRange erased_range() const noexcept
        {
            return erased_;
        }

        [[nodiscard]] SourceText new_source() const noexcept
        {
            return source_;
        }
    };

    class Document final
    {
        std::uint64_t const id_ =
            store_detail::next_id(document_detail::next_document);
        std::shared_ptr<Store> const                                  store_;
        DocumentLimits const                                          limits_;
        std::atomic<std::shared_ptr<document_detail::Revision const>> current_;

        Document(
            std::shared_ptr<Store> s,
            SourceText             text,
            NodeId                 root,
            DocumentLimits         l
        )
            : store_(std::move(s))
            , limits_(l)
        {
            if (!store_ || !l.max_verify_occurrences)
            {
                throw std::invalid_argument(
                    "Light AST: bad document configuration"
                );
            }
            VerifySubtree(
                *store_,
                root,
                text,
                {0, text.size()},
                l.max_verify_occurrences
            );
            current_.store(
                std::make_shared<document_detail::Revision const>(
                    document_detail::Revision{
                        store_,
                        std::move(text),
                        root,
                        id_,
                        1
                    }
                )
            );
        }

        void validate_base(Snapshot const& base) const
        {
            if (base.document_id() != id_ || base.store() != store_)
            {
                throw std::invalid_argument(
                    "Light AST: foreign document snapshot"
                );
            }
        }

        [[nodiscard]] NodeId rebuild(
            Snapshot const&                base,
            std::span<std::uint32_t const> path,
            NodeId                         replacement
        )
        {
            struct Parent
            {
                NodeView      node;
                std::uint32_t index;
            };

            std::vector<Parent> parents;
            parents.reserve(path.size());
            auto id = base.root_id();
            for (auto idx : path)
            {
                auto v = store_->view(id);
                if (idx >= v.edges().size())
                {
                    throw std::out_of_range("Light AST: invalid edit path");
                }
                id = v.edges()[idx].child;
                parents.push_back({std::move(v), idx});
            }
            if (id == replacement)
            {
                return base.root_id();
            }
            for (auto i = parents.rbegin(); i != parents.rend(); ++i)
            {
                auto&      p   = i->node;
                auto       idx = i->index;
                auto const old_width =
                               store_->view(p.edges()[idx].child).width(),
                           new_width = store_->view(replacement).width();
                if (new_width
                    > store_->limits().max_width - (p.width() - old_width))
                {
                    throw std::length_error("Light AST: parent width overflow");
                }
                auto              width = p.width() - old_width + new_width;
                std::vector<Edge> edges(p.edges().begin(), p.edges().end());
                edges[idx].child = replacement;
                if (p.kind() == NodeKind::AmbiguousNode)
                {
                    if (new_width != old_width)
                    {
                        throw std::invalid_argument(
                            "Light AST: cannot resize one alternative"
                        );
                    }
                }
                else
                {
                    for (std::size_t j = static_cast<std::size_t>(idx) + 1;
                         j < edges.size();
                         ++j)
                    {
                        edges[j].offset =
                            edges[j].offset - old_width + new_width;
                    }
                }
                replacement = store_->make(p.kind(), width, edges, p.state());
            }
            return replacement;
        }

        [[nodiscard]] CommitResult publish(
            Snapshot const& base,
            SourceText      text,
            NodeId          root
        )
        {
            if (store_->view(root).width() != text.size())
            {
                throw std::invalid_argument("Light AST: root width mismatch");
            }
            if (base.revision() == std::numeric_limits<std::uint64_t>::max())
            {
                throw std::overflow_error("Light AST: revision exhausted");
            }
            auto candidate = std::make_shared<document_detail::Revision const>(
                document_detail::Revision{
                    store_,
                    std::move(text),
                    root,
                    id_,
                    base.revision() + 1
                }
            );
            auto expected = base.r_;
            if (!current_.compare_exchange_strong(
                    expected,
                    candidate,
                    std::memory_order_acq_rel,
                    std::memory_order_acquire
                ))
            {
                return {CommitStatus::Stale, std::nullopt};
            }
            return {CommitStatus::Committed, Snapshot(std::move(candidate))};
        }

      public:

        static std::shared_ptr<Document> create(
            std::shared_ptr<Store> store,
            SourceText             text,
            NodeId                 root,
            DocumentLimits         l = {}
        )
        {
            return std::shared_ptr<Document>(
                new Document(std::move(store), std::move(text), root, l)
            );
        }

        Document(Document const&)            = delete;
        Document& operator=(Document const&) = delete;

        [[nodiscard]] Snapshot snapshot() const
        {
            return Snapshot(current_.load(std::memory_order_acquire));
        }

        [[nodiscard]] bool is_current(Snapshot const& s) const noexcept
        {
            return current_.load(std::memory_order_acquire) == s.r_;
        }

        // The parser chooses a safe reparse boundary. Default is root, always
        // conservative. Insertion at a boundary may affect neighboring lexemes:
        // caller must widen the boundary.
        [[nodiscard]] EditPlan plan_edit(
            Snapshot const& base,
            ByteRange       erased,
            std::string     inserted,
            NodePath        path = {}
        ) const
        {
            validate_base(base);
            auto target = base.root();
            for (auto slot : path)
            {
                if ((erased.length || !inserted.empty())
                    && target.green().kind() == NodeKind::AmbiguousNode)
                {
                    throw std::invalid_argument(
                        "Light AST: reparse the whole ambiguous range"
                    );
                }
                target = target.child(slot);
            }
            auto r = target.range();
            if (!erased.fits(base.source().size()) || erased.begin < r.begin
                || erased.end() > r.end())
            {
                throw std::invalid_argument(
                    "Light AST: edit is outside chosen reparse boundary"
                );
            }
            auto      n    = inserted.size();
            auto      text = base.source().edit(erased, std::move(inserted));
            ByteRange next{r.begin, r.length - erased.length + n};
            return EditPlan(
                base,
                std::move(path),
                target.id(),
                r,
                next,
                erased,
                std::move(text)
            );
        }

        [[nodiscard]] EditPlan plan_edit(
            ByteRange   erased,
            std::string inserted,
            NodePath    path = {}
        ) const
        {
            return plan_edit(
                snapshot(),
                erased,
                std::move(inserted),
                std::move(path)
            );
        }

        [[nodiscard]] CommitResult commit(
            EditPlan const& plan,
            NodeId          replacement
        )
        {
            validate_base(plan.base_);
            if (!is_current(plan.base_))
            {
                return {CommitStatus::Stale, std::nullopt};
            }
            auto target = plan.base_.at(plan.path_);
            if (target.id() != plan.target_
                || target.range() != plan.old_range_)
            {
                throw std::invalid_argument(
                    "Light AST: invalid/moved-from edit plan"
                );
            }
            VerifySubtree(
                *store_,
                replacement,
                plan.source_,
                plan.new_range_,
                limits_.max_verify_occurrences
            );
            auto root = rebuild(plan.base_, plan.path_, replacement);
            return publish(plan.base_, plan.source_, root);
        }

        // Materialization is a no-text-edit transaction on an exact occurrence
        // in one revision. A partial may be replaced by a more complete
        // partial, Complete or Error; not Deferred.
        [[nodiscard]] CommitResult materialize(
            Snapshot const&                base,
            std::span<std::uint32_t const> path,
            NodeId                         expected,
            NodeId                         replacement
        )
        {
            validate_base(base);
            if (!is_current(base))
            {
                return {CommitStatus::Stale, std::nullopt};
            }
            auto target = base.at(path);
            auto old    = target.green();
            auto next   = store_->view(replacement);
            if (old.id() != expected
                || (old.state() != NodeState::Partial
                    && old.state() != NodeState::Deferred))
            {
                throw std::invalid_argument(
                    "Light AST: target is not the expected pending occurrence"
                );
            }
            if (next.id() == old.id() || next.kind() != old.kind()
                || next.width() != old.width()
                || next.state() == NodeState::Deferred
                || next.state() == NodeState::Missing)
            {
                throw std::invalid_argument(
                    "Light AST: incompatible deferred delivery"
                );
            }
            VerifySubtree(
                *store_,
                replacement,
                base.source(),
                target.range(),
                limits_.max_verify_occurrences
            );
            return publish(
                base,
                base.source(),
                rebuild(base, path, replacement)
            );
        }

        [[nodiscard]] CommitResult resolve_ambiguity(
            Snapshot const&                base,
            std::span<std::uint32_t const> path,
            std::size_t                    alternative
        )
        {
            validate_base(base);
            if (!is_current(base))
            {
                return {CommitStatus::Stale, std::nullopt};
            }
            auto target = base.at(path);
            auto v      = target.green();
            if (v.kind() != NodeKind::AmbiguousNode
                || alternative >= v.edges().size())
            {
                throw std::invalid_argument(
                    "Light AST: invalid ambiguity selection"
                );
            }
            auto selected = v.edges()[alternative].child;
            return publish(base, base.source(), rebuild(base, path, selected));
        }

        // Opt-in for context-independent syntax tasks only. Never rebase across
        // a text edit. Unchanged occurrence, ancestor shapes and source
        // identity must all agree.
        [[nodiscard]] CommitResult materialize_rebased(
            Snapshot const&                original,
            std::span<std::uint32_t const> path,
            NodeId                         expected,
            NodeId                         replacement,
            std::size_t                    attempts = 16
        )
        {
            validate_base(original);
            auto original_target = original.at(path);
            if (original_target.id() != expected)
            {
                throw std::invalid_argument(
                    "Light AST: invalid original occurrence"
                );
            }
            for (std::size_t i = 0; i < attempts; ++i)
            {
                auto now = snapshot();
                if (!now.source().same_storage(original.source()))
                {
                    return {CommitStatus::Stale, std::nullopt};
                }
                auto a = original.root(), b = now.root();
                bool compatible = true;
                for (auto slot : path)
                {
                    auto av = a.green(), bv = b.green();
                    if (av.kind() != bv.kind() || av.state() != bv.state()
                        || av.width() != bv.width()
                        || av.edges().size() != bv.edges().size()
                        || slot >= bv.edges().size()
                        || av.edges()[slot].offset != bv.edges()[slot].offset
                        || av.edges()[slot].role != bv.edges()[slot].role)
                    {
                        compatible = false;
                        break;
                    }
                    a = a.child(slot);
                    b = b.child(slot);
                }
                if (!compatible || b.id() != expected
                    || b.range() != original_target.range())
                {
                    return {CommitStatus::Stale, std::nullopt};
                }
                auto result = materialize(now, path, expected, replacement);
                if (result.status == CommitStatus::Committed)
                {
                    return result;
                }
            }
            return {CommitStatus::Stale, std::nullopt};
        }
    };
}  // namespace light::ast
