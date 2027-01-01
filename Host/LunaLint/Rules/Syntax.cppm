// Structure-based rules (RFC-0001 §13: R01–R07) over the syntax skeleton that
// the frontend view projects from Luna Frontend, plus configured library
// models. Every rule says what it could not see: a missing skeleton or an
// unknown callee becomes a gap, never "checked and clean".
export module LunaLint.Rules.Syntax;

import std;
import LunaLint.Core;
import LunaLint.Text;

export namespace lunalint::rules::syn
{
    // ───────────────────────── tree helpers ─────────────────────────

    struct Tree
    {
        UnitView const&    u;
        SyntaxIndex const& ix;

        [[nodiscard]] std::string_view kind(std::uint32_t n) const
        {
            return ix.kind_of(n);
        }

        [[nodiscard]] bool is(std::uint32_t n, std::string_view k) const
        {
            return ix.is(n, k);
        }

        [[nodiscard]] bool is_token(std::uint32_t n) const
        {
            return ix.is(n, "Token");
        }

        [[nodiscard]] SynNode const& node(std::uint32_t n) const
        {
            return ix.nodes[n];
        }

        [[nodiscard]] std::size_t count() const
        {
            return ix.nodes.size();
        }

        [[nodiscard]] std::vector<std::uint32_t> const& kids(
            std::uint32_t n
        ) const
        {
            return ix.nodes[n].kids;
        }

        [[nodiscard]] std::int32_t parent(std::uint32_t n) const
        {
            return ix.nodes[n].parent;
        }

        [[nodiscard]] std::string_view text(std::uint32_t n) const
        {
            auto const& x = ix.nodes[n];
            return std::string_view(u.bytes).substr(
                static_cast<std::size_t>(x.begin),
                static_cast<std::size_t>(x.end - x.begin)
            );
        }

        [[nodiscard]] Span span(std::uint32_t n) const
        {
            return Span{u.file, ix.nodes[n].begin, ix.nodes[n].end};
        }

        [[nodiscard]] bool tok_is(std::uint32_t n, std::string_view s) const
        {
            return is_token(n) && text(n) == s;
        }

        // Tokens of a subtree in source order.
        void tokens(std::uint32_t n, std::vector<std::uint32_t>& out) const
        {
            if (is_token(n))
            {
                out.push_back(n);
                return;
            }
            for (auto k : kids(n))
            {
                tokens(k, out);
            }
        }

        [[nodiscard]] std::vector<std::uint32_t> tokens(std::uint32_t n) const
        {
            std::vector<std::uint32_t> v;
            tokens(n, v);
            return v;
        }

        // Text of the tokens of a subtree without whitespace:
        // `std::string_view`.
        [[nodiscard]] std::string squeezed(std::uint32_t n) const
        {
            std::string s;
            for (auto t : tokens(n))
            {
                s += text(t);
            }
            return s;
        }

        // Pre-order walk; `f(n)` returns false to skip the subtree.
        template <class F>
        void walk(std::uint32_t n, F&& f) const
        {
            if (!f(n))
            {
                return;
            }
            for (auto k : kids(n))
            {
                walk(k, f);
            }
        }

        [[nodiscard]] std::optional<std::uint32_t> ancestor(
            std::uint32_t    n,
            std::string_view kind_name
        ) const
        {
            for (auto p = parent(n); p >= 0;
                 p      = parent(static_cast<std::uint32_t>(p)))
            {
                if (is(static_cast<std::uint32_t>(p), kind_name))
                {
                    return static_cast<std::uint32_t>(p);
                }
            }
            return std::nullopt;
        }

        [[nodiscard]] bool has_ancestor(
            std::uint32_t    n,
            std::string_view kind_name
        ) const
        {
            return ancestor(n, kind_name).has_value();
        }

        // Name token of an IdExpression (`x`), empty otherwise.
        [[nodiscard]] std::string id_name(std::uint32_t n) const
        {
            if (!is(n, "IdExpression"))
            {
                return {};
            }
            auto t = tokens(n);
            return t.size() == 1 ? std::string(text(t[0])) : std::string{};
        }

        // Statements of a block in source order (StatementSeq nesting
        // flattened).
        void statements(
            std::uint32_t               block,
            std::vector<std::uint32_t>& out
        ) const
        {
            for (auto k : kids(block))
            {
                if (is_token(k))
                {
                    continue;
                }
                if (is(k, "StatementSeq"))
                {
                    statements(k, out);
                }
                else
                {
                    out.push_back(k);
                }
            }
        }

        [[nodiscard]] std::vector<std::uint32_t> statements(
            std::uint32_t block
        ) const
        {
            std::vector<std::uint32_t> v;
            statements(block, v);
            return v;
        }
    };

    [[nodiscard]] inline bool contains_any(
        std::string_view                        k,
        std::initializer_list<std::string_view> parts
    )
    {
        return std::ranges::any_of(
            parts,
            [&](std::string_view p)
            {
                return k.find(p) != std::string_view::npos;
            }
        );
    }

    // Common prologue: a rule that needs the skeleton reports why it is absent.
    [[nodiscard]] inline bool need_syntax(
        RuleContext const& ctx,
        std::string_view   rule,
        RuleOutput&        out
    )
    {
        if (ctx.unit.syntax.ready() && !ctx.unit.syntax.value.empty())
        {
            return true;
        }
        out.unknown_scope = true;
        out.gaps.push_back(make_gap(
            std::string(rule),
            ctx.unit,
            ctx.unit.syntax.reason,
            "syntax skeleton of the unit: " + ctx.unit.syntax.detail,
            "make the unit parse and type-check so that Luna Frontend commits "
            "the whole tree"
        ));
        return false;
    }

    [[nodiscard]] inline RuleDescriptor describe(
        std::string              id,
        Scope                    scope,
        std::vector<Evidence>    ev,
        Evidence                 min,
        std::vector<std::string> facts,
        std::vector<std::string> caps,
        std::vector<std::string> messages,
        std::string              en,
        std::string              ru,
        std::string              profile = "correctness"
    )
    {
        RuleDescriptor d;
        d.id                    = std::move(id);
        d.version               = 1;
        d.scope                 = scope;
        d.facts                 = std::move(facts);
        d.required_capabilities = std::move(caps);
        d.evidence              = std::move(ev);
        d.default_minimum       = min;
        d.default_severity      = Severity::Warning;
        d.fix                   = FixClass::None;
        d.budget                = "flow";
        d.messages              = std::move(messages);
        d.profile               = std::move(profile);
        d.behavioural           = true;
        d.summary_en            = std::move(en);
        d.summary_ru            = std::move(ru);
        return d;
    }

    // Names declared by DeclaratorId nodes: the variables a rule may reason
    // about.
    [[nodiscard]] inline std::set<std::string> declared_names(Tree const& t)
    {
        std::set<std::string> s;
        for (std::uint32_t n = 0; n < t.count(); ++n)
        {
            if (t.is(n, "DeclaratorId"))
            {
                auto tk = t.tokens(n);
                if (!tk.empty())
                {
                    s.insert(std::string(t.text(tk.back())));
                }
            }
        }
        return s;
    }

    // ───────────────────────── R04 flow.unsequenced-write
    // ─────────────────────────

    class UnsequencedWriteRule final : public Rule
    {
      public:

        UnsequencedWriteRule()
            : d_(describe(
                  "flow.unsequenced-write",
                  Scope::FunctionInstance,
                  {Evidence::Must, Evidence::Witness, Evidence::Possible},
                  Evidence::Witness,
                  {"syntax_roles", "declared_names"},
                  {"syntax"},
                  {"unsequenced_write"},
                  "Two potentially conflicting accesses of one scalar are not "
                  "sequenced.",
                  "Два потенциально конфликтующих обращения к одному скаляру "
                  "не упорядочены."
              ))
        {}

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            if (!need_syntax(ctx, d_.id, out))
            {
                return;
            }
            Tree t{ctx.unit, ctx.unit.syntax.value};
            auto vars = declared_names(t);

            // Operators whose operands are unsequenced in C++17 and later.
            // `<<`, `>>`, `&&`, `||`, `,` and `?:` sequence their operands;
            // assignment orders right before left.
            static std::set<std::string_view, std::less<>> const binary = {
                "AdditiveExpression",
                "MultiplicativeExpression",
                "RelationalExpression",
                "EqualityExpression",
                "CompareExpression",
                "AndExpression",
                "InclusiveOrExpression",
                "ExclusiveOrExpression",
                "PmExpression"
            };

