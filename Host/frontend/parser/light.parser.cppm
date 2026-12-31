// Streaming parser. One producer per Parser, many producers/workers per graph.
export module light.parser;
import std;
export import light.parser.types;
export import light.parser.generalized;
import light.parser.grammar;
import light.ast.streaming.lexer;
import light.ast.streaming.diagnostics;
import light.lexer.rules;
import light.lexer.rules.unicode;
import light.diagnostics.broker;

export namespace light::parser
{
    using ast::stream::Dependency;
    using ast::stream::Requirement;
    using ast::stream::TaskState;
    using ast::stream::Work;

    // Dispatch only this operation; lease data is re-read from the graph.
    [[nodiscard]] inline Delivery ExecuteHypothesis(
        CompilationGraph& graph,
        Work const&       supplied
    )
    {
        if (supplied.operation != kSelectHypothesisOperation)
        {
            throw std::invalid_argument("not a parser hypothesis operation");
        }
        auto [status, w] = graph.leased_work(supplied.lease);
        if (!w)
        {
            return status;
        }
        try
        {
            if (w->operation != kSelectHypothesisOperation || !w->final_inputs
                || w->inputs.size() != 2 || w->outputs.size() != 1
                || w->inputs[0].address.field != NameClassification
                || w->inputs[1].address.field != HypothesisMask
                || w->outputs[0].address.field != SelectedAlternative
                || w->inputs[0].address.node != w->outputs[0].address.node
                || w->inputs[1].address.node != w->outputs[0].address.node
                || graph.info(w->outputs[0].address.node).kind
                       != NodeKind::AmbiguousNode)
            {
                throw std::invalid_argument("malformed hypothesis task");
            }
            auto c = w->inputs[0].value.get<std::uint64_t>();
            auto m = w->inputs[1].value.get<std::uint64_t>();
            if (!c || *c < 1 || *c > 3 || !m
                || *m > std::numeric_limits<Hypotheses>::max())
            {
                throw std::invalid_argument("malformed hypothesis facts");
            }
            std::array values{Value::u64(
                static_cast<std::uint64_t>(Select(
                    static_cast<Hypotheses>(*m),
                    static_cast<NameClass>(*c)
                ))
            )};
            return graph.commit_values(w->lease, values);
        }
        catch (...)
        {
            (void)graph.release(supplied.lease);
            throw;
        }
    }

    [[nodiscard]] inline lexer::LexerRuleOptions LexerProfile(LanguageProfile p)
    {
        using ast::Feature;
        lexer::LexerRuleOptions o{};
        o.version              = p.version == LanguageVersion::Cpp29Draft
                                     ? lexer::LexerLanguageVersion::Cpp29Draft
                                     : lexer::LexerLanguageVersion::Cpp26;
        o.pattern_matching     = p.enabled(Feature::PatternMatching);
        o.implication_operator = p.enabled(Feature::Implication);
        o.dollar_identifiers   = p.enabled(Feature::DollarIdentifiers);
        o.unicode_operators    = p.enabled(Feature::UnicodeOperators);
        o.backtick_operator    = p.enabled(Feature::Backtick);
        o.remove_digraphs      = p.enabled(Feature::RemoveDigraphs);
        o.template_strings     = p.enabled(Feature::TemplateStrings);
        return o;
    }

    class Parser final
    {
        using Context    = grammar::Context;
        using HeaderForm = grammar::HeaderForm;
        using Plan       = grammar::Plan;
        using Index      = grammar::Index;

        struct Event
        {
            ByteOffset point;
            NameClass  classification;
            NodeId     conditional{};
        };

        struct Scope
        {
            NodeId      node;
            std::size_t parent;
            Context     context;
            bool        ended = false, sealed = false;
            std::size_t pending = 0, children = 0;
            bool        reclaimed = false;
            std::map<std::string, std::vector<Event>, std::less<>> symbols;
        };

        struct WaitingClose
        {
            NodeId     node;
            ByteOffset begin, end;
            bool       recovered = false;
        };

        struct Frame
        {
            NodeId              node;
            std::size_t         scope;
            ByteOffset          begin;
            Role                role    = Role::Item;
            std::uint32_t       ordinal = 0;
            std::vector<Lexeme> buffer;
            std::vector<T>      closers;
            bool malformed = false, recovered = false, is_enum = false,
                 needs_semi = false;
            std::optional<WaitingClose> outer;
            bool                        if_then = false;
            std::optional<WaitingClose> after_if, after_class;
            bool                        else_wait_brace = false;
            Hypotheses                  hypotheses      = 0;
        };

        struct Pending
        {
            LookupRequest       request;
            std::size_t         scope;
            ByteRange           range;
            std::vector<Lexeme> tokens;
        };

        std::shared_ptr<CompilationGraph> const graph_;
        FileId const                            file_;
        Options const                           options_;
        ast::SourceText                         source_;
        ast::stream::TokenPublisher             scanner_;
        std::vector<Scope>                      scopes_;
        std::vector<Frame>                      frames_;
        std::map<NodeId, Pending>               pending_;
        std::vector<Issue>                      issues_;
        Stats                                   stats_;
        NodeId                                  root_{};
        std::size_t      pending_tokens_ = 0, symbols_ = 0;
        NodeId           poll_cursor_{};
        bool             eof_ = false, failed_ = false;
        std::atomic_flag active_{};

        struct Entry
        {
            Parser& p;

            explicit Entry(Parser& x)
                : p(x)
            {
                if (p.active_.test_and_set(std::memory_order_acquire))
                {
                    throw std::logic_error("concurrent/reentrant parser use");
                }
            }

            ~Entry()
            {
                p.active_.clear(std::memory_order_release);
            }
        };

        static std::shared_ptr<CompilationGraph> checked(
            std::shared_ptr<CompilationGraph> p,
            Options const&                    o
        )
        {
            o.limits.validate();
            if (!p)
            {
                throw std::invalid_argument("null parser graph");
            }
            return p;
        }

        [[nodiscard]] SourceSpan span(ByteRange r) const
        {
            return {file_, r};
        }

        [[nodiscard]] ByteRange range(std::vector<Lexeme> const& ts) const
        {
            if (ts.empty())
            {
                return {scanner_.consumed(), 0};
            }
            return {
                ts.front().range.begin,
                ts.back().range.end() - ts.front().range.begin
            };
        }

        [[nodiscard]] static ByteRange through(ByteRange r, ByteOffset end)
        {
            if (end < r.begin)
            {
                throw std::logic_error("parser reversed range");
            }
            return {r.begin, end - r.begin};
        }

        [[nodiscard]] std::string spelling(Lexeme const& t) const
        {
            return Spelling(source_, t);
        }

        [[nodiscard]] bool word(Lexeme const& t, std::string_view s) const
        {
            return IsWord(t.kind) && Spelling(source_, t) == s;
        }

