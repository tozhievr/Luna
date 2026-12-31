// Incremental generalized chart parser with a binarized shared packed forest.
// No syntax decision is made by guessing a semantic category.
export module light.parser.earley;
import std;
export import light.parser.conditions;
import light.ast.scc;
import light.lexer.types;

export namespace light::parser::generalized
{
    struct ChartLimits
    {
        std::size_t   positions = 16'384, states = 750'000,
                      column_states = 65'536, forest_nodes = 1'000'000,
                      alternatives = 1'600'000, alternatives_per_node = 8192,
                      conditions = 65'536;
        std::uint64_t steps      = 10'000'000;

        void validate() const
        {
            if (!positions || positions >= none || !states || states >= none
                || !column_states || column_states >= none || !forest_nodes
                || forest_nodes >= none || !alternatives || alternatives >= none
                || !alternatives_per_node || !conditions || conditions >= none
                || !steps)
            {
                throw std::invalid_argument("invalid chart limits");
            }
        }
    };

    struct ChartStats
    {
        std::size_t   positions = 0, states = 0, forest_nodes = 0,
                      alternatives = 0, peak_column = 0;
        std::uint64_t steps = 0;
    };

    struct BoundaryHypothesis
    {
        bool          accepts_here            = false;
        bool          can_continue            = false;
        bool          can_start_next          = false;
        bool          class_or_enum_semicolon = false;
        std::uint64_t milestone_mask          = 0;
        std::size_t   root_alternatives       = 0;
    };
    enum class ForestKind : std::uint8_t
    {
        Token,
        Symbol,
        Intermediate
    };

    struct ForestNode
    {
        ForestKind  kind   = ForestKind::Symbol;
        cfg::Symbol symbol = cfg::no_symbol;
        cfg::RuleId rule   = none;
        ByteRange   range{};
        T           token = T::Invalid;
        Index       first = none, count = 0;
    };

    struct Packed
    {
        Index       left = none, right = none, next = none;
        cfg::RuleId rule      = none;
        Index       condition = none;
    };

    struct Condition
    {
        cfg::Predicate kind = cfg::Predicate::None;
        ByteRange      range{};
        friend bool    operator==(Condition const&, Condition const&) = default;
    };

    struct Selection
    {
        Index       node, alternative;
        friend auto operator<=>(Selection const&, Selection const&) = default;
    };
    enum class Resolution : std::uint8_t
    {
        Unique,
        Pending,
        Ambiguous,
        Rejected,
        Conflict
    };

    struct Decision
    {
        Resolution             state = Resolution::Pending;
        std::vector<Selection> selections;
        std::size_t            cyclic_components = 0;
        std::vector<Index>     ambiguous_nodes;
        std::vector<Index>     pending_conditions;
    };

    struct ForestEquations
    {
        std::vector<Index> nodes, alternatives;
        Index              root = none;
    };

    // Immutable forest owned by a pending syntax region. The graph never
    // retains an envelope or a losing AST tree; the consumer can inspect the
    // forest by ID.
    class Forest final
    {
        friend class Chart;
        std::bitset<std::size(cfg::symbols)> present_;
        std::vector<ForestNode> nodes_;
        std::vector<Packed>     packed_;
        std::vector<Condition>  conditions_;
        Index                   root_ = none;

        void check_node(Index i) const
        {
            if (i >= nodes_.size())
            {
                throw std::out_of_range("forest node ID");
            }
        }

        void check_alt(Index i) const
        {
            if (i >= packed_.size())
            {
                throw std::out_of_range("forest alternative ID");
            }
        }

      public:

        [[nodiscard]] Index root() const noexcept
        {
            return root_;
        }

        [[nodiscard]] std::span<ForestNode const> nodes() const& noexcept
        {
            return nodes_;
        }

        std::span<ForestNode const> nodes() const&& = delete;

        [[nodiscard]] std::span<Packed const> alternatives() const& noexcept
        {
            return packed_;
        }

        std::span<Packed const> alternatives() const&& = delete;

        [[nodiscard]] std::span<Condition const> conditions() const& noexcept
        {
            return conditions_;
        }

        std::span<Condition const> conditions() const&& = delete;

        [[nodiscard]] ForestNode const& node(Index i) const&
        {
            check_node(i);
            return nodes_[i];
        }

        [[nodiscard]] Packed const& alternative(Index i) const&
        {
            check_alt(i);
            return packed_[i];
        }

        ForestNode const& node(Index) const&&        = delete;
        Packed const&     alternative(Index) const&& = delete;

        // Derive AND/OR equations directly from the forest: an OR over packed
        // alternatives, and an AND over subderivations and independent
        // conditions. A future Sema supplies the input evidence and explicit
        // syntax choices; it does not get to mutate the forest or select an
        // alternative of another node.
        [[nodiscard]] std::vector<Index> selection_map(
            std::span<Selection const> choices
        ) const
        {
            if (choices.size() > nodes_.size())
            {
                throw std::invalid_argument("too many forest choices");
            }
            std::vector<Index> selected(nodes_.size(), none);
            for (auto choice : choices)
            {
                check_node(choice.node);
                check_alt(choice.alternative);
                auto& n = nodes_[choice.node];
                if (selected[choice.node] != none)
                {
                    throw std::invalid_argument("duplicate forest choice");
                }
                bool owned = false;
                for (auto a = n.first; a != none; a = packed_[a].next)
                {
                    owned |= a == choice.alternative;
                }
                if (!owned)
                {
                    throw std::invalid_argument("foreign forest alternative");
                }
                selected[choice.node] = choice.alternative;
            }
            return selected;
        }