            for (std::uint32_t n = 0; n < t.count(); ++n)
            {
                if (!binary.contains(t.kind(n)))
                {
                    continue;
                }
                auto const& kids = t.kids(n);
                if (kids.size() != 3 || !t.is_token(kids[1]))
                {
                    continue;
                }
                std::vector<Access> left, right;
                collect(t, vars, kids[0], false, left);
                collect(t, vars, kids[2], false, right);
                bool any_write = std::ranges::any_of(
                                     left,
                                     [](Access const& a)
                                     {
                                         return a.write;
                                     }
                                 )
                                 || std::ranges::any_of(
                                     right,
                                     [](Access const& a)
                                     {
                                         return a.write;
                                     }
                                 );
                if (!any_write)
                {
                    continue;
                }
                out.object(ObjectState::Complete);

                std::set<std::string> reported;
                auto report = [&](Access const& w, Access const& o)
                {
                    if (!reported.insert(w.name).second)
                    {
                        return;
                    }
                    bool      conditional = w.cond || o.cond;
                    Candidate c;
                    c.rule         = d_.id;
                    c.rule_version = d_.version;
                    c.message      = "unsequenced_write";
                    c.arguments    = {
                        {"object", w.name},
                        {"operator", std::string(t.text(kids[1]))}
                    };
                    c.primary = t.span(w.node);
                    c.evidence =
                        conditional ? Evidence::Witness : Evidence::Must;
                    if (conditional)
                    {
                        c.condition = "the access sits on a conditionally "
                                      "evaluated operand";
                    }
                    c.anchor =
                        "binary/" + std::string(t.kind(n)) + "/" + w.name;
                    c.owner   = ctx.unit.path;
                    c.context = std::string(t.text(n));
                    c.trace.push_back(TraceStep{"write", t.span(w.node)});
                    c.trace.push_back(
                        TraceStep{"conflicting_access", t.span(o.node)}
                    );
                    c.assumptions = {
                        "same-name-same-object-in-one-full-expression"
                    };
                    out.candidates.push_back(std::move(c));
                };
                for (auto const& w : left)
                {
                    if (w.write)
                    {
                        for (auto const& o : right)
                        {
                            if (o.name == w.name)
                            {
                                report(w, o);
                                break;
                            }
                        }
                    }
                }
                for (auto const& w : right)
                {
                    if (w.write)
                    {
                        for (auto const& o : left)
                        {
                            if (o.name == w.name)
                            {
                                report(w, o);
                                break;
                            }
                        }
                    }
                }
            }
        }

      private:

        struct Access
        {
            std::string   name;
            bool          write;
            bool          cond;
            std::uint32_t node;
        };

        static void collect(
            Tree const&                  t,
            std::set<std::string> const& vars,
            std::uint32_t                n,
            bool                         cond,
            std::vector<Access>&         out
        )
        {
            auto k = t.kind(n);
            if (k == "LambdaExpression"
                || contains_any(
                    k,
                    {"Sizeof", "Alignof", "Noexcept", "Typeid", "Decltype"}
                ))
            {
                return;
            }
            if (k == "IdExpression")
            {
                auto name = t.id_name(n);
                if (name.empty() || !vars.contains(name))
                {
                    return;
                }
                auto p     = t.parent(n);
                bool write = false;
                if (p >= 0)
                {
                    auto        pu    = static_cast<std::uint32_t>(p);
                    auto        pk    = t.kind(pu);
                    auto const& pkids = t.kids(pu);
                    if ((pk == "PostIncrementExpression"
                         || pk == "PostDecrementExpression")
                        && !pkids.empty() && pkids[0] == n)
                    {
                        write = true;
                    }
                    else if (
                        pk == "UnaryExpression" && pkids.size() == 2
                        && pkids[1] == n
                        && (t.tok_is(pkids[0], "++")
                            || t.tok_is(pkids[0], "--"))
                    )
                    {
                        write = true;
                    }
                    else if (
                        pk == "AssignmentExpression" && !pkids.empty()
                        && pkids[0] == n
                    )
                    {
                        write = true;
                    }
                    else if (
                        pk == "FunctionCallExpression" && !pkids.empty()
                        && pkids[0] == n
                    )
                    {
                        return;  // callee, not an object
                    }
                    else if (
                        pk == "ClassMemberAccessExpression" && pkids.size() == 3
                        && pkids[2] == n
                    )
                    {
                        return;  // member name
                    }
                }
                out.push_back(Access{name, write, cond, n});
                return;
            }
            bool conditional_kind =
                k == "LogicalAndExpression" || k == "LogicalOrExpression"
                || k == "ConditionalExpression" || k == "TernaryExpression";
            auto const& kids = t.kids(n);
            for (std::size_t i = 0; i < kids.size(); ++i)
            {
                collect(
                    t,
                    vars,
                    kids[i],
                    cond || (conditional_kind && i >= 1),
                    out
                );
            }
        }

