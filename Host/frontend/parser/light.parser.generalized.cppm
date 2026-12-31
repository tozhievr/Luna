// Syntax-only generalized parser. No symbol-table or type inference.
export module light.parser.generalized;
import std;
export import light.parser.earley;
export import light.parser.derivation;
import light.ast.streaming.lexer;
import light.lexer.rules;
import light.diagnostics.broker;
import light.ast.streaming.diagnostics;

export namespace light::parser::generalized
{
    enum class ParseMode : std::uint8_t
    {
        Regions,
        WholeUnit
    };
    inline constexpr FieldKey GrammarSymbol = ast::stream::ProductionSymbol;
    inline constexpr FieldKey GrammarRule   = ast::stream::ProductionRule;
    inline constexpr FieldKey ChartStateCount =
        Field(Facet::Custom, 0x4c510003u);
    inline constexpr FieldKey SyntaxAccepted =
        Field(Facet::Custom, 0x4c510004u);
    inline constexpr FieldKey ForestSize = Field(Facet::Custom, 0x4c510005u);
    inline constexpr FieldKey BoundaryHypothesisMask =
        Field(Facet::Custom, 0x4c510006u);
    inline constexpr FieldKey NamespaceEnter =
        Field(Facet::Custom, 0x4c510007u);
    inline constexpr FieldKey NamespaceExit = Field(Facet::Custom, 0x4c510008u);
    inline constexpr FieldKey AliasPayload = Field(Facet::Custom, 0x4c510009u);
    inline constexpr std::uint64_t ScopeFlagExport      = 1u << 0;
    inline constexpr std::uint64_t ScopeFlagInline      = 1u << 1;
    inline constexpr std::uint64_t ScopeFlagUnnamed     = 1u << 2;
    inline constexpr std::uint64_t ScopeFlagExportGroup = 1u << 3;
    inline constexpr std::uint64_t ScopeFlagExternC     = 1u << 4;
    inline constexpr std::uint64_t ScopeFlagExternCpp   = 1u << 5;
    inline constexpr std::uint64_t ScopeFlagNamespace   = 1u << 6;
    inline constexpr std::uint64_t ScopeFlagConsteval   = 1u << 7;

    constexpr FieldKey Milestone(cfg::Symbol s) noexcept
    {
        return Field(Facet::Custom, 0x4c520000u + s);
    }

    struct ParserOptions
    {
        ParseMode             mode = ParseMode::Regions;
        ChartLimits           chart{};
        EvidenceLimits        evidence{};
        std::size_t           max_regions = 100'000, max_pending = 1024,
                              max_pending_nodes        = 1'000'000,
                              max_pending_alternatives = 2'000'000,
                              max_tokens               = 10'000'000;
        bool                  recover_errors           = false;
        std::size_t           max_errors               = 64;
        bool                  stream_namespaces        = false;
        bool                  deliver_diagnostics      = true;
        diagnostics::Language language = diagnostics::Language::English;
        std::string           filename;
        diagnostics::DiagnosticMessageBroker const* broker = nullptr;

        void validate() const
        {
            chart.validate();
            if (mode > ParseMode::WholeUnit || !max_regions
                || max_regions >= none || !max_pending || !max_pending_nodes
                || !max_pending_alternatives || !max_tokens || !max_errors)
            {
                throw std::invalid_argument(
                    "invalid generalized parser limits"
                );
            }
        }
    };

    struct ParserStats
    {
        std::uint64_t tokens = 0, significant = 0, regions = 0, resolved = 0,
                      chart_states = 0, chart_steps = 0, boundary_checks = 0,
                      boundary_replays = 0, recovered_regions = 0;
        std::size_t   peak_active_tokens = 0, peak_pending_nodes = 0,
                      peak_pending_alternatives = 0, pending_nodes = 0,
                      pending_alternatives = 0;
    };

    struct PendingRegion
    {
        NodeId                        anchor;
        std::shared_ptr<Forest const> forest;
    };

    [[nodiscard]] inline lexer::LexerRuleOptions SyntaxLexerProfile(
        LanguageProfile p
    )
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

    namespace materialization_detail
    {
        inline std::vector<Index> children(
            Forest const&          f,
            Index                  id,
            std::span<Index const> selections
        )
        {
            auto& n = f.node(id);
            if (n.kind != ForestKind::Symbol || selections[id] == none)
            {
                throw std::logic_error("unselected syntax symbol");
            }
            auto& alt = f.alternative(selections[id]);
            auto  r   = alt.rule;
            if (r >= std::size(cfg::rules))
            {
                throw std::logic_error("bad rule");
            }
            auto               p = alt.left;
            std::vector<Index> out;
            out.reserve(cfg::rules[r].size);
            for (std::size_t i = cfg::rules[r].size; i > 0; --i)
            {
                if (p == none || f.node(p).kind != ForestKind::Intermediate
                    || f.node(p).rule != r || selections[p] == none)
                {
                    throw std::logic_error("invalid intermediate forest");
                }
                auto& a = f.alternative(selections[p]);
                if (a.right == none)
                {
                    throw std::logic_error("missing RHS");
                }
                out.push_back(a.right);
                p = a.left;
            }
            if (p != none)
            {
                throw std::logic_error("surplus RHS");
            }
            std::ranges::reverse(out);
            return out;
        }

        inline Role child_role(NodeKind k, std::size_t i, std::size_t n)
        {
            using K = NodeKind;
            using R = Role;
            switch (k)
            {
                case K::BinaryExpression:
                case K::BinaryOperatorExpression:
                case K::ThreeWayComparisonExpression:
                case K::PointerToMemberExpression:
                case K::SimpleAssignmentExpression:
                case K::CompoundAssignmentExpression:
                case K::ImplicationExpression:
                case K::UnicodeOperatorExpression:
                case K::BacktickInfixExpression:
                    return i == 0       ? R::Left
                           : i == 1     ? R::Operator
                           : i + 1 == n ? R::Right
                                        : R::Item;
                case K::UnaryOperatorExpression:
                    return i == 0       ? R::Operator
                           : i + 1 == n ? R::Operand
                                        : R::Item;
                case K::TernaryExpression:
                    return i == 0       ? R::Condition
                           : i == 2     ? R::Then
                           : i + 1 == n ? R::Else
                                        : R::Item;
                case K::CallExpression:
                case K::PostfixCallExpression:
                case K::FunctionCallExpression:
                    return i == 0 ? R::Callee : R::Item;
                case K::SubscriptExpression:
                case K::PostfixSubscriptExpression:
                    return i == 0 ? R::Base : R::Item;
                case K::MemberAccessExpression:
                case K::ArrowMemberAccessExpression:
                case K::SplicedMemberAccessExpression:
                case K::SplicedArrowMemberAccessExpression:
                case K::PostfixMemberAccessExpression:
                case K::ClassMemberAccessExpression:
                    return i == 0 ? R::Base : i + 1 == n ? R::Member : R::Item;
                case K::ExpansionStatement:
                case K::ForStatement:
                case K::RangeForStatement:
                    return i + 1 == n ? R::Body : R::Item;
                case K::LabeledBreakStatement:
                case K::LabeledContinueStatement:
                case K::GotoStatement:
                    return i == 1 ? R::Label : R::Item;
                case K::ParenthesizedExpression:
                    return i == 1 ? R::Operand : R::Item;
                case K::CoAwaitExpression:
                    return i + 1 == n ? R::Operand : R::Item;
                default:
                    return R::Item;
            }
        }

        inline NodeKind production_kind(cfg::RuleId r, std::size_t count)
        {
            auto k = cfg::rules[r].kind;
            if (k == NodeKind::Invalid)
            {
                k = NodeKind::SyntaxList;
            }
            // Keep grammar identity for factored rules that cannot satisfy
            // an existing concrete node's required roles.
            for (auto role : ast::RequiredRoles(k))
            {
                if (role != Role::Unspecified)
                {
                    bool found = false;
                    for (std::size_t j = 0; j < count; ++j)
                    {
                        found |= child_role(k, j, count) == role;
                    }
                    if (!found)
                    {
                        k = NodeKind::SyntaxList;
                        break;
                    }
                }
            }
            return k;
        }

