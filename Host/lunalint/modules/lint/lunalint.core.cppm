// LunaLint core contracts (RFC-0001 §3.3, §12, §15, §16): the internal C++
// reading contract, rule descriptors, candidates, gaps, coverage and edits.
// This module must not import the compiler frontend. The frontend adapter
// (lunalint.frontend) fills these structures; rules only read them.
export module lunalint.core;

import std;
import lunalint.json;
import lunalint.text;

export namespace lunalint
{
    inline constexpr std::string_view lunalint_version = "0.1.0";

    // ───────────── Vocabulary ─────────────

    enum class Severity : std::uint8_t
    {
        Off,
        Note,
        Warning,
        Error
    };

    // Evidence ordering for behavioural rules: possible < witness < must.
    // `fact` is a standalone measurement and never takes part in comparisons.
    enum class Evidence : std::uint8_t
    {
        Fact,
        Possible,
        Witness,
        Must
    };

    enum class Scope : std::uint8_t
    {
        PhysicalFile,
        Token,
        Declaration,
        FunctionInstance,
        Unit,
        Program
    };

    enum class FixClass : std::uint8_t
    {
        None,
        Review,
        Automatic
    };

    // RFC §15.4: reasons for incompleteness.
    enum class GapReason : std::uint8_t
    {
        MissingProfile,
        UnknownReturnOrigin,
        UnavailableInterface,
        ModelConflict,
        UnsupportedFeature,
        Recovery,
        Budget,
        WorkerFailure,
        MissingLinkSet,
        UnknownEncoding,
    };

    [[nodiscard]] constexpr std::string_view to_string(Severity s) noexcept
    {
        switch (s)
        {
            case Severity::Off:
                return "off";
            case Severity::Note:
                return "note";
            case Severity::Warning:
                return "warning";
            case Severity::Error:
                return "error";
        }
        return "off";
    }

    [[nodiscard]] constexpr std::string_view to_string(Evidence e) noexcept
    {
        switch (e)
        {
            case Evidence::Fact:
                return "fact";
            case Evidence::Possible:
                return "possible";
            case Evidence::Witness:
                return "witness";
            case Evidence::Must:
                return "must";
        }
        return "fact";
    }

    [[nodiscard]] constexpr std::string_view to_string(Scope s) noexcept
    {
        switch (s)
        {
            case Scope::PhysicalFile:
                return "physical_file";
            case Scope::Token:
                return "token";
            case Scope::Declaration:
                return "declaration";
            case Scope::FunctionInstance:
                return "function_instance";
            case Scope::Unit:
                return "unit";
            case Scope::Program:
                return "program";
        }
        return "unit";
    }

    [[nodiscard]] constexpr std::string_view to_string(FixClass c) noexcept
    {
        switch (c)
        {
            case FixClass::None:
                return "none";
            case FixClass::Review:
                return "review";
            case FixClass::Automatic:
                return "automatic";
        }
        return "none";
    }

    [[nodiscard]] constexpr std::string_view to_string(GapReason r) noexcept
    {
        switch (r)
        {
            case GapReason::MissingProfile:
                return "missing-profile";
            case GapReason::UnknownReturnOrigin:
                return "unknown-return-origin";
            case GapReason::UnavailableInterface:
                return "unavailable-interface";
            case GapReason::ModelConflict:
                return "model-conflict";
            case GapReason::UnsupportedFeature:
                return "unsupported-feature";
            case GapReason::Recovery:
                return "recovery";
            case GapReason::Budget:
                return "budget";
            case GapReason::WorkerFailure:
                return "worker-failure";
            case GapReason::MissingLinkSet:
                return "missing-link-set";
            case GapReason::UnknownEncoding:
                return "unknown-encoding";
        }
        return "unsupported-feature";
    }

    [[nodiscard]] inline std::optional<Severity> parse_severity(
        std::string_view s
    ) noexcept
    {
        if (s == "off")
        {
            return Severity::Off;
        }
        if (s == "note")
        {
            return Severity::Note;
        }
        if (s == "warning")
        {
            return Severity::Warning;
        }
        if (s == "error")
        {
            return Severity::Error;
        }
        return std::nullopt;
    }

    [[nodiscard]] inline std::optional<Evidence> parse_evidence(
        std::string_view s
    ) noexcept
    {
        if (s == "possible")
        {
            return Evidence::Possible;
        }
        if (s == "witness")
        {
            return Evidence::Witness;
        }
        if (s == "must")
        {
            return Evidence::Must;
        }
        if (s == "fact")
        {
            return Evidence::Fact;
        }
        return std::nullopt;
    }