        void issue(
            IssueKind              kind,
            diagnostics::ErrorCode code,
            ByteRange              r,
            std::string            detail
        )
        {
            ++stats_.issues;
            if (issues_.size() < options_.limits.max_issues)
            {
                issues_.push_back({kind, code, span(r), detail});
            }
            if (!options_.deliver_diagnostics || kind == IssueKind::Lexical)
            {
                return;
            }
            auto msg = diagnostics::DiagnosticEngineMessageProps::Make(
                code,
                options_.language
            );
            auto req = ast::stream::MakeStreamingDiagnostic(
                *graph_,
                span(r),
                msg,
                {.filename = options_.filename}
            );
            req.note = std::move(detail);
            try
            {
                auto& broker =
                    options_.broker
                        ? *options_.broker
                        : diagnostics::DiagnosticMessageBroker::Instance();
                if (!broker.Delivery(std::move(req)).get())
                {
                    ++stats_.diagnostic_delivery_failures;
                }
            }
            catch (...)
            {
                ++stats_.diagnostic_delivery_failures;
            }
        }

        [[nodiscard]] NodeId new_node(
            NodeKind  kind,
            ByteRange r,
            NodeId    lexical,
            bool      open,
            bool      recovered = false
        )
        {
            std::vector keys{
                Field(Facet::Range),
                Field(Facet::SyntaxClosed),
                ParserRecovered
            };
            if (lexical)
            {
                keys.push_back(LexicalScope);
            }
            auto        id = graph_->create(kind, file_, keys);
            PartialNode p;
            p.set({id, Field(Facet::Range)}, Value::source(span(r)), 0, !open);
            if (lexical)
            {
                p.set({id, LexicalScope}, Value::node(lexical), 0, true);
            }
            if (!open)
            {
                p.set(
                    {id, ParserRecovered},
                    Value::boolean(recovered),
                    0,
                    true
                );
                p.set(
                    {id, Field(Facet::SyntaxClosed)},
                    Value::boolean(true),
                    0,
                    true
                );
            }
            graph_->apply(std::move(p));
            return id;
        }

        void close_node(
            NodeId     id,
            ByteOffset begin,
            ByteOffset end,
            bool       recovered
        )
        {
            auto        old = graph_->read({id, Field(Facet::Range)});
            PartialNode p;
            p.set(
                old.address,
                Value::source(span(through({begin, 0}, end))),
                old.version,
                true
            );
            p.set({id, ParserRecovered}, Value::boolean(recovered), 0, true);
            p.set(
                {id, Field(Facet::SyntaxClosed)},
                Value::boolean(true),
                0,
                true
            );
            graph_->apply(std::move(p));
        }

        void link(NodeId parent, Role role, std::uint32_t ordinal, NodeId child)
        {
            auto        a = graph_->declare(parent, Child(role, ordinal));
            PartialNode p;
            p.set(a, Value::node(child), 0, true);
            graph_->apply(std::move(p));
        }

        void attach(Frame& f, NodeId child, ByteOffset end)
        {
            if (f.ordinal >= options_.limits.max_items_per_scope)
            {
                throw grammar::LimitExceeded("scope item budget");
            }
            auto a   = graph_->declare(f.node, Child(f.role, f.ordinal));
            auto old = graph_->read({f.node, Field(Facet::Range)});
            auto r   = old.value.get<SourceSpan>();
            if (!r || end < r->range.begin)
            {
                throw std::logic_error("invalid parser container range");
            }
            PartialNode p;
            p.set(a, Value::node(child), 0, true);
            if (end > r->range.end())
            {
                p.set(
                    old.address,
                    Value::source(span(through(r->range, end))),
                    old.version,
                    false
                );
            }
            graph_->apply(std::move(p));
            ++f.ordinal;
            ++stats_.committed_regions;
        }

        void update_open_range(NodeId id, ByteOffset end)
        {
            auto old = graph_->read({id, Field(Facet::Range)});
            auto r   = old.value.get<SourceSpan>();
            if (!r)
            {
                throw std::logic_error("missing open range");
            }
            if (end <= r->range.end())
            {
                return;
            }
            PartialNode p;
            p.set(
                old.address,
                Value::source(span(through(r->range, end))),
                old.version,
                false
            );
            graph_->apply(std::move(p));
        }

        [[nodiscard]] std::size_t scope(
            NodeId      node,
            std::size_t parent,
            Context     context
        )
        {
            if (scopes_.size() >= options_.limits.max_scopes)
            {
                throw grammar::LimitExceeded("scope budget");
            }
            (void)graph_->declare(node, Field(Facet::ScopeClosed));
            auto i = scopes_.size();
            scopes_.push_back({node, parent, context});
            if (i)
            {
                ++scopes_.at(parent).children;
            }
            return i;
        }

        void reclaim_scope(std::size_t i)
        {
            for (;;)
            {
                auto& s = scopes_.at(i);
                if (!s.ended || s.pending || s.children || s.reclaimed)
                {
                    return;
                }
                for (auto& [name, events] : s.symbols)
                {
                    symbols_ -= events.size();
                }
                s.symbols.clear();
                s.reclaimed = true;
                if (s.parent == i)
                {
                    return;
                }
                auto parent = s.parent;
                --scopes_.at(parent).children;
                i = parent;
            }
        }

        void seal_scope(std::size_t i)
        {
            auto& s = scopes_.at(i);
            if (!s.ended || s.pending || s.sealed)
            {
                return;
            }
            PartialNode p;
            p.set(
                {s.node, Field(Facet::ScopeClosed)},
                Value::boolean(true),
                0,
                true
            );
            graph_->apply(std::move(p));
            s.sealed = true;
            reclaim_scope(i);
        }

        void add_symbol(std::size_t i, std::string name, Event e)
        {
            if (symbols_ >= options_.limits.max_symbols)
            {
                throw grammar::LimitExceeded("symbol budget");
            }
            auto& list = scopes_.at(i).symbols[std::move(name)];
            if (!list.empty() && list.back().point > e.point)
            {
                throw std::logic_error("out of order lexical declaration");
            }
            list.push_back(e);
            ++symbols_;
        }

