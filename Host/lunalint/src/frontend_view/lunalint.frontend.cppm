// LunaLint frontend view (RFC-0001 §5, §6, §20.1: src/frontend_view).
// The only place in LunaLint that touches Luna Frontend internals. It opens a
// regular frontend session in analysis mode (no code generation), feeds the
// lossless lexer stream to the generalized parser and Sema exactly once, and
// projects what rules need into the frontend-agnostic UnitView.
// LunaLint never installs a fallback lexer or a regex-based grammar.
export module lunalint.frontend;

import std;
import light.ast;
import light.lexer.rules;
import light.parser;
import light.sema;
import light.diagnostics.broker;
import lunalint.core;
import lunalint.text;

export namespace lunalint::frontend
{
    namespace st   = light::ast::stream;
    namespace pg   = light::parser;
    namespace sm   = light::sema;
    namespace lex  = light::lexer;
    namespace diag = light::diagnostics;

    struct UnitInput
    {
        std::string path;  // normalised project-relative path
        std::string
            text;  // bytes exactly as stored in the file or editor buffer
        std::string program;
        std::string dialect = "cpp26@n5050";
        std::string unit_key;
        std::string module_name;
        // false: lexer only (ad-hoc runs without a build profile, RFC §4.2).
        bool semantic = true;
    };

    [[nodiscard]] inline TokClass classify(
        lex::TokenType   t,
        std::string_view lexeme
    ) noexcept
    {
        auto v  = static_cast<std::uint16_t>(t);
        using T = lex::TokenType;
        switch (t)
        {
            case T::Invalid:
                return TokClass::Invalid;
            case T::Whitespace:
                return TokClass::Whitespace;
            case T::NewLine:
                return TokClass::NewLine;
            case T::LineComment:
                return TokClass::LineComment;
            case T::BlockComment:
                return TokClass::BlockComment;
            case T::Identifier:
                return TokClass::Identifier;
            case T::LeftBrace:
                return TokClass::OpenBrace;
            case T::RightBrace:
                return TokClass::CloseBrace;
            default:
                break;
        }
        if (v >= 0x0100 && v <= 0x0121)
        {
            return TokClass::Number;
        }
        if (v >= 0x0140 && v <= 0x0144)
        {
            return TokClass::CharLiteral;
        }
        if (v >= 0x0165 && v <= 0x0169)
        {
            return TokClass::RawString;
        }
        if (v >= 0x0160 && v <= 0x0164)
        {
            return TokClass::StringLiteral;
        }
        if (v == 0x0180 || v == 0x0181)
        {
            return TokClass::Number;
        }
        if (v == 0x0182)
        {
            return TokClass::CharLiteral;
        }
        if (v == 0x0183)
        {
            return lexeme.find("R\"") != std::string_view::npos
                       ? TokClass::RawString
                       : TokClass::StringLiteral;
        }
        if (v >= 0x0200)
        {
            return TokClass::Punct;
        }
        return TokClass::Other;
    }

    [[nodiscard]] inline std::string_view kind_name(sm::NameKind k) noexcept
    {
        switch (k)
        {
            case sm::NameKind::Variable:
                return "variable";
            case sm::NameKind::Function:
                return "function";
            case sm::NameKind::Type:
                return "type";
            case sm::NameKind::Namespace:
                return "namespace";
            case sm::NameKind::Template:
                return "template";
            case sm::NameKind::Concept:
                return "concept";
            case sm::NameKind::Enumerator:
                return "enumerator";
        }
        return "variable";
    }

    // Same budgets as the compiler driver: big tables are one declaration for
    // the parser.
    [[nodiscard]] inline pg::generalized::ChartLimits large_chart() noexcept
    {
        pg::generalized::ChartLimits c;
        c.positions             = 1u << 20;
        c.states                = 120'000'000;
        c.column_states         = 8'000'000;
        c.forest_nodes          = 60'000'000;
        c.alternatives          = 90'000'000;
        c.alternatives_per_node = 1u << 17;
        c.conditions            = 1u << 20;
        c.steps                 = 8'000'000'000ull;
        return c;
    }

    [[nodiscard]] inline pg::generalized::EvidenceLimits
    large_evidence() noexcept
    {
        pg::generalized::EvidenceLimits e;
        e.variables   = 40'000'000;
        e.edges       = 160'000'000;
        e.arity       = 1u << 20;
        e.evaluations = 800'000'000;
        e.reads       = 6'400'000'000ull;
        return e;
    }

    // Reads declared names from a finished Sema session. Shared by
    // ProgramSession and by hosts (compiler driver, language server) that own
    // their session.
    struct DeclReader
    {
        std::shared_ptr<st::CompilationGraph> const& graph_;
        sm::Session*                                 sema_;