        // Iterative postorder; only the selected derivation is materialized.
        inline NodeId materialize(
            CompilationGraph& g,
            FileId            file,
            Forest const&     f,
            Decision const&   d,
            std::stop_token   stop,
            derivation::Writer* record = nullptr
        )
        {
            if (d.state != Resolution::Unique)
            {
                throw std::logic_error("unresolved forest");
            }
            auto                      select = f.selection_map(d.selections);
            std::vector<NodeId>       ids(f.nodes().size());
            std::vector<Index> ordinal(record ? ids.size() : 0);
            Index emitted{};
            std::vector<std::uint8_t> visiting(f.nodes().size());

            struct Frame
            {
                Index id;
                bool  expanded;
                std::size_t start{};
            };

            std::vector<ast::stream::FinalSyntaxField> fields;
            std::vector<Frame> stack{{f.root(), false}};
            while (!stack.empty())
            {
                if (stop.stop_requested())
                {
                    throw std::runtime_error("materialization cancelled");
                }
                auto [i, expanded, start] = stack.back();
                stack.pop_back();
                if (ids[i])
                {
                    if (record)
                    {
                        record->shared = true;
                        derivation::put(record->bytes, derivation::reference + ordinal[i]);
                        ++record->depth;
                    }
                    continue;
                }
                auto& n = f.node(i);
                if (n.kind == ForestKind::Token)
                {
                    if (record)
                    {
                        ordinal[i] = emitted++;
                        record->token(n.token, n.range);
                    }
                    ids[i] = g.create_token(n.token, {file, n.range});
                    continue;
                }
                if (n.kind != ForestKind::Symbol)
                {
                    throw std::logic_error(
                        "unexpected intermediate materialization"
                    );
                }
                auto kids = children(f, i, select);
                if (!expanded)
                {
                    if (visiting[i])
                    {
                        throw std::logic_error("cyclic selected syntax");
                    }
                    visiting[i] = 1;
                    stack.push_back({i, true, record ? record->bytes.size() : 0});
                    for (auto j = kids.rbegin(); j != kids.rend(); ++j)
                    {
                        if (record || !ids[*j])
                        {
                            stack.push_back({*j, false});
                        }
                    }
                    continue;
                }
                auto r = f.alternative(select[i]).rule;
                if (record)
                {
                    ordinal[i] = emitted++;
                    record->reduce(r, n.range, f, kids);
                    record->signature(n.symbol, n.range, start);
                }
                auto k = production_kind(r, kids.size());
                fields.clear();
                fields.reserve(4 + kids.size());
                fields = {
                    {Field(Facet::Range), Value::source({file, n.range})},
                    {Field(Facet::SyntaxClosed), Value::boolean(true)},
                    {GrammarSymbol, Value::u64(n.symbol)},
                    {GrammarRule, Value::u64(r)}
                };
                for (std::size_t j = 0; j < kids.size(); ++j)
                {
                    if (!ids[kids[j]])
                    {
                        throw std::logic_error("missing materialized child");
                    }
                    fields.push_back(
                        {Child(
                             child_role(k, j, kids.size()),
                             static_cast<std::uint32_t>(j)
                         ),
                         Value::node(ids[kids[j]])}
                    );
                }
                ids[i]      = g.create_closed_syntax(k, file, fields);
                visiting[i] = 2;
            }
            return ids[f.root()];
        }
    }  // namespace materialization_detail

    // All operations on one parser are externally serialized. Multiple
    // parsers can publish concurrently to one CompilationGraph.
    class StreamingParser final
    {
        struct Ref
        {
            T         kind;
            ByteRange range;
        };

        std::shared_ptr<CompilationGraph>               graph_;
        FileId                                          file_;
        ParserOptions                                   opt_;
        std::stop_token                                 stop_;
        ast::SourceText                                 source_;
        ast::stream::TokenPublisher                     scan_;
        std::shared_ptr<Grammar const>                  grammar_;
        std::unique_ptr<Chart>                          chart_;
        std::vector<Ref>                                refs_;
        std::map<NodeId, std::shared_ptr<Forest const>> pending_;
        Decision                                        last_decision_{};
        NodeId                                          decision_anchor_{};
        std::vector<Evidence>                           decision_facts_;
        NodeId                                          root_{}, anchor_{};
        ByteOffset                                      begin_ = 0, last_ = 0;
        std::vector<cfg::Symbol>                        milestones_, published_;
        enum class Phase
        {
            Initial,
            Ordinary,
            Global,
            Module,
            Private
        };
        Phase                phase_ = Phase::Initial;
        ParserStats          stats_;
        std::optional<Issue> issue_;
        std::vector<Issue>   issues_;
        bool             consuming_ = false, sequence_ = false, eof_ = false,
                         rejected_ = false, failed_ = false, reported_ = false;
        bool             recovering_ = false, halted_ = false;
        std::vector<T>   recovery_closers_;
        ByteOffset       recovery_begin_ = 0, recovery_end_ = 0;
        std::vector<Ref> scope_header_buf_;
        std::vector<std::uint64_t> scope_frames_;
        std::atomic_flag           active_{};

        bool recording_ = false;
        std::map<NodeId, std::string> records_;

        struct Guard
        {
            StreamingParser& p;

            explicit Guard(StreamingParser& a)
                : p(a)
            {
                if (p.active_.test_and_set(std::memory_order_acquire))
                {
                    throw std::logic_error("concurrent parser use");
                }
            }

            ~Guard()
            {
                p.active_.clear(std::memory_order_release);
            }
        };

        static std::shared_ptr<CompilationGraph> check(
            std::shared_ptr<CompilationGraph> g,
            ParserOptions const&              o
        )
        {
            o.validate();
            if (!g)
            {
                throw std::invalid_argument("null parser graph");
            }
            return g;
        }

        [[nodiscard]] SourceSpan span(ByteRange r) const noexcept
        {
            return {file_, r};
        }

        void patch(PartialNode& p, NodeId id, FieldKey key, Value v, bool final)
        {
            auto r = graph_->read({id, key});
            p.set(r.address, std::move(v), r.version, final);
        }

        void fatal() noexcept
        {
            failed_ = true;
            graph_->poison_syntax(file_);
            chart_.reset();
            refs_.clear();
            pending_.clear();
            stats_.pending_nodes = stats_.pending_alternatives = 0;
        }

        void report()
        {
            if (!reported_ && !consuming_ && eof_
                && (rejected_ || pending_.empty()))
            {
                graph_->finish_syntax(file_, !rejected_ && !failed_);
                reported_ = true;
            }
        }

        [[nodiscard]] bool recovery_enabled() const noexcept
        {
            return !halted_ && opt_.recover_errors
                   && opt_.mode == ParseMode::Regions;
        }

        void recovery_delimiter(T kind)
        {
            if (auto close = CloseFor(kind))
            {
                recovery_closers_.push_back(*close);
            }
            else if (
                IsClose(kind) && !recovery_closers_.empty()
                && recovery_closers_.back() == kind
            )
            {
                recovery_closers_.pop_back();
            }
        }

        [[nodiscard]] static bool is_sync_start(T k) noexcept
        {
            switch (k)
            {
                case T::KwClass:
                case T::KwStruct:
                case T::KwUnion:
                case T::KwEnum:
                case T::KwNamespace:
                case T::KwTemplate:
                case T::KwUsing:
                case T::KwExport:
                case T::KwTypedef:
                case T::KwExtern:
                    return true;
                default:
                    return false;
            }
        }

        void publish_recovery_region(ByteRange region)
        {
            if (anchor_)
            {
                std::array efields{
                    ast::stream::FinalSyntaxField{
                        Field(Facet::Range),
                        Value::source(span(region))
                    },
                    ast::stream::FinalSyntaxField{
                        Field(Facet::SyntaxClosed),
                        Value::boolean(true)
                    }
                };
                auto error = graph_->create_closed_syntax(
                    NodeKind::ErrorNode,
                    file_,
                    efields
                );
                auto skipped = graph_->create_closed_syntax(
                    NodeKind::SkippedTokens,
                    file_,
                    efields
                );
                std::array rfields{
                    ast::stream::FinalSyntaxField{
                        Field(Facet::Range),
                        Value::source(span(region))
                    },
                    ast::stream::FinalSyntaxField{
                        Field(Facet::SyntaxClosed),
                        Value::boolean(true)
                    },
                    ast::stream::FinalSyntaxField{
                        Child(Role::Item, 0),
                        Value::node(error)
                    },
                    ast::stream::FinalSyntaxField{
                        Child(Role::Item, 1),
                        Value::node(skipped)
                    }
                };
                auto rec = graph_->create_closed_syntax(
                    NodeKind::RecoveryRegion,
                    file_,
                    rfields
                );
                PartialNode p;
                patch(
                    p,
                    anchor_,
                    Field(Facet::Range),
                    Value::source(span(region)),
                    true
                );
                patch(
                    p,
                    anchor_,
                    ChartStateCount,
                    Value::u64(chart_ ? chart_->stats().states : 0u),
                    true
                );
                p.set(
                    {anchor_, SyntaxAccepted},
                    Value::boolean(false),
                    0,
                    true
                );
                p.set({anchor_, ForestSize}, Value::u64(0), 0, true);
                p.set(
                    {anchor_, BoundaryHypothesisMask},
                    Value::u64(0),
                    0,
                    true
                );
                p.set(
                    {anchor_, Child(Role::Alternative)},
                    Value::node(rec),
                    0,
                    true
                );
                for (auto sym : published_)
                {
                    auto field = graph_->read({anchor_, Milestone(sym)});
                    p.set(field.address, Value{}, field.version, true);
                }
                p.set(
                    {anchor_, Field(Facet::SyntaxClosed)},
                    Value::boolean(true),
                    0,
                    true
                );
                graph_->apply(std::move(p));
                anchor_ = {};
                published_.clear();
                ++stats_.recovered_regions;
            }
            chart_.reset();
            refs_.clear();
            sequence_   = false;
            recovering_ = false;
            recovery_closers_.clear();
        }