        [[nodiscard]] NameClass classify(
            std::size_t      i,
            std::string_view name,
            ByteOffset       point,
            NodeId*          blocker = nullptr
        ) const
        {
            // Point-of-declaration lookup. Class/import/qualified lookup is
            // Sema's job.
            for (;;)
            {
                auto& s = scopes_.at(i);
                if (s.context == Context::Class)
                {
                    return NameClass::Unknown;
                }
                auto it = s.symbols.find(name);
                if (it != s.symbols.end())
                {
                    auto& events = it->second;
                    auto  upper  = std::upper_bound(
                        events.begin(),
                        events.end(),
                        point,
                        [](auto p, Event const& e)
                        {
                            return p < e.point;
                        }
                    );
                    while (upper != events.begin())
                    {
                        auto const& e = *--upper;
                        if (!e.conditional)
                        {
                            return e.classification;
                        }
                        auto selected =
                            graph_->read({e.conditional, SelectedAlternative});
                        if (!selected.final())
                        {
                            if (blocker)
                            {
                                *blocker = e.conditional;
                            }
                            return NameClass::Unknown;
                        }
                        auto v = selected.value.get<std::uint64_t>();
                        if (!v)
                        {
                            throw std::logic_error(
                                "invalid conditional declaration"
                            );
                        }
                        auto fact =
                            graph_->read({e.conditional, NameClassification});
                        auto mask =
                            graph_->read({e.conditional, HypothesisMask});
                        auto fv = fact.value.get<std::uint64_t>();
                        auto mv = mask.value.get<std::uint64_t>();
                        if (!fact.final() || !mask.final() || !fv || !mv
                            || *fv < 1 || *fv > 3
                            || *mv > std::numeric_limits<Hypotheses>::max()
                            || static_cast<std::uint64_t>(Select(
                                   static_cast<Hypotheses>(*mv),
                                   static_cast<NameClass>(*fv)
                               )) != *v)
                        {
                            throw std::logic_error(
                                "inconsistent conditional declaration"
                            );
                        }
                        if (*v
                                == static_cast<std::uint64_t>(
                                    Choice::Declaration
                                )
                            || *v
                                   == static_cast<std::uint64_t>(
                                       Choice::FunctionDeclaration
                                   )
                            || *v
                                   == static_cast<std::uint64_t>(
                                       Choice::DirectInitialization
                                   ))
                        {
                            return e.classification;
                        }
                    }
                }
                if (s.context == Context::Namespace || s.parent == i)
                {
                    return NameClass::Unknown;
                }
                i = s.parent;
            }
        }

        [[nodiscard]] NodeId materialize(
            Plan const& p,
            std::size_t scope_id,
            ByteRange   full,
            bool        open = false
        )
        {
            if (p.root >= p.nodes.size())
            {
                throw std::logic_error("invalid parser plan root");
            }
            std::vector<bool>  live(p.nodes.size());
            std::vector<Index> work{p.root};
            while (!work.empty())
            {
                auto i = work.back();
                work.pop_back();
                if (i >= live.size())
                {
                    throw std::logic_error("invalid parser edge");
                }
                if (live[i])
                {
                    continue;
                }
                live[i] = true;
                for (auto edge : p.nodes[i].edges)
                {
                    work.push_back(edge.index);
                }
            }
            std::vector<NodeId>    ids(p.nodes.size());
            std::vector<NameClass> classes(p.nodes.size(), NameClass::Unknown);
            for (auto& s : p.symbols)
            {
                if (s.declaration < classes.size())
                {
                    classes[s.declaration] = s.classification;
                }
            }
            for (auto& s : p.template_symbols)
            {
                if (s.declaration < classes.size())
                {
                    classes[s.declaration] = s.classification;
                }
            }
            for (std::size_t i = 0; i < p.nodes.size(); ++i)
            {
                if (!live[i])
                {
                    continue;
                }
                auto& d          = p.nodes[i];
                auto  r          = i == p.root ? full : d.range;
                bool  unfinished = open && i == p.root;
                if (d.kind == NodeKind::Token)
                {
                    if (!d.token)
                    {
                        throw std::logic_error("missing physical token kind");
                    }
                    ids[i] = graph_->create_token(*d.token, span(r));
                    continue;
                }
                std::vector keys{
                    Field(Facet::Range),
                    Field(Facet::SyntaxClosed),
                    LexicalScope,
                    ParserRecovered
                };
                if (d.name)
                {
                    keys.push_back(Field(Facet::Name));
                }
                if (classes[i] != NameClass::Unknown)
                {
                    keys.push_back(DeclaredNameClass);
                }
                std::array<std::uint32_t, static_cast<std::size_t>(Role::Count)>
                                      counters{};
                std::vector<FieldKey> edges;
                edges.reserve(d.edges.size());
                for (auto e : d.edges)
                {
                    auto rindex = static_cast<std::size_t>(e.role);
                    if (rindex >= counters.size() || e.index >= i
                        || !ids[e.index])
                    {
                        throw std::logic_error("invalid draft edge");
                    }
                    auto k = Child(e.role, counters[rindex]++);
                    keys.push_back(k);
                    edges.push_back(k);
                }
                auto        id = graph_->create(d.kind, file_, keys);
                PartialNode patch;
                patch.set(
                    {id, Field(Facet::Range)},
                    Value::source(span(r)),
                    0,
                    !unfinished
                );
                patch.set(
                    {id, LexicalScope},
                    Value::node(scopes_.at(scope_id).node),
                    0,
                    true
                );
                if (d.name)
                {
                    patch.set(
                        {id, Field(Facet::Name)},
                        Value::source(span(*d.name)),
                        0,
                        true
                    );
                }
                if (classes[i] != NameClass::Unknown)
                {
                    patch.set(
                        {id, DeclaredNameClass},
                        Value::u64(static_cast<std::uint64_t>(classes[i])),
                        0,
                        true
                    );
                }
                for (std::size_t j = 0; j < d.edges.size(); ++j)
                {
                    patch.set(
                        {id, edges[j]},
                        Value::node(ids[d.edges[j].index]),
                        0,
                        true
                    );
                }
                if (!unfinished)
                {
                    patch.set(
                        {id, ParserRecovered},
                        Value::boolean(false),
                        0,
                        true
                    );
                    patch.set(
                        {id, Field(Facet::SyntaxClosed)},
                        Value::boolean(true),
                        0,
                        true
                    );
                }
                graph_->apply(std::move(patch));
                ids[i] = id;
            }
            return ids[p.root];
        }

        void register_symbols(
            Plan const& p,
            std::size_t i,
            NodeId      conditional = {},
            std::size_t first       = 0,
            std::size_t count       = std::numeric_limits<std::size_t>::max(),
            std::optional<ByteOffset> publication = {}
        )
        {
            auto end = first + std::min(count, p.symbols.size() - first);
            for (auto j = first; j < end; ++j)
            {
                auto& s = p.symbols[j];
                add_symbol(
                    i,
                    s.identifier,
                    {publication.value_or(s.name.end()),
                     s.classification,
                     conditional}
                );
            }
        }

        void recover(
            Frame&                 f,
            ByteRange              r,
            IssueKind              kind,
            diagnostics::ErrorCode code,
            std::string            detail
        )
        {
            auto id = new_node(
                NodeKind::ErrorNode,
                r,
                scopes_[f.scope].node,
                false,
                true
            );
            attach(f, id, r.end());
            f.recovered = true;
            issue(kind, code, r, std::move(detail));
        }

        [[nodiscard]] std::optional<Plan> parse_decl(
            std::span<Lexeme const> ts,
            bool                    direct = false
        )
        {
            ++stats_.hypotheses_tested;
            auto p = grammar::Try(
                [&]
                {
                    return grammar::Reader(
                               ts,
                               source_,
                               options_.limits,
                               graph_->profile(),
                               direct
                    )
                        .declaration_statement();
                }
            );
            if (!p)
            {
                ++stats_.branches_rejected;
            }
            return p;
        }