    // ───────────── answer<T> (RFC §3.3) ─────────────

    enum class AnswerKind : std::uint8_t
    {
        Ready,
        Missing,
        Failed
    };

    struct Quality
    {
        bool                     exact = true;
        std::vector<std::string> assumptions;
        std::vector<std::string> losses;
    };

    // `missing` describes an unavailable input, `failed` a provider fault.
    // Cancellation is a property of the computation, never a negative answer.
    template <class T>
    struct Answer
    {
        AnswerKind  kind = AnswerKind::Missing;
        T           value{};
        Quality     quality;
        GapReason   reason = GapReason::UnsupportedFeature;
        std::string detail;

        [[nodiscard]] bool ready() const noexcept
        {
            return kind == AnswerKind::Ready;
        }

        [[nodiscard]] static Answer ok(T v, Quality q = {})
        {
            Answer a;
            a.kind    = AnswerKind::Ready;
            a.value   = std::move(v);
            a.quality = std::move(q);
            return a;
        }

        [[nodiscard]] static Answer missing(GapReason r, std::string d)
        {
            Answer a;
            a.kind   = AnswerKind::Missing;
            a.reason = r;
            a.detail = std::move(d);
            return a;
        }

        [[nodiscard]] static Answer failed(GapReason r, std::string d)
        {
            Answer a;
            a.kind   = AnswerKind::Failed;
            a.reason = r;
            a.detail = std::move(d);
            return a;
        }
    };

    // ───────────── Source reading contract (modules/lint) ─────────────

    struct Span
    {
        std::uint32_t file  = 0;  // index into the report file table
        std::uint64_t begin = 0;  // physical bytes, half-open [begin, end)
        std::uint64_t end   = 0;

        friend auto operator<=>(Span const&, Span const&) = default;
    };

    enum class TokClass : std::uint8_t
    {
        Whitespace,
        NewLine,
        LineComment,
        BlockComment,
        Identifier,
        StringLiteral,
        RawString,
        CharLiteral,
        Number,
        Punct,
        OpenBrace,
        CloseBrace,
        Other,
        Invalid,
    };

    struct Tok
    {
        TokClass      cls   = TokClass::Other;
        std::uint16_t kind  = 0;  // frontend token type, opaque to rules
        std::uint64_t begin = 0;
        std::uint64_t end   = 0;
    };

    // Declared user name, taken from Luna Sema (never from regular
    // expressions).
    struct DeclFact
    {
        std::string spelling;  // as written in the source (UCNs not decoded)
        std::string
            qualified;  // namespace/class path from Sema, e.g. ns::batch_size
        std::string kind;  // namespace | type | function | variable | template
                           // | concept | enumerator
        std::uint64_t begin    = 0;  // byte range of the name token
        std::uint64_t end      = 0;
        bool          exported = false;
        bool          external_name =
            false;  // C linkage / dll boundary: name is dictated from outside
        bool generated =
            false;  // synthesised by instantiation, no written name
        bool operator_name = false;  // `operator+`: spelling is not measured
        bool override_name = false;  // required by a base class
    };

    struct LangDiag
    {
        std::string   severity;  // error | warning | note
        std::string   code;
        std::string   message;
        std::uint64_t begin  = 0;
        std::uint64_t end    = 0;
        bool          ranged = false;
    };

    // How far the frontend got for this unit (RFC §6.1 readiness).
    enum class Readiness : std::uint8_t
    {
        None,
        SourceReady,
        SyntaxReady,
        UnitReady
    };

    [[nodiscard]] constexpr std::string_view to_string(Readiness r) noexcept
    {
        switch (r)
        {
            case Readiness::None:
                return "none";
            case Readiness::SourceReady:
                return "source_ready";
            case Readiness::SyntaxReady:
                return "syntax_ready";
            case Readiness::UnitReady:
                return "unit_ready";
        }
        return "none";
    }

    // Skeleton of the syntax tree Luna Frontend built for a unit: pass-through
    // nodes of the precedence ladder are collapsed, empty lists dropped, tokens
    // kept. It is a read-only projection (kind names, ranges, parent/children)
    // built once by the host, not a second parser and not a copy of Sema.
    struct SynNode
    {
        std::uint32_t              kind   = 0;  // index into SyntaxIndex::kinds
        std::uint64_t              begin  = 0;
        std::uint64_t              end    = 0;
        std::int32_t               parent = -1;
        std::vector<std::uint32_t> kids;
    };

