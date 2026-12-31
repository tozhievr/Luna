// Built-in LunaLint rules (RFC-0001 §13, §14). They use the same interface as
// out-of-tree test rules and read only the UnitView projection.
export module lunalint.rules;

import std;
import lunalint.core;
import lunalint.text;
import lunalint.rules.syntax;

export namespace lunalint::rules
{
    namespace detail
    {
        [[nodiscard]] inline std::string_view slice(
            UnitView const& u,
            std::uint64_t   b,
            std::uint64_t   e
        )
        {
            return std::string_view(u.bytes).substr(
                static_cast<std::size_t>(b),
                static_cast<std::size_t>(e - b)
            );
        }

        // Token covering byte `pos` (nullptr if none or tokens unavailable).
        [[nodiscard]] inline Tok const* token_at(
            UnitView const& u,
            std::uint64_t   pos
        )
        {
            auto it = std::upper_bound(
                u.tokens.begin(),
                u.tokens.end(),
                pos,
                [](std::uint64_t x, Tok const& t)
                {
                    return x < t.begin;
                }
            );
            if (it == u.tokens.begin())
            {
                return nullptr;
            }
            --it;
            return pos < it->end ? &*it : nullptr;
        }

        // First significant (non-trivia) token on physical line `line`.
        [[nodiscard]] inline Tok const* first_significant(
            UnitView const& u,
            std::size_t     line,
            std::uint64_t   line_end
        )
        {
            auto b  = u.lines.line_begin(line);
            auto it = std::lower_bound(
                u.tokens.begin(),
                u.tokens.end(),
                b,
                [](Tok const& t, std::uint64_t x)
                {
                    return t.end <= x;
                }
            );
            for (; it != u.tokens.end() && it->begin < line_end; ++it)
            {
                switch (it->cls)
                {
                    case TokClass::Whitespace:
                    case TokClass::NewLine:
                    case TokClass::LineComment:
                    case TokClass::BlockComment:
                        continue;
                    default:
                        return &*it;
                }
            }
            return nullptr;
        }

        [[nodiscard]] inline std::string trim_trailing(std::string_view s)
        {
            while (!s.empty()
                   && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
            {
                s.remove_suffix(1);
            }
            return std::string(s);
        }

        [[nodiscard]] inline std::string line_context(
            UnitView const& u,
            std::size_t     line
        )
        {
            auto b = u.lines.line_begin(line);
            auto e = u.lines.line_end(u.bytes, line);
            auto s = slice(u, b, e);
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
            {
                s.remove_prefix(1);
            }
            return trim_trailing(s);
        }

        inline void tokens_unavailable(
            RuleOutput&      out,
            UnitView const&  u,
            std::string_view rule,
            std::uint64_t    objects
        )
        {
            for (std::uint64_t i = 0; i < objects; ++i)
            {
                out.object(ObjectState::Unavailable);
            }
            out.gaps.push_back(make_gap(
                std::string(rule),
                u,
                u.valid_utf8 ? GapReason::Recovery : GapReason::UnknownEncoding,
                u.valid_utf8 ? "lossless token stream of the unit"
                             : "valid UTF-8 source text",
                u.valid_utf8 ? "fix the lexical error reported by the compiler "
                               "or rerun with a working frontend profile"
                             : "convert the file to UTF-8 or declare its "
                               "encoding in the project manifest"
            ));
        }
    }  // namespace detail

    // ─────────────────────────── style.trailing-space (R08)
    // ───────────────────────────

    class TrailingSpaceRule final : public Rule
    {
      public:

        TrailingSpaceRule()
        {
            d_.id                    = "style.trailing-space";
            d_.version               = 1;
            d_.scope                 = Scope::PhysicalFile;
            d_.facts                 = {"source_bytes", "token_roles"};
            d_.required_capabilities = {"source"};
            d_.evidence              = {Evidence::Fact};
            d_.default_minimum       = Evidence::Fact;
            d_.default_severity      = Severity::Warning;
            d_.fix                   = FixClass::Automatic;
            d_.budget                = "none";
            d_.messages              = {"trailing_space"};
            d_.profile               = "lowercase-32";
            d_.summary_en =
                "Horizontal whitespace at the end of a physical line.";
            d_.summary_ru = "Горизонтальный пробел в конце физической строки.";
        }

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            auto const& u     = ctx.unit;
            auto const  lines = u.lines.line_count();
            if (!u.valid_utf8 || !u.tokens_exact)
            {
                // Without exact lexical boundaries literals and comments cannot
                // be told from code.
                detail::tokens_unavailable(out, u, d_.id, lines);
                return;
            }
            for (std::size_t li = 0; li < lines; ++li)
            {
                auto        b = u.lines.line_begin(li);
                auto        e = u.lines.line_end(u.bytes, li);
                auto        s = detail::slice(u, b, e);
                std::size_t n = s.size();
                while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t'))
                {
                    --n;
                }
                if (n == s.size())
                {
                    out.object(ObjectState::Complete);
                    continue;
                }
                std::uint64_t tb = b + n, te = e;

                // Owner of the first trailing byte decides the treatment.
                auto const* owner  = detail::token_at(u, tb);
                FixClass    klass  = FixClass::None;
                bool        report = true;
                if (!owner)
                {
                    out.object(ObjectState::Partial);
                    out.gaps.push_back(make_gap(
                        d_.id,
                        u,
                        GapReason::Recovery,
                        "token covering the trailing range",
                        "none: the lexer produced no token here"
                    ));
                    continue;
                }
                switch (owner->cls)
                {
                    case TokClass::Whitespace:
                        // Whole trailing run is its own whitespace token:
                        // ordinary code line.
                        klass = (owner->begin == tb && owner->end == te)
                                    ? FixClass::Automatic
                                    : FixClass::Review;
                        break;
                    case TokClass::LineComment:
                        klass = FixClass::Review;  // changes comment text, not
                                                   // tokens
                        break;
                    case TokClass::BlockComment:
                        // Interior of a multi-line block comment carries
                        // intentional formatting.
                        report = !(owner->end > e || owner->begin < b);
                        if (report)
                        {
                            klass = FixClass::Review;
                        }
                        break;
                    case TokClass::RawString:
                        report = false;  // data of a multi-line raw literal:
                                         // never touched
                        break;
                    default:
                        klass = FixClass::None;
                        break;
                }
                out.object(ObjectState::Complete);
                if (!report)
                {
                    continue;
                }

                Candidate c;
                c.rule         = d_.id;
                c.rule_version = d_.version;
                c.message      = "trailing_space";
                c.arguments    = {
                    {"count", std::to_string(te - tb)},
                    {"line", std::to_string(li + 1)}
                };
                c.primary  = span_of(u, tb, te);
                c.evidence = Evidence::Fact;
                c.anchor   = "line/trailing-space";
                c.owner    = u.path;
                c.context  = detail::line_context(u, li);
                if (klass != FixClass::None)
                {
                    FixPlan p;
                    p.rule     = d_.id;
                    p.group_id = std::format("{}:{}", d_.id, tb);
                    p.klass    = klass;
                    p.edits.push_back(
                        Edit{
                            u.file,
                            tb,
                            te,
                            text::sha256_hex(detail::slice(u, tb, te)),
                            ""
                        }
                    );
                    p.preconditions = {
                        "revision-matches",
                        "range-hash-matches",
                        "range-is-trailing",
                        "tokens-unchanged"
                    };
                    c.fixes.push_back(std::move(p));
                }
                out.candidates.push_back(std::move(c));
            }
        }

      private:

        RuleDescriptor d_;
    };

    // ─────────────────────────── style.line-length ───────────────────────────

    class LineLengthRule final : public Rule
    {
      public:

        LineLengthRule()
        {
            d_.id                    = "style.line-length";
            d_.version               = 1;
            d_.scope                 = Scope::PhysicalFile;
            d_.facts                 = {"source_bytes"};
            d_.required_capabilities = {"source"};
            d_.evidence              = {Evidence::Fact};
            d_.default_severity      = Severity::Warning;
            d_.fix                   = FixClass::None;
            d_.messages              = {"line_too_long"};
            d_.profile               = "lowercase-32";
            d_.summary_en =
                "Physical line wider than the configured column limit.";
            d_.summary_ru = "Физическая строка шире заданного предела колонок.";
        }

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            auto const& u = ctx.unit;
            if (ctx.style.column_mode != "scalar-tabs")
            {
                out.unknown_scope = true;
                out.gaps.push_back(make_gap(
                    d_.id,
                    u,
                    GapReason::UnsupportedFeature,
                    "column_mode '" + ctx.style.column_mode + "'",
                    "use column_mode = \"scalar-tabs\""
                ));
                return;
            }
            auto const limit = ctx.style.max_columns;
            auto const tab   = ctx.style.tab_width;
            for (std::size_t li = 0; li < u.lines.line_count(); ++li)
            {
                auto b = u.lines.line_begin(li);
                auto e = u.lines.line_end(u.bytes, li);
                auto s = detail::slice(u, b, e);
                auto w = text::width_scalar_tabs(s, tab);
                if (!w)
                {
                    out.object(ObjectState::Unavailable);
                    out.gaps.push_back(make_gap(
                        d_.id,
                        u,
                        GapReason::UnknownEncoding,
                        std::format("line {} is not valid UTF-8", li + 1),
                        "convert the file to UTF-8"
                    ));
                    continue;
                }
                out.object(ObjectState::Complete);
                if (*w <= limit)
                {
                    continue;
                }

                // Primary range: from the first scalar past the limit to the
                // end of the line.
                std::uint64_t cut = e;
                {
                    std::size_t width = 0;
                    auto        sc    = *text::decode_utf8(s);
                    for (auto const& x : sc)
                    {
                        std::size_t nw =
                            x.cp == '\t'
                                ? (tab ? (width / tab + 1) * tab : width + 1)
                                : width + 1;
                        if (nw > limit)
                        {
                            cut = b + x.begin;
                            break;
                        }
                        width = nw;
                    }
                }
                Candidate c;
                c.rule         = d_.id;
                c.rule_version = d_.version;
                c.message      = "line_too_long";
                c.arguments    = {
                    {"width", std::to_string(*w)},
                    {"limit", std::to_string(limit)},
                    {"line", std::to_string(li + 1)}
                };
                c.primary  = span_of(u, cut, e);
                c.evidence = Evidence::Fact;
                c.anchor   = "line/width";
                c.owner    = u.path;
                c.context  = detail::line_context(u, li);
                out.candidates.push_back(std::move(c));
            }
        }