        [[nodiscard]] std::optional<Plan> parse_expr(std::span<Lexeme const> ts)
        {
            ++stats_.hypotheses_tested;
            auto p = grammar::Try(
                [&]
                {
                    return grammar::Reader(
                               ts,
                               source_,
                               options_.limits,
                               graph_->profile()
                    )
                        .expression_statement();
                }
            );
            if (!p)
            {
                ++stats_.branches_rejected;
            }
            return p;
        }

        void defer(
            Frame&        f,
            Plan const&   decl,
            ByteRange     full,
            Lexeme const& probe,
            Hypotheses    alternatives
        )
        {
            auto& ts = f.buffer;
            if (pending_.size() >= options_.limits.max_pending
                || ts.size()
                       > options_.limits.max_pending_tokens - pending_tokens_)
            {
                throw grammar::LimitExceeded("pending hypothesis budget");
            }
            if (decl.symbols.empty() || ts.empty() || !IsWord(probe.kind))
            {
                throw std::logic_error("invalid ambiguity plan");
            }
            auto id = graph_->create(
                NodeKind::AmbiguousNode,
                file_,
                std::array{
                    Field(Facet::Range),
                    Field(Facet::Name),
                    Field(Facet::SyntaxClosed),
                    LexicalScope,
                    ParserRecovered,
                    HypothesisMask,
                    NameClassification,
                    SelectedAlternative,
                    Child(Role::Alternative)
                }
            );
            PartialNode patch;
            patch.set(
                {id, Field(Facet::Range)},
                Value::source(span(full)),
                0,
                true
            );
            patch.set(
                {id, Field(Facet::Name)},
                Value::source(span(probe.range)),
                0,
                true
            );
            patch.set(
                {id, LexicalScope},
                Value::node(scopes_[f.scope].node),
                0,
                true
            );
            patch.set({id, HypothesisMask}, Value::u64(alternatives), 0, true);
            graph_->apply(std::move(patch));
            std::array deps{
                Dependency{{id, NameClassification}, Requirement::Final},
                Dependency{{id, HypothesisMask}, Requirement::Final}
            };
            std::array outs{Address{id, SelectedAlternative}};
            auto       task =
                graph_->subscribe(kSelectHypothesisOperation, deps, outs);
            LookupRequest request{
                id,
                scopes_[f.scope].node,
                span(probe.range),
                probe.range.begin,
                spelling(probe),
                task,
                alternatives
            };
            register_symbols(
                decl,
                f.scope,
                id,
                0,
                std::numeric_limits<std::size_t>::max(),
                full.end()
            );
            ++scopes_[f.scope].pending;
            auto n = ts.size();
            pending_.emplace(
                id,
                Pending{std::move(request), f.scope, full, std::move(ts)}
            );
            pending_tokens_ += n;
            stats_.peak_pending_tokens =
                std::max(stats_.peak_pending_tokens, pending_tokens_);
            ++stats_.ambiguities;
            attach(f, id, full.end());
        }

        void region(Frame& f, ByteOffset end, bool terminated)
        {
            if (f.buffer.empty())
            {
                if (terminated)
                {
                    auto r  = ByteRange{end - 1, 1};
                    auto id = new_node(
                        scopes_[f.scope].context == Context::Block
                            ? NodeKind::NullStatement
                            : NodeKind::EmptyDeclaration,
                        r,
                        scopes_[f.scope].node,
                        false
                    );
                    attach(f, id, end);
                }
                return;
            }
            auto full = through(range(f.buffer), end);
            auto c    = scopes_[f.scope].context;
            if (!terminated || f.malformed)
            {
                recover(
                    f,
                    full,
                    IssueKind::Syntax,
                    diagnostics::ErrorCode::ParserExpectedSemicolon,
                    "incomplete or mismatched token region"
                );
            }
            else if (
                std::ranges::any_of(
                    f.buffer,
                    [](auto& t)
                    {
                        return t.kind == T::Invalid;
                    }
                )
            )
            {
                recover(
                    f,
                    full,
                    IssueKind::Lexical,
                    diagnostics::ErrorCode::ParserExpectedExpression,
                    "invalid lexer token"
                );
            }
            else
            {
                auto sp = grammar::Try(
                    [&]
                    {
                        return grammar::Reader(
                                   f.buffer,
                                   source_,
                                   options_.limits,
                                   graph_->profile()
                        )
                            .special(c);
                    }
                );
                if (sp)
                {
                    attach(f, materialize(*sp, f.scope, full), end);
                }
                else
                {
                    auto                d = parse_decl(f.buffer);
                    std::optional<Plan> e;
                    if (c == Context::Block)
                    {
                        e = parse_expr(f.buffer);
                    }
                    if (d && !d->function_probes.empty())
                    {
                        auto direct = parse_decl(f.buffer, true);
                        if (direct)
                        {
                            // Multi-dimensional ambiguities must not be
                            // resolved by guesswork. The one-probe initializer
                            // case uses the same scheduler protocol.
                            if (e || d->symbols.size() != 1)
                            {
                                recover(
                                    f,
                                    full,
                                    IssueKind::Unsupported,
                                    diagnostics::ErrorCode::
                                        ParserRecoveryAbandoned,
                                    "combined declaration/initializer "
                                    "ambiguity not implemented"
                                );
                            }
                            else
                            {
                                bool has_value = false, not_found = false;
                                std::vector<Lexeme> unknown;
                                for (auto& probe : d->function_probes)
                                {
                                    auto cls = classify(
                                        f.scope,
                                        spelling(probe),
                                        probe.range.begin
                                    );
                                    has_value |= cls == NameClass::Value;
                                    not_found |= cls == NameClass::NotFound;
                                    if (cls == NameClass::Unknown)
                                    {
                                        unknown.push_back(probe);
                                    }
                                }
                                if (not_found)
                                {
                                    recover(
                                        f,
                                        full,
                                        IssueKind::Unresolved,
                                        diagnostics::ErrorCode::
                                            ParserAmbiguousParse,
                                        "initializer name not found"
                                    );
                                }
                                else if (has_value)
                                {
                                    auto id =
                                        materialize(*direct, f.scope, full);
                                    register_symbols(*direct, f.scope);
                                    attach(f, id, end);
                                }
                                else if (unknown.empty())
                                {
                                    auto id = materialize(*d, f.scope, full);
                                    register_symbols(*d, f.scope);
                                    attach(f, id, end);
                                }
                                else if (unknown.size() == 1)
                                {
                                    defer(
                                        f,
                                        *d,
                                        full,
                                        unknown.front(),
                                        kInitializerAlternatives
                                    );
                                }
                                else
                                {
                                    recover(
                                        f,
                                        full,
                                        IssueKind::Unsupported,
                                        diagnostics::ErrorCode::
                                            ParserRecoveryAbandoned,
                                        "multiple independent initializer "
                                        "lookup facts not implemented"
                                    );
                                }
                            }
                        }
                        else if (e)
                        {
                            recover(
                                f,
                                full,
                                IssueKind::Unsupported,
                                diagnostics::ErrorCode::ParserRecoveryAbandoned,
                                "nested declarator ambiguity not implemented"
                            );
                        }
                        else
                        {
                            auto id = materialize(*d, f.scope, full);
                            register_symbols(*d, f.scope);
                            attach(f, id, end);
                        }
                    }
                    else if (
                        d && e && d->type_probe && IsWord(f.buffer.front().kind)
                    )
                    {
                        auto cls = classify(
                            f.scope,
                            *d->type_probe,
                            f.buffer.front().range.begin
                        );
                        if (cls == NameClass::Unknown)
                        {
                            defer(
                                f,
                                *d,
                                full,
                                f.buffer.front(),
                                kStatementAlternatives
                            );
                        }
                        else if (cls == NameClass::Type)
                        {
                            auto id = materialize(*d, f.scope, full);
                            register_symbols(*d, f.scope);
                            attach(f, id, end);
                        }
                        else if (cls == NameClass::Value)
                        {
                            attach(f, materialize(*e, f.scope, full), end);
                        }
                        else
                        {
                            recover(
                                f,
                                full,
                                IssueKind::Unresolved,
                                diagnostics::ErrorCode::ParserAmbiguousParse,
                                "type-name classification failed"
                            );
                        }
                    }
                    else if (
                        d && e && !d->type_probe
                        && !IsBuiltin(f.buffer.front().kind)
                    )
                    {
                        recover(
                            f,
                            full,
                            IssueKind::Unsupported,
                            diagnostics::ErrorCode::ParserRecoveryAbandoned,
                            "qualified/template-name disambiguation requires a "
                            "richer semantic probe"
                        );
                    }
                    else if (d)
                    {
                        auto id = materialize(*d, f.scope, full);
                        register_symbols(*d, f.scope);
                        attach(f, id, end);
                    }
                    else if (e)
                    {
                        attach(f, materialize(*e, f.scope, full), end);
                    }
                    else
                    {
                        recover(
                            f,
                            full,
                            IssueKind::Unsupported,
                            diagnostics::ErrorCode::ParserRecoveryAbandoned,
                            "no implemented grammar alternative accepted this "
                            "region; may be valid C++ outside the current "
                            "subset"
                        );
                    }
                }
            }
            f.buffer.clear();
            f.closers.clear();
            f.malformed  = false;
            f.hypotheses = 0;
        }