        // Negative semantic evidence is not a selection: an alternative can
        // be refuted even in a losing (unreachable) derivation. Keep the packed
        // forest immutable and validate the node/alternative ownership first.
        [[nodiscard]] std::vector<std::uint8_t> refutation_map(
            std::span<Selection const> refuted,
            std::span<Index const>     selected
        ) const
        {
            if (refuted.size() > packed_.size()
                || selected.size() != nodes_.size())
            {
                throw std::invalid_argument("invalid forest refutations");
            }
            if (refuted.empty())
            {
                return {};
            }
            std::vector<Index>        owners(packed_.size(), none);
            std::vector<std::uint8_t> out(packed_.size());
            for (auto r : refuted)
            {
                check_node(r.node);
                check_alt(r.alternative);
                if (owners[r.alternative] != none)
                {
                    throw std::invalid_argument("duplicate forest refutation");
                }
                if (selected[r.node] == r.alternative)
                {
                    throw std::invalid_argument("selected alternative refuted");
                }
                owners[r.alternative] = r.node;
            }
            std::size_t checked = 0;
            for (Index i = 0; i < nodes_.size(); ++i)
            {
                for (auto a = nodes_[i].first; a != none; a = packed_[a].next)
                {
                    if (owners[a] == none)
                    {
                        continue;
                    }
                    if (owners[a] != i)
                    {
                        throw std::invalid_argument(
                            "foreign forest refutation"
                        );
                    }
                    out[a] = 1;
                    ++checked;
                }
            }
            if (checked != refuted.size())
            {
                throw std::invalid_argument("unowned forest refutation");
            }
            return out;
        }

        // Multiple forests and externally specified condition equations may
        // share a single network. A failed append rolls back all added
        // equations.
        [[nodiscard]] ForestEquations bind(
            EvidenceNetwork&           eq,
            std::span<Index const>     conditions,
            std::span<Selection const> choices = {},
            std::stop_token            stop    = {},
            std::span<Selection const> refuted = {}
        ) const
        {
            if (conditions.size() != conditions_.size() || root_ == none)
            {
                throw std::invalid_argument("forest condition arity");
            }
            for (auto c : conditions)
            {
                if (c >= eq.size())
                {
                    throw std::out_of_range("foreign condition variable");
                }
            }
            auto            selected = selection_map(choices);
            auto            excluded = refutation_map(refuted, selected);
            ForestEquations vars;
            auto&           nv = vars.nodes;
            auto&           av = vars.alternatives;
            nv.reserve(nodes_.size());
            av.reserve(packed_.size());
            auto checkpoint = eq.size();
            try
            {
                for (auto& n : nodes_)
                {
                    nv.push_back(eq.variable(
                        n.kind == ForestKind::Token ? Evidence::Proven
                                                    : Evidence::Unknown
                    ));
                }
                for (std::size_t i = 0; i < packed_.size(); ++i)
                {
                    av.push_back(eq.variable(
                        !excluded.empty() && excluded[i] ? Evidence::Refuted
                                                         : Evidence::Unknown
                    ));
                }
                for (Index i = 0; i < packed_.size(); ++i)
                {
                    if (stop.stop_requested())
                    {
                        throw std::runtime_error("forest solve cancelled");
                    }
                    if (!excluded.empty() && excluded[i])
                    {
                        continue;
                    }
                    auto&                          a = packed_[i];
                    std::array<SignedCondition, 3> in{};
                    std::size_t                    count = 0;
                    if (a.left != none)
                    {
                        in[count++] = {nv[a.left]};
                    }
                    if (a.right != none)
                    {
                        in[count++] = {nv[a.right]};
                    }
                    if (a.condition != none)
                    {
                        in[count++] = {conditions[a.condition]};
                    }
                    eq.define(av[i], Formula::All, std::span(in).first(count));
                }
                std::vector<SignedCondition> in;
                for (Index i = 0; i < nodes_.size(); ++i)
                {
                    auto& n = nodes_[i];
                    if (n.kind == ForestKind::Token)
                    {
                        continue;
                    }
                    in.clear();
                    for (auto a = n.first; a != none; a = packed_[a].next)
                    {
                        if (selected[i] == none || selected[i] == a)
                        {
                            in.push_back({av[a]});
                        }
                    }
                    eq.define(nv[i], Formula::Any, in);
                }
                vars.root = nv[root_];
                return vars;
            }
            catch (...)
            {
                eq.rollback_append(checkpoint);
                throw;
            }
        }