        [[nodiscard]] std::optional<st::SourceSpan> range_of(
            light::ast::NodeId n
        ) const
        {
            auto r =
                graph_->try_read(st::Address{n, st::Field(st::Facet::Range)});
            if (!r)
            {
                return std::nullopt;
            }
            auto const* sp = r->value.template get<st::SourceSpan>();
            if (!sp)
            {
                return std::nullopt;
            }
            return *sp;
        }

        // Names written in declarators anywhere in the syntax tree, including
        // block-scope variables and parameters that Sema does not retain.
        // Reading the existing tree is allowed (RFC §3.1); no new grammar is
        // applied here.
        void collect_declarator_ids(
            st::FileId             file,
            UnitView const&        u,
            std::vector<DeclFact>& out
        )
        {
            std::set<std::uint64_t> have;
            for (auto const& d : out)
            {
                if (!d.generated)
                {
                    have.insert(d.begin);
                }
            }

            auto root = graph_->syntax_root(file);
            std::vector<std::pair<light::ast::NodeId, bool>>
                stack;  // (node, parent is ParameterDeclaration)
            std::unordered_set<light::ast::NodeId, light::ast::NodeIdHash> seen;
            stack.push_back({root, false});
            std::size_t budget = 5'000'000;
            while (!stack.empty() && budget--)
            {
                auto [id, in_param] = stack.back();
                stack.pop_back();
                if (!seen.insert(id).second)
                {
                    continue;
                }
                auto info = graph_->info(id);
                if (info.kind == light::ast::NodeKind::DeclaratorId)
                {
                    auto sp = range_of(id);
                    if (sp && sp->file == file)
                    {
                        record_declarator(
                            sp->range.begin,
                            sp->range.end(),
                            in_param,
                            u,
                            out,
                            have
                        );
                    }
                    continue;
                }
                bool param =
                    info.kind == light::ast::NodeKind::ParameterDeclaration;
                for (auto const& f : graph_->fields(id))
                {
                    if (f.address.field.facet != st::Facet::Child)
                    {
                        continue;
                    }
                    if (auto const* c =
                            f.value.template get<light::ast::NodeId>())
                    {
                        stack.push_back({*c, param});
                    }
                }
            }
        }

        void record_declarator(
            std::uint64_t            b,
            std::uint64_t            e,
            bool                     param,
            UnitView const&          u,
            std::vector<DeclFact>&   out,
            std::set<std::uint64_t>& have
        )
        {
            auto it = std::lower_bound(
                u.tokens.begin(),
                u.tokens.end(),
                b,
                [](Tok const& t, std::uint64_t x)
                {
                    return t.begin < x;
                }
            );
            Tok const* last_ident   = nullptr;
            bool       has_operator = false, has_tilde = false;
            int        angle = 0;
            for (; it != u.tokens.end() && it->begin < e; ++it)
            {
                auto txt = std::string_view(u.bytes).substr(
                    it->begin,
                    it->end - it->begin
                );
                if (it->cls == TokClass::Identifier && angle == 0)
                {
                    last_ident = &*it;
                }
                else if (txt == "operator")
                {
                    has_operator = true;
                }
                else if (txt == "~")
                {
                    has_tilde = true;
                }
                else if (txt == "<")
                {
                    ++angle;
                }
                else if (txt == ">")
                {
                    --angle;
                }
            }
            if (has_tilde || !last_ident || has_operator)
            {
                return;  // destructor / operator spellings are not measured
            }
            if (!have.insert(last_ident->begin).second)
            {
                return;
            }
            DeclFact f;
            f.spelling = std::string(
                std::string_view(u.bytes).substr(
                    last_ident->begin,
                    last_ident->end - last_ident->begin
                )
            );
            f.kind  = param ? "parameter" : "declarator";
            f.begin = last_ident->begin;
            f.end   = last_ident->end;
            out.push_back(std::move(f));
        }