        void enum_item(Frame& f, ByteOffset end)
        {
            if (f.buffer.empty())
            {
                return;
            }
            auto full = through(range(f.buffer), end);
            auto p    = grammar::Try(
                [&]
                {
                    return grammar::Reader(
                               f.buffer,
                               source_,
                               options_.limits,
                               graph_->profile()
                    )
                        .enumerator();
                }
            );
            if (!p || f.malformed)
            {
                recover(
                    f,
                    full,
                    IssueKind::Unsupported,
                    diagnostics::ErrorCode::ParserRecoveryAbandoned,
                    "unsupported enumerator"
                );
            }
            else
            {
                auto id = materialize(*p, f.scope, full);
                register_symbols(*p, f.scope);
                attach(f, id, end);
            }
            f.buffer.clear();
            f.closers.clear();
            f.malformed  = false;
            f.hypotheses = 0;
        }

        void push_frame(Frame f)
        {
            if (frames_.size() >= options_.limits.max_frames)
            {
                throw grammar::LimitExceeded("parser frame budget");
            }
            frames_.push_back(std::move(f));
            stats_.peak_frames = std::max(stats_.peak_frames, frames_.size());
        }

        [[nodiscard]] bool open_block(Frame& parent, Lexeme const& brace)
        {
            auto begin = parent.buffer.empty()
                             ? brace.range.begin
                             : parent.buffer.front().range.begin;
            auto end   = brace.range.end();
            auto c     = scopes_[parent.scope].context;
            if (parent.buffer.empty())
            {
                if (c != Context::Block)
                {
                    return false;
                }
                auto id = new_node(
                    NodeKind::CompoundStatement,
                    brace.range,
                    parent.node,
                    true
                );
                auto s = scope(id, parent.scope, Context::Block);
                attach(parent, id, end);
                push_frame({id, s, brace.range.begin});
                return true;
            }
            auto header = grammar::Try(
                [&]
                {
                    return grammar::Reader(
                               parent.buffer,
                               source_,
                               options_.limits,
                               graph_->profile()
                    )
                        .header(c);
                }
            );
            if (!header)
            {
                return false;
            }
            auto& h    = *header;
            auto  form = h.form;
            auto  id =
                materialize(h.plan, parent.scope, {begin, end - begin}, true);
            bool const fn      = form == HeaderForm::Function,
                       control = form == HeaderForm::Control;
            bool if_then = control && parent.buffer.front().kind == T::KwIf;
            auto parent_scope = parent.scope;
            auto parent_node  = parent.node;
            if (fn)
            {
                if (!h.plan.symbols.empty())
                {
                    register_symbols(h.plan, parent_scope, {}, 0, 1);
                }
            }
            else if (!control)
            {
                register_symbols(h.plan, parent_scope);
            }
            attach(parent, id, end);
            parent.buffer.clear();
            parent.closers.clear();
            parent.hypotheses = 0;
            if (fn || control)
            {
                auto body = new_node(
                    NodeKind::CompoundStatement,
                    brace.range,
                    parent_node,
                    true
                );
                link(id, h.body_role, 0, body);
                auto s = scope(body, parent_scope, Context::Block);
                for (auto& t : h.plan.template_symbols)
                {
                    add_symbol(
                        s,
                        t.identifier,
                        {t.name.end(), t.classification, {}}
                    );
                }
                if (fn && !h.plan.symbols.empty())
                {
                    register_symbols(h.plan, s, {}, 1);
                }
                else if (control)
                {
                    register_symbols(h.plan, s);
                }
                Frame f{body, s, brace.range.begin};
                f.outer   = WaitingClose{id, begin, end};
                f.if_then = if_then;
                push_frame(std::move(f));
            }
            else
            {
                auto subctx =
                    form == HeaderForm::Class || form == HeaderForm::Enum
                        ? Context::Class
                    : form == HeaderForm::Consteval ? Context::Block
                                                    : Context::Namespace;
                auto s = scope(id, parent_scope, subctx);
                for (auto& t : h.plan.template_symbols)
                {
                    add_symbol(
                        s,
                        t.identifier,
                        {t.name.end(), t.classification, {}}
                    );
                }
                Frame f{id, s, begin};
                f.role = form == HeaderForm::Class ? Role::Member : Role::Item;
                f.needs_semi = h.needs_semicolon;
                f.is_enum    = form == HeaderForm::Enum;
                push_frame(std::move(f));
            }
            return true;
        }