        void reject(ByteRange r, std::string detail, bool recoverable = true)
        {
            if (!recoverable)
            {
                halted_ = true;
            }
            auto  code = diagnostics::ErrorCode::ParserExpectedToken;
            Issue current{IssueKind::Syntax, code, span(r), std::move(detail)};
            if (!issue_)
            {
                issue_ = current;
            }
            issues_.push_back(current);
            if (opt_.deliver_diagnostics)
            {
                try
                {
                    auto msg = diagnostics::DiagnosticEngineMessageProps::Make(
                        code,
                        opt_.language
                    );
                    auto req = ast::stream::MakeStreamingDiagnostic(
                        *graph_,
                        span(r),
                        msg,
                        {.filename = opt_.filename}
                    );
                    req.arguments = {"valid syntax", source_.copy(r)};
                    req.note      = current.detail;
                    auto& b =
                        opt_.broker
                            ? *opt_.broker
                            : diagnostics::DiagnosticMessageBroker::Instance();
                    (void)b.Delivery(std::move(req)).get();
                }
                catch (...)
                {}
            }
            rejected_ = true;
            if (recoverable && recovery_enabled()
                && issues_.size() <= opt_.max_errors)
            {
                recovery_begin_ = anchor_ ? begin_ : r.begin;
                recovery_end_   = std::max(last_, r.end());
                recovery_closers_.clear();
                for (auto const& ref : refs_)
                {
                    recovery_delimiter(ref.kind);
                }
                if (!anchor_)
                {
                    if (stats_.regions >= opt_.max_regions)
                    {
                        throw std::length_error("syntax region budget");
                    }
                    std::array keys{
                        Field(Facet::Range),
                        Field(Facet::SyntaxClosed),
                        ChartStateCount,
                        SyntaxAccepted,
                        ForestSize,
                        BoundaryHypothesisMask,
                        Child(Role::Alternative)
                    };
                    anchor_ =
                        graph_->create(NodeKind::AmbiguousNode, file_, keys);
                    published_.clear();
                    auto link = graph_->declare(
                        root_,
                        Child(
                            Role::Item,
                            static_cast<std::uint32_t>(stats_.regions)
                        )
                    );
                    PartialNode p;
                    p.set(link, Value::node(anchor_), 0, true);
                    p.set(
                        {anchor_, Field(Facet::Range)},
                        Value::source(span({recovery_begin_, 0}))
                    );
                    p.set({anchor_, ChartStateCount}, Value::u64(0));
                    graph_->apply(std::move(p));
                    ++stats_.regions;
                }
                if (issues_.size() == opt_.max_errors
                    || (recovery_closers_.empty() && !refs_.empty()
                        && (refs_.back().kind == T::Semicolon
                            || refs_.back().kind == T::RightBrace)))
                {
                    publish_recovery_region(
                        {recovery_begin_, recovery_end_ - recovery_begin_}
                    );
                }
                else
                {
                    chart_.reset();
                    refs_.clear();
                    sequence_   = false;
                    recovering_ = true;
                }
                return;
            }
            // Publish a terminal error for the active region before discarding
            // its chart. Consumers must never mistake stale milestones for a
            // completed hypothesis or wait forever on the abandoned anchor.
            if (anchor_ && chart_)
            {
                auto       end    = std::max(last_, r.end());
                auto       region = ByteRange{begin_, end - begin_};
                std::array fields{
                    ast::stream::FinalSyntaxField{
                        Field(Facet::Range),
                        Value::source(span(region))
                    },
                    ast::stream::FinalSyntaxField{
                        Field(Facet::SyntaxClosed),
                        Value::boolean(true)
                    }
                };
                auto error = graph_->create_closed_syntax(
                    NodeKind::ErrorNode,
                    file_,
                    fields
                );
                PartialNode p;
                patch(
                    p,
                    anchor_,
                    Field(Facet::Range),
                    Value::source(span(region)),
                    true
                );
                patch(
                    p,
                    anchor_,
                    ChartStateCount,
                    Value::u64(chart_->stats().states),
                    true
                );
                p.set(
                    {anchor_, SyntaxAccepted},
                    Value::boolean(false),
                    0,
                    true
                );
                p.set({anchor_, ForestSize}, Value::u64(0), 0, true);
                p.set(
                    {anchor_, BoundaryHypothesisMask},
                    Value::u64(0),
                    0,
                    true
                );
                p.set(
                    {anchor_, Child(Role::Alternative)},
                    Value::node(error),
                    0,
                    true
                );
                for (auto sym : published_)
                {
                    auto field = graph_->read({anchor_, Milestone(sym)});
                    p.set(field.address, Value{}, field.version, true);
                }
                p.set(
                    {anchor_, Field(Facet::SyntaxClosed)},
                    Value::boolean(true),
                    0,
                    true
                );
                graph_->apply(std::move(p));
                anchor_ = {};
                published_.clear();
            }
            pending_.clear();
            stats_.pending_nodes = stats_.pending_alternatives = 0;
            chart_.reset();
            refs_.clear();
        }

        void start(ByteOffset at)
        {
            if (stats_.regions >= opt_.max_regions)
            {
                throw std::length_error("syntax region budget");
            }
            begin_ = last_ = at;
            sequence_      = opt_.mode == ParseMode::WholeUnit;
            chart_         = std::make_unique<Chart>(
                grammar_,
                cfg::Find(sequence_ ? "translation-unit" : "unit-item"),
                opt_.chart,
                at,
                stop_
            );
            std::array keys{
                Field(Facet::Range),
                Field(Facet::SyntaxClosed),
                ChartStateCount,
                SyntaxAccepted,
                ForestSize,
                BoundaryHypothesisMask,
                Child(Role::Alternative)
            };
            anchor_ = graph_->create(NodeKind::AmbiguousNode, file_, keys);
            published_.clear();
            auto link = graph_->declare(
                root_,
                Child(Role::Item, static_cast<std::uint32_t>(stats_.regions))
            );
            PartialNode p;
            p.set(link, Value::node(anchor_), 0, true);
            p.set({anchor_, Field(Facet::Range)}, Value::source(span({at, 0})));
            p.set(
                {anchor_, ChartStateCount},
                Value::u64(chart_->stats().states)
            );
            graph_->apply(std::move(p));
            ++stats_.regions;
        }

        void publish_progress()
        {
            PartialNode p;
            patch(
                p,
                anchor_,
                Field(Facet::Range),
                Value::source(span({begin_, last_ - begin_})),
                false
            );
            patch(
                p,
                anchor_,
                ChartStateCount,
                Value::u64(chart_->stats().states),
                false
            );
            for (auto [sym, r] : chart_->completions(milestones_))
            {
                auto key = Milestone(sym);
                if (std::ranges::find(published_, sym) == published_.end())
                {
                    (void)graph_->declare(anchor_, key);
                    published_.push_back(sym);
                }
                patch(p, anchor_, key, Value::source(span(r)), false);
            }
            graph_->apply(std::move(p));
        }

        void attach(NodeId anchor, Forest const& f, Decision const& d)
        {
            derivation::Writer writer;
            auto tree = materialization_detail::materialize(
                *graph_,
                file_,
                f,
                d,
                stop_,
                recording_ ? &writer : nullptr
            );
            if (recording_)
            {
                if (!writer.valid || writer.depth != 1)
                {
                    recording_ = false;
                    records_.clear();
                }
                else
                {
                    records_.emplace(anchor, writer.finish());
                }
            }
            PartialNode p;
            p.set(
                {anchor, Child(Role::Alternative)},
                Value::node(tree),
                0,
                true
            );
            p.set(
                {anchor, Field(Facet::SyntaxClosed)},
                Value::boolean(true),
                0,
                true
            );
            graph_->apply(std::move(p));
            ++stats_.resolved;
        }