        // Projects the tree Luna Frontend built into the rule-facing skeleton
        // (see SyntaxIndex).
        [[nodiscard]] Answer<SyntaxIndex> build_syntax(
            st::FileId      file,
            UnitView const& u
        )
        {
            struct Tmp
            {
                std::uint32_t              kind   = 0;
                std::uint64_t              b      = 0;
                std::uint64_t              e      = 0;
                std::int32_t               parent = -1;
                std::vector<std::uint32_t> kids;
            };

            SyntaxIndex                                    ix;
            std::unordered_map<std::string, std::uint32_t> ids;
            std::size_t                                    count = 0;
            constexpr std::size_t                          limit = 3'000'000;
            bool                                           over  = false;
            auto kind_id = [&](std::string_view n) -> std::uint32_t
            {
                auto it = ids.find(std::string(n));
                if (it != ids.end())
                {
                    return it->second;
                }
                auto id = static_cast<std::uint32_t>(ix.kinds.size());
                ix.kinds.emplace_back(n);
                ids.emplace(std::string(n), id);
                return id;
            };

            struct Frame
            {
                light::ast::NodeId   id;
                int                  depth;
                bool                 entered = false;
                std::string_view     name;
                light::ast::NodeKind kind = light::ast::NodeKind::Token;
                std::optional<st::SourceSpan>                             sp;
                std::vector<std::pair<std::uint64_t, light::ast::NodeId>> kids;
                std::size_t                next_kid = 0;
                std::vector<std::uint32_t> sub;
            };

            std::vector<Tmp>   pool;
            std::vector<Frame> frames;
            std::unordered_set<light::ast::NodeId, light::ast::NodeIdHash> seen;
            frames.push_back(Frame{graph_->syntax_root(file), 0});
            std::vector<std::uint32_t> top;

            while (!frames.empty())
            {
                Frame& f = frames.back();
                if (!f.entered)
                {
                    if (f.depth > 700 || over || !seen.insert(f.id).second)
                    {
                        frames.pop_back();
                        continue;
                    }
                    f.entered = true;
                    auto info = graph_->info(f.id);
                    f.kind    = info.kind;
                    f.name    = light::ast::NodeKindName(info.kind);
                    f.sp      = range_of(f.id);
                    for (auto const& fld : graph_->fields(f.id))
                    {
                        if (fld.address.field.facet != st::Facet::Child)
                        {
                            continue;
                        }
                        if (auto const* c =
                                fld.value.template get<light::ast::NodeId>())
                        {
                            auto cs = range_of(*c);
                            f.kids.push_back(
                                {cs ? cs->range.begin : ~std::uint64_t{0}, *c}
                            );
                        }
                    }
                    std::ranges::stable_sort(
                        f.kids,
                        {},
                        [](auto const& k)
                        {
                            return k.first;
                        }
                    );
                    if (f.name == "AmbiguousNode" && !f.kids.empty())
                    {
                        f.kids.resize(1);
                    }
                }

                if (f.next_kid < f.kids.size())
                {
                    auto kid_id = f.kids[f.next_kid++].second;
                    int  nd     = f.depth + 1;
                    frames.push_back(Frame{kid_id, nd});
                    continue;
                }

                std::vector<std::uint32_t> produced;
                bool                       ranged =
                    f.sp && f.sp->file == file && f.sp->range.length > 0;
                if (!ranged || f.name == "SyntaxList"
                    || f.name == "AmbiguousNode")
                {
                    produced = std::move(f.sub);
                }
                else
                {
                    auto b    = f.sp->range.begin;
                    auto e    = f.sp->range.end();
                    bool keep = f.name == "IdExpression"
                                || f.name == "DeclaratorId"
                                || f.kind == light::ast::NodeKind::Token;
                    if (f.sub.size() == 1 && pool[f.sub[0]].b == b
                        && pool[f.sub[0]].e == e && !keep)
                    {
                        produced = std::move(f.sub);
                    }
                    else
                    {
                        if (++count > limit)
                        {
                            over = true;
                        }
                        auto node_idx = static_cast<std::uint32_t>(pool.size());
                        pool.push_back(
                            Tmp{kind_id(f.name), b, e, -1, std::move(f.sub)}
                        );
                        produced.push_back(node_idx);
                    }
                }
                frames.pop_back();
                if (frames.empty())
                {
                    top = std::move(produced);
                }
                else
                {
                    for (auto idx : produced)
                    {
                        frames.back().sub.push_back(idx);
                    }
                }
            }

            if (over)
            {
                return Answer<SyntaxIndex>::missing(
                    GapReason::Budget,
                    "syntax skeleton exceeds the node budget"
                );
            }
            if (top.size() != 1)
            {
                return Answer<SyntaxIndex>::missing(
                    GapReason::Recovery,
                    "the frontend produced no syntax tree for this unit"
                );
            }

            struct FlatItem
            {
                std::uint32_t pool_idx;
                std::int32_t  parent;
            };

            std::vector<FlatItem> flat_stack;
            flat_stack.push_back(FlatItem{top[0], -1});
            while (!flat_stack.empty())
            {
                auto [pidx, parent] = flat_stack.back();
                flat_stack.pop_back();
                auto        self = static_cast<std::uint32_t>(ix.nodes.size());
                auto const& t    = pool[pidx];
                ix.nodes.push_back(SynNode{t.kind, t.b, t.e, parent, {}});
                if (parent >= 0)
                {
                    ix.nodes[static_cast<std::size_t>(parent)].kids.push_back(
                        self
                    );
                }
                for (std::size_t k = t.kids.size(); k > 0; --k)
                {
                    flat_stack.push_back(
                        FlatItem{t.kids[k - 1], static_cast<std::int32_t>(self)}
                    );
                }
            }
            (void)u;
            Quality q;
            q.assumptions.push_back(
                "syntax-skeleton:first-ambiguity-alternative"
            );
            return Answer<SyntaxIndex>::ok(std::move(ix), std::move(q));
        }