        void finish_if(Frame& f)
        {
            if (!f.after_if)
            {
                return;
            }
            auto w = *f.after_if;
            close_node(w.node, w.begin, w.end, w.recovered);
            f.after_if.reset();
            f.else_wait_brace = false;
        }

        void finish_class(Frame& f, ByteOffset end, bool recovered)
        {
            auto w = *f.after_class;
            close_node(w.node, w.begin, end, w.recovered || recovered);
            f.after_class.reset();
            f.recovered |= recovered;
        }

        void finish_frame(
            ByteOffset end,
            ByteOffset closing_begin,
            bool       recovered
        )
        {
            if (frames_.size() < 2)
            {
                throw std::logic_error("parser root pop");
            }
            auto& f = frames_.back();
            if (f.after_if)
            {
                if (f.else_wait_brace)
                {
                    f.after_if->recovered = true;
                    f.recovered           = true;
                    issue(
                        IssueKind::Syntax,
                        diagnostics::ErrorCode::ParserUnexpectedEndOfFile,
                        {closing_begin, 0},
                        "missing else body"
                    );
                }
                finish_if(f);
            }
            if (f.after_class)
            {
                auto w = *f.after_class;
                issue(
                    IssueKind::Syntax,
                    diagnostics::ErrorCode::ParserExpectedSemicolon,
                    {w.end, 0},
                    "expected semicolon after type definition"
                );
                finish_class(f, w.end, true);
            }
            if (f.is_enum)
            {
                enum_item(f, closing_begin);
            }
            else if (!f.buffer.empty())
            {
                region(f, closing_begin, false);
            }
            f.recovered |= recovered;
            auto id       = f.node;
            auto begin    = f.begin;
            auto scope_id = f.scope;
            auto outer    = f.outer;
            bool needs = f.needs_semi, if_then = f.if_then, bad = f.recovered;
            scopes_[scope_id].ended = true;
            seal_scope(scope_id);
            if (!needs || recovered)
            {
                close_node(id, begin, end, bad);
            }
            else
            {
                update_open_range(id, end);
            }
            frames_.pop_back();
            auto& parent = frames_.back();
            parent.recovered |= bad;
            if (needs && !recovered)
            {
                parent.after_class = WaitingClose{id, begin, end, bad};
            }
            if (outer)
            {
                outer->end = end;
                outer->recovered |= bad;
                update_open_range(outer->node, end);
                if (if_then && !recovered)
                {
                    parent.after_if = *outer;
                }
                else
                {
                    close_node(
                        outer->node,
                        outer->begin,
                        end,
                        outer->recovered
                    );
                }
            }
            update_open_range(parent.node, end);
        }

        void prefix_hypotheses(Frame& f, Lexeme const& token)
        {
            using H = Hypothesis;
            auto k  = token.kind;
            if (f.buffer.empty())
            {
                if (k == T::KwNamespace || k == T::KwClass || k == T::KwStruct
                    || k == T::KwUnion || k == T::KwEnum)
                {
                    f.hypotheses = Bit(H::Scope) | Bit(H::Declaration);
                }
                else if (
                    k == T::KwReturn || k == T::KwCoReturn || k == T::KwBreak
                    || k == T::KwContinue || k == T::KwGoto
                )
                {
                    f.hypotheses = Bit(H::Jump);
                }
                else if (
                    k == T::KwIf || k == T::KwFor || k == T::KwWhile
                    || k == T::KwSwitch || k == T::KwDo
                )
                {
                    f.hypotheses = Bit(H::Control);
                }
                else if (
                    k == T::KwExport || word(token, "module")
                    || word(token, "import")
                )
                {
                    f.hypotheses = Bit(H::Module) | Bit(H::Declaration)
                                   | Bit(H::Expression) | Bit(H::Scope);
                }
                else if (IsWord(k) || IsBuiltin(k) || IsSpecifier(k))
                {
                    f.hypotheses = Bit(H::Declaration) | Bit(H::Expression)
                                   | Bit(H::Function);
                }
                else
                {
                    f.hypotheses = Bit(H::Expression) | Bit(H::Other);
                }
            }
            else if (
                f.buffer.size() == 1 && IsWord(f.buffer.front().kind)
                && IsWord(k)
            )
            {
                f.hypotheses &= ~Bit(H::Expression);
            }
        }

        void significant(Lexeme token)
        {
            auto& f   = frames_.back();
            auto  k   = token.kind;
            auto  end = token.range.end();
            if (f.after_class)
            {
                if (k == T::Semicolon)
                {
                    finish_class(f, end, false);
                    update_open_range(f.node, end);
                    return;
                }
                auto w = *f.after_class;
                issue(
                    IssueKind::Unsupported,
                    diagnostics::ErrorCode::ParserRecoveryAbandoned,
                    {w.end, 0},
                    "missing semicolon or unsupported trailing declarator "
                    "after type definition"
                );
                finish_class(f, w.end, true);
            }
            if (f.after_if)
            {
                if (!f.else_wait_brace && k == T::KwElse)
                {
                    f.else_wait_brace = true;
                    return;
                }
                if (f.else_wait_brace)
                {
                    if (k == T::LeftBrace)
                    {
                        auto w    = *f.after_if;
                        auto body = new_node(
                            NodeKind::CompoundStatement,
                            token.range,
                            f.node,
                            true
                        );
                        link(w.node, Role::Else, 0, body);
                        auto s = scope(body, f.scope, Context::Block);
                        f.after_if.reset();
                        f.else_wait_brace = false;
                        Frame next{body, s, token.range.begin};
                        next.outer = w;
                        push_frame(std::move(next));
                        return;
                    }
                    issue(
                        IssueKind::Unsupported,
                        diagnostics::ErrorCode::ParserRecoveryAbandoned,
                        token.range,
                        "unbraced else/else-if is not implemented"
                    );
                    f.after_if->recovered = true;
                    f.recovered           = true;
                }
                finish_if(f);
            }
            if (k == T::RightBrace && !f.closers.empty()
                && f.closers.back() != T::RightBrace && frames_.size() > 1)
            {
                f.malformed = true;
                finish_frame(end, token.range.begin, false);
                return;
            }
            if (f.closers.empty())
            {
                if (k == T::RightBrace)
                {
                    if (frames_.size() == 1)
                    {
                        if (!f.buffer.empty())
                        {
                            region(f, token.range.begin, false);
                        }
                        recover(
                            f,
                            token.range,
                            IssueKind::Syntax,
                            diagnostics::ErrorCode::ParserUnmatchedDelimiter,
                            "unmatched closing brace"
                        );
                    }
                    else
                    {
                        finish_frame(end, token.range.begin, false);
                    }
                    return;
                }
                if (f.is_enum && k == T::Comma)
                {
                    enum_item(f, end);
                    return;
                }
                if (!f.is_enum && k == T::Semicolon)
                {
                    region(f, end, true);
                    return;
                }
                if (k == T::LeftBrace && !f.malformed && !f.is_enum
                    && open_block(f, token))
                {
                    return;
                }
                if (scopes_[f.scope].context == Context::Class && k == T::Colon
                    && f.buffer.size() == 1
                    && (f.buffer[0].kind == T::KwPublic
                        || f.buffer[0].kind == T::KwPrivate
                        || f.buffer[0].kind == T::KwProtected))
                {
                    auto id = new_node(
                        NodeKind::AccessSpecifier,
                        through(range(f.buffer), end),
                        f.node,
                        false
                    );
                    attach(f, id, end);
                    f.buffer.clear();
                    f.hypotheses = 0;
                    return;
                }
            }
            if (f.buffer.size() >= options_.limits.max_segment_tokens)
            {
                throw grammar::LimitExceeded("parser token region budget");
            }
            if (auto close = CloseFor(k))
            {
                if (f.closers.size() >= options_.limits.max_nesting)
                {
                    throw grammar::LimitExceeded("parser delimiter budget");
                }
                f.closers.push_back(*close);
            }
            else if (IsClose(k))
            {
                if (f.closers.empty() || f.closers.back() != k)
                {
                    f.malformed = true;
                    f.closers.clear();
                }
                else
                {
                    f.closers.pop_back();
                }
            }
            prefix_hypotheses(f, token);
            f.buffer.push_back(std::move(token));
            stats_.peak_segment_tokens =
                std::max(stats_.peak_segment_tokens, f.buffer.size());
        }