    struct SyntaxIndex
    {
        std::vector<std::string> kinds;
        std::vector<SynNode>     nodes;  // nodes[0] is the root when non-empty

        [[nodiscard]] std::string_view kind_of(std::uint32_t n) const noexcept
        {
            return kinds[nodes[n].kind];
        }

        [[nodiscard]] bool is(
            std::uint32_t    n,
            std::string_view k
        ) const noexcept
        {
            return kinds[nodes[n].kind] == k;
        }

        [[nodiscard]] bool empty() const noexcept
        {
            return nodes.empty();
        }
    };

    // Facts that come from configuration rather than from the unit (RFC §11.3
    // models, §14.2 portable_to).
    struct ProjectFacts
    {
        std::vector<std::string> portable_to;
        std::set<std::string>    effect_calls{
            "printf",
            "puts",
            "fprintf",
            "fputs",
            "fwrite",
            "putchar",
            "std::println",
            "std::print",
            "rand",
            "srand",
            "malloc",
            "free",
            "exit",
            "abort"
        };  // callees with an observable effect (library model)
        std::set<std::string>
            pure_calls;  // callees known to be free of effects
        std::set<std::string> lock_types{
            "lock_guard",
            "unique_lock",
            "scoped_lock",
            "shared_lock"
        };
        std::set<std::string> view_types{
            "string_view",
            "wstring_view",
            "u8string_view",
            "u16string_view",
            "u32string_view",
            "span"
        };
        std::set<std::string>
            owner_types{"string", "wstring", "u8string", "vector", "array"};
    };

    struct UnitView
    {
        std::uint32_t file = 0;
        std::string
            path;  // normalised, '/' separators, relative to the project root
        std::string     unit_key;  // root file + profile + program
        std::string     program;   // program id, empty for ad-hoc runs
        std::string     dialect;   // e.g. cpp26@n5050
        std::string     bytes;     // immutable source bytes
        std::string     sha256;
        text::LineIndex lines;
        bool            valid_utf8 = true;

        std::vector<Tok> tokens;  // lossless; empty when lexing failed
        bool             tokens_exact = false;

        bool named_module =
            false;  // unit belongs to a named module (ODR rules skip those)

        // Syntax skeleton for structure-based rules; unavailable when the
        // parser stopped.
        Answer<SyntaxIndex> syntax = Answer<SyntaxIndex>::missing(
            GapReason::Recovery,
            "syntax skeleton was not requested"
        );

        // Declarations come from Sema and may be unavailable.
        Answer<std::vector<DeclFact>> decls;

        std::vector<LangDiag>
                    language;  // diagnostics owned by the compiler frontend
        Readiness   readiness = Readiness::None;
        std::string semantic_status;
    };

    // ───────────── Rule contract (RFC §12) ─────────────

    struct RuleDescriptor
    {
        std::string              id;
        std::uint32_t            version = 1;
        Scope                    scope   = Scope::Unit;
        std::vector<std::string> facts;  // fact kinds the rule reads
        std::vector<std::string> required_capabilities;
        std::vector<Evidence>    evidence;
        Evidence                 default_minimum  = Evidence::Fact;
        Severity                 default_severity = Severity::Warning;
        FixClass                 fix              = FixClass::None;
        std::string              budget           = "none";
        std::vector<std::string> messages;
        std::string
             profile;  // correctness | lowercase-32 | (empty = explicit only)
        bool behavioural = false;
        std::string summary_en;
        std::string summary_ru;
    };

    struct TraceStep
    {
        std::string kind;
        Span        at;
    };

    struct Edit
    {
        std::uint32_t file  = 0;
        std::uint64_t begin = 0;
        std::uint64_t end   = 0;
        std::string   expected_sha256;  // hash of the bytes being replaced
        std::string   replacement;
    };

    struct FixPlan
    {
        std::string              rule;
        std::string              group_id;
        FixClass                 klass = FixClass::None;
        std::vector<Edit>        edits;
        std::vector<std::string> preconditions;
    };

    struct Candidate
    {
        std::string                                      rule;
        std::uint32_t                                    rule_version = 1;
        std::string                                      message;  // local key
        std::vector<std::pair<std::string, std::string>> arguments;
        Span                                             primary;
        Evidence    evidence = Evidence::Fact;
        std::string condition;
        std::string anchor;   // stable role path for fingerprints
        std::string owner;    // logical owner for fingerprints
        std::string context;  // normalised local context for fingerprints
        std::vector<TraceStep>   trace;
        std::vector<std::string> assumptions;
        std::vector<FixPlan>     fixes;
    };

