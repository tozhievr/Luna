// A lossless, lazy bridge. It does not construct a syntax tree or buffer
// tokens.
export module light.ast.streaming.lexer;
import std;
export import light.ast.streaming;
import light.lexer.types;

export namespace light::ast::stream
{
    struct ScannedToken
    {
        SourceSpan span;
        TokenKind  kind;
    };

    struct StreamToken
    {
        NodeId     id;
        SourceSpan span;
        TokenKind  kind;
    };

    class TokenPublisher final
    {
        std::shared_ptr<CompilationGraph> graph_;
        FileId                            file_;
        SourceText                        source_;
        ByteRange                         window_;
        ByteOffset                        consumed_ = 0;
        bool                              eof_      = false;

        static SourceText get_source(
            std::shared_ptr<CompilationGraph> const& g,
            FileId                                   f
        )
        {
            if (!g)
            {
                throw std::invalid_argument("Light streaming AST: null graph");
            }
            return g->source(f);
        }

        [[nodiscard]] std::optional<ScannedToken> inspect(
            light::lexer::Token const& t
        ) const
        {
            if (eof_)
            {
                throw std::logic_error("Light streaming AST: token after EOF");
            }
            auto const n = t.lexeme.size();
            using T      = TokenKind;
            if (n > window_.length - consumed_)
            {
                throw std::out_of_range(
                    "Light streaming AST: token crosses source window"
                );
            }
            SourceSpan s{file_, {window_.begin + consumed_, n}};
            if (t.type == T::EndOfFile)
            {
                if (n || consumed_ != window_.length)
                {
                    throw std::invalid_argument(
                        "Light streaming AST: early/malformed EOF"
                    );
                }
                return std::nullopt;
            }
            if (!n || !source_.equals(s.range, t.lexeme))
            {
                throw std::invalid_argument(
                    "Light streaming AST: nonphysical token or source mismatch"
                );
            }
            graph_->check_physical_kind(t.type);
            return ScannedToken{s, t.type};
        }

        void advance(std::optional<ScannedToken> const& t) noexcept
        {
            if (t)
            {
                consumed_ += t->span.range.length;
            }
            else
            {
                eof_ = true;
            }
        }

      public:

        TokenPublisher(
            std::shared_ptr<CompilationGraph> graph,
            FileId                            f,
            ByteRange                         window
        )
            : graph_(std::move(graph))
            , file_(f)
            , source_(get_source(graph_, f))
            , window_(window)
        {
            if (!window_.fits(source_.size()))
            {
                throw std::out_of_range("Light streaming AST: token window");
            }
        }

        TokenPublisher(std::shared_ptr<CompilationGraph> graph, FileId f)
            : graph_(std::move(graph))
            , file_(f)
            , source_(get_source(graph_, f))
            , window_{0, source_.size()}
        {}

        TokenPublisher(TokenPublisher const&)            = delete;
        TokenPublisher& operator=(TokenPublisher const&) = delete;

        // Scan only: no permanent AST allocation, no copy of spelling. The
        // parser can retain selected spans, or materialize a token later.
        [[nodiscard]] std::optional<ScannedToken> scan(
            light::lexer::Token const& t
        )
        {
            auto r = inspect(t);
            advance(r);
            return r;
        }

        [[nodiscard]] std::optional<StreamToken> accept(
            light::lexer::Token const& t
        )
        {
            auto r = inspect(t);
            if (!r)
            {
                advance(r);
                return std::nullopt;
            }
            auto id = graph_->create_token(r->kind, r->span);
            advance(r);
            return StreamToken{id, r->span, r->kind};
        }

        [[nodiscard]] ByteOffset consumed() const noexcept
        {
            return consumed_;
        }

        [[nodiscard]] bool finished() const noexcept
        {
            return eof_;
        }

        void require_finished() const
        {
            if (!eof_)
            {
                throw std::logic_error(
                    "Light streaming AST: truncated token stream"
                );
            }
        }
    };
}  // namespace light::ast::stream