        [[nodiscard]] Decision resolve(
            std::span<Evidence const>  facts,
            std::span<Selection const> choices = {},
            EvidenceLimits             limits  = {},
            std::stop_token            stop    = {},
            std::span<Selection const> refuted = {}
        ) const
        {
            if (facts.size() != conditions_.size() || root_ == none)
            {
                throw std::invalid_argument("forest fact arity");
            }
            auto               selected = selection_map(choices);
            EvidenceNetwork    eq(limits);
            std::vector<Index> fv;
            auto total = facts.size() + nodes_.size() + packed_.size();
            if (total <= limits.variables) eq.reserve(total);
            fv.reserve(facts.size());
            for (auto f : facts)
            {
                if (f > Evidence::Conflict)
                {
                    throw std::invalid_argument("invalid forest evidence");
                }
                if (f == Evidence::Conflict)
                {
                    return {Resolution::Conflict};
                }
                fv.push_back(eq.variable(f));
            }
            auto     vars   = bind(eq, fv, choices, stop, refuted);
            auto&    nv     = vars.nodes;
            auto&    av     = vars.alternatives;
            auto     solved = eq.solve(stop);
            auto     root   = solved.values[nv[root_]];
            Decision out;
            out.cyclic_components = solved.cyclic_components;
            if (root == Evidence::Conflict)
            {
                out.state = Resolution::Conflict;
                return out;
            }
            if (refutation(root))
            {
                out.state = Resolution::Rejected;
                return out;
            }
            bool                      pending = !proof(root), ambiguous = false;
            std::vector<Index>        todo{root_};
            std::vector<std::uint8_t> visited(nodes_.size());
            std::size_t               used_choices = 0;
            while (!todo.empty())
            {
                if (stop.stop_requested())
                {
                    throw std::runtime_error("forest selection cancelled");
                }
                auto i = todo.back();
                todo.pop_back();
                if (visited[i])
                {
                    continue;
                }
                visited[i] = 1;
                auto& n    = nodes_[i];
                if (n.kind == ForestKind::Token)
                {
                    continue;
                }
                Index       only   = none;
                std::size_t viable = 0;
                for (auto a = n.first; a != none; a = packed_[a].next)
                {
                    if (selected[i] != none && selected[i] != a)
                    {
                        continue;
                    }
                    auto v = solved.values[av[a]];
                    if (v == Evidence::Conflict)
                    {
                        out.state = Resolution::Conflict;
                        return out;
                    }
                    if (!refutation(v))
                    {
                        ++viable;
                        only = a;
                    }
                }
                if (viable != 1)
                {
                    if (viable == 0)
                    {
                        out.state = Resolution::Rejected;
                        return out;
                    }
                    out.ambiguous_nodes.push_back(i);
                    ambiguous = true;
                    continue;
                }
                if (selected[i] != none)
                {
                    ++used_choices;
                }
                auto v = solved.values[av[only]];
                if (!proof(v))
                {
                    pending  = true;
                    auto& pa = packed_[only];
                    if (pa.condition != none
                        && facts[pa.condition] == Evidence::Unknown)
                    {
                        out.pending_conditions.push_back(pa.condition);
                    }
                }
                out.selections.push_back({i, only});
                auto& a = packed_[only];
                if (a.left != none)
                {
                    todo.push_back(a.left);
                }
                if (a.right != none)
                {
                    todo.push_back(a.right);
                }
            }
            if (!ambiguous && used_choices != choices.size())
            {
                throw std::invalid_argument(
                    "choice not reachable from selected root"
                );
            }
            out.state = ambiguous ? Resolution::Ambiguous
                        : pending ? Resolution::Pending
                                  : Resolution::Unique;
            if (out.state != Resolution::Unique)
            {
                out.selections.clear();
            }
            return out;
        }

        // The grammar forest is syntax, not a proof that every alternative is
        // semantically admissible. This helper is useful to inspect all shapes.
        [[nodiscard]] bool contains(std::string_view name) const noexcept
        {
            auto s = cfg::Find(name);
            return s != cfg::no_symbol && present_[s];
        }
    };

    namespace chart_detail
    {
        struct Key
        {
            cfg::RuleId   rule;
            Index         origin;
            std::uint16_t dot;
            friend bool   operator==(Key, Key) = default;
        };

        struct Hash
        {
            std::size_t operator()(Key k) const noexcept
            {
                std::uint64_t x =
                    (static_cast<std::uint64_t>(k.rule) << 32) | k.origin;
                x ^= static_cast<std::uint64_t>(k.dot)
                     * 0x9e37'79b9'7f4a'7c15ull;
                x ^= x >> 30;
                x *= 0xbf58'476d'1ce4'e5b9ull;
                x ^= x >> 27;
                x *= 0x94d0'49bb'1331'11ebull;
                return static_cast<std::size_t>(x ^ (x >> 31));
            }
        };

        struct State
        {
            Key   key;
            Index tree = none;
            Index next = none;
        };

        struct RawNode
        {
            ForestKind  kind;
            cfg::Symbol symbol;
            cfg::RuleId rule;
            Index       begin, end;
            T           token = T::Invalid;
            Index       first = none, count = 0;
        };

        // Each chart state waits for at most one symbol. Link those states by
        // index, preserving insertion order even when the state vector grows.
        struct WaitQueue
        {
            cfg::Symbol symbol = cfg::no_symbol;
            Index first = none, last = none;
        };

        struct Column
        {
            std::vector<State> states;
            std::vector<Index> advanced;
            std::vector<WaitQueue> queues;
            std::vector<Index> scanning;
            std::unordered_map<std::uint64_t, Index> completed;
            std::size_t processed = 0, indexed = 0, waiting = 0;