        void account_chart()
        {
            auto s = chart_->stats();
            stats_.chart_states += s.states;
            stats_.chart_steps += s.steps;
        }

        [[nodiscard]] bool advance_phase()
        {
            if (sequence_)
            {
                return true;
            }
            auto text = [&](std::size_t i, std::string_view x)
            {
                return i < refs_.size() && source_.equals(refs_[i].range, x);
            };
            std::size_t i =
                !refs_.empty() && refs_[0].kind == T::KwExport ? 1 : 0;
            if (!text(i, "module"))
            {
                if (phase_ == Phase::Initial)
                {
                    phase_ = Phase::Ordinary;
                }
                return true;
            }
            if (text(i + 1, ";"))
            {
                if (i || phase_ != Phase::Initial)
                {
                    return false;
                }
                phase_ = Phase::Global;
                return true;
            }
            if (text(i + 1, ":") && text(i + 2, "private"))
            {
                if (i || phase_ != Phase::Module)
                {
                    return false;
                }
                phase_ = Phase::Private;
                return true;
            }
            if (phase_ != Phase::Initial && phase_ != Phase::Global)
            {
                return false;
            }
            phase_ = Phase::Module;
            return true;
        }

        [[nodiscard]] std::string_view tail_root() const noexcept
        {
            switch (phase_)
            {
                case Phase::Initial:
                    return "translation-unit";
                case Phase::Global:
                    return "global-tail";
                case Phase::Module:
                    return "module-tail";
                default:
                    return "declaration-seq";
            }
        }

        void finish_region()
        {
            if (!chart_ || !chart_->accepts())
            {
                throw std::logic_error("finish incomplete syntax region");
            }
            if (!advance_phase())
            {
                reject(
                    {begin_, last_ - begin_},
                    "invalid module directive order"
                );
                return;
            }
            auto f      = chart_->freeze();
            auto states = chart_->stats().states;
            account_chart();
            chart_.reset();
            refs_.clear();
            sequence_                    = false;
            std::uint64_t surviving_mask = 0;
            for (std::size_t idx = 0; idx < milestones_.size() && idx < 64;
                 ++idx)
            {
                auto sym = milestones_[idx];
                if (std::ranges::any_of(
                        f->nodes(),
                        [&](auto n)
                        {
                            return n.kind == ForestKind::Symbol
                                   && n.symbol == sym;
                        }
                    ))
                {
                    surviving_mask |= (std::uint64_t{1} << idx);
                }
            }
            PartialNode p;
            patch(
                p,
                anchor_,
                Field(Facet::Range),
                Value::source(span({begin_, last_ - begin_})),
                true
            );
            patch(p, anchor_, ChartStateCount, Value::u64(states), true);
            p.set({anchor_, SyntaxAccepted}, Value::boolean(true), 0, true);
            p.set(
                {anchor_, ForestSize},
                Value::u64(f->nodes().size()),
                0,
                true
            );
            p.set(
                {anchor_, BoundaryHypothesisMask},
                Value::u64(surviving_mask),
                0,
                true
            );
            for (auto sym : published_)
            {
                auto r        = graph_->read({anchor_, Milestone(sym)});
                auto span     = r.value.get<SourceSpan>();
                bool survived = span
                                && std::ranges::any_of(
                                    f->nodes(),
                                    [&](auto n)
                                    {
                                        return n.kind == ForestKind::Symbol
                                               && n.symbol == sym
                                               && n.range == span->range;
                                    }
                                );
                p.set(r.address, survived ? r.value : Value{}, r.version, true);
            }
            graph_->apply(std::move(p));
            published_.clear();
            std::vector<Evidence> facts(f->conditions().size());
            auto d = f->resolve(facts, {}, opt_.evidence, stop_);
            if (d.state == Resolution::Unique)
            {
                attach(anchor_, *f, d);
            }
            else
            {
                if (pending_.size() >= opt_.max_pending
                    || f->nodes().size()
                           > opt_.max_pending_nodes - stats_.pending_nodes
                    || f->alternatives().size()
                           > opt_.max_pending_alternatives
                                 - stats_.pending_alternatives)
                {
                    throw std::length_error("pending forest budget");
                }
                pending_.emplace(anchor_, f);
                stats_.pending_nodes += f->nodes().size();
                stats_.pending_alternatives += f->alternatives().size();
                stats_.peak_pending_nodes =
                    std::max(stats_.peak_pending_nodes, stats_.pending_nodes);
                stats_.peak_pending_alternatives = std::max(
                    stats_.peak_pending_alternatives,
                    stats_.pending_alternatives
                );
            }
            anchor_ = {};
        }

        void emit_scope_enter(
            std::uint64_t           flags,
            std::vector<Ref> const& name_toks,
            ByteRange               full_range
        )
        {
            if (stats_.regions >= opt_.max_regions)
            {
                throw std::length_error("syntax region budget");
            }
            if (phase_ == Phase::Initial)
            {
                phase_ = Phase::Ordinary;
            }
            std::vector<ast::stream::FinalSyntaxField> fields;
            fields.reserve(2 + name_toks.size());
            fields.push_back(
                {Field(Facet::Range), Value::source(span(full_range))}
            );
            fields.push_back(
                {Field(Facet::SyntaxClosed), Value::boolean(true)}
            );
            for (std::size_t i = 0; i < name_toks.size(); ++i)
            {
                auto tid = graph_->create_token(
                    name_toks[i].kind,
                    span(name_toks[i].range)
                );
                fields.push_back(
                    {Child(Role::Item, static_cast<std::uint32_t>(i)),
                     Value::node(tid)}
                );
            }
            auto node = graph_->create_closed_syntax(
                NodeKind::SyntaxList,
                file_,
                fields
            );
            std::array keys{
                Field(Facet::Range),
                Field(Facet::SyntaxClosed),
                ChartStateCount,
                SyntaxAccepted,
                ForestSize,
                BoundaryHypothesisMask,
                NamespaceEnter,
                Child(Role::Alternative)
            };
            auto anchor = graph_->create(NodeKind::AmbiguousNode, file_, keys);
            auto link   = graph_->declare(
                root_,
                Child(Role::Item, static_cast<std::uint32_t>(stats_.regions))
            );
            PartialNode p;
            p.set(link, Value::node(anchor), 0, true);
            p.set(
                {anchor, Field(Facet::Range)},
                Value::source(span(full_range)),
                0,
                true
            );
            p.set({anchor, ChartStateCount}, Value::u64(0), 0, true);
            p.set({anchor, SyntaxAccepted}, Value::boolean(true), 0, true);
            p.set({anchor, ForestSize}, Value::u64(1), 0, true);
            p.set({anchor, BoundaryHypothesisMask}, Value::u64(0), 0, true);
            p.set({anchor, NamespaceEnter}, Value::u64(flags), 0, true);
            p.set(
                {anchor, Child(Role::Alternative)},
                Value::node(node),
                0,
                true
            );
            p.set(
                {anchor, Field(Facet::SyntaxClosed)},
                Value::boolean(true),
                0,
                true
            );
            graph_->apply(std::move(p));
            ++stats_.regions;
            ++stats_.resolved;
            if (recording_)
            {
                auto& bytes = records_[anchor];
                derivation::put(bytes, 1);
                derivation::put(bytes, flags);
                derivation::write_range(bytes, full_range);
                derivation::put(bytes, name_toks.size());
                for (auto t : name_toks)
                {
                    derivation::put(bytes, unsigned(t.kind));
                    derivation::write_range(bytes, t.range);
                }
            }
            scope_frames_.push_back(flags);
        }