        // Developer aid: the skeleton rules see (`lunalint dump-syntax`).
        [[nodiscard]] std::string dump_syntax(
            st::FileId      file,
            UnitView const& u
        )
        {
            auto s = build_syntax(file, u);
            if (!s.ready())
            {
                return "<no syntax: " + s.detail + ">\n";
            }
            std::string                             out;
            std::function<void(std::uint32_t, int)> go =
                [&](std::uint32_t n, int d)
            {
                auto const& x = s.value.nodes[n];
                out.append(static_cast<std::size_t>(d) * 2, ' ');
                out += std::string(s.value.kind_of(n))
                       + std::format(" [{},{})", x.begin, x.end);
                if (s.value.is(n, "Token") && x.end <= u.bytes.size())
                {
                    out +=
                        " '" + u.bytes.substr(x.begin, x.end - x.begin) + "'";
                }
                out += '\n';
                for (auto k : x.kids)
                {
                    go(k, d + 1);
                }
            };
            go(0, 0);
            return out;
        }

        [[nodiscard]] Answer<std::vector<DeclFact>> collect_declarations(
            st::FileId      file,
            UnitView const& u
        )
        {
            std::vector<DeclFact>   out;
            std::set<std::uint64_t> seen_scopes;
            std::set<std::uint64_t> seen_syms;
            std::size_t             unlocated = 0;
            auto const&             scopes    = std::as_const(*sema_).scopes();

            std::function<void(sm::ScopeId, int, std::string const&)> walk =
                [&](sm::ScopeId scope, int depth, std::string const& prefix)
            {
                if (!scope || depth > 64
                    || !seen_scopes.insert(scope.slot).second)
                {
                    return;
                }
                for (auto sym : scopes.declarations(scope))
                {
                    if (!seen_syms.insert(sym.slot).second)
                    {
                        continue;
                    }
                    auto const& d = scopes.get(sym);
                    if (d.file != file)
                    {
                        continue;
                    }
                    if (d.member_scope)
                    {
                        walk(d.member_scope, depth + 1, prefix + d.name + "::");
                    }

                    DeclFact f;
                    f.spelling      = d.name;
                    f.qualified     = prefix + d.name;
                    f.kind          = std::string(kind_name(d.kind));
                    f.exported      = d.exported;
                    f.operator_name = d.name.starts_with("operator");
                    f.external_name = sema_->symbol_is_c_linkage(sym)
                                      || sema_->symbol_is_dllimport(sym);

                    auto sp    = range_of(d.syntax);
                    bool found = false;
                    if (sp && sp->file == file)
                    {
                        // Locate the written name token inside the syntax
                        // range.
                        auto b = sp->range.begin, e = sp->range.end();
                        auto it = std::lower_bound(
                            u.tokens.begin(),
                            u.tokens.end(),
                            b,
                            [](Tok const& t, std::uint64_t x)
                            {
                                return t.begin < x;
                            }
                        );
                        for (; it != u.tokens.end() && it->begin < e; ++it)
                        {
                            if (it->cls != TokClass::Identifier)
                            {
                                continue;
                            }
                            auto spelling = std::string_view(u.bytes).substr(
                                it->begin,
                                it->end - it->begin
                            );
                            if (spelling == d.name || f.operator_name)
                            {
                                f.begin = it->begin;
                                f.end   = it->end;
                                found   = true;
                                break;
                            }
                        }
                    }
                    if (!found)
                    {
                        // Synthesised or not tied to a written token: nothing
                        // to measure.
                        f.generated = true;
                        ++unlocated;
                    }
                    out.push_back(std::move(f));
                }
            };
            walk(sema_->file_scope(file), 0, "");
            collect_declarator_ids(file, u, out);

            std::ranges::sort(
                out,
                [](DeclFact const& a, DeclFact const& b)
                {
                    return std::tie(a.begin, a.end, a.spelling)
                           < std::tie(b.begin, b.end, b.spelling);
                }
            );
            Quality q;
            q.exact = true;
            q.assumptions.push_back("sema-scopes+declarator-ids");
            if (unlocated)
            {
                q.losses.push_back(
                    std::format(
                        "{} declaration(s) without a written name token",
                        unlocated
                    )
                );
            }
            return Answer<std::vector<DeclFact>>::ok(
                std::move(out),
                std::move(q)
            );
        }
    };