      private:

        RuleDescriptor d_;
    };

    // ─────────────────────────── style.brace-line ───────────────────────────

    class BraceLineRule final : public Rule
    {
      public:

        BraceLineRule()
        {
            d_.id                    = "style.brace-line";
            d_.version               = 1;
            d_.scope                 = Scope::Token;
            d_.facts                 = {"token_roles"};
            d_.required_capabilities = {"tokens"};
            d_.evidence              = {Evidence::Fact};
            d_.default_severity      = Severity::Warning;
            d_.fix                   = FixClass::None;
            d_.messages   = {"open_brace_not_first", "close_brace_not_first"};
            d_.profile    = "lowercase-32";
            d_.summary_en = "A curly brace must be the first significant token "
                            "on its line.";
            d_.summary_ru =
                "Фигурная скобка должна быть первой значимой лексемой строки.";
        }

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            auto const& u     = ctx.unit;
            bool const  open  = ctx.style.brace_open == "all";
            bool const  close = ctx.style.brace_close == "own-line";
            if (!open && !close)
            {
                return;
            }
            if (!u.tokens_exact)
            {
                out.unknown_scope = true;
                out.gaps.push_back(make_gap(
                    d_.id,
                    u,
                    u.valid_utf8 ? GapReason::Recovery
                                 : GapReason::UnknownEncoding,
                    "lossless token stream of the unit",
                    "fix the lexical error reported by the compiler"
                ));
                return;
            }
            for (auto const& t : u.tokens)
            {
                bool is_open  = t.cls == TokClass::OpenBrace;
                bool is_close = t.cls == TokClass::CloseBrace;
                if ((is_open && !open) || (is_close && !close)
                    || (!is_open && !is_close))
                {
                    continue;
                }

                auto        line  = u.lines.line_of(t.begin);
                auto        le    = u.lines.line_end(u.bytes, line);
                auto const* first = detail::first_significant(u, line, le);
                out.object(ObjectState::Complete);
                if (first && first->begin == t.begin)
                {
                    continue;
                }

                Candidate c;
                c.rule         = d_.id;
                c.rule_version = d_.version;
                c.message =
                    is_open ? "open_brace_not_first" : "close_brace_not_first";
                c.arguments = {{"line", std::to_string(line + 1)}};
                c.primary   = span_of(u, t.begin, t.end);
                c.evidence  = Evidence::Fact;
                c.anchor    = is_open ? "brace/open" : "brace/close";
                c.owner     = u.path;
                c.context   = detail::line_context(u, line);
                if (first)
                {
                    c.trace.push_back(
                        TraceStep{
                            "first_significant",
                            span_of(u, first->begin, first->end)
                        }
                    );
                }
                out.candidates.push_back(std::move(c));
            }
        }

      private:

        RuleDescriptor d_;
    };

    // ─────────────────────── style.uppercase-id / style.id-length
    // ───────────────────────

    class DeclNameRule final : public Rule
    {
      public:

        enum class Kind : std::uint8_t
        {
            Uppercase,
            Length
        };

        explicit DeclNameRule(Kind k)
            : kind_(k)
        {
            d_.version               = 1;
            d_.scope                 = Scope::Declaration;
            d_.facts                 = {"declared_names"};
            d_.required_capabilities = {"bind"};
            d_.evidence              = {Evidence::Fact};
            d_.default_severity      = Severity::Warning;
            d_.fix =
                FixClass::None;  // renaming a public symbol is never automatic
            d_.profile = "lowercase-32";
            if (k == Kind::Uppercase)
            {
                d_.id         = "style.uppercase-id";
                d_.messages   = {"uppercase_in_name"};
                d_.summary_en = "A declared user name contains an uppercase or "
                                "titlecase letter.";
                d_.summary_ru = "В объявленном пользовательском имени есть "
                                "заглавная буква.";
            }
            else
            {
                d_.id       = "style.id-length";
                d_.messages = {"name_too_long"};
                d_.summary_en =
                    "A declared user name is longer than the configured limit.";
                d_.summary_ru = "Объявленное имя длиннее заданного предела.";
            }
        }

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            auto const& u = ctx.unit;
            if (!u.decls.ready())
            {
                // The number of declarations is unknown, so a zero count proves
                // nothing (RFC §12.2 step 2).
                out.unknown_scope = true;
                out.gaps.push_back(make_gap(
                    d_.id,
                    u,
                    u.decls.reason,
                    "declared names from Luna Sema: " + u.decls.detail,
                    "make the unit compile: provide imported module interfaces "
                    "in the manifest and fix language errors"
                ));
                return;
            }
            for (auto const& d : u.decls.value)
            {
                if (d.generated || d.external_name || d.override_name
                    || d.operator_name)
                {
                    continue;  // default exclusions: external, required,
                               // generated, operator spelling
                }
                auto sc = text::identifier_scalars(d.spelling);
                if (!sc)
                {
                    out.object(ObjectState::Partial);
                    out.gaps.push_back(make_gap(
                        d_.id,
                        u,
                        GapReason::Recovery,
                        "valid identifier encoding of '" + d.spelling + "'",
                        "the language layer reports malformed identifiers"
                    ));
                    continue;
                }
                out.object(ObjectState::Complete);
                Candidate c;
                c.rule         = d_.id;
                c.rule_version = d_.version;
                c.primary      = span_of(u, d.begin, d.end);
                c.evidence     = Evidence::Fact;
                c.anchor       = "declarator/name";
                c.owner        = u.path;
                c.context      = d.spelling;
                c.assumptions  = u.decls.quality.assumptions;
                if (kind_ == Kind::Uppercase)
                {
                    auto it = std::ranges::find_if(
                        *sc,
                        [](char32_t x)
                        {
                            return text::is_upper_or_title(x);
                        }
                    );
                    if (it == sc->end())
                    {
                        continue;
                    }
                    std::string ch;
                    text::append_utf8(ch, *it);
                    c.message   = "uppercase_in_name";
                    c.arguments = {
                        {"name", d.spelling},
                        {"kind", d.kind},
                        {"character", ch}
                    };
                    c.assumptions.push_back(std::string(text::unicode_profile));
                }
                else
                {
                    if (sc->size() <= ctx.style.max_identifier)
                    {
                        continue;
                    }
                    c.message   = "name_too_long";
                    c.arguments = {
                        {"name", d.spelling},
                        {"kind", d.kind},
                        {"length", std::to_string(sc->size())},
                        {"limit", std::to_string(ctx.style.max_identifier)}
                    };
                }
                out.candidates.push_back(std::move(c));
            }
            // Honest coverage: Sema does not expose block-scope names, so the
            // set is bounded.
            if (!u.decls.quality.exact)
            {
                out.gaps.push_back(make_gap(
                    d_.id,
                    u,
                    GapReason::UnsupportedFeature,
                    u.decls.quality.losses.empty()
                        ? "complete declaration set"
                        : u.decls.quality.losses.back(),
                    "expose block-scope declarations from Luna Sema"
                ));
                out.unknown_scope = true;
            }
        }

      private:

        Kind           kind_;
        RuleDescriptor d_;
    };

    // Registers every built-in rule. Returns an error string on a registry
    // fault.
    [[nodiscard]] inline std::optional<std::string> register_builtin(
        Registry& reg
    )
    {
        std::vector<std::unique_ptr<Rule>> all;
        all.push_back(std::make_unique<TrailingSpaceRule>());
        all.push_back(std::make_unique<LineLengthRule>());
        all.push_back(std::make_unique<BraceLineRule>());
        all.push_back(
            std::make_unique<DeclNameRule>(DeclNameRule::Kind::Uppercase)
        );
        all.push_back(
            std::make_unique<DeclNameRule>(DeclNameRule::Kind::Length)
        );

        all.push_back(std::make_unique<syn::ExpiredViewRule>());
        all.push_back(std::make_unique<syn::LockAcrossSuspendRule>());
        all.push_back(std::make_unique<syn::ObservableEffectRule>());
        all.push_back(std::make_unique<syn::UnsequencedWriteRule>());
        all.push_back(std::make_unique<syn::OdrDivergenceRule>());
        all.push_back(std::make_unique<syn::TemplatePackIndexRule>());
        all.push_back(std::make_unique<syn::InvalidReadRule>());

        for (auto& r : all)
        {
            if (auto e = reg.add(std::move(r)))
            {
                return e;
            }
        }
        return std::nullopt;
    }
}  // namespace lunalint::rules