            // Keys already live in states. The open-addressed index only
            // stores their positions. Empty slots terminate every probe.
            Index& position(Key key)
            {
                auto mask = advanced.size() - 1;
                auto i = Hash{}(key) & mask;
                while (advanced[i] != none && states[advanced[i]].key != key)
                    i = (i + 1) & mask;
                return advanced[i];
            }

            Index& find_state(Key key)
            {
                if (3 * indexed >= 2 * advanced.size())
                {
                    auto old = std::move(advanced);
                    advanced.assign(old.empty() ? 16 : 2 * old.size(), none);
                    for (auto i : old)
                        if (i != none) position(states[i].key) = i;
                }
                return position(key);
            }

            WaitQueue& queue(cfg::Symbol symbol)
            {
                auto mask = queues.size() - 1;
                auto i = std::size_t(symbol) & mask;
                while (queues[i].symbol != cfg::no_symbol && queues[i].symbol != symbol)
                    i = (i + 1) & mask;
                return queues[i];
            }

            bool wait(cfg::Symbol symbol, Index state)
            {
                if (3 * waiting >= 2 * queues.size())
                {
                    auto old = std::move(queues);
                    queues.resize(old.empty() ? 16 : 2 * old.size());
                    for (auto const& entry : old)
                        if (entry.first != none) queue(entry.symbol) = entry;
                }
                auto& q = queue(symbol);
                bool first = q.first == none;
                if (first)
                {
                    ++waiting;
                    q = {symbol, state, state};
                }
                else
                {
                    states[q.last].next = state;
                    q.last = state;
                }
                return first;
            }

            // Older columns can still satisfy completions via queues and
            // states. Only the current column needs its deduplication tables.
            void take_scratch(Column& previous)
            {
                advanced.swap(previous.advanced);
                std::ranges::fill(advanced, none);
                completed.swap(previous.completed);
                completed.clear();
            }
        };

        struct Point
        {
            ByteOffset next_begin = 0, previous_end = 0;
        };

        inline bool match(
            cfg::Symbol      s,
            T                k,
            std::string_view spelling,
            bool             first_split = false,
            bool             directive   = false
        ) noexcept
        {
            auto& t = cfg::symbols[s];
            if (first_split)
            {
                return t.terminal == cfg::Terminal::CloseAngle;
            }
            auto n = static_cast<std::uint16_t>(k);
            switch (t.terminal)
            {
                case cfg::Terminal::Exact:
                    return t.token == k;
                case cfg::Terminal::Identifier:
                    return !directive
                           && (IsWord(k)
                               || k == T::ExperimentalContextualMatch);
                case cfg::Terminal::Integer:
                    return (n >= 0x0100 && n <= 0x0103)
                           || k == T::IntegerLiteralOctalExplicit;
                case cfg::Terminal::Floating:
                    return n == 0x0120 || n == 0x0121;
                case cfg::Terminal::Character:
                    return n >= 0x0140 && n <= 0x0144;
                case cfg::Terminal::String:
                    return n >= 0x0160 && n <= 0x0169;
                case cfg::Terminal::AttributeWord:
                    return !directive
                           && (IsWord(k) || (n >= 0x0200 && n <= 0x0251));
                case cfg::Terminal::Balanced:
                    return !IsTrivia(k) && !CloseFor(k) && !IsClose(k)
                           && k != T::Invalid && k != T::EndOfFile;
                case cfg::Terminal::CloseAngle:
                    return k == T::Greater;
                case cfg::Terminal::Zero:
                    return k == T::IntegerLiteralOctal && spelling == "0";
                case cfg::Terminal::Contextual:
                    return (IsWord(k) || k == T::ExperimentalContextualMatch)
                           && spelling == t.spelling;
                default:
                    return false;
            }
        }
    }  // namespace chart_detail

    class Grammar final
    {
        LanguageProfile                       profile_;
        std::vector<std::vector<cfg::RuleId>> by_lhs_;
        std::vector<std::uint8_t>             nullable_;

      public:

        explicit Grammar(LanguageProfile p = {})
            : profile_(p)
            , by_lhs_(std::size(cfg::symbols))
            , nullable_(std::size(cfg::symbols))
        {
            if (!p.valid())
            {
                throw std::invalid_argument("invalid parser language profile");
            }
            for (cfg::RuleId i = 0; i < std::size(cfg::rules); ++i)
            {
                if (cfg::Enabled(cfg::rules[i], p))
                {
                    by_lhs_[cfg::rules[i].lhs].push_back(i);
                }
            }
            bool change = true;
            while (change)
            {
                change = false;
                for (auto& r : cfg::rules)
                {
                    if (cfg::Enabled(r, p) && !nullable_[r.lhs]
                        && std::ranges::all_of(
                            cfg::Right(r),
                            [&](auto s)
                            {
                                return nullable_[s] != 0;
                            }
                        ))
                    {
                        nullable_[r.lhs] = 1;
                        change           = true;
                    }
                }
            }
            // A zero-width recursion can produce infinitely many derivations of
            // the same text. Reject it before admitting any token stream.
            std::vector<ast::scc::Arc> arcs;
            for (auto& r : cfg::rules)
            {
                if (cfg::Enabled(r, p))
                {
                    auto rs = cfg::Right(r);
                    for (std::size_t j = 0; j < rs.size(); ++j)
                    {
                        if (cfg::IsTerminal(rs[j]))
                        {
                            continue;
                        }
                        bool rest = true;
                        for (std::size_t k = 0; k < rs.size(); ++k)
                        {
                            if (k != j && !nullable_[rs[k]])
                            {
                                rest = false;
                                break;
                            }
                        }
                        if (rest)
                        {
                            arcs.push_back({r.lhs, rs[j]});
                        }
                    }
                }
            }
            ast::scc::Topology t(std::size(cfg::symbols), arcs);
            for (Index c = 0; c < t.components(); ++c)
            {
                if (t.cyclic(c))
                {
                    throw std::logic_error(
                        "zero-width cycle in parser grammar: "
                        + std::string(cfg::symbols[t.members(c).front()].name)
                    );
                }
            }
        }

