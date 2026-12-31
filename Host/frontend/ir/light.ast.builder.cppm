// Parser-facing incremental drafts and lossless lexer bridge.
export module light.ast.builder;
import std;
export import light.ast.document;
import light.lexer.types;

export namespace light::ast
{
    class NodeDraft final
    {
        std::shared_ptr<Store> store_;
        NodeKind               kind_;
        ByteOffset             width_, end_ = 0;
        std::vector<Edge>      edges_;

      public:

        explicit NodeDraft(
            std::shared_ptr<Store> store,
            NodeKind               kind,
            ByteOffset             width
        )
            : store_(std::move(store))
            , kind_(kind)
            , width_(width)
        {
            if (!store_ || !IsEnabled(kind_, store_->profile())
                || kind_ == NodeKind::Token || kind_ == NodeKind::MissingToken
                || width_ > store_->limits().max_width)
            {
                throw std::invalid_argument("Light AST: invalid draft");
            }
        }

        void push(
            NodeId     child,
            ByteOffset offset,
            Role       role = Role::Unspecified
        )
        {
            auto v = store_->view(child);
            if (role >= Role::Count || offset < end_
                || !ByteRange{offset, v.width()}.fits(width_))
            {
                throw std::invalid_argument("Light AST: invalid draft edge");
            }
            if (edges_.size() >= store_->limits().max_children)
            {
                throw std::length_error("Light AST: draft edge budget");
            }
            edges_.push_back({child, offset, role});
            end_ = offset + v.width();
        }

        void push(NodeId child, Role role = Role::Unspecified)
        {
            push(child, end_, role);
        }

        void widen(ByteOffset new_width)
        {
            if (new_width < width_ || new_width > store_->limits().max_width)
            {
                throw std::invalid_argument("Light AST: invalid draft width");
            }
            width_ = new_width;
        }

        [[nodiscard]] NodeId partial() const
        {
            return store_->partial(kind_, width_, edges_);
        }

        [[nodiscard]] NodeId finish() const
        {
            return store_->make(kind_, width_, edges_);
        }

        [[nodiscard]] NodeId recover() const
        {
            return store_->make(kind_, width_, edges_, NodeState::Error);
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return edges_.size();
        }

        [[nodiscard]] ByteOffset consumed() const noexcept
        {
            return end_;
        }
    };

    // Build a bounded-fanout persistent list for very wide translation
    // units/blocks. Replacing one item then copies O(fanout * log_fanout(N))
    // edges, not N edges.
    [[nodiscard]] inline NodeId BuildChunkedList(
        Store&                store,
        ByteOffset            width,
        std::span<Edge const> items,
        std::size_t           fanout = 64
    )
    {
        if (fanout < 2 || fanout > store.limits().max_children
            || width > store.limits().max_width)
        {
            throw std::invalid_argument("Light AST: bad list fanout/width");
        }
        ByteOffset end = 0;
        for (auto& e : items)
        {
            auto n = store.view(e.child);
            if (e.offset < end || !ByteRange{e.offset, n.width()}.fits(width)
                || e.role >= Role::Count)
            {
                throw std::invalid_argument("Light AST: invalid list item");
            }
            end = e.offset + n.width();
        }
        if (items.size() <= fanout)
        {
            return store.make(NodeKind::SyntaxList, width, items);
        }
        std::vector<Edge> level(items.begin(), items.end());
        while (level.size() > fanout)
        {
            std::vector<Edge> next;
            next.reserve(level.size() / fanout + (level.size() % fanout != 0));
            for (std::size_t i = 0; i < level.size();)
            {
                auto count = std::min(fanout, level.size() - i);
                auto start = level[i].offset;
                auto last  = level[i + count - 1];
                auto stop  = last.offset + store.view(last.child).width();
                std::vector<Edge> local(
                    level.begin() + i,
                    level.begin() + i + count
                );
                for (auto& e : local)
                {
                    e.offset -= start;
                }
                auto id = store.make(NodeKind::SyntaxList, stop - start, local);
                next.push_back({id, start, Role::Item});
                i += count;
            }
            level = std::move(next);
        }
        return store.make(NodeKind::SyntaxList, width, level);
    }