    // Records the lossless token stream while a host feeds the same tokens to
    // its parser. Offsets are verified against the source bytes; any mismatch
    // disables the record.
    class TokenRecorder final
    {
      public:

        explicit TokenRecorder(UnitView& u)
            : u_(&u)
        {}

        void add(lex::Token const& token)
        {
            if (token.type == lex::TokenType::EndOfFile)
            {
                return;
            }
            auto len = static_cast<std::uint64_t>(token.lexeme.size());
            if (off_ + len > u_->bytes.size()
                || std::string_view(u_->bytes).substr(off_, len)
                       != token.lexeme)
            {
                exact_ = false;
            }
            if (exact_)
            {
                u_->tokens.push_back(
                    Tok{classify(token.type, token.lexeme),
                        static_cast<std::uint16_t>(token.type),
                        off_,
                        off_ + len}
                );
            }
            off_ += len;
        }

        // Call after the last token. Leaves 	okens_exact true only for a
        // complete, verified record.
        void finish()
        {
            u_->tokens_exact = exact_ && off_ == u_->bytes.size();
            if (!u_->tokens_exact)
            {
                u_->tokens.clear();
            }
        }

      private:

        UnitView*     u_;
        std::uint64_t off_   = 0;
        bool          exact_ = true;
    };

    // Lexer-only fallback for units the host could not finish (compile errors):
    // textual rules keep working while semantic facts are reported as
    // unavailable.
    inline void relex_for_lint(UnitView& u, std::string_view reason)
    {
        u.tokens.clear();
        u.tokens_exact = false;
        u.valid_utf8   = text::decode_utf8(u.bytes).has_value();
        if (u.valid_utf8)
        {
            try
            {
                diag::DiagnosticBrokerOptions bo{};
                bo.sinks.push_back(
                    [](diag::DiagnosticEvent const&)
                    {
                        return true;
                    }
                );
                auto broker =
                    diag::DiagnosticMessageBroker::Create(std::move(bo));
                lex::LexerOptions lo{};
                lo.preserve_trivia = true;
                lo.filename        = u.path;
                lo.broker          = broker.get();
                lex::LightLexer lexer(std::move(lo), lex::LexerRuleOptions{});
                TokenRecorder   rec(u);
                for (auto&& token : lexer.process(u.bytes))
                {
                    rec.add(token);
                }
                rec.finish();
                broker->Close();
            }
            catch (...)
            {
                u.tokens.clear();
                u.tokens_exact = false;
            }
        }
        u.readiness = u.tokens_exact ? Readiness::SourceReady : Readiness::None;
        u.semantic_status = std::string(reason);
        if (!u.decls.ready())
        {
            u.decls = Answer<std::vector<DeclFact>>::missing(
                GapReason::Recovery,
                std::string(reason)
            );
        }
    }

    // One frontend session shared by all units of a program, in provider order.
    // Mirrors the driver: one CompilationGraph + one Sema session.
    class ProgramSession final
    {
      public:

        static st::Limits default_graph_limits() noexcept
        {
            st::Limits gl{};
            gl.max_nodes           = 25'000'000;
            gl.max_fields          = 100'000'000;
            gl.max_fields_per_node = 1'048'576;
            // Bound traversal in proportion to the large translation-unit profile.
            gl.max_walk = 8 * gl.max_fields_per_node;
            gl.max_tasks           = 8'000'000;
            gl.max_dependencies    = 40'000'000;
            return gl;
        }

        explicit ProgramSession(std::string language = "en")
            : graph_(
                  std::make_shared<st::CompilationGraph>(
                      light::ast::LanguageProfile{},
                      default_graph_limits()
                  )
              )
            , language_(
                  language == "ru" ? diag::Language::Russian
                                   : diag::Language::English
              )
        {
            diag::DiagnosticBrokerOptions bo{};
            bo.sinks.push_back(
                [this](diag::DiagnosticEvent const& ev) -> bool
                {
                    std::scoped_lock lk(mu_);
                    events_.push_back(ev);
                    return true;
                }
            );
            broker_ = diag::DiagnosticMessageBroker::Create(std::move(bo));
        }

        ProgramSession(ProgramSession const&)            = delete;
        ProgramSession& operator=(ProgramSession const&) = delete;

        ~ProgramSession()
        {
            if (broker_)
            {
                broker_->Close();
            }
        }