        [[nodiscard]] LanguageProfile profile() const noexcept
        {
            return profile_;
        }

        [[nodiscard]] std::span<cfg::RuleId const> rules(cfg::Symbol s) const&
        {
            return by_lhs_.at(s);
        }

        std::span<cfg::RuleId const> rules(cfg::Symbol) const&& = delete;

        [[nodiscard]] bool first_matches(
            cfg::Symbol      start,
            T                k,
            std::string_view spelling
        ) const
        {
            if (start >= by_lhs_.size())
            {
                throw std::out_of_range("grammar start symbol");
            }
            std::vector<std::uint8_t> seen(by_lhs_.size());
            std::vector<cfg::Symbol>  todo{start};
            while (!todo.empty())
            {
                auto s = todo.back();
                todo.pop_back();
                if (seen[s])
                {
                    continue;
                }
                seen[s] = 1;
                if (cfg::IsTerminal(s))
                {
                    if (chart_detail::match(s, k, spelling)
                        || (k == T::ShiftRight
                            && chart_detail::match(s, T::Greater, ">", true)))
                    {
                        return true;
                    }
                    continue;
                }
                for (auto id : by_lhs_[s])
                {
                    for (auto sym : cfg::Right(cfg::rules[id]))
                    {
                        todo.push_back(sym);
                        if (!nullable_[sym])
                        {
                            break;
                        }
                    }
                }
            }
            return false;
        }
    };

    class Chart final
    {
        using Key     = chart_detail::Key;
        using State   = chart_detail::State;
        using Column  = chart_detail::Column;
        using RawNode = chart_detail::RawNode;
        std::shared_ptr<Grammar const>   grammar_;
        cfg::Symbol                      start_;
        ChartLimits                      limits_;
        std::stop_token                  stop_;
        std::deque<Column>               columns_;
        std::vector<chart_detail::Point> points_;
        std::vector<RawNode>             nodes_;
        std::vector<Packed>              packed_;
        ChartStats                       stats_;
        bool        failed_ = false, unit_root_ = false, directive_site_ = true;
        std::size_t delimiter_depth_ = 0;

        // Light has no preprocessing translation phase. Recognize module/import
        // introducers at a top-level declaration boundary (also after export).
        // Names in ordinary identifier positions are not globally reserved.
        [[nodiscard]] bool directive(T k, std::string_view text) const noexcept
        {
            return unit_root_ && !delimiter_depth_ && directive_site_
                   && IsWord(k) && (text == "module" || text == "import");
        }

        void advance_site(T k) noexcept
        {
            if (CloseFor(k))
            {
                ++delimiter_depth_;
                directive_site_ = false;
                return;
            }
            if (IsClose(k))
            {
                if (delimiter_depth_)
                {
                    --delimiter_depth_;
                }
                directive_site_ = !delimiter_depth_ && k == T::RightBrace;
                return;
            }
            if (delimiter_depth_)
            {
                directive_site_ = false;
                return;
            }
            directive_site_ =
                k == T::Semicolon || (directive_site_ && k == T::KwExport);
        }

        void tick()
        {
            if (stop_.stop_requested())
            {
                throw std::runtime_error("chart cancelled");
            }
            if (stats_.steps >= limits_.steps)
            {
                throw std::length_error("chart work budget");
            }
            ++stats_.steps;
        }

        [[nodiscard]] static std::uint64_t complete_key(
            Index       origin,
            cfg::Symbol symbol
        ) noexcept
        {
            return (static_cast<std::uint64_t>(origin) << 16) | symbol;
        }

        Index make(RawNode n)
        {
            if (nodes_.size() >= limits_.forest_nodes)
            {
                throw std::length_error("chart forest node budget");
            }
            auto i = static_cast<Index>(nodes_.size());
            nodes_.push_back(n);
            return i;
        }

        void pack(Index node, Index l, Index r, cfg::RuleId rule)
        {
            auto& n = nodes_[node];
            for (auto i = n.first; i != none; i = packed_[i].next)
            {
                tick();
                auto& a = packed_[i];
                if (a.left == l && a.right == r && a.rule == rule)
                {
                    return;
                }
            }
            if (n.count >= limits_.alternatives_per_node
                || packed_.size() >= limits_.alternatives)
            {
                throw std::length_error("chart packed alternative budget");
            }
            auto i = static_cast<Index>(packed_.size());
            packed_.push_back({l, r, n.first, rule});
            n.first = i;
            ++n.count;
        }