        void finish_input()
        {
            auto end = source_.size();
            while (frames_.size() > 1)
            {
                issue(
                    IssueKind::Syntax,
                    diagnostics::ErrorCode::ParserUnexpectedEndOfFile,
                    {end, 0},
                    "unclosed scope"
                );
                finish_frame(end, end, true);
            }
            auto& f = frames_.back();
            if (f.after_if)
            {
                if (f.else_wait_brace)
                {
                    f.after_if->recovered = true;
                    f.recovered           = true;
                    issue(
                        IssueKind::Syntax,
                        diagnostics::ErrorCode::ParserUnexpectedEndOfFile,
                        {end, 0},
                        "missing else body"
                    );
                }
                finish_if(f);
            }
            if (f.after_class)
            {
                auto w = *f.after_class;
                issue(
                    IssueKind::Syntax,
                    diagnostics::ErrorCode::ParserExpectedSemicolon,
                    {w.end, 0},
                    "missing semicolon after type definition"
                );
                finish_class(f, w.end, true);
            }
            if (!f.buffer.empty())
            {
                region(f, end, false);
            }
            scopes_[0].ended = true;
            seal_scope(0);
            close_node(root_, 0, end, f.recovered);
            eof_ = true;
        }

        bool publish_name(Pending& p, NameClass cls)
        {
            if (cls == NameClass::Unknown || cls > NameClass::NotFound)
            {
                throw std::invalid_argument(
                    "invalid final name classification"
                );
            }
            auto a   = Address{p.request.ambiguity, NameClassification};
            auto old = graph_->read(a);
            if (old.final())
            {
                auto v = old.value.get<std::uint64_t>();
                if (!v || *v != static_cast<std::uint64_t>(cls))
                {
                    throw std::logic_error("conflicting sealed classification");
                }
                return false;
            }
            PartialNode patch;
            patch.set(
                a,
                Value::u64(static_cast<std::uint64_t>(cls)),
                old.version,
                true
            );
            graph_->apply(std::move(patch));
            return true;
        }

        void complete_pending(Pending& p, Choice choice)
        {
            NodeId target;
            bool   recovered = choice == Choice::Rejected;
            if (recovered)
            {
                target = new_node(
                    NodeKind::ErrorNode,
                    p.range,
                    scopes_[p.scope].node,
                    false,
                    true
                );
                issue(
                    IssueKind::Unresolved,
                    diagnostics::ErrorCode::ParserAmbiguousParse,
                    p.range,
                    "name resolver could not classify ambiguous type/name"
                );
            }
            else
            {
                auto plan = choice == Choice::Expression
                                ? parse_expr(p.tokens)
                                : parse_decl(
                                      p.tokens,
                                      choice == Choice::DirectInitialization
                                  );
                if (!plan)
                {
                    throw std::logic_error(
                        "winning hypothesis no longer parses"
                    );
                }
                target = materialize(*plan, p.scope, p.range);
            }
            auto        id = p.request.ambiguity;
            PartialNode patch;
            patch.set(
                {id, Child(Role::Alternative)},
                Value::node(target),
                0,
                true
            );
            patch
                .set({id, ParserRecovered}, Value::boolean(recovered), 0, true);
            patch.set(
                {id, Field(Facet::SyntaxClosed)},
                Value::boolean(true),
                0,
                true
            );
            graph_->apply(std::move(patch));
            --scopes_[p.scope].pending;
            seal_scope(p.scope);
            pending_tokens_ -= p.tokens.size();
            ++stats_.resolved;
        }

        std::size_t poll_impl(std::size_t max)
        {
            std::size_t processed = 0, visited = 0;
            auto const  budget = std::min(max, pending_.size());
            while (visited < budget && !pending_.empty())
            {
                auto it = pending_.upper_bound(poll_cursor_);
                if (it == pending_.end())
                {
                    it = pending_.begin();
                }
                poll_cursor_ = it->first;
                ++visited;
                auto& p = it->second;
                auto  selected =
                    graph_->read({p.request.ambiguity, SelectedAlternative});
                if (selected.final())
                {
                    auto v = selected.value.get<std::uint64_t>();
                    auto cls =
                        graph_->read({p.request.ambiguity, NameClassification});
                    auto fact = cls.value.get<std::uint64_t>();
                    if (!v || !cls.final() || !fact || *fact < 1 || *fact > 3
                        || static_cast<std::uint64_t>(Select(
                               p.request.alternatives,
                               static_cast<NameClass>(*fact)
                           )) != *v)
                    {
                        throw std::logic_error(
                            "hypothesis result inconsistent with authoritative "
                            "name fact"
                        );
                    }
                    NodeId blocked;
                    auto   local = classify(
                        p.scope,
                        p.request.identifier,
                        p.request.point,
                        &blocked
                    );
                    if (blocked)
                    {
                        continue;
                    }
                    if (local != NameClass::Unknown
                        && static_cast<std::uint64_t>(local) != *fact)
                    {
                        throw std::logic_error(
                            "external classification conflicts with lexical "
                            "dependency"
                        );
                    }
                    complete_pending(p, static_cast<Choice>(*v));
                    pending_.erase(it);
                    ++processed;
                    continue;
                }
                auto cls =
                    classify(p.scope, p.request.identifier, p.request.point);
                if (cls != NameClass::Unknown && publish_name(p, cls))
                {
                    ++processed;
                }
            }
            return processed;
        }

        bool producer_finished_ = false;
        bool consuming_         = false;