        // Runs lexer → parser → Sema for one unit. Never throws: failures turn
        // into explicit unavailability inside the returned view.
        [[nodiscard]] UnitView add_unit(
            UnitInput const& in,
            std::uint32_t    file_index
        )
        {
            UnitView u;
            u.file       = file_index;
            u.path       = in.path;
            u.unit_key   = in.unit_key.empty() ? in.path : in.unit_key;
            u.program    = in.program;
            u.dialect    = in.dialect;
            u.bytes      = in.text;
            u.sha256     = text::sha256_hex(u.bytes);
            u.lines      = text::LineIndex(u.bytes);
            u.valid_utf8 = text::decode_utf8(u.bytes).has_value();
            u.readiness  = Readiness::SourceReady;
            u.decls      = Answer<std::vector<DeclFact>>::missing(
                GapReason::Recovery,
                "semantic declarations were not requested yet"
            );

            if (!u.valid_utf8)
            {
                // Without a valid encoding the frontend cannot define
                // coordinates.
                u.decls = Answer<std::vector<DeclFact>>::missing(
                    GapReason::UnknownEncoding,
                    "source is not valid UTF-8"
                );
                u.semantic_status = "not-run:encoding";
                return u;
            }

            std::size_t first_event = 0;
            {
                std::scoped_lock lk(mu_);
                first_event = events_.size();
            }

            try
            {
                run_pipeline(in, u);
            }
            catch (std::exception const& e)
            {
                u.decls = Answer<std::vector<DeclFact>>::failed(
                    GapReason::Recovery,
                    std::string("frontend exception: ") + e.what()
                );
                u.semantic_status = "exception";
            }
            catch (...)
            {
                u.decls = Answer<std::vector<DeclFact>>::failed(
                    GapReason::Recovery,
                    "frontend raised a non-standard exception"
                );
                u.semantic_status = "exception";
            }

            (void)broker_->Flush().get();
            std::scoped_lock lk(mu_);
            for (std::size_t i = first_event; i < events_.size(); ++i)
            {
                auto const& ev = events_[i];
                LangDiag    d;
                switch (ev.severity)
                {
                    case diag::Severity::Warning:
                        d.severity = "warning";
                        break;
                    case diag::Severity::Note:
                    case diag::Severity::Help:
                        d.severity = "note";
                        break;
                    default:
                        d.severity = "error";
                        break;
                }
                d.code =
                    !ev.stable_id.empty()
                        ? ev.stable_id
                        : std::format(
                              "E{:08X}",
                              static_cast<std::uint32_t>(ev.request.msg.e_code)
                          );
                d.message = ev.message;
                if (d.message.empty())
                {
                    for (std::size_t k = 0; k < ev.request.arguments.size();
                         ++k)
                    {
                        if (k)
                        {
                            d.message += ", ";
                        }
                        d.message += ev.request.arguments[k];
                    }
                }
                d.begin  = ev.request.primary_range.begin;
                d.end    = ev.request.primary_range.end;
                d.ranged = d.end >= d.begin && d.end <= u.bytes.size()
                           && !ev.request.filename.empty();
                u.language.push_back(std::move(d));
            }
            return u;
        }

        // Developer aid for `lunalint dump-syntax`: the tree of the most
        // recently added unit.
        [[nodiscard]] std::string dump_last_syntax(UnitView const& u)
        {
            if (!last_file_ || !sema_)
            {
                return "<no semantic session>\n";
            }
            return DeclReader{graph_, sema_.get()}.dump_syntax(*last_file_, u);
        }

      private:

        std::shared_ptr<st::CompilationGraph>          graph_;
        diag::Language                                 language_;
        std::unique_ptr<diag::DiagnosticMessageBroker> broker_;
        std::unique_ptr<sm::Session>                   sema_;
        std::mutex                                     mu_;
        std::vector<diag::DiagnosticEvent>             events_;
        bool                                           poisoned_ = false;
        std::optional<st::FileId>                      last_file_;