    struct PhysicalToken
    {
        NodeId    id;
        ByteRange range;
    };

    class TokenIngestor final
    {
        std::shared_ptr<Store> store_;
        SourceText             source_;
        ByteRange              window_;
        ByteOffset             consumed_ = 0;
        bool                   eof_      = false;

      public:

        TokenIngestor(
            std::shared_ptr<Store> store,
            SourceText             source,
            ByteRange              window
        )
            : store_(std::move(store))
            , source_(std::move(source))
            , window_(window)
        {
            if (!store_ || !window_.fits(source_.size()))
            {
                throw std::invalid_argument("Light AST: invalid token window");
            }
        }

        TokenIngestor(std::shared_ptr<Store> store, SourceText source)
            : TokenIngestor(std::move(store), source, {0, source.size()})
        {}

        [[nodiscard]] PhysicalToken accept(light::lexer::Token const& token)
        {
            if (eof_)
            {
                throw std::logic_error("Light AST: token after EOF");
            }
            using T = TokenKind;
            auto n  = token.lexeme.size();
            if (n > window_.length - consumed_)
            {
                throw std::invalid_argument(
                    "Light AST: token crosses source window"
                );
            }
            ByteRange r{window_.begin + consumed_, n};
            if (token.type == T::EndOfFile)
            {
                if (n || consumed_ != window_.length)
                {
                    throw std::invalid_argument(
                        "Light AST: early/malformed EOF"
                    );
                }
            }
            else if (!n || token.type >= T::ExperimentalTemplateStringEnd)
            {
                throw std::invalid_argument(
                    "Light AST: nonphysical token (use preserve_trivia)"
                );
            }
            if (!source_.equals(r, token.lexeme))
            {
                throw std::invalid_argument(
                    "Light AST: lexer/source mismatch; lossless input required"
                );
            }
            auto id = store_->token(token.type, source_, r);
            consumed_ += n;
            eof_ = token.type == T::EndOfFile;
            return {id, r};
        }

        [[nodiscard]] bool finished() const noexcept
        {
            return eof_;
        }

        [[nodiscard]] ByteOffset consumed() const noexcept
        {
            return consumed_;
        }

        void require_finished() const
        {
            if (!eof_)
            {
                throw std::logic_error("Light AST: truncated lexer stream");
            }
        }
    };

    // Builds only a token envelope, NOT a parsed translation unit. Useful for
    // IDE bootstrap, transport and deferred parsing; parser later replaces
    // Partial TranslationUnit.
    template <std::ranges::input_range Tokens>
    [[nodiscard]] NodeId IngestPartialUnit(
        std::shared_ptr<Store> store,
        SourceText const&      source,
        Tokens&&               tokens,
        std::size_t            fanout = 64
    )
    {
        TokenIngestor     ingest(store, source);
        std::vector<Edge> edges;
        for (auto&& t : tokens)
        {
            if (edges.size() >= store->limits().max_edges)
            {
                throw std::length_error("Light AST: token envelope budget");
            }
            auto p  = ingest.accept(t);
            using T = TokenKind;
            auto role =
                (t.type == T::Whitespace || t.type == T::NewLine
                 || t.type == T::LineComment || t.type == T::BlockComment)
                    ? Role::Trivia
                    : Role::Token;
            edges.push_back({p.id, p.range.begin, role});
        }
        ingest.require_finished();
        auto list = BuildChunkedList(*store, source.size(), edges, fanout);
        std::array root_edges{Edge{list, 0, Role::Item}};
        return store
            ->partial(NodeKind::TranslationUnit, source.size(), root_edges);
    }
}  // namespace light::ast