        void emit_scope_exit(ByteRange r)
        {
            if (stats_.regions >= opt_.max_regions)
            {
                throw std::length_error("syntax region budget");
            }
            auto       tid = graph_->create_token(T::RightBrace, span(r));
            std::array fields{
                ast::stream::FinalSyntaxField{
                    Field(Facet::Range),
                    Value::source(span(r))
                },
                ast::stream::FinalSyntaxField{
                    Field(Facet::SyntaxClosed),
                    Value::boolean(true)
                },
                ast::stream::FinalSyntaxField{
                    Child(Role::Item, 0),
                    Value::node(tid)
                }
            };
            auto node = graph_->create_closed_syntax(
                NodeKind::SyntaxList,
                file_,
                fields
            );
            std::array keys{
                Field(Facet::Range),
                Field(Facet::SyntaxClosed),
                ChartStateCount,
                SyntaxAccepted,
                ForestSize,
                BoundaryHypothesisMask,
                NamespaceExit,
                Child(Role::Alternative)
            };
            auto anchor = graph_->create(NodeKind::AmbiguousNode, file_, keys);
            auto link   = graph_->declare(
                root_,
                Child(Role::Item, static_cast<std::uint32_t>(stats_.regions))
            );
            PartialNode p;
            p.set(link, Value::node(anchor), 0, true);
            p.set(
                {anchor, Field(Facet::Range)},
                Value::source(span(r)),
                0,
                true
            );
            p.set({anchor, ChartStateCount}, Value::u64(0), 0, true);
            p.set({anchor, SyntaxAccepted}, Value::boolean(true), 0, true);
            p.set({anchor, ForestSize}, Value::u64(1), 0, true);
            p.set({anchor, BoundaryHypothesisMask}, Value::u64(0), 0, true);
            p.set({anchor, NamespaceExit}, Value::boolean(true), 0, true);
            p.set(
                {anchor, Child(Role::Alternative)},
                Value::node(node),
                0,
                true
            );
            p.set(
                {anchor, Field(Facet::SyntaxClosed)},
                Value::boolean(true),
                0,
                true
            );
            graph_->apply(std::move(p));
            ++stats_.regions;
            ++stats_.resolved;
            if (recording_)
            {
                auto& bytes = records_[anchor];
                derivation::put(bytes, 2);
                derivation::write_range(bytes, r);
            }
            scope_frames_.pop_back();
        }

        bool is_consteval_context(Ref token) const
        {
            constexpr std::string_view name = "__luna_consteval_context";
            if (token.kind != T::Identifier
                || token.range.length != name.size())
            {
                return false;
            }
            auto spelling = source_.slice(token.range);
            return spelling.view() == name;
        }

        // Returns: 0 = not a scope opener prefix, 1 = valid prefix (keep
        // buffering), 2 = complete opener ending with '{'
        int classify_scope_header(
            std::uint64_t&    flags_out,
            std::vector<Ref>& names_out
        ) const
        {
            flags_out = 0;
            names_out.clear();
            auto const& b = scope_header_buf_;
            std::size_t n = b.size(), i = 0;
            if (!n)
            {
                return 0;
            }
            if (b[i].kind == T::KwExport)
            {
                flags_out |= ScopeFlagExport;
                ++i;
                if (i == n)
                {
                    return 1;
                }
                if (b[i].kind == T::LeftBrace)
                {
                    flags_out |= ScopeFlagExportGroup;
                    return 2;
                }
            }
            // A consteval declaration group shares its enclosing scope.
            // Stream its declarations individually so later aliases see
            // the types declared earlier in the group.
            if (is_consteval_context(b[i]))
            {
                flags_out |= ScopeFlagConsteval;
                if (++i == n)
                {
                    return 1;
                }
                return b[i].kind == T::LeftBrace ? 2 : 0;
            }
            if (b[i].kind == T::KwExtern)
            {
                ++i;
                if (i == n)
                {
                    return 1;
                }
                if (b[i].kind != T::StringLiteral)
                {
                    return 0;
                }
                auto pin = source_.slice(b[i].range);
                auto sp  = pin.view();
                if (sp == "\"C\"")
                {
                    flags_out |= ScopeFlagExternC;
                }
                else if (sp == "\"C++\"")
                {
                    flags_out |= ScopeFlagExternCpp;
                }
                else
                {
                    return 0;
                }
                ++i;
                if (i == n)
                {
                    return 1;
                }
                if (b[i].kind == T::LeftBrace)
                {
                    return 2;
                }
                return 0;
            }
            if (b[i].kind == T::KwInline)
            {
                flags_out |= ScopeFlagInline;
                ++i;
                if (i == n)
                {
                    return 1;
                }
            }
            if (b[i].kind != T::KwNamespace)
            {
                return 0;
            }
            flags_out |= ScopeFlagNamespace;
            ++i;
            if (i == n)
            {
                return 1;
            }
            if (b[i].kind == T::LeftBrace)
            {
                flags_out |= ScopeFlagUnnamed;
                return 2;
            }
            // Expect identifier (:: [inline] identifier)* '{'
            bool expect_id = true;
            for (; i < n; ++i)
            {
                if (expect_id)
                {
                    if (b[i].kind == T::KwInline && !names_out.empty())
                    {
                        continue;
                    }
                    if (b[i].kind != T::Identifier)
                    {
                        return 0;
                    }
                    names_out.push_back(b[i]);
                    expect_id = false;
                }
                else
                {
                    if (b[i].kind == T::LeftBrace)
                    {
                        return 2;
                    }
                    if (b[i].kind == T::ScopeResolution)
                    {
                        expect_id = true;
                        continue;
                    }
                    return 0;
                }
            }
            return 1;
        }

        void push_token_to_chart(T kind, ByteRange r)
        {
            auto pin      = source_.slice(r);
            auto spelling = pin.view();
            if (chart_ && !sequence_ && chart_->accepts())
            {
                ++stats_.boundary_checks;
                auto hyp = chart_->boundary_hypotheses(
                    kind,
                    spelling,
                    cfg::Find("unit-item"),
                    milestones_
                );
                if (!hyp.can_continue)
                {
                    finish_region();
                    if (rejected_
                        && (!recovery_enabled()
                            || issues_.size() >= opt_.max_errors))
                    {
                        return;
                    }
                    if (recovering_)
                    {
                        return;
                    }
                }
                else if (
                    hyp.can_start_next && !hyp.class_or_enum_semicolon
                    && kind != T::Semicolon
                )
                {
                    // Keep both continuation and boundary; replay only spans
                    // of the current region under the sequence grammar.
                    ++stats_.boundary_replays;
                    account_chart();
                    auto next = std::make_unique<Chart>(
                        grammar_,
                        cfg::Find(tail_root()),
                        opt_.chart,
                        begin_,
                        stop_
                    );
                    for (auto x : refs_)
                    {
                        auto p = source_.slice(x.range);
                        if (!next->push(x.kind, x.range, p.view()))
                        {
                            throw std::logic_error("lost region during replay");
                        }
                    }
                    chart_    = std::move(next);
                    sequence_ = true;
                }
            }
            if (!chart_)
            {
                start(r.begin);
            }
            refs_.push_back({kind, r});
            stats_.peak_active_tokens =
                std::max(stats_.peak_active_tokens, refs_.size());
            last_ = r.end();
            if (!chart_->push(kind, r, spelling))
            {
                reject(r, "no viable grammatical alternative");
                return;
            }
            publish_progress();
            if (!sequence_ && chart_->accepts() && !chart_->can_continue())
            {
                finish_region();
            }
        }