        void run_pipeline(UnitInput const& in, UnitView& u)
        {
            if (!in.semantic)
            {
                lex_only(in, u);
                return;
            }
            if (!sema_)
            {
                if (in.dialect.starts_with("cpp29"))
                {
                    graph_ = std::make_shared<st::CompilationGraph>(
                        light::ast::LanguageProfile{
                            light::ast::LanguageVersion::Cpp29Draft,
                            0
                        },
                        default_graph_limits()
                    );
                }
                sm::Options so{};
                so.target              = sm::Target::llp64();
                so.deliver_diagnostics = true;

                // Big declarations (generated tables, catalogues) need more
                // headroom than the interactive defaults.
                so.max_region_nodes           = 20'000'000;
                so.max_regions                = 1'000'000;
                so.max_types                  = 8'000'000;
                so.max_functions              = 262'144;
                so.scopes.scopes              = 1'000'000;
                so.scopes.symbols             = 4'000'000;
                so.scopes.name_bytes          = 512u << 20;
                so.computations.programs      = 131'072;
                so.computations.bitcode_bytes = 512ull * 1024 * 1024;
                so.computations.results       = 524'288;
                so.computations.plans         = 131'072;
                so.computations.facts         = 1'000'000;
                so.computations.key_cells     = 16'000'000;
                so.templates.definitions      = 100'000;
                so.templates.instances        = 1'000'000;
                so.templates.slots            = 8'000'000;
                so.templates.steps            = 100'000'000;
                so.vm.functions               = 262'144;
                so.vm.steps                   = 400'000'000;
                so.vm.instructions            = 8'000'000;
                so.vm.registers               = 1u << 20;
                so.vm.cells                   = 16'000'000;
                so.vm.total_cells             = 64'000'000;
                so.vm.objects                 = 4'000'000;
                so.computations.codec.bytes   = 512ull * 1024 * 1024;
                so.computations.codec.vm      = so.vm;
                so.language                   = language_;
                so.broker                     = broker_.get();
                so.filename                   = in.path;
                sema_ = std::make_unique<sm::Session>(graph_, so);
            }

            light::ast::SourceText source(in.text);
            auto                   file = graph_->add_source(source);
            if (!in.module_name.empty())
            {
                sema_->register_implicit_module_interface(file, in.module_name);
            }
            last_file_ = file;

            pg::GeneralizedParser parser(
                graph_,
                file,
                {.chart                    = large_chart(),
                 .evidence                 = large_evidence(),
                 .max_regions              = 1'000'000,
                 .max_pending              = 65'536,
                 .max_pending_nodes        = 200'000'000,
                 .max_pending_alternatives = 400'000'000,
                 .max_tokens               = 200'000'000,
                 .stream_namespaces        = true,
                 .deliver_diagnostics      = true,
                 .language                 = language_,
                 .filename                 = in.path,
                 .broker                   = broker_.get()}
            );

            auto              pinned = source.slice({0, source.size()});
            lex::LexerOptions lo{};
            lo.preserve_trivia     = true;
            lo.filename            = in.path;
            lo.language            = language_;
            lo.compilation_id      = graph_->session();
            lo.translation_unit_id = file.slot;
            lo.broker              = broker_.get();
            lex::LightLexer lexer(
                std::move(lo),
                pg::generalized::SyntaxLexerProfile(graph_->profile())
            );

            // One pass: every token goes to the parser and to the lossless
            // record.
            std::uint64_t      off          = 0;
            bool               exact        = true;
            bool               stopped      = false;
            sm::Status         last         = sm::Status::Pending;
            std::size_t        last_regions = parser.stats().regions;
            light::ast::NodeId last_active  = parser.active_region();
            for (auto&& token : lexer.process(pinned.view()))
            {
                if (token.type != lex::TokenType::EndOfFile)
                {
                    auto len = static_cast<std::uint64_t>(token.lexeme.size());
                    if (off + len > in.text.size()
                        || std::string_view(in.text).substr(off, len)
                               != token.lexeme)
                    {
                        exact = false;  // offsets can no longer be trusted
                    }
                    if (exact)
                    {
                        u.tokens.push_back(
                            Tok{classify(token.type, token.lexeme),
                                static_cast<std::uint16_t>(token.type),
                                off,
                                off + len}
                        );
                    }
                    off += len;
                }
                if (!parser.failed() && !parser.rejected())
                {
                    parser.push(token);
                }
                std::size_t const        cur_regions = parser.stats().regions;
                light::ast::NodeId const cur_active  = parser.active_region();
                if (!stopped
                    && (cur_regions != last_regions || cur_active != last_active
                        || parser.failed() || parser.rejected()))
                {
                    last_regions  = cur_regions;
                    last_active   = cur_active;
                    auto progress = sema_->advance(file, parser);
                    last          = progress.status;
                    if (progress.status != sm::Status::Pending
                        && progress.status != sm::Status::Valid)
                    {
                        stopped = true;
                    }
                }
            }
            u.tokens_exact = exact && off == in.text.size();
            if (!u.tokens_exact)
            {
                u.tokens.clear();
            }
            else
            {
                u.readiness = Readiness::SourceReady;
            }

            if (parser.failed() || parser.rejected() || stopped)
            {
                u.readiness =
                    u.tokens_exact ? Readiness::SourceReady : Readiness::None;
                u.semantic_status = std::format(
                    "parse-or-sema-stopped:{}",
                    static_cast<unsigned>(last)
                );
                if (auto const& is = sema_->issues(); !is.empty())
                {
                    LangDiag d;
                    d.severity = "error";
                    d.code     = "sema.issue";
                    d.message  = is.front().message;
                    d.begin    = is.front().span.range.begin;
                    d.end      = is.front().span.range.end();
                    d.ranged   = true;
                    u.language.push_back(std::move(d));
                }
                u.decls = Answer<std::vector<DeclFact>>::missing(
                    GapReason::Recovery,
                    "the frontend stopped before the unit was complete (parse "
                    "or semantic error)"
                );
                // Whatever the parser did commit is still readable for
                // structure-based rules.
                if (!parser.failed() && !parser.rejected())
                {
                    try
                    {
                        u.syntax = DeclReader{graph_, sema_.get()}.build_syntax(
                            file,
                            u
                        );
                    }
                    catch (std::exception const& e)
                    {
                        u.syntax = Answer<SyntaxIndex>::failed(
                            GapReason::Recovery,
                            e.what()
                        );
                    }
                }
                return;
            }

            u.readiness = Readiness::SyntaxReady;
            auto fin    = sema_->advance(file, parser);
            try
            {
                u.syntax =
                    DeclReader{graph_, sema_.get()}.build_syntax(file, u);
            }
            catch (std::exception const& e)
            {
                u.syntax =
                    Answer<SyntaxIndex>::failed(GapReason::Recovery, e.what());
            }
            u.semantic_status =
                std::format("status:{}", static_cast<unsigned>(fin.status));
            if (fin.status != sm::Status::Valid)
            {
                u.decls = Answer<std::vector<DeclFact>>::missing(
                    GapReason::UnavailableInterface,
                    "semantic analysis is incomplete; an imported interface or "
                    "a dependent type is not available"
                );
                for (auto const& is : sema_->issues())
                {
                    LangDiag d;
                    d.severity = "error";
                    d.code     = "sema.issue";
                    d.message  = is.message;
                    d.begin    = is.span.range.begin;
                    d.end      = is.span.range.end();
                    d.ranged   = true;
                    u.language.push_back(std::move(d));
                }
                return;
            }

            u.readiness = Readiness::UnitReady;
            if (!u.tokens_exact)
            {
                u.decls = Answer<std::vector<DeclFact>>::missing(
                    GapReason::Recovery,
                    "token offsets are unreliable; names cannot be located"
                );
                return;
            }
            u.decls =
                DeclReader{graph_, sema_.get()}.collect_declarations(file, u);
        }

