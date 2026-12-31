// Parser protocol: bounded speculation, owned source ranges, no borrowed token
// text.
export module light.parser.types;
import std;
export import light.ast.streaming;
import light.lexer.types;
import light.diagnostics.broker;

export namespace light::parser
{
    using ast::ByteOffset;
    using ast::ByteRange;
    using ast::LanguageProfile;
    using ast::LanguageVersion;
    using ast::NodeId;
    using ast::NodeKind;
    using ast::Role;
    using ast::stream::Address;
    using ast::stream::Child;
    using ast::stream::CompilationGraph;
    using ast::stream::Delivery;
    using ast::stream::Facet;
    using ast::stream::Field;
    using ast::stream::FieldKey;
    using ast::stream::FileId;
    using ast::stream::PartialNode;
    using ast::stream::SourceSpan;
    using ast::stream::TaskId;
    using ast::stream::Value;
    using T = lexer::TokenType;
    enum class NameClass : std::uint64_t
    {
        Unknown  = 0,
        Type     = 1,
        Value    = 2,
        NotFound = 3
    };
    enum class Choice : std::uint64_t
    {
        Declaration          = 1,
        Expression           = 2,
        Rejected             = 3,
        FunctionDeclaration  = 4,
        DirectInitialization = 5
    };
    enum class Hypothesis : std::uint32_t
    {
        Declaration       = 1,
        Expression        = 2,
        Scope             = 4,
        Function          = 8,
        Control           = 16,
        Module            = 32,
        Jump              = 64,
        Other             = 128,
        DirectInitializer = 256
    };
    using Hypotheses = std::uint32_t;

    constexpr Hypotheses Bit(Hypothesis h) noexcept
    {
        return static_cast<Hypotheses>(h);
    }

    // Reserved parser-owned Custom keys. Sema must use a separate ordinal
    // range.
    inline constexpr FieldKey HypothesisMask =
        Field(Facet::Custom, 0x4c500001u);
    inline constexpr FieldKey NameClassification =
        Field(Facet::Custom, 0x4c500002u);
    inline constexpr FieldKey SelectedAlternative =
        Field(Facet::Custom, 0x4c500003u);
    inline constexpr FieldKey LexicalScope = Field(Facet::Custom, 0x4c500004u);
    inline constexpr FieldKey DeclaredNameClass =
        Field(Facet::Custom, 0x4c500005u);
    inline constexpr FieldKey ParserRecovered =
        Field(Facet::Custom, 0x4c500006u);
    inline constexpr Hypotheses kStatementAlternatives =
        Bit(Hypothesis::Declaration) | Bit(Hypothesis::Expression);
    inline constexpr Hypotheses kInitializerAlternatives =
        Bit(Hypothesis::Function) | Bit(Hypothesis::DirectInitializer);

    [[nodiscard]] constexpr Choice Select(Hypotheses alternatives, NameClass c)
    {
        if ((alternatives != kStatementAlternatives
             && alternatives != kInitializerAlternatives)
            || c == NameClass::Unknown || c > NameClass::NotFound)
        {
            throw std::invalid_argument("invalid hypothesis fact");
        }
        if (c == NameClass::NotFound)
        {
            return Choice::Rejected;
        }
        if (alternatives == kStatementAlternatives)
        {
            return c == NameClass::Type ? Choice::Declaration
                                        : Choice::Expression;
        }
        return c == NameClass::Type ? Choice::FunctionDeclaration
                                    : Choice::DirectInitialization;
    }

    inline constexpr std::uint64_t kSelectHypothesisOperation =
        0x4c50'4152'0000'0001ull;

    enum class IssueKind : std::uint8_t
    {
        Syntax,
        Unsupported,
        Unresolved,
        Limit,
        Lexical
    };

    struct Issue
    {
        IssueKind              kind;
        diagnostics::ErrorCode code;
        SourceSpan             span;
        std::string            detail;
    };

    struct Limits
    {
        std::size_t max_segment_tokens = 8192, max_draft_nodes = 8192,
                    max_draft_edges = 16'384;
        std::size_t max_nesting = 128, max_expression_depth = 128,
                    max_frames  = 128;
        std::size_t max_pending = 1024, max_pending_tokens = 262'144,
                    max_symbols = 500'000;
        std::size_t max_scopes = 100'000, max_items_per_scope = 200'000,
                    max_issues = 1024;
        std::size_t max_tokens = 10'000'000, max_grammar_steps = 250'000;
        std::size_t max_identifier_bytes = 65'536;