        RuleDescriptor d_;
    };

    // ───────────────────────── R02 coro.lock-across-suspend
    // ─────────────────────────

    class LockAcrossSuspendRule final : public Rule
    {
      public:

        LockAcrossSuspendRule()
            : d_(describe(
                  "coro.lock-across-suspend",
                  Scope::FunctionInstance,
                  {Evidence::Must, Evidence::Witness, Evidence::Possible},
                  Evidence::Witness,
                  {"syntax_roles", "library_model"},
                  {"syntax"},
                  {"lock_across_suspend"},
                  "A resource that must not be held across suspension is held "
                  "at a possible suspend point.",
                  "Ресурс, который нельзя удерживать при приостановке, "
                  "удерживается в возможной точке приостановки."
              ))
        {}

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            if (!need_syntax(ctx, d_.id, out))
            {
                return;
            }
            Tree                t{ctx.unit, ctx.unit.syntax.value};
            ProjectFacts const& pf =
                ctx.project ? *ctx.project : default_facts();
            for (std::uint32_t n = 0; n < t.count(); ++n)
            {
                if (!t.is(n, "FunctionDefinition"))
                {
                    continue;
                }
                for (auto k : t.kids(n))
                {
                    if (t.is(k, "CompoundStatement"))
                    {
                        scan(t, pf, ctx, k, {}, out);
                    }
                }
            }
        }

      private:

        struct Held
        {
            std::string   name, type;
            std::uint32_t decl;
            bool          maybe;
        };

        static ProjectFacts const& default_facts()
        {
            static ProjectFacts f;
            return f;
        }

        [[nodiscard]] static bool is_suspend(Tree const& t, std::uint32_t n)
        {
            auto k = t.kind(n);
            return k == "AwaitExpression" || k == "YieldExpression"
                   || k == "CoYieldExpression" || k == "CoAwaitExpression";
        }

        void scan(
            Tree const&         t,
            ProjectFacts const& pf,
            RuleContext const&  ctx,
            std::uint32_t       block,
            std::vector<Held>   held,
            RuleOutput&         out
        ) const
        {
            for (auto s : t.statements(block))
            {
                if (t.is(s, "SimpleDeclaration"))
                {
                    if (auto type = lock_type(t, pf, s))
                    {
                        auto decl_text = t.text(s);
                        bool defer     = decl_text.find("defer_lock")
                                         != std::string_view::npos;
                        bool maybe     = decl_text.find("try_to_lock")
                                         != std::string_view::npos;
                        if (!defer)
                        {
                            for (auto name_node : declarator_ids(t, s))
                            {
                                auto tk = t.tokens(name_node);
                                if (!tk.empty())
                                {
                                    held.push_back(
                                        Held{
                                            std::string(t.text(tk.back())),
                                            *type,
                                            s,
                                            maybe
                                        }
                                    );
                                }
                            }
                        }
                    }
                    visit(t, pf, ctx, s, held, out);  // an initializer may
                                                      // itself suspend
                    continue;
                }
                if (t.is(s, "ExpressionStatement"))
                {
                    auto tk = t.tokens(s);
                    if (tk.size() >= 5 && t.tok_is(tk[1], ".")
                        && t.tok_is(tk[2], "unlock"))
                    {
                        auto name = std::string(t.text(tk[0]));
                        std::erase_if(
                            held,
                            [&](Held const& h)
                            {
                                return h.name == name;
                            }
                        );
                        continue;
                    }
                }
                visit(t, pf, ctx, s, held, out);
            }
        }

        void visit(
            Tree const&              t,
            ProjectFacts const&      pf,
            RuleContext const&       ctx,
            std::uint32_t            s,
            std::vector<Held> const& held,
            RuleOutput&              out
        ) const
        {
            if (t.is(s, "CompoundStatement"))
            {
                scan(t, pf, ctx, s, held, out);
                return;
            }
            t.walk(
                s,
                [&](std::uint32_t x)
                {
                    if (x != s && t.is(x, "LambdaExpression"))
                    {
                        return false;
                    }
                    if (x != s && t.is(x, "CompoundStatement"))
                    {
                        scan(t, pf, ctx, x, held, out);
                        return false;
                    }
                    if (is_suspend(t, x))
                    {
                        out.object(ObjectState::Complete);
                        if (t.text(x).find("suspend_never")
                            != std::string_view::npos)
                        {
                            return true;  // known not to suspend
                        }
                        for (auto const& h : held)
                        {
                            Candidate c;
                            c.rule         = d_.id;
                            c.rule_version = d_.version;
                            c.message      = "lock_across_suspend";
                            c.arguments    = {
                                {"object", h.name},
                                {"type", h.type}
                            };
                            c.primary  = t.span(x);
                            c.evidence = Evidence::Witness;
                            c.anchor   = "suspend/" + h.name;
                            c.owner    = ctx.unit.path;
                            c.context  = std::string(t.text(x));
                            c.trace.push_back(
                                TraceStep{"acquire", t.span(h.decl)}
                            );
                            c.trace.push_back(
                                TraceStep{"suspend_enter", t.span(x)}
                            );
                            c.assumptions = {
                                "lock-types:" + h.type,
                                "no-proof-that-await_ready-is-true"
                            };
                            if (h.maybe)
                            {
                                c.condition = "try_to_lock succeeded";
                            }
                            out.candidates.push_back(std::move(c));
                        }
                        return true;
                    }
                    return true;
                }
            );
            (void)pf;
        }

        [[nodiscard]] static std::optional<std::string> lock_type(
            Tree const&         t,
            ProjectFacts const& pf,
            std::uint32_t       decl
        )
        {
            // Type part = tokens before the first declarator.
            std::uint64_t limit = t.node(decl).end;
            t.walk(
                decl,
                [&](std::uint32_t x)
                {
                    if (t.is(x, "DeclaratorId") || t.is(x, "InitDeclarator"))
                    {
                        limit = std::min(limit, t.node(x).begin);
                        return false;
                    }
                    return true;
                }
            );
            for (auto tk : t.tokens(decl))
            {
                if (t.node(tk).begin >= limit)
                {
                    break;
                }
                auto s = std::string(t.text(tk));
                if (pf.lock_types.contains(s))
                {
                    return s;
                }
            }
            return std::nullopt;
        }

        [[nodiscard]] static std::vector<std::uint32_t> declarator_ids(
            Tree const&   t,
            std::uint32_t decl
        )
        {
            std::vector<std::uint32_t> v;
            t.walk(
                decl,
                [&](std::uint32_t x)
                {
                    if (t.is(x, "DeclaratorId"))
                    {
                        v.push_back(x);
                        return false;
                    }
                    // do not look into initializers
                    return !t.is(x, "BracedInitList")
                           && !t.is(x, "BraceOrEqualInitializer");
                }
            );
            return v;
        }

        RuleDescriptor d_;
    };

    // ───────────────────────── R07 init.invalid-read ─────────────────────────

    class InvalidReadRule final : public Rule
    {
      public:

        InvalidReadRule()
            : d_(describe(
                  "init.invalid-read",
                  Scope::FunctionInstance,
                  {Evidence::Must, Evidence::Witness, Evidence::Possible},
                  Evidence::Witness,
                  {"syntax_roles", "initialization"},
                  {"syntax"},
                  {"invalid_read"},
                  "Read of a value with an indeterminate origin.",
                  "Чтение значения с неопределённым происхождением."
              ))
        {}

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            if (!need_syntax(ctx, d_.id, out))
            {
                return;
            }
            Tree t{ctx.unit, ctx.unit.syntax.value};
            for (std::uint32_t n = 0; n < t.count(); ++n)
            {
                if (!t.is(n, "FunctionDefinition"))
                {
                    continue;
                }
                for (auto k : t.kids(n))
                {
                    if (t.is(k, "CompoundStatement"))
                    {
                        block(t, ctx, k, out);
                    }
                }
            }
        }

      private:

        void block(
            Tree const&        t,
            RuleContext const& ctx,
            std::uint32_t      blk,
            RuleOutput&        out
        ) const
        {
            auto stmts = t.statements(blk);
            for (std::size_t i = 0; i < stmts.size(); ++i)
            {
                auto s = stmts[i];
                if (t.is(s, "CompoundStatement"))
                {
                    block(t, ctx, s, out);
                    continue;
                }
                if (!t.is(s, "SimpleDeclaration"))
                {
                    continue;
                }
                if (!scalar_type(t, s))
                {
                    continue;
                }
                for (auto id : uninitialised(t, s))
                {
                    auto name = std::string(t.text(t.tokens(id).back()));
                    analyse(t, ctx, stmts, i, s, id, name, out);
                }
            }
            // nested blocks inside control flow
            for (auto s : stmts)
            {
                if (!t.is(s, "SimpleDeclaration")
                    && !t.is(s, "CompoundStatement"))
                {
                    t.walk(
                        s,
                        [&](std::uint32_t x)
                        {
                            if (x != s && t.is(x, "LambdaExpression"))
                            {
                                return false;
                            }
                            if (x != s && t.is(x, "CompoundStatement"))
                            {
                                block(t, ctx, x, out);
                                return false;
                            }
                            return true;
                        }
                    );
                }
            }
        }

        // Only plain builtin scalar types of automatic storage. `unsigned char`
        // keeps the byte-copy exception.
        [[nodiscard]] static bool scalar_type(Tree const& t, std::uint32_t decl)
        {
            static std::set<std::string_view, std::less<>> const builtin = {
                "int",
                "short",
                "long",
                "char",
                "signed",
                "unsigned",
                "float",
                "double",
                "bool",
                "wchar_t",
                "char8_t",
                "char16_t",
                "char32_t"
            };
            std::uint64_t limit = t.node(decl).end;
            t.walk(
                decl,
                [&](std::uint32_t x)
                {
                    if (t.is(x, "DeclaratorId") || t.is(x, "InitDeclarator")
                        || t.is(x, "PtrDeclarator")
                        || t.is(x, "NoptrDeclarator"))
                    {
                        limit = std::min(limit, t.node(x).begin);
                        return false;
                    }
                    return true;
                }
            );
            bool any = false, uns = false, ch = false;
            for (auto tk : t.tokens(decl))
            {
                if (t.node(tk).begin >= limit)
                {
                    break;
                }
                auto s = t.text(tk);
                if (s == "[" || s == "[[")
                {
                    return false;
                }
                if (s == "unsigned")
                {
                    uns = true;
                }
                if (s == "char")
                {
                    ch = true;
                }
                if (builtin.contains(s))
                {
                    any = true;
                    continue;
                }
                return false;  // static, const, typedef names, auto, ...
            }
            return any && !(uns && ch);
        }

        // Declarator ids without an initializer and without array/function
        // shape.
        [[nodiscard]] static std::vector<std::uint32_t> uninitialised(
            Tree const&   t,
            std::uint32_t decl
        )
        {
            std::vector<std::uint32_t> v;
            for (auto k : t.kids(decl))
            {
                if (t.is(k, "DeclaratorId"))
                {
                    v.push_back(k);
                }
                else if (t.is(k, "PtrDeclarator"))
                {
                    for (auto x : t.kids(k))
                    {
                        if (t.is(x, "DeclaratorId"))
                        {
                            v.push_back(x);
                        }
                    }
                }
                else if (t.is(k, "InitDeclaratorList"))
                {
                    for (auto x : t.kids(k))
                    {
                        if (t.is(x, "DeclaratorId"))
                        {
                            v.push_back(x);
                        }
                    }
                }
            }
            return v;
        }

        static void analyse(
            Tree const&                       t,
            RuleContext const&                ctx,
            std::vector<std::uint32_t> const& stmts,
            std::size_t                       decl_index,
            std::uint32_t                     decl,
            std::uint32_t                     id,
            std::string const&                name,
            RuleOutput&                       out
        )
        {
            bool straight = true;  // every statement before the use is plain
                                   // straight-line code
            for (std::size_t j = decl_index + 1; j < stmts.size(); ++j)
            {
                auto                       s = stmts[j];
                std::vector<std::uint32_t> uses;
                t.walk(
                    s,
                    [&](std::uint32_t x)
                    {
                        if (t.is(x, "LambdaExpression"))
                        {
                            if (t.text(x).find(name) != std::string_view::npos)
                            {
                                uses.push_back(x);
                            }
                            return false;
                        }
                        if (t.id_name(x) == name)
                        {
                            uses.push_back(x);
                        }
                        return true;
                    }
                );
                bool plain = t.is(s, "ExpressionStatement")
                             || t.is(s, "SimpleDeclaration")
                             || t.is(s, "JumpStatement");
                if (uses.empty())
                {
                    if (!plain)
                    {
                        straight = false;
                    }
                    if (t.is(s, "JumpStatement"))
                    {
                        out.object(ObjectState::Complete);
                        return;
                    }  // function ends first
                    continue;
                }
                if (!plain)
                {
                    out.object(ObjectState::Partial);
                    out.gaps.push_back(make_gap(
                        "init.invalid-read",
                        ctx.unit,
                        GapReason::UnsupportedFeature,
                        "path-sensitive state of '" + name
                            + "' through control flow",
                        "provide CFG events (RFC §09)"
                    ));
                    return;
                }
                // Plain assignment `name = expr;` writes after evaluating expr:
                // only a read inside expr counts.
                std::vector<std::uint32_t> reads;
                bool                       write_first = false;
                if (t.is(s, "ExpressionStatement"))
                {
                    for (auto k : t.kids(s))
                    {
                        if (t.is(k, "AssignmentExpression")
                            && t.kids(k).size() == 3
                            && t.id_name(t.kids(k)[0]) == name
                            && t.tok_is(t.kids(k)[1], "="))
                        {
                            write_first = true;
                            for (auto u : uses)
                            {
                                if (u != t.kids(k)[0])
                                {
                                    reads.push_back(u);
                                }
                            }
                        }
                    }
                }
                if (!write_first)
                {
                    reads = uses;
                }
                if (reads.empty())
                {
                    out.object(
                        ObjectState::Complete
                    );  // initialised by assignment before any read
                    return;
                }
                auto r = reads.front();
                if (!pure_read(t, r, s))
                {
                    out.object(ObjectState::Partial);
                    out.gaps.push_back(make_gap(
                        "init.invalid-read",
                        ctx.unit,
                        GapReason::UnsupportedFeature,
                        "effect of passing/aliasing '" + name
                            + "' (argument, address-of, member access)",
                        "provide callee summaries (RFC §11)"
                    ));
                    return;
                }
                out.object(ObjectState::Complete);
                Candidate c;
                c.rule         = "init.invalid-read";
                c.rule_version = 1;
                c.message      = "invalid_read";
                c.arguments    = {
                    {"object", name},
                    {"classification", "erroneous-behavior"}
                };
                c.primary  = t.span(r);
                c.evidence = straight ? Evidence::Must : Evidence::Witness;
                if (!straight)
                {
                    c.condition =
                        "the statements before the read do not diverge";
                }
                c.anchor  = "read/" + name;
                c.owner   = ctx.unit.path;
                c.context = std::string(t.text(s));
                c.trace.push_back(TraceStep{"declaration", t.span(id)});
                c.trace.push_back(TraceStep{"read", t.span(r)});
                c.assumptions = {
                    "erroneous-behavior:cpp26",
                    "no-[[indeterminate]]",
                    "automatic-storage"
                };
                (void)decl;
                out.candidates.push_back(std::move(c));
                return;
            }
            out.object(ObjectState::Complete);  // never used
        }

        // The read feeds plain arithmetic, a return value or the initializer of
        // another object.
        [[nodiscard]] static bool pure_read(
            Tree const&   t,
            std::uint32_t id,
            std::uint32_t stmt
        )
        {
            static std::set<std::string_view, std::less<>> const pure = {
                "AdditiveExpression",
                "MultiplicativeExpression",
                "ShiftExpression",
                "RelationalExpression",
                "EqualityExpression",
                "CompareExpression",
                "AndExpression",
                "InclusiveOrExpression",
                "ExclusiveOrExpression",
                "PrimaryExpression",
                "ParenthesizedExpression",
                "JumpStatement",
                "InitDeclarator",
                "BraceOrEqualInitializer",
                "ExpressionStatement",
                "SimpleDeclaration",
                "Expression",
                "PostIncrementExpression",
                "PostDecrementExpression"
            };
            auto child = id;
            for (auto p = t.parent(id); p >= 0;
                 p      = t.parent(static_cast<std::uint32_t>(p)))
            {
                auto pu = static_cast<std::uint32_t>(p);
                auto k  = t.kind(pu);
                if (k == "AssignmentExpression")
                {
                    if (t.kids(pu)[0] == child)
                    {
                        if (!t.tok_is(t.kids(pu)[1], "="))
                        { /* compound: reads the old value */
                        }
                    }
                }
                else if (k == "UnaryExpression")
                {
                    auto op = t.text(t.kids(pu)[0]);
                    if (op == "&" || op == "*")
                    {
                        return false;
                    }
                }
                else if (!pure.contains(k))
                {
                    return false;
                }
                if (pu == stmt)
                {
                    return true;
                }
                child = pu;
            }
            return false;
        }

        RuleDescriptor d_;
    };

    // ───────────────────────── R03 contract.observable-effect
    // ─────────────────────────

    class ObservableEffectRule final : public Rule
    {
      public:

        ObservableEffectRule()
            : d_(describe(
                  "contract.observable-effect",
                  Scope::Declaration,
                  {Evidence::Witness, Evidence::Possible},
                  Evidence::Witness,
                  {"syntax_roles", "library_model", "effects"},
                  {"syntax", "effects"},
                  {"observable_effect"},
                  "A contract predicate may depend on an observable side "
                  "effect.",
                  "Предикат контракта может зависеть от наблюдаемого побочного "
                  "эффекта."
              ))
        {}

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            if (!need_syntax(ctx, d_.id, out))
            {
                return;
            }
            Tree         t{ctx.unit, ctx.unit.syntax.value};
            ProjectFacts fallback;
            auto const&  pf = ctx.project ? *ctx.project : fallback;
            for (std::uint32_t n = 0; n < t.count(); ++n)
            {
                auto k = t.kind(n);
                if (k != "PreconditionSpecifier"
                    && k != "PostconditionSpecifier"
                    && k != "ContractAssertStatement")
                {
                    continue;
                }
                predicate(t, pf, ctx, n, out);
            }
        }

      private:

        void predicate(
            Tree const&         t,
            ProjectFacts const& pf,
            RuleContext const&  ctx,
            std::uint32_t       spec,
            RuleOutput&         out
        ) const
        {
            bool                  found = false, unknown = false;
            std::set<std::string> unknown_callees;
            auto                  emit =
                [&](std::uint32_t at, std::string what, std::string kind)
            {
                found = true;
                Candidate c;
                c.rule         = d_.id;
                c.rule_version = d_.version;
                c.message      = "observable_effect";
                c.arguments    = {{"effect", what}, {"kind", kind}};
                c.primary      = t.span(at);
                c.evidence     = Evidence::Witness;
                c.anchor       = "contract/" + kind;
                c.owner        = ctx.unit.path;
                c.context      = std::string(t.text(spec));
                c.trace.push_back(
                    TraceStep{"contract_predicate", t.span(spec)}
                );
                c.trace.push_back(TraceStep{"effect", t.span(at)});
                c.assumptions = {
                    "predicate-may-be-evaluated",
                    "library-model:configured-effects"
                };
                out.candidates.push_back(std::move(c));
            };
            t.walk(
                spec,
                [&](std::uint32_t x)
                {
                    if (t.is(x, "LambdaExpression"))
                    {
                        return false;
                    }
                    auto k = t.kind(x);
                    if (k == "AssignmentExpression")
                    {
                        emit(
                            x,
                            std::string(t.text(t.kids(x)[0])),
                            "assignment"
                        );
                    }
                    else if (
                        k == "PostIncrementExpression"
                        || k == "PostDecrementExpression"
                    )
                    {
                        emit(x, std::string(t.text(x)), "increment");
                    }
                    else if (
                        k == "UnaryExpression" && t.kids(x).size() == 2
                        && (t.tok_is(t.kids(x)[0], "++")
                            || t.tok_is(t.kids(x)[0], "--"))
                    )
                    {
                        emit(x, std::string(t.text(x)), "increment");
                    }
                    else if (
                        k == "FunctionCallExpression" && !t.kids(x).empty()
                    )
                    {
                        auto callee = t.squeezed(t.kids(x)[0]);
                        auto last   = callee.substr(
                            callee.rfind("::") == std::string::npos
                                ? 0
                                : callee.rfind("::") + 2
                        );
                        if (pf.effect_calls.contains(callee)
                            || pf.effect_calls.contains(last))
                        {
                            emit(x, callee, "call");
                        }
                        else if (
                            pf.pure_calls.contains(callee)
                            || pf.pure_calls.contains(last)
                        )
                        {
                        }
                        else if (!t.is(
                                     t.kids(x)[0],
                                     "ClassMemberAccessExpression"
                                 ))
                        {
                            unknown = true;
                            unknown_callees.insert(callee);
                        }
                        else
                        {
                            unknown = true;
                            unknown_callees.insert(callee);
                        }
                    }
                    return true;
                }
            );
            if (unknown)
            {
                // Declarations alone do not prove an effect; the object stays
                // partial (RFC §13, R03).
                for (auto const& cal : unknown_callees)
                {
                    out.gaps.push_back(make_gap(
                        d_.id,
                        ctx.unit,
                        GapReason::MissingProfile,
                        "effect model of callee '" + cal + "'",
                        "list it under [models] observable_calls or pure_calls "
                        "in lint.toml"
                    ));
                }
            }
            out.object(
                unknown && !found ? ObjectState::Partial : ObjectState::Complete
            );
        }

        RuleDescriptor d_;
    };

    // ───────────────────────── R06 port.template-pack-index
    // ─────────────────────────

    class TemplatePackIndexRule final : public Rule
    {
      public:

        TemplatePackIndexRule()
            : d_(describe(
                  "port.template-pack-index",
                  Scope::Declaration,
                  {Evidence::Fact},
                  Evidence::Fact,
                  {"syntax_roles", "dialect_matrix"},
                  {"syntax"},
                  {"pack_index_not_portable"},
                  "A form of the current edition is not available in a "
                  "portability target.",
                  "Форма текущей редакции недоступна в целевой редакции "
                  "переносимости.",
                  ""
              ))
        {}

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            if (!ctx.project || ctx.project->portable_to.empty())
            {
                out.unknown_scope = true;
                out.gaps.push_back(make_gap(
                    d_.id,
                    ctx.unit,
                    GapReason::MissingProfile,
                    "portable_to targets",
                    "set portable_to in lint.toml"
                ));
                return;
            }
            if (!need_syntax(ctx, d_.id, out))
            {
                return;
            }
            Tree t{ctx.unit, ctx.unit.syntax.value};
            // The pack-index template name exists in cpp29@n5054 and is absent
            // in cpp26@n5050 (RFC §7.3).
            bool const  current_has = ctx.unit.dialect.starts_with("cpp29");
            std::string target;
            for (auto const& p : ctx.project->portable_to)
            {
                if (p.starts_with("cpp26"))
                {
                    target = p;
                    break;
                }
            }
            for (std::uint32_t n = 0; n < t.count(); ++n)
            {
                if (!t.is(n, "PackIndexTemplateName"))
                {
                    continue;
                }
                out.object(ObjectState::Complete);
                if (!current_has || target.empty())
                {
                    continue;
                }
                Candidate c;
                c.rule         = d_.id;
                c.rule_version = d_.version;
                c.message      = "pack_index_not_portable";
                c.arguments    = {
                    {"form", std::string(t.text(n))},
                    {"target", target},
                    {"current", ctx.unit.dialect}
                };
                c.primary  = t.span(n);
                c.evidence = Evidence::Fact;
                c.anchor   = "pack-index-template-name";
                c.owner    = ctx.unit.path;
                c.context  = std::string(t.text(n));
                out.candidates.push_back(std::move(c));
            }
        }

      private:

        RuleDescriptor d_;
    };

    // ───────────────────────── R05 project.odr-divergence
    // ─────────────────────────

    class OdrDivergenceRule final : public Rule
    {
      public:

        OdrDivergenceRule()
            : d_(describe(
                  "project.odr-divergence",
                  Scope::Program,
                  {Evidence::Fact, Evidence::Witness},
                  Evidence::Witness,
                  {"syntax_roles", "definition_tokens", "program_membership"},
                  {"program", "syntax"},
                  {"odr_divergence"},
                  "Definitions of one inline entity differ between units of "
                  "one program.",
                  "Определения одной inline-сущности различаются между "
                  "единицами одной программы."
              ))
        {}

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const&, RuleOutput&) const override
        {}

        void check_program(
            ProgramContext const& pc,
            RuleOutput&           out
        ) const override
        {
            if (!pc.link_set_known)
            {
                out.unknown_scope = true;
                Gap g;
                g.rule       = d_.id;
                g.program    = pc.program;
                g.scope      = "program";
                g.reason     = GapReason::MissingLinkSet;
                g.dependency = "the set of units that are linked together "
                               "(manifest `programs`)";
                g.action = "run with --project so that the program membership "
                           "is known";
                out.gaps.push_back(std::move(g));
                return;
            }

            struct Def
            {
                UnitView const*          unit;
                std::vector<std::string> tokens;
                std::vector<Span>        spans;
            };

            std::map<std::string, std::vector<Def>> by_entity;
            for (auto const* u : pc.units)
            {
                if (u->named_module)
                {
                    continue;  // entities of different named modules are never
                               // merged by spelling
                }
                if (!u->syntax.ready() || u->syntax.value.empty())
                {
                    out.unknown_scope = true;
                    out.gaps.push_back(
                        Gap{d_.id,
                            pc.program,
                            u->path,
                            u->syntax.reason,
                            "syntax skeleton of " + u->path,
                            "make the unit parse and type-check",
                            u->file}
                    );
                    continue;
                }
                Tree t{*u, u->syntax.value};
                for (std::uint32_t n = 0; n < t.count(); ++n)
                {
                    if (!t.is(n, "FunctionDefinition"))
                    {
                        continue;
                    }
                    if (auto key = entity_key(t, n))
                    {
                        Def d;
                        d.unit = u;
                        for (auto tk : t.tokens(n))
                        {
                            d.tokens.emplace_back(t.text(tk));
                            d.spans.push_back(t.span(tk));
                        }
                        by_entity[*key].push_back(std::move(d));
                    }
                }
            }
            for (auto const& [key, defs] : by_entity)
            {
                out.object(ObjectState::Complete);
                for (std::size_t i = 1; i < defs.size(); ++i)
                {
                    if (defs[i].unit->file == defs[0].unit->file)
                    {
                        continue;
                    }
                    auto const& a = defs[0];
                    auto const& b = defs[i];
                    std::size_t d = 0;
                    while (d < a.tokens.size() && d < b.tokens.size()
                           && a.tokens[d] == b.tokens[d])
                    {
                        ++d;
                    }
                    if (d == a.tokens.size() && d == b.tokens.size())
                    {
                        continue;
                    }
                    Candidate c;
                    c.rule         = d_.id;
                    c.rule_version = d_.version;
                    c.message      = "odr_divergence";
                    c.arguments    = {
                        {"entity", key},
                        {"first", a.unit->path},
                        {"second", b.unit->path}
                    };
                    c.primary =
                        d < b.spans.size() ? b.spans[d] : b.spans.back();
                    c.evidence = Evidence::Witness;
                    c.anchor   = "inline-definition/" + key;
                    c.owner    = key;
                    c.context  = d < b.tokens.size() ? b.tokens[d]
                                                     : std::string("<end>");
                    c.trace.push_back(
                        TraceStep{
                            "definition",
                            d < a.spans.size() ? a.spans[d] : a.spans.back()
                        }
                    );
                    c.trace.push_back(
                        TraceStep{"differing_definition", c.primary}
                    );
                    c.assumptions = {
                        "entity-identity-by-qualified-name-and-parameter-"
                        "tokens",
                        "token-equality-does-not-prove-odr-compliance"
                    };
                    out.candidates.push_back(std::move(c));
                }
            }
        }

      private:

        // Namespace-scope `inline` function with external linkage; identity =
        // qualified name + parameter tokens.
        [[nodiscard]] static std::optional<std::string> entity_key(
            Tree const&   t,
            std::uint32_t fn
        )
        {
            auto const& kids       = t.kids(fn);
            bool        has_inline = false, internal = false;
            for (auto k : kids)
            {
                if (t.is(k, "CompoundStatement") || t.is(k, "NoptrDeclarator")
                    || t.is(k, "PtrDeclarator") || t.is(k, "Declarator"))
                {
                    break;
                }
                for (auto tk : t.tokens(k))
                {
                    auto s = t.text(tk);
                    if (s == "inline")
                    {
                        has_inline = true;
                    }
                    if (s == "static")
                    {
                        internal = true;
                    }
                }
            }
            if (!has_inline || internal)
            {
                return std::nullopt;
            }
            // members, templates and local classes are out of scope for v1
            if (t.has_ancestor(fn, "ClassSpecifier")
                || t.has_ancestor(fn, "TemplateDeclaration"))
            {
                return std::nullopt;
            }
            std::optional<std::uint32_t> id, params;
            t.walk(
                fn,
                [&](std::uint32_t x)
                {
                    if (t.is(x, "CompoundStatement"))
                    {
                        return false;
                    }
                    if (!id && t.is(x, "DeclaratorId"))
                    {
                        id = x;
                    }
                    if (!params && t.is(x, "ParametersAndQualifiers"))
                    {
                        params = x;
                    }
                    return true;
                }
            );
            if (!id || !params)
            {
                return std::nullopt;
            }
            auto ns = namespace_path(t.u, t.node(fn).begin);
            if (!ns)
            {
                return std::nullopt;  // unnamed namespace: internal linkage
            }
            return *ns + t.squeezed(*id) + t.squeezed(*params);
        }

        // Enclosing named namespaces by bracket tracking over the lossless
        // tokens; nullopt inside an unnamed namespace.
        [[nodiscard]] static std::optional<std::string> namespace_path(
            UnitView const& u,
            std::uint64_t   pos
        )
        {
            struct Frame
            {
                std::string name;
                int         depth;
                bool        anonymous;
            };

            std::vector<Frame> stack;
            int                depth = 0;
            auto const&        tk    = u.tokens;
            auto               txt   = [&](Tok const& x)
            {
                return std::string_view(u.bytes).substr(
                    x.begin,
                    x.end - x.begin
                );
            };
            for (std::size_t i = 0; i < tk.size() && tk[i].begin < pos; ++i)
            {
                auto c = tk[i].cls;
                if (c == TokClass::Whitespace || c == TokClass::NewLine
                    || c == TokClass::LineComment
                    || c == TokClass::BlockComment)
                {
                    continue;
                }
                auto s = txt(tk[i]);
                if (s == "namespace")
                {
                    std::string name;
                    std::size_t j = i + 1;
                    for (; j < tk.size(); ++j)
                    {
                        auto cj = tk[j].cls;
                        if (cj == TokClass::Whitespace
                            || cj == TokClass::NewLine
                            || cj == TokClass::LineComment
                            || cj == TokClass::BlockComment)
                        {
                            continue;
                        }
                        auto sj = txt(tk[j]);
                        if (cj == TokClass::Identifier || sj == "::"
                            || sj == "inline")
                        {
                            if (sj != "inline")
                            {
                                name += sj;
                            }
                            continue;
                        }
                        break;
                    }
                    if (j < tk.size() && tk[j].cls == TokClass::OpenBrace)
                    {
                        ++depth;
                        stack.push_back(Frame{name, depth, name.empty()});
                        i = j;
                    }
                    continue;  // `namespace a = b;` has no brace and is skipped
                }
                if (tk[i].cls == TokClass::OpenBrace)
                {
                    ++depth;
                }
                else if (tk[i].cls == TokClass::CloseBrace)
                {
                    if (!stack.empty() && stack.back().depth == depth)
                    {
                        stack.pop_back();
                    }
                    --depth;
                }
            }
            std::string path;
            for (auto const& f : stack)
            {
                if (f.anonymous)
                {
                    return std::nullopt;
                }
                path += f.name + "::";
            }
            return path;
        }

        RuleDescriptor d_;
    };

    // ───────────────────────── R01 life.expired-view ─────────────────────────

    class ExpiredViewRule final : public Rule
    {
      public:

        ExpiredViewRule()
            : d_(describe(
                  "life.expired-view",
                  Scope::FunctionInstance,
                  {Evidence::Must, Evidence::Witness, Evidence::Possible},
                  Evidence::Witness,
                  {"syntax_roles", "view_origin", "lifetime", "summary"},
                  {"syntax"},
                  {"expired_read", "origin", "lifetime_end", "propagation"},
                  "Read through a non-owning view whose owner's lifetime has "
                  "ended.",
                  "Чтение через невладеющее представление после окончания "
                  "жизни владельца."
              ))
        {}

        [[nodiscard]] RuleDescriptor const& descriptor() const noexcept override
        {
            return d_;
        }

        void check(RuleContext const& ctx, RuleOutput& out) const override
        {
            if (!need_syntax(ctx, d_.id, out))
            {
                return;
            }
            Tree         t{ctx.unit, ctx.unit.syntax.value};
            ProjectFacts fallback;
            auto const&  pf = ctx.project ? *ctx.project : fallback;

            auto                       fns = functions(t);
            std::map<std::string, int> name_count;
            for (auto const& f : fns)
            {
                ++name_count[f.name];
            }

            // Phase 1: conditional summaries of functions that return a view by
            // value.
            std::map<std::string, Summary> summaries;
            for (auto const& f : fns)
            {
                if (!returns_view(t, pf, f))
                {
                    continue;
                }
                if (name_count[f.name] > 1)
                {
                    out.object(ObjectState::Partial);
                    out.gaps.push_back(make_gap(
                        d_.id,
                        ctx.unit,
                        GapReason::UnknownReturnOrigin,
                        "overload set of '" + f.name + "'",
                        "overload resolution is needed to pick one summary"
                    ));
                    continue;
                }
                bool unknown = false;
                auto s       = summarise(t, pf, f, unknown);
                if (unknown)
                {
                    out.object(ObjectState::Partial);
                    out.gaps.push_back(make_gap(
                        d_.id,
                        ctx.unit,
                        GapReason::UnknownReturnOrigin,
                        "origin of the view returned by '" + f.name + "'",
                        "return a view of a named object or a literal, or "
                        "provide a library model"
                    ));
                    continue;
                }
                out.object(ObjectState::Complete);
                if (s)
                {
                    summaries[f.name] = std::move(*s);
                }
            }

            // Phase 2: callers that bind the result and read it later.
            for (auto const& f : fns)
            {
                if (returns_view(t, pf, f))
                {
                    continue;
                }
                std::size_t before = out.candidates.size();
                scan_caller(t, ctx, summaries, f, out);
                (void)before;
                out.object(ObjectState::Complete);
            }
        }

      private:

        struct Fn
        {
            std::string              name;
            std::uint32_t            node, body;
            std::vector<std::string> params;
        };

        struct Summary
        {
            std::string fn;
            std::string owner;
            std::uint32_t
                owner_decl;  // identifier token of the owner declaration
            std::uint32_t
                borrow;  // argument naming the owner in the return statement
            std::uint32_t ret;  // the return keyword
            std::string
                 cond_text;  // textual path condition, empty if unconditional
            int  cond_param  = -1;
            bool negated     = false;
            bool conditional = false;
        };

        [[nodiscard]] static std::vector<Fn> functions(Tree const& t)
        {
            std::vector<Fn> v;
            for (std::uint32_t n = 0; n < t.count(); ++n)
            {
                if (!t.is(n, "FunctionDefinition")
                    || t.has_ancestor(n, "ClassSpecifier"))
                {
                    continue;
                }
                Fn f;
                f.node = n;
                f.body = ~0u;
                std::optional<std::uint32_t> id, params;
                for (auto k : t.kids(n))
                {
                    if (t.is(k, "CompoundStatement"))
                    {
                        f.body = k;
                    }
                    t.walk(
                        k,
                        [&](std::uint32_t x)
                        {
                            if (t.is(x, "CompoundStatement"))
                            {
                                return false;
                            }
                            if (!id && t.is(x, "DeclaratorId"))
                            {
                                id = x;
                            }
                            if (!params && t.is(x, "ParametersAndQualifiers"))
                            {
                                params = x;
                            }
                            return true;
                        }
                    );
                }
                if (!id || f.body == ~0u)
                {
                    continue;
                }
                auto tk = t.tokens(*id);
                if (tk.empty())
                {
                    continue;
                }
                bool qualified = tk.size() > 1;
                if (qualified)
                {
                    continue;  // members defined out of line need type lookup
                }
                f.name = std::string(t.text(tk.back()));
                if (params)
                {
                    t.walk(
                        *params,
                        [&](std::uint32_t x)
                        {
                            if (t.is(x, "ParameterDeclaration"))
                            {
                                std::string pname;
                                t.walk(
                                    x,
                                    [&](std::uint32_t y)
                                    {
                                        if (t.is(y, "DeclaratorId"))
                                        {
                                            auto tt = t.tokens(y);
                                            if (!tt.empty())
                                            {
                                                pname = std::string(
                                                    t.text(tt.back())
                                                );
                                            }
                                            return false;
                                        }
                                        return true;
                                    }
                                );
                                f.params.push_back(pname);
                                return false;
                            }
                            return true;
                        }
                    );
                }
                v.push_back(std::move(f));
            }
            return v;
        }

        // Type tokens before the declarator: a by-value view type of the model.
        [[nodiscard]] static bool returns_view(
            Tree const&         t,
            ProjectFacts const& pf,
            Fn const&           f
        )
        {
            std::uint64_t limit = t.node(f.node).end;
            for (auto k : t.kids(f.node))
            {
                if (t.is(k, "NoptrDeclarator") || t.is(k, "PtrDeclarator")
                    || t.is(k, "Declarator") || t.is(k, "DeclaratorId"))
                {
                    limit = t.node(k).begin;
                    break;
                }
            }
            bool view = false;
            for (auto tk : t.tokens(f.node))
            {
                if (t.node(tk).begin >= limit)
                {
                    break;
                }
                auto s = t.text(tk);
                if (s == "&" || s == "*" || s == "&&")
                {
                    return false;
                }
                if (pf.view_types.contains(std::string(s)))
                {
                    view = true;
                }
            }
            return view;
        }

        struct Local
        {
            bool          array;
            std::uint32_t id;
        };

        [[nodiscard]] static std::map<std::string, Local> locals(
            Tree const&         t,
            ProjectFacts const& pf,
            std::uint32_t       body
        )
        {
            std::map<std::string, Local> m;
            t.walk(
                body,
                [&](std::uint32_t x)
                {
                    if (t.is(x, "LambdaExpression"))
                    {
                        return false;
                    }
                    if (!t.is(x, "SimpleDeclaration"))
                    {
                        return true;
                    }
                    bool          is_static = false, owner = false;
                    std::uint64_t limit = t.node(x).end;
                    t.walk(
                        x,
                        [&](std::uint32_t y)
                        {
                            if (t.is(y, "DeclaratorId")
                                || t.is(y, "InitDeclarator")
                                || t.is(y, "NoptrDeclarator")
                                || t.is(y, "PtrDeclarator"))
                            {
                                limit = std::min(limit, t.node(y).begin);
                                return false;
                            }
                            return true;
                        }
                    );
                    for (auto tk : t.tokens(x))
                    {
                        if (t.node(tk).begin >= limit)
                        {
                            break;
                        }
                        auto s = std::string(t.text(tk));
                        if (s == "static" || s == "thread_local"
                            || s == "extern" || s == "constexpr")
                        {
                            is_static = true;
                        }
                        if (pf.owner_types.contains(s))
                        {
                            owner = true;
                        }
                    }
                    if (is_static)
                    {
                        return false;
                    }
                    t.walk(
                        x,
                        [&](std::uint32_t y)
                        {
                            if (t.is(y, "DeclaratorId"))
                            {
                                auto tk = t.tokens(y);
                                if (tk.empty())
                                {
                                    return false;
                                }
                                bool array = false;
                                auto p     = t.parent(y);
                                if (p >= 0)
                                {
                                    for (auto sib :
                                         t.kids(static_cast<std::uint32_t>(p)))
                                    {
                                        if (t.tok_is(sib, "["))
                                        {
                                            array = true;
                                        }
                                    }
                                }
                                if (array || owner)
                                {
                                    m[std::string(t.text(tk.back()))] =
                                        Local{array, tk.back()};
                                }
                                return false;
                            }
                            return !t.is(y, "BraceOrEqualInitializer")
                                   && !t.is(y, "BracedInitList");
                        }
                    );
                    return true;
                }
            );
            return m;
        }

        // Textual path condition of a return statement inside `if (cond) { ...
        // } [else { ... }]` chains.
        static void path_condition(
            Tree const&   t,
            std::uint32_t ret,
            std::uint32_t body,
            Summary&      s,
            Fn const&     f
        )
        {
            std::vector<std::pair<std::string, bool>> conds;  // (text, negated)
            auto                                      child = ret;
            for (auto p = t.parent(ret);
                 p >= 0 && static_cast<std::uint32_t>(p) != body;
                 p = t.parent(static_cast<std::uint32_t>(p)))
            {
                auto pu = static_cast<std::uint32_t>(p);
                if (t.is(pu, "SelectionStatement"))
                {
                    auto const& k = t.kids(pu);
                    if (k.size() < 5 || !t.tok_is(k[0], "if"))
                    {
                        conds.emplace_back("<switch>", false);
                    }
                    else
                    {
                        std::size_t open = k.size(), close = k.size();
                        for (std::size_t i = 0; i < k.size(); ++i)
                        {
                            if (open == k.size() && t.tok_is(k[i], "("))
                            {
                                open = i;
                            }
                            else if (
                                open != k.size() && close == k.size()
                                && t.tok_is(k[i], ")")
                            )
                            {
                                close = i;
                            }
                        }
                        if (open == k.size() || close == k.size())
                        {
                            conds.emplace_back("<condition>", false);
                        }
                        else
                        {
                            auto txt = std::string(
                                std::string_view(t.u.bytes).substr(
                                    static_cast<std::size_t>(
                                        t.node(k[open]).end
                                    ),
                                    static_cast<std::size_t>(
                                        t.node(k[close]).begin
                                        - t.node(k[open]).end
                                    )
                                )
                            );
                            while (!txt.empty()
                                   && (txt.front() == ' ' || txt.front() == '\t'
                                       || txt.front() == '\n'
                                       || txt.front() == '\r'))
                            {
                                txt.erase(txt.begin());
                            }
                            while (!txt.empty()
                                   && (txt.back() == ' ' || txt.back() == '\t'
                                       || txt.back() == '\n'
                                       || txt.back() == '\r'))
                            {
                                txt.pop_back();
                            }
                            bool seen_else = false, in_else = false;
                            for (std::size_t i = close + 1; i < k.size(); ++i)
                            {
                                if (t.tok_is(k[i], "else"))
                                {
                                    seen_else = true;
                                }
                                else if (k[i] == child && seen_else)
                                {
                                    in_else = true;
                                }
                            }
                            conds.emplace_back(txt, in_else);
                        }
                    }
                }
                else if (
                    contains_any(t.kind(pu), {"IterationStatement", "TryBlock"})
                )
                {
                    conds.emplace_back("<loop>", false);
                }
                child = pu;
            }
            if (conds.empty())
            {
                s.conditional = false;
                return;
            }
            s.conditional = true;
            std::reverse(conds.begin(), conds.end());
            if (conds.size() == 1)
            {
                auto const& [txt, neg] = conds[0];
                auto it                = std::ranges::find(f.params, txt);
                if (it != f.params.end())
                {
                    s.cond_param = static_cast<int>(it - f.params.begin());
                    s.negated    = neg;
                }
                s.cond_text = neg ? "!(" + txt + ")" : txt;
            }
            else
            {
                std::string all;
                for (auto const& [txt, neg] : conds)
                {
                    all += (all.empty() ? "" : " && ")
                           + (neg ? "!(" + txt + ")" : txt);
                }
                s.cond_text = all;
            }
        }

        [[nodiscard]] std::optional<Summary> summarise(
            Tree const&         t,
            ProjectFacts const& pf,
            Fn const&           f,
            bool&               unknown
        ) const
        {
            auto                   loc = locals(t, pf, f.body);
            std::optional<Summary> found;
            t.walk(
                f.body,
                [&](std::uint32_t x)
                {
                    if (t.is(x, "LambdaExpression"))
                    {
                        return false;
                    }
                    if (!t.is(x, "JumpStatement"))
                    {
                        return true;
                    }
                    auto const& k = t.kids(x);
                    if (k.size() >= 2 && t.tok_is(k[0], "return")
                        && t.is_token(k[1]) && t.text(k[1]).starts_with("\""))
                    {
                        return false;  // static literal
                    }
                    if (k.size() < 2 || !t.tok_is(k[0], "return")
                        || t.is_token(k[1]))
                    {
                        if (k.size() >= 2 && !t.tok_is(k[1], ";"))
                        {
                            unknown = true;
                        }
                        return false;
                    }
                    auto e = k[1];
                    // origin = first element of a braced list / ctor call, or
                    // the expression itself
                    std::optional<std::uint32_t> arg;
                    if (t.is(e, "IdExpression"))
                    {
                        arg = e;
                    }
                    else if (
                        t.is(e, "BracedInitList")
                        || t.is(e, "FunctionCallExpression")
                        || t.is(e, "TypeConversionExpression")
                    )
                    {
                        t.walk(
                            e,
                            [&](std::uint32_t y)
                            {
                                if (!arg && t.is(y, "IdExpression"))
                                {
                                    arg = y;
                                }
                                return !arg && !t.is(y, "LambdaExpression");
                            }
                        );
                    }
                    bool literal = false;
                    if (!arg)
                    {
                        for (auto tk : t.tokens(e))
                        {
                            if (t.text(tk).starts_with("\""))
                            {
                                literal = true;
                            }
                        }
                        if (!literal)
                        {
                            unknown = true;
                        }
                        return false;
                    }
                    auto name = t.id_name(*arg);
                    auto it   = loc.find(name);
                    if (it == loc.end())
                    {
                        // a parameter, a global or a member: origin is not a
                        // local owner
                        if (std::ranges::find(f.params, name) != f.params.end())
                        { /* tied to the caller: no local dies */
                        }
                        return false;
                    }
                    Summary s;
                    s.fn         = f.name;
                    s.owner      = name;
                    s.owner_decl = it->second.id;
                    s.borrow     = *arg;
                    s.ret        = k[0];
                    path_condition(t, x, f.body, s, f);
                    if (!found)
                    {
                        found = std::move(
                            s
                        );  // the first dangling return stands for the function
                    }
                    return false;
                }
            );
            return found;
        }

        void scan_caller(
            Tree const&                           t,
            RuleContext const&                    ctx,
            std::map<std::string, Summary> const& summaries,
            Fn const&                             f,
            RuleOutput&                           out
        ) const
        {
            struct Bound
            {
                std::string              callee;
                std::uint32_t            call;
                std::uint32_t            decl;
                std::vector<std::string> args;
            };

            std::map<std::string, Bound>       bound;
            std::function<void(std::uint32_t)> block = [&](std::uint32_t blk)
            {
                for (auto s : t.statements(blk))
                {
                    if (t.is(s, "CompoundStatement"))
                    {
                        block(s);
                        continue;
                    }
                    // binding: `auto v = callee(args);`
                    if (t.is(s, "SimpleDeclaration"))
                    {
                        for (auto k : t.kids(s))
                        {
                            if (!t.is(k, "InitDeclarator"))
                            {
                                continue;
                            }
                            std::string                  var;
                            std::optional<std::uint32_t> call;
                            for (auto y : t.kids(k))
                            {
                                if (t.is(y, "DeclaratorId"))
                                {
                                    var =
                                        std::string(t.text(t.tokens(y).back()));
                                }
                                if (t.is(y, "BraceOrEqualInitializer"))
                                {
                                    for (auto z : t.kids(y))
                                    {
                                        if (t.is(z, "FunctionCallExpression"))
                                        {
                                            call = z;
                                        }
                                    }
                                }
                            }
                            if (var.empty() || !call)
                            {
                                continue;
                            }
                            auto const& ck = t.kids(*call);
                            if (ck.empty() || !t.is(ck[0], "IdExpression"))
                            {
                                continue;
                            }
                            auto callee = t.id_name(ck[0]);
                            if (!summaries.contains(callee))
                            {
                                continue;
                            }
                            Bound b{callee, *call, s, {}};
                            for (std::size_t i = 1; i < ck.size(); ++i)
                            {
                                auto txt = t.text(ck[i]);
                                if (t.is_token(ck[i])
                                    && (txt == "(" || txt == ")" || txt == ","))
                                {
                                    continue;  // literals are tokens too
                                }
                                b.args.push_back(std::string(txt));
                            }
                            bound[var] = std::move(b);
                        }
                        continue;
                    }
                    if (bound.empty())
                    {
                        continue;
                    }
                    // reads: v[...], v.front(), v.back(), v.at(...)
                    t.walk(
                        s,
                        [&](std::uint32_t x)
                        {
                            if (t.is(x, "LambdaExpression"))
                            {
                                return false;
                            }
                            std::string var;
                            if (t.is(x, "SubscriptExpression")
                                && !t.kids(x).empty())
                            {
                                var = t.id_name(t.kids(x)[0]);
                            }
                            else if (
                                t.is(x, "FunctionCallExpression")
                                && !t.kids(x).empty()
                                && t.is(
                                    t.kids(x)[0],
                                    "ClassMemberAccessExpression"
                                )
                            )
                            {
                                auto const& m = t.kids(t.kids(x)[0]);
                                if (m.size() == 3)
                                {
                                    auto member = t.id_name(m[2]);
                                    if (member == "front" || member == "back"
                                        || member == "at")
                                    {
                                        var = t.id_name(m[0]);
                                    }
                                }
                            }
                            auto it = bound.find(var);
                            if (var.empty() || it == bound.end())
                            {
                                return true;
                            }
                            report(
                                t,
                                ctx,
                                summaries.at(it->second.callee),
                                it->second,
                                f,
                                var,
                                x,
                                out
                            );
                            return true;
                        }
                    );
                    // reassignment ends tracking
                    t.walk(
                        s,
                        [&](std::uint32_t x)
                        {
                            if (t.is(x, "AssignmentExpression")
                                && !t.kids(x).empty())
                            {
                                bound.erase(t.id_name(t.kids(x)[0]));
                            }
                            return true;
                        }
                    );
                }
            };
            block(f.body);
        }

        template <class B>
        void report(
            Tree const&        t,
            RuleContext const& ctx,
            Summary const&     s,
            B const&           b,
            Fn const&          caller,
            std::string const& view,
            std::uint32_t      read,
            RuleOutput&        out
        ) const
        {
            // Substitute the argument for the parameter in the callee's
            // condition.
            std::string condition = s.cond_text;
            if (s.conditional && s.cond_param >= 0)
            {
                auto const idx = static_cast<std::size_t>(s.cond_param);
                if (idx < b.args.size())
                {
                    auto const& a    = b.args[idx];
                    bool        want = !s.negated;  // the owner dies when the
                                                    // parameter equals `want`
                    if (a == "true" || a == "false")
                    {
                        if ((a == "true") != want)
                        {
                            return;  // this call takes the safe path
                        }
                        condition.clear();  // the dangling path is taken
                                            // unconditionally
                    }
                    else
                    {
                        condition = a + (want ? " == true" : " == false");
                    }
                }
            }
            bool      unconditional_here = condition.empty();
            Candidate c;
            c.rule         = d_.id;
            c.rule_version = d_.version;
            c.message      = "expired_read";
            c.arguments    = {{"view", view}, {"owner", s.owner}};
            c.primary      = t.span(read);
            c.evidence =
                unconditional_here ? Evidence::Must : Evidence::Witness;
            c.condition = condition;
            c.anchor =
                caller.name + "/read/" + view + "/" + s.fn + "/" + s.owner;
            c.owner   = caller.name;
            c.context = std::string(t.text(read));
            c.trace.push_back(TraceStep{"life_begin", t.span(s.owner_decl)});
            c.trace.push_back(TraceStep{"borrow", t.span(s.borrow)});
            c.trace.push_back(TraceStep{"life_end_on_return", t.span(s.ret)});
            c.trace.push_back(TraceStep{"propagation", t.span(b.call)});
            c.trace.push_back(TraceStep{"read", t.span(read)});
            c.assumptions = {
                "view-type-model",
                "owner-types-model",
                "dangling-return-summary"
            };
            (void)ctx;
            out.candidates.push_back(std::move(c));
        }

        RuleDescriptor d_;
    };
}  // namespace lunalint::rules::syn