    struct Gap
    {
        std::string   rule;
        std::string   program;
        std::string   scope;  // human-readable area (file, unit, declaration)
        GapReason     reason = GapReason::UnsupportedFeature;
        std::string   dependency;  // what is missing
        std::string   action;      // what can remove the cause
        std::uint32_t file = 0;
    };

    enum class ObjectState : std::uint8_t
    {
        Complete,
        Partial,
        Unavailable
    };

    // Result of one rule applied to one unit.
    struct RuleOutput
    {
        std::vector<Candidate> candidates;
        std::vector<Gap>       gaps;
        std::uint64_t          requested     = 0;
        std::uint64_t          complete      = 0;
        std::uint64_t          partial       = 0;
        std::uint64_t          unavailable   = 0;
        bool                   unknown_scope = false;

        void object(ObjectState s)
        {
            ++requested;
            switch (s)
            {
                case ObjectState::Complete:
                    ++complete;
                    break;
                case ObjectState::Partial:
                    ++partial;
                    break;
                case ObjectState::Unavailable:
                    ++unavailable;
                    break;
            }
        }
    };

    struct StyleOptions
    {
        std::uint32_t max_identifier = 32;
        std::uint32_t max_columns    = 120;
        std::string   column_mode    = "scalar-tabs";
        std::uint32_t tab_width      = 4;
        std::string   brace_open     = "all";       // all | off
        std::string   brace_close    = "own-line";  // own-line | off
        bool          trailing_space_in_comments = false;
    };

    struct RuleContext
    {
        UnitView const&     unit;
        StyleOptions const& style;
        ProjectFacts const* project = nullptr;  // never null inside the engine
    };

    // Program scope input: every unit of one program, in provider order.
    struct ProgramContext
    {
        std::vector<UnitView const*> units;
        ProjectFacts const*          project = nullptr;
        bool                         link_set_known =
            false;  // true when the manifest lists the program's units
        std::string program;
    };

    class Rule
    {
      public:

        virtual ~Rule() = default;
        [[nodiscard]] virtual RuleDescriptor const&
        descriptor() const noexcept = 0;
        // Deterministic and free of hidden state: the same input yields the
        // same output.
        virtual void check(RuleContext const& ctx, RuleOutput& out) const = 0;

        // Rules with scope `program` also see all units of a program at once.
        virtual void check_program(ProgramContext const&, RuleOutput&) const
        {}
    };

    class Registry final
    {
      public:

        // Registration validates uniqueness (RFC §12.2 step 1).
        [[nodiscard]] std::optional<std::string> add(std::unique_ptr<Rule> r)
        {
            auto const& id = r->descriptor().id;
            if (id.empty())
            {
                return "rule has an empty identifier";
            }
            if (index_.contains(id))
            {
                return "duplicate rule identifier '" + id + "'";
            }
            if (r->descriptor().messages.empty())
            {
                return "rule '" + id + "' declares no messages";
            }
            index_[id] = rules_.size();
            rules_.push_back(std::move(r));
            return std::nullopt;
        }

        [[nodiscard]] Rule const* find(std::string_view id) const
        {
            auto it = index_.find(std::string(id));
            return it == index_.end() ? nullptr : rules_[it->second].get();
        }

        [[nodiscard]] std::vector<Rule const*> all() const
        {
            std::vector<Rule const*> out;
            for (auto const& r : rules_)
            {
                out.push_back(r.get());
            }
            std::ranges::sort(
                out,
                {},
                [](Rule const* r)
                {
                    return r->descriptor().id;
                }
            );
            return out;
        }

      private:

        std::vector<std::unique_ptr<Rule>>              rules_;
        std::map<std::string, std::size_t, std::less<>> index_;
    };

    // ───────────── Helpers shared by all rules ─────────────

    [[nodiscard]] inline Span span_of(
        UnitView const& u,
        std::uint64_t   b,
        std::uint64_t   e
    )
    {
        return Span{u.file, b, e};
    }

    // The set of messages every behavioural rule answers with when the frontend
    // cannot provide the facts it needs (RFC §6.1, §15.4).
    [[nodiscard]] inline Gap make_gap(
        std::string     rule,
        UnitView const& u,
        GapReason       r,
        std::string     dependency,
        std::string     action
    )
    {
        return Gap{
            std::move(rule),
            u.program,
            u.path,
            r,
            std::move(dependency),
            std::move(action),
            u.file
        };
    }
}  // namespace lunalint