        void lex_only(UnitInput const& in, UnitView& u) const
        {
            lex::LexerOptions lo{};
            lo.preserve_trivia = true;
            lo.filename        = in.path;
            lo.language        = language_;
            lo.broker          = broker_.get();
            lex::LightLexer lexer(std::move(lo), lex::LexerRuleOptions{});
            std::uint64_t   off   = 0;
            bool            exact = true;
            for (auto&& token : lexer.process(in.text))
            {
                if (token.type == lex::TokenType::EndOfFile)
                {
                    continue;
                }
                auto len = static_cast<std::uint64_t>(token.lexeme.size());
                if (off + len > in.text.size()
                    || std::string_view(in.text).substr(off, len)
                           != token.lexeme)
                {
                    exact = false;
                }
                if (exact)
                {
                    u.tokens.push_back(
                        Tok{classify(token.type, token.lexeme),
                            static_cast<std::uint16_t>(token.type),
                            off,
                            off + len}
                    );
                }
                off += len;
            }
            u.tokens_exact = exact && off == in.text.size();
            if (!u.tokens_exact)
            {
                u.tokens.clear();
            }
            u.readiness       = Readiness::SourceReady;
            u.semantic_status = "not-run:no-profile";
            u.decls           = Answer<std::vector<DeclFact>>::missing(
                GapReason::MissingProfile,
                "no build profile selected: semantic facts are off (RFC §4.2)"
            );
        }
    };

    // Pure text read for the commands that never open a frontend (RFC §17.1).
    // Produces source-level facts only: no tokens, no declarations.
    [[nodiscard]] inline UnitView source_only(
        UnitInput const& in,
        std::uint32_t    file_index
    )
    {
        UnitView u;
        u.file       = file_index;
        u.path       = in.path;
        u.unit_key   = in.unit_key.empty() ? in.path : in.unit_key;
        u.program    = in.program;
        u.dialect    = in.dialect;
        u.bytes      = in.text;
        u.sha256     = text::sha256_hex(u.bytes);
        u.lines      = text::LineIndex(u.bytes);
        u.valid_utf8 = text::decode_utf8(u.bytes).has_value();
        u.readiness  = Readiness::SourceReady;
        u.decls      = Answer<std::vector<DeclFact>>::missing(
            GapReason::MissingProfile,
            "no frontend session was opened"
        );
        return u;
    }
}  // namespace lunalint::frontend