        // Prediction visits each nonterminal once per column. Its dot-zero
        // states cannot be produced by advance(), so only advanced states
        // need a hash index to merge alternative derivations.
        Index append(Column& col, Key key, Index tree)
        {
            if (stats_.states >= limits_.states
                || col.states.size() >= limits_.column_states)
            {
                throw std::length_error("chart state budget");
            }
            auto i = static_cast<Index>(col.states.size());
            col.states.push_back({key, tree});
            ++stats_.states;
            stats_.peak_column =
                std::max(stats_.peak_column, col.states.size());
            return i;
        }

        void predict(Index pos, cfg::Symbol sym)
        {
            for (auto id : grammar_->rules(sym))
            {
                tick();
                append(columns_[pos], {id, pos, 0}, none);
            }
        }

        void advance(Index pos, State const& state, Index child)
        {
            tick();
            auto key = state.key;
            ++key.dot;
            auto& col = columns_[pos];
            auto& slot = col.find_state(key);
            if (slot == none)
            {
                auto tree = make({ForestKind::Intermediate,
                                  cfg::rules[key.rule].lhs,
                                  key.rule,
                                  key.origin,
                                  pos});
                slot = append(col, key, tree);
                ++col.indexed;
            }
            pack(col.states[slot].tree, state.tree, child, key.rule);
        }

        void close(Index pos)
        {
            auto& col = columns_[pos];
            while (col.processed < col.states.size())
            {
                tick();
                auto  i    = static_cast<Index>(col.processed++);
                auto  st   = col.states[i];
                auto& rule = cfg::rules[st.key.rule];
                auto  rs   = cfg::Right(rule);
                if (st.key.dot == rs.size())
                {
                    auto  key   = complete_key(st.key.origin, rule.lhs);
                    auto  it    = col.completed.find(key);
                    bool  fresh = it == col.completed.end();
                    Index tree;
                    if (fresh)
                    {
                        tree = make(
                            {ForestKind::Symbol,
                             rule.lhs,
                             none,
                             st.key.origin,
                             pos}
                        );
                        col.completed.emplace(key, tree);
                    }
                    else
                    {
                        tree = it->second;
                    }
                    pack(tree, st.tree, none, st.key.rule);
                    if (fresh)
                    {
                        auto& origin = columns_[st.key.origin];
                        auto w = origin.queues.empty() ? none : origin.queue(rule.lhs).first;
                        while (w != none)
                        {
                            tick();
                            auto parent = origin.states[w];
                            w = parent.next;
                            advance(pos, parent, tree);
                        }
                    }
                }
                else
                {
                    auto sym = rs[st.key.dot];
                    if (cfg::IsTerminal(sym))
                    {
                        col.scanning.push_back(i);
                        continue;
                    }
                    bool first = col.wait(sym, i);
                    // The constructor already seeded the root, including
                    // when it is left-recursive.
                    if (first && (pos != 0 || sym != start_))
                    {
                        predict(pos, sym);
                    }
                    auto completed = col.completed.find(complete_key(pos, sym));
                    if (completed != col.completed.end())
                    {
                        advance(pos, st, completed->second);
                    }
                }
            }
        }

        void scan(
            Index            from,
            Index            to,
            T                k,
            std::string_view spelling,
            bool             first_split    = false,
            bool             directive_word = false
        )
        {
            auto& col   = columns_[from];
            Index token = none;
            for (auto idx : col.scanning)
            {
                tick();
                auto st = col.states[idx];
                auto s  = cfg::Right(cfg::rules[st.key.rule])[st.key.dot];
                if (!chart_detail::match(
                        s,
                        k,
                        spelling,
                        first_split,
                        directive_word
                    ))
                {
                    continue;
                }
                if (token == none)
                {
                    token = make(
                        {ForestKind::Token, cfg::no_symbol, none, from, to, k}
                    );
                }
                advance(to, st, token);
            }
        }

        [[nodiscard]] ByteRange range(RawNode const& n) const
        {
            if (n.begin == n.end)
            {
                return {points_[n.begin].previous_end, 0};
            }
            auto begin = points_[n.begin].next_begin;
            auto end   = points_[n.end].previous_end;
            if (end < begin)
            {
                throw std::logic_error("chart invalid range");
            }
            return {begin, end - begin};
        }

      public:

        Chart(
            std::shared_ptr<Grammar const> g,
            cfg::Symbol                    start,
            ChartLimits                    l      = {},
            ByteOffset                     offset = 0,
            std::stop_token                stop   = {}
        )
            : grammar_(std::move(g))
            , start_(start)
            , limits_(l)
            , stop_(stop)
        {
            limits_.validate();
            if (!grammar_ || start >= std::size(cfg::symbols)
                || cfg::IsTerminal(start) || grammar_->rules(start).empty())
            {
                throw std::invalid_argument("invalid chart root");
            }
            auto name  = cfg::symbols[start].name;
            unit_root_ = name == "translation-unit" || name == "unit-item"
                         || name == "unit-sequence" || name == "global-tail"
                         || name == "module-tail" || name == "declaration-seq";
            columns_.emplace_back();
            points_.push_back({offset, offset});
            predict(0, start);
            close(0);
        }

        Chart(Chart const&)            = delete;
        Chart& operator=(Chart const&) = delete;

        [[nodiscard]] bool accepts() const noexcept
        {
            return !failed_
                   && columns_.back().completed.contains(
                       complete_key(0, start_)
                   );
        }

        [[nodiscard]] bool can_continue() const noexcept
        {
            return !failed_ && !columns_.back().scanning.empty();
        }