        void push_inner(lexer::Token const& t)
        {
            if (eof_ || failed_)
            {
                throw std::logic_error("closed parser");
            }
            if (stop_.stop_requested())
            {
                throw std::runtime_error("parser cancelled");
            }
            if (stats_.tokens >= opt_.max_tokens)
            {
                throw std::length_error("physical token budget");
            }
            ++stats_.tokens;
            auto tok = scan_.scan(t);
            if (!tok)
            {
                eof_ = true;
                if (!scope_header_buf_.empty())
                {
                    auto buffered = std::move(scope_header_buf_);
                    scope_header_buf_.clear();
                    for (auto const& x : buffered)
                    {
                        if (rejected_
                            && (!recovery_enabled()
                                || issues_.size() >= opt_.max_errors))
                        {
                            break;
                        }
                        push_token_to_chart(x.kind, x.range);
                    }
                }
                if (recovering_)
                {
                    publish_recovery_region(
                        {recovery_begin_,
                         std::max(recovery_end_, source_.size())
                             - recovery_begin_}
                    );
                }
                else if (
                    !rejected_
                    || (recovery_enabled() && issues_.size() < opt_.max_errors)
                )
                {
                    if (!chart_ && opt_.mode == ParseMode::WholeUnit
                        && !rejected_)
                    {
                        start(0);
                    }
                    if (chart_)
                    {
                        if (chart_->accepts())
                        {
                            finish_region();
                        }
                        else
                        {
                            reject(
                                {source_.size(), 0},
                                "incomplete syntax region at EOF"
                            );
                        }
                    }
                    if (!rejected_ && !scope_frames_.empty())
                    {
                        reject(
                            {source_.size(), 0},
                            "unclosed namespace or linkage block at EOF"
                        );
                    }
                    if (!rejected_ && !sequence_ && phase_ == Phase::Global)
                    {
                        reject(
                            {source_.size(), 0},
                            "global module fragment without module declaration"
                        );
                    }
                    if (recovering_)
                    {
                        publish_recovery_region(
                            {recovery_begin_, source_.size() - recovery_begin_}
                        );
                    }
                }
                PartialNode p;
                p.set(
                    {root_, Field(Facet::Range)},
                    Value::source(span({0, source_.size()})),
                    0,
                    true
                );
                p.set(
                    {root_, SyntaxAccepted},
                    Value::boolean(!rejected_),
                    0,
                    true
                );
                p.set(
                    {root_, Field(Facet::SyntaxClosed)},
                    Value::boolean(true),
                    0,
                    true
                );
                graph_->apply(std::move(p));
                report();
                return;
            }
            if (IsTrivia(tok->kind))
            {
                return;
            }
            if (rejected_
                && (!recovery_enabled() || issues_.size() >= opt_.max_errors))
            {
                return;
            }
            ++stats_.significant;
            auto r = tok->span.range;
            if (recovering_)
            {
                if (recovery_closers_.empty() && is_sync_start(tok->kind))
                {
                    publish_recovery_region(
                        {recovery_begin_, recovery_end_ - recovery_begin_}
                    );
                    // Fall through to start a fresh region with this token!
                }
                else
                {
                    recovery_end_ = r.end();
                    recovery_delimiter(tok->kind);
                    if (recovery_closers_.empty() && tok->kind == T::RightBrace)
                    {
                        publish_recovery_region(
                            {recovery_begin_, recovery_end_ - recovery_begin_}
                        );
                    }
                    else if (
                        recovery_closers_.empty() && tok->kind == T::Semicolon
                    )
                    {
                        publish_recovery_region(
                            {recovery_begin_, recovery_end_ - recovery_begin_}
                        );
                    }
                    return;
                }
            }
            if (tok->kind == T::Invalid)
            {
                reject(r, "invalid lexical token");
                return;
            }
            if (opt_.stream_namespaces && sequence_
                && opt_.mode == ParseMode::Regions && tok->kind == T::RightBrace
                && !scope_frames_.empty() && chart_ && chart_->accepts())
            {
                auto pin = source_.slice(r);
                auto hyp = chart_->boundary_hypotheses(
                    tok->kind,
                    pin.view(),
                    cfg::Find("unit-item"),
                    milestones_
                );
                if (!hyp.can_continue)
                {
                    finish_region();
                    if (rejected_
                        && (!recovery_enabled()
                            || issues_.size() >= opt_.max_errors))
                    {
                        return;
                    }
                    if (recovering_)
                    {
                        return;
                    }
                }
            }
            if (opt_.stream_namespaces && !sequence_
                && opt_.mode == ParseMode::Regions)
            {
                if (chart_ && chart_->accepts())
                {
                    auto pin      = source_.slice(r);
                    auto spelling = pin.view();
                    ++stats_.boundary_checks;
                    auto hyp = chart_->boundary_hypotheses(
                        tok->kind,
                        spelling,
                        cfg::Find("unit-item"),
                        milestones_
                    );
                    if (!hyp.can_continue)
                    {
                        finish_region();
                        if (rejected_
                            && (!recovery_enabled()
                                || issues_.size() >= opt_.max_errors))
                        {
                            return;
                        }
                        if (recovering_)
                        {
                            return;
                        }
                    }
                    else if (
                        hyp.can_start_next && !hyp.class_or_enum_semicolon
                        && tok->kind != T::Semicolon
                    )
                    {
                        ++stats_.boundary_replays;
                        account_chart();
                        auto next = std::make_unique<Chart>(
                            grammar_,
                            cfg::Find(tail_root()),
                            opt_.chart,
                            begin_,
                            stop_
                        );
                        for (auto x : refs_)
                        {
                            auto p = source_.slice(x.range);
                            if (!next->push(x.kind, x.range, p.view()))
                            {
                                throw std::logic_error(
                                    "lost region during replay"
                                );
                            }
                        }
                        chart_    = std::move(next);
                        sequence_ = true;
                    }
                }
                if (!chart_)
                {
                    if (!scope_header_buf_.empty())
                    {
                        scope_header_buf_.push_back({tok->kind, r});
                        std::uint64_t    flags = 0;
                        std::vector<Ref> names;
                        int cls = classify_scope_header(flags, names);
                        if (cls == 1)
                        {
                            return;
                        }
                        if (cls == 2)
                        {
                            ByteRange full{
                                scope_header_buf_.front().range.begin,
                                r.end() - scope_header_buf_.front().range.begin
                            };
                            scope_header_buf_.clear();
                            emit_scope_enter(flags, names, full);
                            return;
                        }
                        auto buffered = std::move(scope_header_buf_);
                        scope_header_buf_.clear();
                        for (auto const& x : buffered)
                        {
                            if (rejected_
                                && (!recovery_enabled()
                                    || issues_.size() >= opt_.max_errors))
                            {
                                return;
                            }
                            push_token_to_chart(x.kind, x.range);
                        }
                        return;
                    }
                    if (tok->kind == T::RightBrace && !scope_frames_.empty())
                    {
                        emit_scope_exit(r);
                        return;
                    }
                    if (tok->kind == T::KwNamespace || tok->kind == T::KwExport
                        || tok->kind == T::KwInline || tok->kind == T::KwExtern
                        || is_consteval_context({tok->kind, r}))
                    {
                        scope_header_buf_.push_back({tok->kind, r});
                        return;
                    }
                }
            }
            push_token_to_chart(tok->kind, r);
        }

        static std::shared_ptr<Grammar const> cached_grammar(LanguageProfile p)
        {
            using Key = std::pair<std::uint8_t, std::uint64_t>;
            static std::mutex                                    mu;
            static std::map<Key, std::shared_ptr<Grammar const>> cache;
            Key             k{static_cast<std::uint8_t>(p.version), p.features};
            std::lock_guard lock(mu);
            auto&           slot = cache[k];
            if (!slot)
            {
                slot = std::make_shared<Grammar>(p);
            }
            return slot;
        }

      public:

        StreamingParser(
            std::shared_ptr<CompilationGraph> g,
            FileId                            f,
            ParserOptions                     o    = {},
            std::stop_token                   stop = {}
        )
            : graph_(check(std::move(g), o))
            , file_(f)
            , opt_(std::move(o))
            , stop_(stop)
            , source_(graph_->source(f))
            , scan_(graph_, f)
            , grammar_(cached_grammar(graph_->profile()))
        {
            for (auto name :
                 {"class-head",
                  "namespace-definition",
                  "function-definition",
                  "simple-declaration",
                  "template-head",
                  "declarator",
                  "compound-statement",
                  "module-declaration"})
            {
                auto s = cfg::Find(name);
                if (s != cfg::no_symbol)
                {
                    milestones_.push_back(s);
                }
            }
            graph_->begin_syntax(file_);
            try
            {
                std::array keys{
                    Field(Facet::Range),
                    Field(Facet::SyntaxClosed),
                    SyntaxAccepted
                };
                root_ = graph_->create(NodeKind::TranslationUnit, file_, keys);
                graph_->register_syntax_root(file_, root_);
            }
            catch (...)
            {
                fatal();
                throw;
            }
        }

        ~StreamingParser()
        {
            if (!reported_ && eof_ && !failed_ && !pending_.empty())
            {
                // Unresolved alternatives at EOF reject this file. Other
                // producers may still be finishing their own syntax trees.
                try
                {
                    graph_->finish_syntax(file_, false);
                    return;
                }
                catch (...) { /* graph already closed or poisoned */ }
            }
            if (!reported_)
            {
                graph_->abandon_syntax(file_);
            }
        }

        StreamingParser(StreamingParser const&)            = delete;
        StreamingParser& operator=(StreamingParser const&) = delete;

        void record_derivations()
        {
            if (stats_.regions || eof_) throw std::logic_error("late LBMI recording");
            recording_ = true;
        }

        bool recording_derivations() const noexcept { return recording_; }