        void validate() const
        {
            if (!max_segment_tokens || !max_draft_nodes || !max_draft_edges
                || !max_nesting || !max_expression_depth || !max_frames
                || !max_pending || !max_pending_tokens || !max_symbols
                || !max_scopes || !max_items_per_scope || !max_issues
                || !max_tokens || !max_grammar_steps || !max_identifier_bytes
                || max_expression_depth > 256 || max_nesting > 1024
                || max_frames > 1024
                || max_items_per_scope
                       > std::numeric_limits<std::uint32_t>::max())
            {
                throw std::invalid_argument("Light parser: invalid limits");
            }
        }
    };

    struct Options
    {
        Limits                limits{};
        diagnostics::Language language = diagnostics::Language::English;
        std::string           filename;
        bool                  deliver_diagnostics = true;
        diagnostics::DiagnosticMessageBroker const* broker =
            nullptr;  // must outlive parser
    };

    struct LookupRequest
    {
        NodeId      ambiguity;
        NodeId      scope;
        SourceSpan  name;
        ByteOffset  point;
        std::string identifier;
        TaskId      task;
        Hypotheses  alternatives = 0;
        NodeId      blocked_by{};
    };

    struct Progress
    {
        ByteOffset  consumed = 0;
        std::size_t buffered = 0, frames = 0, pending = 0;
        Hypotheses  hypotheses = 0;
        NodeId      scope{};
        bool        eof = false, failed = false;
        std::size_t retained_pending_tokens = 0, live_symbols = 0;
    };

    struct Stats
    {
        std::uint64_t physical_tokens = 0, significant_tokens = 0,
                      hypotheses_tested = 0, branches_rejected = 0,
                      ambiguities = 0, resolved = 0, committed_regions = 0,
                      issues = 0, diagnostic_delivery_failures = 0;
        std::size_t   peak_segment_tokens = 0, peak_pending_tokens = 0,
                      peak_frames = 0;
    };

    // Compact token references. Ordinary spellings live in SourceText; only a
    // decoded spelling which differs from source bytes needs a private owner.
    struct Lexeme
    {
        T                                  kind = T::Invalid;
        ByteRange                          range{};
        std::shared_ptr<std::string const> decoded;
    };

    [[nodiscard]] inline bool IsTrivia(T t) noexcept
    {
        return t == T::Whitespace || t == T::NewLine || t == T::LineComment
               || t == T::BlockComment;
    }

    [[nodiscard]] inline std::string Spelling(
        ast::SourceText const& source,
        Lexeme const&          t
    )
    {
        return t.decoded ? *t.decoded : source.copy(t.range);
    }

    [[nodiscard]] inline bool IsWord(T t) noexcept
    {
        auto n = static_cast<std::uint16_t>(t);
        return t == T::Identifier || (n >= 0x0300 && n <= 0x0305);
    }

    [[nodiscard]] inline bool IsBuiltin(T t) noexcept
    {
        switch (t)
        {
            case T::KwAuto:
            case T::KwBool:
            case T::KwChar:
            case T::KwChar8T:
            case T::KwChar16T:
            case T::KwChar32T:
            case T::KwDouble:
            case T::KwFloat:
            case T::KwInt:
            case T::KwLong:
            case T::KwShort:
            case T::KwSigned:
            case T::KwUnsigned:
            case T::KwVoid:
            case T::KwWcharT:
                return true;
            default:
                return false;
        }
    }

    [[nodiscard]] inline bool IsSpecifier(T t) noexcept
    {
        switch (t)
        {
            case T::KwConst:
            case T::KwVolatile:
            case T::KwStatic:
            case T::KwExtern:
            case T::KwInline:
            case T::KwConstexpr:
            case T::KwConsteval:
            case T::KwConstinit:
            case T::KwThreadLocal:
            case T::KwTypedef:
            case T::KwMutable:
            case T::KwVirtual:
            case T::KwFriend:
            case T::KwExplicit:
                return true;
            default:
                return false;
        }
    }

    [[nodiscard]] inline std::optional<T> CloseFor(T t) noexcept
    {
        switch (t)
        {
            case T::LeftParen:
                return T::RightParen;
            case T::LeftBracket:
                return T::RightBracket;
            case T::LeftBrace:
                return T::RightBrace;
            case T::SpliceBegin:
                return T::SpliceEnd;
            default:
                return std::nullopt;
        }
    }

    [[nodiscard]] inline bool IsClose(T t) noexcept
    {
        return t == T::RightParen || t == T::RightBracket || t == T::RightBrace
               || t == T::SpliceEnd;
    }
}  // namespace light::parser