        void report_producer()
        {
            if (!consuming_ && eof_ && pending_.empty() && !producer_finished_)
            {
                graph_->finish_syntax(file_, !failed_ && !stats_.issues);
                producer_finished_ = true;
            }
        }

      public:

        explicit Parser(
            std::shared_ptr<CompilationGraph> graph,
            FileId                            file,
            Options                           options = {}
        )
            : graph_(checked(std::move(graph), options))
            , file_(file)
            , options_(std::move(options))
            , source_(graph_->source(file))
            , scanner_(graph_, file)
        {
            graph_->begin_syntax(file_);
            try
            {
                root_ = new_node(NodeKind::TranslationUnit, {0, 0}, {}, true);
                graph_->register_syntax_root(file_, root_);
                auto i = scope(root_, 0, Context::Unit);
                push_frame({root_, i, 0});
            }
            catch (...)
            {
                graph_->poison_syntax(file_);
                throw;
            }
        }

        ~Parser() noexcept
        {
            for (auto& [id, p] : pending_)
            {
                try
                {
                    (void)graph_->cancel(p.request.task);
                }
                catch (...)
                {}
            }
            graph_->abandon_syntax(file_);
        }

        Parser(Parser const&)            = delete;
        Parser& operator=(Parser const&) = delete;
        Parser(Parser&&)                 = delete;
        Parser& operator=(Parser&&)      = delete;

        [[nodiscard]] NodeId root() const noexcept
        {
            return root_;
        }

        // Accessors, push, provide and poll are producer-thread operations.
        // Graph readers and ExecuteHypothesis workers can run concurrently.
        [[nodiscard]] Progress progress() const noexcept
        {
            return {
                scanner_.consumed(),
                frames_.back().buffer.size(),
                frames_.size(),
                pending_.size(),
                frames_.back().hypotheses,
                frames_.back().node,
                eof_,
                failed_,
                pending_tokens_,
                symbols_
            };
        }

        [[nodiscard]] Stats stats() const noexcept
        {
            return stats_;
        }

        [[nodiscard]] std::vector<Issue> const& issues() const noexcept
        {
            return issues_;
        }

        [[nodiscard]] std::vector<LookupRequest> requests() const
        {
            std::vector<LookupRequest> out;
            out.reserve(pending_.size());
            for (auto& [id, p] : pending_)
            {
                if (!graph_->read({id, NameClassification}).final())
                {
                    auto r = p.request;
                    (void)
                        classify(p.scope, r.identifier, r.point, &r.blocked_by);
                    out.push_back(std::move(r));
                }
            }
            return out;
        }

        bool provide(NodeId ambiguity, NameClass classification)
        {
            Entry e(*this);
            if (failed_)
            {
                throw std::logic_error("parser failed");
            }
            auto it = pending_.find(ambiguity);
            if (it == pending_.end())
            {
                return false;
            }
            NodeId blocked;
            auto   known = classify(
                it->second.scope,
                it->second.request.identifier,
                it->second.request.point,
                &blocked
            );
            if (blocked)
            {
                throw std::logic_error(
                    "lookup depends on earlier unresolved hypothesis"
                );
            }
            if (known != NameClass::Unknown && known != classification)
            {
                throw std::invalid_argument(
                    "classification conflicts with lexical fact"
                );
            }
            return publish_name(it->second, classification);
        }

        std::size_t poll(std::size_t max = 1024)
        {
            Entry e(*this);
            if (failed_)
            {
                throw std::logic_error("parser failed");
            }
            try
            {
                auto n = poll_impl(max);
                report_producer();
                return n;
            }
            catch (...)
            {
                failed_ = true;
                graph_->poison_syntax(file_);
                throw;
            }
        }

        void push(lexer::Token const& t)
        {
            Entry e(*this);
            if (eof_ || failed_)
            {
                throw std::logic_error("parser already finished/failed");
            }
            try
            {
                if (stats_.physical_tokens >= options_.limits.max_tokens)
                {
                    throw grammar::LimitExceeded("physical token budget");
                }
                ++stats_.physical_tokens;
                auto physical = scanner_.scan(t);
                if (!physical)
                {
                    finish_input();
                    report_producer();
                    return;
                }
                if (IsTrivia(t.type))
                {
                    return;
                }
                ++stats_.significant_tokens;
                Lexeme x{physical->kind, physical->span.range};
                if (IsWord(x.kind))
                {
                    if (x.range.length > options_.limits.max_identifier_bytes)
                    {
                        throw grammar::LimitExceeded("identifier byte budget");
                    }
                    auto decoded = lexer::rules_detail::scan_identifier(
                        t.lexeme,
                        LexerProfile(graph_->profile()),
                        true
                    );
                    if (decoded.length != t.lexeme.size()
                        || decoded.code != diagnostics::ErrorCode::Unknown)
                    {
                        throw std::invalid_argument(
                            "malformed identifier token"
                        );
                    }
                    if (decoded.decoded != t.lexeme)
                    {
                        x.decoded = std::make_shared<std::string const>(
                            std::move(decoded.decoded)
                        );
                    }
                }
                significant(std::move(x));
            }
            catch (...)
            {
                failed_ = true;
                graph_->poison_syntax(file_);
                throw;
            }
        }

        template <std::ranges::input_range Range>
        void consume(Range&& tokens, std::stop_token stop = {})
        {
            try
            {
                consuming_ = true;
                if (stop.stop_requested())
                {
                    throw std::runtime_error("parser cancelled");
                }
                for (auto&& t : tokens)
                {
                    if (stop.stop_requested())
                    {
                        throw std::runtime_error(
                            "parser cancelled; incomplete graph must not be "
                            "compiled"
                        );
                    }
                    push(t);
                }
                if (!eof_)
                {
                    throw std::logic_error("truncated lexer token stream");
                }
                consuming_ = false;
                report_producer();
            }
            catch (...)
            {
                failed_ = true;
                graph_->poison_syntax(file_);
                throw;
            }
        }

        // Slice pins the source bytes across lexer coroutine suspension.
        void parse_source(std::stop_token stop = {})
        {
            if (scanner_.consumed() || eof_ || failed_)
            {
                throw std::logic_error("parse_source requires fresh parser");
            }
            try
            {
                auto                pin = source_.slice({0, source_.size()});
                lexer::LexerOptions lo;
                lo.preserve_trivia     = true;
                lo.filename            = options_.filename;
                lo.language            = options_.language;
                lo.compilation_id      = graph_->session();
                lo.translation_unit_id = file_.slot;
                lo.broker              = options_.broker;
                lexer::LightLexer lex(
                    std::move(lo),
                    LexerProfile(graph_->profile())
                );
                auto tokens = lex.process(pin.view());
                consume(tokens, stop);
            }
            catch (...)
            {
                failed_ = true;
                graph_->poison_syntax(file_);
                throw;
            }
        }

        [[nodiscard]] bool complete() const noexcept
        {
            return eof_ && !failed_ && pending_.empty() && !stats_.issues;
        }
    };
}  // namespace light::parser