        // Sema may replace a resolved region with a declaration and an
        // opaque payload. Parser retains the spelling and source positions.
        void record_alias(NodeId anchor, ByteRange range, ByteRange name,
                          ByteOffset point, std::uint8_t payload)
        {
            auto it = records_.find(anchor);
            if (!recording_ || it == records_.end()
                || !std::in_range<std::uint32_t>(point)) return;
            std::string bytes;
            derivation::put(bytes, 3);
            derivation::write_range(bytes, range);
            derivation::write_range(bytes, name);
            derivation::put(bytes, point);
            derivation::put(bytes, payload);
            it->second.swap(bytes);
        }

        std::string derivations() const
        {
            // Pending alternatives can resolve after later regions. Anchor
            // IDs preserve lexical order independently of resolution order.
            if (!recording_ || !complete() || records_.size() != stats_.regions)
                return {};
            std::string bytes;
            for (auto const& [id, record] : records_) bytes.append(record);
            return bytes;
        }

        // Recreate one region per call, so sema sees declarations in the
        // same order as streaming input and can run between regions.
        void restore_region(std::string_view& bytes)
        {
            using namespace derivation;
            Guard guard(*this);
            if (recording_ || eof_ || anchor_ || !pending_.empty()) invalid();
            if (bytes.empty())
            {
                if (!scope_frames_.empty()) invalid();
                PartialNode p;
                p.set({root_, Field(Facet::Range)}, Value::source(span({0, source_.size()})), 0, true);
                p.set({root_, SyntaxAccepted}, Value::boolean(true), 0, true);
                p.set({root_, Field(Facet::SyntaxClosed)}, Value::boolean(true), 0, true);
                graph_->apply(std::move(p));
                eof_ = true;
                report();
                return;
            }
            if (stats_.regions >= opt_.max_regions) invalid();
            auto token_kind = [&] {
                auto raw = take(bytes);
                if (raw >= unsigned(T::ExperimentalTemplateStringEnd)) invalid();
                return static_cast<T>(raw);
            };
            auto tag = take(bytes);
            if (tag == 1)
            {
                auto flags = take(bytes);
                if (flags > 255) invalid();
                auto range = read_range(bytes, source_.size());
                auto count = take(bytes);
                if (count > bytes.size() / 3 || count > opt_.max_tokens) invalid();
                std::vector<Ref> names;
                for (std::size_t i = 0; i < count; ++i)
                {
                    auto kind = token_kind();
                    auto r = read_range(bytes, source_.size());
                    if (r.begin < range.begin || r.end() > range.end()) invalid();
                    names.push_back({kind, r});
                }
                emit_scope_enter(flags, names, range);
                return;
            }
            if (tag == 2)
            {
                if (scope_frames_.empty()) invalid();
                emit_scope_exit(read_range(bytes, source_.size()));
                return;
            }
            if (tag != 0 && tag != 3 && tag != 4) invalid();
            struct Entry
            {
                NodeId id;
                ByteRange range;
                cfg::Symbol symbol;
            };
            std::vector<Entry> stack, history;
            std::vector<ast::stream::FinalSyntaxField> fields;
            ByteOffset cursor{};
            auto anchor = graph_->create(NodeKind::AmbiguousNode, file_);
            if (tag == 3)
            {
                auto range = read_range(bytes, source_.size());
                auto name = read_range(bytes, source_.size());
                auto point = take(bytes);
                auto payload = take(bytes);
                if (!name.length || name.begin < range.begin || name.end() > point
                    || point > range.end() || payload > 255) invalid();
                auto token = graph_->create_token(T::Identifier, span(name));
                fields = {
                    {Field(Facet::Range), Value::source(span(range))},
                    {Field(Facet::SyntaxClosed), Value::boolean(true)},
                    {Child(Role::Item, 0), Value::node(token)}
                };
                auto alias = graph_->create_closed_syntax(NodeKind::AliasDeclaration, file_, fields);
                PartialNode patch;
                patch.set(graph_->declare(anchor, AliasPayload),
                          Value::u64((std::uint64_t(point) << 8) | payload), 0, true);
                graph_->apply(std::move(patch));
                stack.push_back({alias, range, cfg::Find("alias-declaration")});
            }
            while (auto code = tag == 3 ? 0u : take(bytes))
            {
                if (stop_.stop_requested()) throw std::runtime_error("LBMI import cancelled");
                if (stack.size() >= opt_.max_pending_nodes) invalid();
                if (tag == 0 && code >= reference)
                {
                    auto index = code - reference;
                    if (index >= history.size()) invalid();
                    stack.push_back(history[index]);
                    continue;
                }
                if (code == 1 || (tag == 4 && (code == type_leaf || code == name_leaf)))
                {
                    auto kind = token_kind();
                    auto gap = take(bytes);
                    if (gap > source_.size() - cursor) invalid();
                    ByteRange range{cursor + gap, take(bytes)};
                    if (!range.fits(source_.size()) || !range.length) invalid();
                    cursor = range.end();
                    Entry entry{graph_->create_token(kind, span(range)), range, cfg::no_symbol};
                    // Retain the semantic nodes queried by name lookup,
                    // reflection and declarator traversal. Optional empty
                    // wrappers are not needed for these exact spellings.
                    auto wrap = [&](cfg::Symbol symbol) {
                        auto k = cfg::symbols[symbol].kind;
                        if (k == NodeKind::Invalid) k = NodeKind::SyntaxList;
                        fields = {
                            {Field(Facet::Range), Value::source(span(range))},
                            {Field(Facet::SyntaxClosed), Value::boolean(true)},
                            {GrammarSymbol, Value::u64(symbol)},
                            {GrammarRule, Value::u64(signature_rule)},
                            {Child(Role::Item, 0), Value::node(entry.id)}
                        };
                        entry = {graph_->create_closed_syntax(k, file_, fields), range, symbol};
                    };
                    if (code == type_leaf)
                    {
                        if (!simple_type(kind)) invalid();
                        if (kind == T::Identifier)
                        {
                            wrap(cfg::Find("type-name"));
                            wrap(cfg::Find("named-type-core"));
                        }
                        wrap(type_symbol);
                    }
                    else if (code == name_leaf)
                    {
                        if (kind != T::Identifier) invalid();
                        wrap(cfg::Find("unqualified-id"));
                        wrap(cfg::Find("id-expression"));
                        wrap(cfg::Find("declarator-id"));
                        wrap(name_symbol);
                    }
                    stack.push_back(entry);
                    if (tag == 0) history.push_back(entry);
                    continue;
                }
                auto rule = (code - 2) / 2;
                if (rule >= std::size(cfg::rules)) invalid();
                auto const& production = cfg::rules[rule];
                if (!cfg::Enabled(production, graph_->profile())) invalid();
                auto rhs = cfg::Right(production);
                if (stack.size() < rhs.size() || (rhs.empty() && !(code & 1))) invalid();
                auto children = std::span(stack).last(rhs.size());
                ByteRange range{};
                if (code & 1) range = read_range(bytes, source_.size());
                else
                {
                    range.begin = children.front().range.begin;
                    auto end = children.back().range.end();
                    if (end < range.begin) invalid();
                    range.length = end - range.begin;
                }
                auto kind = materialization_detail::production_kind(rule, rhs.size());
                fields = {
                    {Field(Facet::Range), Value::source(span(range))},
                    {Field(Facet::SyntaxClosed), Value::boolean(true)},
                    {GrammarSymbol, Value::u64(production.lhs)},
                    {GrammarRule, Value::u64(rule)}
                };
                for (std::uint32_t i = 0; i < rhs.size(); ++i)
                {
                    auto expected = cfg::IsTerminal(rhs[i]) ? cfg::no_symbol : rhs[i];
                    if (children[i].symbol != expected) invalid();
                    auto role = materialization_detail::child_role(kind, i, rhs.size());
                    fields.push_back({Child(role, i), Value::node(children[i].id)});
                }
                stack.resize(stack.size() - rhs.size());
                auto id = graph_->create_closed_syntax(kind, file_, fields);
                stack.push_back({id, range, production.lhs});
                if (tag == 0) history.push_back(stack.back());
            }
            if (stack.size() != 1 || stack.front().symbol == cfg::no_symbol) invalid();
            PartialNode p;
            auto set = [&](FieldKey key, Value value) {
                p.set(graph_->declare(anchor, key), std::move(value), 0, true);
            };
            set(Field(Facet::Range), Value::source(span(stack.front().range)));
            set(SyntaxAccepted, Value::boolean(true));
            set(Child(Role::Alternative), Value::node(stack.front().id));
            set(Field(Facet::SyntaxClosed), Value::boolean(true));
            auto link = graph_->declare(root_, Child(Role::Item, std::uint32_t(stats_.regions)));
            p.set(link, Value::node(anchor), 0, true);
            graph_->apply(std::move(p));
            ++stats_.regions;
            ++stats_.resolved;
        }