        [[nodiscard]] bool can_scan(
            T                k,
            std::string_view spelling
        ) const noexcept
        {
            if (failed_)
            {
                return false;
            }
            auto& c = columns_.back();
            for (auto i : c.scanning)
            {
                auto st = c.states[i];
                auto s  = cfg::Right(cfg::rules[st.key.rule])[st.key.dot];
                if (chart_detail::match(
                        s,
                        k,
                        spelling,
                        false,
                        directive(k, spelling)
                    )
                    || (k == T::ShiftRight && spelling == ">>"
                        && chart_detail::match(s, T::Greater, ">", true)))
                {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] ChartStats stats() const noexcept
        {
            auto s         = stats_;
            s.positions    = columns_.size();
            s.forest_nodes = nodes_.size();
            s.alternatives = packed_.size();
            return s;
        }

        [[nodiscard]] std::vector<std::string_view> expected(
            std::size_t max = 32
        ) const
        {
            std::vector<std::string_view> out;
            for (auto i : columns_.back().scanning)
            {
                auto st   = columns_.back().states[i];
                auto sym  = cfg::Right(cfg::rules[st.key.rule])[st.key.dot];
                auto name = cfg::symbols[sym].name;
                if (std::ranges::find(out, name) == out.end())
                {
                    if (out.size() == max)
                    {
                        break;
                    }
                    out.push_back(name);
                }
            }
            return out;
        }

        // Process one physical token; a >> token also offers the legal
        // template-closer split without losing the ordinary shift
        // interpretation. The chart is fail-stop if allocation, cancellation or
        // a budget fails.
        bool push(T k, ByteRange r, std::string_view spelling)
        {
            if (failed_)
            {
                throw std::logic_error("failed chart");
            }
            try
            {
                auto profile = grammar_->profile();
                if ((k == T::IntegerLiteralOctalExplicit
                     && profile.version != LanguageVersion::Cpp29Draft)
                    || (k == T::ExperimentalFatArrow
                        && !profile.enabled(ast::Feature::Implication)
                        && !profile.enabled(ast::Feature::PatternMatching))
                    || (k == T::ExperimentalBacktick
                        && !profile.enabled(ast::Feature::Backtick))
                    || (k == T::ExperimentalUnicodeOperator
                        && !profile.enabled(ast::Feature::UnicodeOperators))
                    || (k == T::ExperimentalTemplateStringBegin
                        && !profile.enabled(ast::Feature::TemplateStrings)))
                {
                    throw std::invalid_argument("disabled chart token");
                }
                if (lexer::TokenTypeName(k).empty() || k == T::Invalid
                    || k == T::EndOfFile || IsTrivia(k) || !r.length
                    || r.begin < points_.back().previous_end
                    || r.length != spelling.size()
                    || !r.fits(std::numeric_limits<ByteOffset>::max()))
                {
                    throw std::invalid_argument("invalid chart token");
                }
                lexer::TokenLookupOptions lookup{
                    .contextual_keywords = true,
                    .pattern_matching =
                        profile.enabled(ast::Feature::PatternMatching),
                    .implication_operator =
                        profile.enabled(ast::Feature::Implication),
                    .backtick_operator =
                        profile.enabled(ast::Feature::Backtick),
                    .remove_digraphs =
                        profile.enabled(ast::Feature::RemoveDigraphs)
                };
                if (auto fixed = lexer::TokenSpelling(k);
                    fixed && lexer::LookupTokenType(spelling, lookup) != k)
                {
                    throw std::invalid_argument(
                        "fixed token spelling mismatch"
                    );
                }
                if (k == T::Identifier)
                {
                    lookup.contextual_keywords = false;
                    if (lexer::LookupTokenType(spelling, lookup))
                    {
                        throw std::invalid_argument(
                            "reserved spelling in identifier token"
                        );
                    }
                }
                bool split = k == T::ShiftRight && spelling == ">>";
                auto extra = split ? 2u : 1u;
                if (extra > limits_.positions
                    || columns_.size() > limits_.positions - extra)
                {
                    throw std::length_error("chart position budget");
                }
                auto from = static_cast<Index>(columns_.size() - 1);
                auto to   = from + extra;
                points_.back().next_begin = r.begin;
                if (split)
                {
                    columns_.emplace_back();
                    points_.push_back({r.begin + 1, r.begin + 1});
                }
                columns_.emplace_back();
                points_.push_back({r.end(), r.end()});
                columns_[to].take_scratch(columns_[from]);
                scan(from, to, k, spelling, false, directive(k, spelling));
                if (split)
                {
                    scan(from, from + 1, T::Greater, ">", true);
                    close(from + 1);
                    scan(from + 1, to, T::Greater, ">");
                }
                close(to);
                advance_site(k);
                return accepts() || can_continue();
            }
            catch (...)
            {
                failed_ = true;
                throw;
            }
        }

        // Completed prefix productions at this token boundary, independent of
        // whether the enclosing rule is finished. These are hypotheses, not
        // final facts. Caller can publish selected syntax milestones early.
        [[nodiscard]] std::vector<std::pair<cfg::Symbol, ByteRange>>
        prefix_completions(std::span<cfg::Symbol const> filter) const
        {
            std::vector<std::pair<cfg::Symbol, ByteRange>> out;
            for (auto s : filter)
            {
                auto it = columns_.back().completed.find(complete_key(0, s));
                if (it != columns_.back().completed.end())
                {
                    out.emplace_back(s, range(nodes_[it->second]));
                }
            }
            return out;
        }

        // Completed subproductions at the current boundary. Report a single
        // maximal span per requested kind, not a committed interpretation.
        [[nodiscard]] std::vector<std::pair<cfg::Symbol, ByteRange>>
        completions(std::span<cfg::Symbol const> filter) const
        {
            std::vector<std::pair<cfg::Symbol, ByteRange>> out;
            for (auto s : filter)
            {
                Index best = none;
                for (auto [key, id] : columns_.back().completed)
                {
                    if (nodes_[id].symbol == s
                        && (best == none
                            || nodes_[id].begin < nodes_[best].begin))
                    {
                        best = id;
                    }
                }
                if (best != none)
                {
                    out.emplace_back(s, range(nodes_[best]));
                }
            }
            return out;
        }

        [[nodiscard]] bool has_completed_symbol(cfg::Symbol sym) const noexcept
        {
            if (failed_ || sym == cfg::no_symbol)
            {
                return false;
            }
            for (auto [key, id] : columns_.back().completed)
            {
                if (nodes_[id].symbol == sym)
                {
                    return true;
                }
            }
            return false;
        }

        // Full hypothesis inspection at a potential region boundary before
        // consuming the lookahead token (next_kind, next_spelling).
        [[nodiscard]] BoundaryHypothesis boundary_hypotheses(
            T                            next_kind,
            std::string_view             next_spelling,
            cfg::Symbol                  next_root,
            std::span<cfg::Symbol const> milestones = {}
        ) const
        {
            BoundaryHypothesis h{};
            if (failed_)
            {
                return h;
            }
            auto it = columns_.back().completed.find(complete_key(0, start_));
            h.accepts_here = it != columns_.back().completed.end();
            if (h.accepts_here)
            {
                h.root_alternatives = nodes_[it->second].count;
            }
            h.can_continue = can_scan(next_kind, next_spelling);
            h.can_start_next =
                (next_root != cfg::no_symbol)
                && grammar_->first_matches(next_root, next_kind, next_spelling);
            if (next_kind == T::Semicolon && h.can_continue)
            {
                auto cls = cfg::Find("class-specifier");
                auto enm = cfg::Find("enum-specifier");
                h.class_or_enum_semicolon =
                    has_completed_symbol(cls) || has_completed_symbol(enm);
            }
            for (std::size_t i = 0; i < milestones.size() && i < 64; ++i)
            {
                if (has_completed_symbol(milestones[i]))
                {
                    h.milestone_mask |= (std::uint64_t{1} << i);
                }
            }
            return h;
        }

        [[nodiscard]] std::shared_ptr<Forest const> freeze() const
        {
            if (!accepts())
            {
                throw std::logic_error("chart has no accepted root");
            }
            auto root   = columns_.back().completed.at(complete_key(0, start_));
            auto result = std::make_shared<Forest>();
            std::vector<Index> map(nodes_.size(), none), todo;
            auto               add_node = [&](Index i)
            {
                if (i == none)
                {
                    return none;
                }
                if (map[i] != none)
                {
                    return map[i];
                }
                auto id = static_cast<Index>(result->nodes_.size());
                map[i]  = id;
                auto& n = nodes_[i];
                if (n.kind == ForestKind::Symbol)
                {
                    result->present_.set(n.symbol);
                }
                result->nodes_.push_back(
                    {n.kind, n.symbol, n.rule, range(n), n.token}
                );
                todo.push_back(i);
                return id;
            };
            result->root_ = add_node(root);
            std::map<std::tuple<cfg::Predicate, ByteOffset, ByteOffset>, Index>
                conditions;
            for (std::size_t i = 0; i < todo.size(); ++i)
            {
                if (stop_.stop_requested())
                {
                    throw std::runtime_error("forest freeze cancelled");
                }
                auto  raw   = todo[i];
                auto  id    = map[raw];
                auto& n     = nodes_[raw];
                Index first = none, count = 0;
                for (auto a = n.first; a != none; a = packed_[a].next)
                {
                    auto p  = packed_[a];
                    p.left  = add_node(p.left);
                    p.right = add_node(p.right);
                    p.next  = first;
                    if (n.kind == ForestKind::Symbol)
                    {
                        auto pred = cfg::rules[p.rule].predicate;
                        if (pred != cfg::Predicate::None)
                        {
                            auto r   = range(n);
                            auto key = std::tuple{pred, r.begin, r.length};
                            auto it  = conditions.find(key);
                            if (it == conditions.end())
                            {
                                if (result->conditions_.size()
                                    >= limits_.conditions)
                                {
                                    throw std::length_error(
                                        "forest condition budget"
                                    );
                                }
                                auto index = static_cast<Index>(
                                    result->conditions_.size()
                                );
                                result->conditions_.push_back({pred, r});
                                it = conditions.emplace(key, index).first;
                            }
                            p.condition = it->second;
                        }
                    }
                    first = static_cast<Index>(result->packed_.size());
                    result->packed_.push_back(p);
                    ++count;
                }
                result->nodes_[id].first = first;
                result->nodes_[id].count = count;
            }
            return result;
        }
    };
}  // namespace light::parser::generalized