        [[nodiscard]] NodeId root() const noexcept
        {
            return root_;
        }

        [[nodiscard]] NodeId active_region() const noexcept
        {
            return anchor_;
        }

        [[nodiscard]] bool complete() const noexcept
        {
            return eof_ && !consuming_ && !failed_ && !rejected_
                   && pending_.empty();
        }

        [[nodiscard]] bool rejected() const noexcept
        {
            return rejected_;
        }

        [[nodiscard]] bool failed() const noexcept
        {
            return failed_;
        }

        [[nodiscard]] ParserStats stats() const noexcept
        {
            return stats_;
        }

        [[nodiscard]] std::optional<Issue> const& issue() const& noexcept
        {
            return issue_;
        }

        [[nodiscard]] std::span<Issue const> issues() const& noexcept
        {
            return issues_;
        }

        [[nodiscard]] ChartStats active_chart() const noexcept
        {
            return chart_ ? chart_->stats() : ChartStats{};
        }

        [[nodiscard]] std::optional<PendingRegion> find_pending(
            NodeId anchor
        ) const
        {
            if (auto it = pending_.find(anchor); it != pending_.end())
            {
                return PendingRegion{anchor, it->second};
            }
            return {};
        }

        [[nodiscard]] std::vector<PendingRegion> pending() const
        {
            std::vector<PendingRegion> out;
            for (auto& [id, f] : pending_)
            {
                out.push_back({id, f});
            }
            return out;
        }

        void push(lexer::Token const& t)
        {
            Guard hold(*this);
            if (eof_ || failed_)
            {
                throw std::logic_error("closed parser");
            }
            try
            {
                push_inner(t);
            }
            catch (...)
            {
                fatal();
                throw;
            }
        }

        void consume(std::generator<lexer::Token>& tokens)
        {
            Guard hold(*this);
            if (eof_ || failed_)
            {
                throw std::logic_error("closed parser");
            }
            try
            {
                consuming_ = true;
                for (auto&& t : tokens)
                {
                    push_inner(t);
                }
                if (!eof_)
                {
                    throw std::logic_error("truncated lexer stream");
                }
                consuming_ = false;
                report();
            }
            catch (...)
            {
                fatal();
                throw;
            }
        }

        void parse_source()
        {
            Guard hold(*this);
            if (scan_.consumed() || eof_ || failed_)
            {
                throw std::logic_error("parse_source requires fresh parser");
            }
            try
            {
                auto                pin = source_.slice({0, source_.size()});
                lexer::LexerOptions lo;
                lo.preserve_trivia     = true;
                lo.filename            = opt_.filename;
                lo.language            = opt_.language;
                lo.compilation_id      = graph_->session();
                lo.translation_unit_id = file_.slot;
                lo.broker              = opt_.broker;
                lexer::LightLexer lex(
                    std::move(lo),
                    SyntaxLexerProfile(graph_->profile())
                );
                auto ts    = lex.process(pin.view());
                consuming_ = true;
                for (auto&& t : ts)
                {
                    push_inner(t);
                }
                if (!eof_)
                {
                    throw std::logic_error("truncated lexer stream");
                }
                consuming_ = false;
                report();
            }
            catch (...)
            {
                fatal();
                throw;
            }
        }

        [[nodiscard]] Decision const& last_decision() const& noexcept
        {
            return last_decision_;
        }

        // A later region may be the last one resolved. Never interpret its
        // node IDs or evidence as belonging to another pending forest.
        [[nodiscard]] std::pair<Decision, std::vector<Evidence>>
        explain_pending(NodeId anchor) const
        {
            auto const& forest = *pending_.at(anchor);
            if (anchor == decision_anchor_)
            {
                return {last_decision_, decision_facts_};
            }
            std::vector<Evidence> unknown(forest.conditions().size());
            auto initial = forest.resolve(unknown, {}, opt_.evidence, stop_);
            return {std::move(initial), std::move(unknown)};
        }

        // Recompute from external evidence. Never accept a forged Decision.
        [[nodiscard]] Resolution resolve(
            NodeId                     anchor,
            std::span<Evidence const>  facts,
            std::span<Selection const> choices = {},
            std::span<Selection const> refuted = {}
        )
        {
            Guard hold(*this);
            if (failed_ || rejected_)
            {
                throw std::logic_error("failed parser");
            }
            auto it = pending_.find(anchor);
            if (it == pending_.end())
            {
                throw std::out_of_range("unknown pending region");
            }
            auto f = it->second;
            auto d = f->resolve(facts, choices, opt_.evidence, stop_, refuted);
            decision_anchor_ = anchor;
            decision_facts_.clear();
            if (d.state == Resolution::Pending
                || d.state == Resolution::Ambiguous)
            {
                decision_facts_.assign(facts.begin(), facts.end());
            }
            last_decision_ = d;
            if (d.state != Resolution::Unique
                && d.state != Resolution::Rejected)
            {
                return d.state;
            }
            try
            {
                if (d.state == Resolution::Rejected)
                {
                    reject(
                        f->node(f->root()).range,
                        "all alternatives refuted by external conditions",
                        false
                    );
                    report();
                    return d.state;
                }
                attach(anchor, *f, d);
                stats_.pending_nodes -= f->nodes().size();
                stats_.pending_alternatives -= f->alternatives().size();
                pending_.erase(it);
                report();
                return d.state;
            }
            catch (...)
            {
                fatal();
                throw;
            }
        }
    };

    [[nodiscard]] inline std::optional<std::pair<FileId, NodeId>>
    parse_expression_snippet(
        std::shared_ptr<CompilationGraph> const&                  graph,
        std::string_view                                          expr_src,
        std::function<Evidence(cfg::Predicate, std::string_view)> classify = {}
    )
    {
        if (!graph || expr_src.empty())
        {
            return std::nullopt;
        }
        ast::SourceText             src{std::string(expr_src)};
        auto                        file   = graph->add_source(src);
        auto                        pinned = src.slice({0, src.size()});
        ast::stream::TokenPublisher scan(graph, file);
        lexer::LexerOptions         lo{};
        lo.preserve_trivia = true;
        lexer::LightLexer lex(
            std::move(lo),
            SyntaxLexerProfile(graph->profile())
        );
        auto  grammar = std::make_shared<Grammar>(graph->profile());
        Chart chart(
            grammar,
            cfg::Find("assignment-expression"),
            ChartLimits{},
            0
        );
        for (auto&& t : lex.process(pinned.view()))
        {
            auto tok = scan.scan(t);
            if (!tok || tok->kind == T::EndOfFile || IsTrivia(tok->kind))
            {
                continue;
            }
            auto r = tok->span.range;
            if (!chart.push(
                    tok->kind,
                    r,
                    pinned.view().substr(r.begin, r.length)
                ))
            {
                return std::nullopt;
            }
        }
        if (!chart.accepts())
        {
            return std::nullopt;
        }
        auto                  f     = chart.freeze();
        auto                  conds = f->conditions();
        std::vector<Evidence> facts;
        facts.reserve(conds.size());
        for (auto& c : conds)
        {
            auto text = src.copy(c.range);
            facts.push_back(
                classify ? classify(c.kind, text) : Evidence::Unknown
            );
        }
        auto d = f->resolve(facts, {}, EvidenceLimits{}, {});
        if (d.state != Resolution::Unique)
        {
            std::vector<Selection> choices;
            auto                   nodes = f->nodes();
            for (Index j = 0; j < nodes.size(); ++j)
            {
                auto& nd = nodes[j];
                if (nd.kind == ForestKind::Symbol
                    && nd.symbol == cfg::Find("postfix-expression")
                    && nd.count == 2)
                {
                    for (auto a = nd.first; a != none;
                         a      = f->alternative(a).next)
                    {
                        auto rule = cfg::rules[f->alternative(a).rule];
                        if (rule.size == 1
                            && cfg::rhs[rule.offset]
                                   == cfg::Find("function-call-expression"))
                        {
                            choices.push_back({j, a});
                            break;
                        }
                    }
                }
            }
            d = f->resolve(facts, choices, EvidenceLimits{}, {});
        }
        if (d.state != Resolution::Unique)
        {
            return std::nullopt;
        }
        auto root =
            materialization_detail::materialize(*graph, file, *f, d, {});
        return std::pair{file, root};
    }
}  // namespace light::parser::generalized

export namespace light::parser
{
    using GeneralizedParser = generalized::StreamingParser;
}  // namespace light::parser
