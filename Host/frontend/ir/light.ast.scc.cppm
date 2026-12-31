// Explicit recursive equation systems for the streaming compilation graph.
// Edges point from a prerequisite to its consumer. No recursive DFS or
// callbacks under the CompilationGraph lock. Only explicitly opted-in finite
// lattices may participate in cyclic evaluation.
export module light.ast.scc;
import std;
export import light.ast.streaming;

export namespace light::ast::scc
{
    using Index                     = std::uint32_t;
    inline constexpr Index no_index = std::numeric_limits<Index>::max();
    enum class ErrorCode : std::uint8_t
    {
        InvalidTopology,
        InvalidEquation,
        ForbiddenCycle,
        InternalFinalBarrier,
        DomainViolation,
        NonMonotone,
        Budget,
        Cancelled,
        WorkMismatch
    };

    class Error final : public std::runtime_error
    {
        ErrorCode          code_;
        Index              vertex_, component_;
        std::vector<Index> path_;

      public:

        Error(
            ErrorCode          code,
            char const*        message,
            Index              vertex    = no_index,
            Index              component = no_index,
            std::vector<Index> path      = {}
        )
            : std::runtime_error(message)
            , code_(code)
            , vertex_(vertex)
            , component_(component)
            , path_(std::move(path))
        {}

        [[nodiscard]] ErrorCode code() const noexcept
        {
            return code_;
        }

        [[nodiscard]] Index vertex() const noexcept
        {
            return vertex_;
        }

        [[nodiscard]] Index component() const noexcept
        {
            return component_;
        }

        [[nodiscard]] std::span<Index const> cycle_path() const& noexcept
        {
            return path_;
        }

        std::span<Index const> cycle_path() const&& = delete;
    };

    struct Limits
    {
        std::size_t   max_vertices = 1'000'000, max_edges = 4'000'000,
                      max_external            = 1'000'000;
        std::size_t   max_inputs_per_equation = 4096;
        std::uint64_t max_evaluations         = 10'000'000,
                      max_input_reads         = 100'000'000,
                      max_notifications = 100'000'000, max_updates = 10'000'000;
        std::size_t   max_value_text      = 16u << 20,
                      max_live_value_text = 512u << 20;
    };

    struct Arc
    {
        Index from, to;
    };

    namespace detail
    {
        inline void stopped(std::stop_token token)
        {
            if (token.stop_requested())
            {
                throw Error(ErrorCode::Cancelled, "SCC: cancelled");
            }
        }

        inline void charge(
            std::uint64_t& used,
            std::uint64_t  amount,
            std::uint64_t  limit
        )
        {
            if (amount > limit - used)
            {
                throw Error(
                    ErrorCode::Budget,
                    "SCC: evaluation budget exhausted"
                );
            }
            used += amount;
        }

        inline bool fits_index(std::size_t n) noexcept
        {
            return n < no_index;
        }
    }  // namespace detail

    // Immutable CSR adjacency and compact SCC membership. Tarjan emits SCCs in
    // reverse topological order; every inter-SCC arc goes from larger to
    // smaller ID.
    class Topology final
    {
        std::vector<std::size_t> offsets_, member_offsets_;
        std::vector<Index>       edges_, members_, component_, member_position_;
        std::vector<std::uint8_t> cyclic_;

        void vertex_check(Index v) const
        {
            if (v >= component_.size())
            {
                throw std::out_of_range("SCC: vertex");
            }
        }

        void component_check(Index c) const
        {
            if (c >= cyclic_.size())
            {
                throw std::out_of_range("SCC: component");
            }
        }

      public:

        explicit Topology(
            std::size_t          vertices,
            std::span<Arc const> arcs,
            Limits               limits = {},
            std::stop_token      stop   = {}
        )
        {
            detail::stopped(stop);
            if (!detail::fits_index(vertices) || vertices > limits.max_vertices
                || arcs.size() > limits.max_edges)
            {
                throw Error(ErrorCode::Budget, "SCC: topology size limit");
            }
            offsets_.assign(vertices + 1, 0);
            component_.assign(vertices, no_index);
            member_position_.resize(vertices);
            for (auto a : arcs)
            {
                detail::stopped(stop);
                if (a.from >= vertices || a.to >= vertices)
                {
                    throw Error(
                        ErrorCode::InvalidTopology,
                        "SCC: invalid edge endpoint"
                    );
                }
                ++offsets_[static_cast<std::size_t>(a.from) + 1];
            }
            for (std::size_t i = 1; i < offsets_.size(); ++i)
            {
                offsets_[i] += offsets_[i - 1];
            }
            edges_.resize(arcs.size());
            auto cursor = offsets_;
            for (auto a : arcs)
            {
                detail::stopped(stop);
                edges_[cursor[a.from]++] = a.to;
            }
            std::vector<std::size_t>{}.swap(cursor);
            std::vector<Index> discovery(vertices, no_index), low(vertices),
                active;
            std::vector<std::uint8_t> on_stack(vertices, 0);

            struct Frame
            {
                Index       vertex;
                std::size_t next;
            };

            std::vector<Frame> dfs;
            active.reserve(vertices);
            dfs.reserve(vertices);
            members_.reserve(vertices);
            member_offsets_.push_back(0);
            Index clock = 0;
            auto  enter = [&](Index v)
            {
                discovery[v] = low[v] = clock++;
                on_stack[v]           = 1;
                active.push_back(v);
                dfs.push_back({v, offsets_[v]});
            };
            for (Index root = 0; root < vertices; ++root)
            {
                detail::stopped(stop);
                if (discovery[root] != no_index)
                {
                    continue;
                }
                enter(root);
                while (!dfs.empty())
                {
                    detail::stopped(stop);
                    auto const v = dfs.back().vertex;
                    if (dfs.back().next
                        < offsets_[static_cast<std::size_t>(v) + 1])
                    {
                        auto const w = edges_[dfs.back().next++];
                        if (discovery[w] == no_index)
                        {
                            enter(w);
                            continue;
                        }
                        if (on_stack[w])
                        {
                            low[v] = std::min(low[v], discovery[w]);
                        }
                        continue;
                    }
                    if (low[v] == discovery[v])
                    {
                        auto const c     = static_cast<Index>(cyclic_.size());
                        auto const start = members_.size();
                        while (true)
                        {
                            detail::stopped(stop);
                            auto const w = active.back();
                            active.pop_back();
                            on_stack[w]   = 0;
                            component_[w] = c;
                            member_position_[w] =
                                static_cast<Index>(members_.size() - start);
                            members_.push_back(w);
                            if (w == v)
                            {
                                break;
                            }
                        }
                        bool cycle = members_.size() - start > 1;
                        if (!cycle)
                        {
                            for (std::size_t i = offsets_[v];
                                 i < offsets_[static_cast<std::size_t>(v) + 1];
                                 ++i)
                            {
                                detail::stopped(stop);
                                if (edges_[i] == v)
                                {
                                    cycle = true;
                                    break;
                                }
                            }
                        }
                        cyclic_.push_back(static_cast<std::uint8_t>(cycle));
                        member_offsets_.push_back(members_.size());
                    }
                    dfs.pop_back();
                    if (!dfs.empty())
                    {
                        auto const parent = dfs.back().vertex;
                        low[parent]       = std::min(low[parent], low[v]);
                    }
                }
            }
        }

        Topology(Topology const&)                = delete;
        Topology& operator=(Topology const&)     = delete;
        Topology(Topology&&) noexcept            = default;
        Topology& operator=(Topology&&) noexcept = default;

        [[nodiscard]] std::size_t vertices() const noexcept
        {
            return component_.size();
        }

        [[nodiscard]] std::size_t edges() const noexcept
        {
            return edges_.size();
        }

        [[nodiscard]] std::size_t components() const noexcept
        {
            return cyclic_.size();
        }

        [[nodiscard]] Index component_of(Index v) const
        {
            vertex_check(v);
            return component_[v];
        }

        [[nodiscard]] bool cyclic(Index c) const
        {
            component_check(c);
            return cyclic_[c] != 0;
        }

        [[nodiscard]] std::span<Index const> successors(Index v) const&
        {
            vertex_check(v);
            return std::span<Index const>{edges_}.subspan(
                offsets_[v],
                offsets_[static_cast<std::size_t>(v) + 1] - offsets_[v]
            );
        }

        std::span<Index const> successors(Index) const&& = delete;

        [[nodiscard]] std::span<Index const> members(Index c) const&
        {
            component_check(c);
            return std::span<Index const>{members_}.subspan(
                member_offsets_[c],
                member_offsets_[static_cast<std::size_t>(c) + 1]
                    - member_offsets_[c]
            );
        }

        std::span<Index const> members(Index) const&& = delete;

        // Closed walk with actual edges, not an unordered list of SCC members.
        // Scratch is proportional to this SCC, not the entire graph. Time is
        // O(V_c + E_out_c); a witness can be anchored at the offending vertex.
        [[nodiscard]] std::vector<Index> witness(
            Index           c,
            std::stop_token stop = {}
        ) const
        {
            component_check(c);
            return witness_from(members(c).front(), stop);
        }

        [[nodiscard]] std::vector<Index> witness_from(
            Index           start,
            std::stop_token stop = {}
        ) const
        {
            vertex_check(start);
            auto const c = component_[start];
            detail::stopped(stop);
            if (!cyclic(c))
            {
                return {};
            }
            std::vector<Index> parent(members(c).size(), no_index), queue;
            queue.reserve(members(c).size());
            auto pred = [&](Index v) -> Index&
            {
                return parent[member_position_[v]];
            };
            pred(start) = start;
            for (auto w : successors(start))
            {
                detail::stopped(stop);
                if (component_[w] != c)
                {
                    continue;
                }
                if (w == start)
                {
                    return {start, start};
                }
                if (pred(w) == no_index)
                {
                    pred(w) = start;
                    queue.push_back(w);
                }
            }
            for (std::size_t i = 0; i < queue.size(); ++i)
            {
                auto v = queue[i];
                for (auto w : successors(v))
                {
                    detail::stopped(stop);
                    if (component_[w] != c)
                    {
                        continue;
                    }
                    if (w == start)
                    {
                        std::vector<Index> path{start};
                        for (auto k = v; k != start; k = pred(k))
                        {
                            detail::stopped(stop);
                            path.push_back(k);
                        }
                        path.push_back(start);
                        std::ranges::reverse(path);
                        return path;
                    }
                    if (pred(w) == no_index)
                    {
                        pred(w) = v;
                        queue.push_back(w);
                    }
                }
            }
            throw std::logic_error("SCC: missing internal cycle witness");
        }
    };
    enum class DomainKind : std::uint8_t
    {
        Exact,
        Boolean,
        Bitset,
        BoundedUnsigned
    };

    // Boolean: false < true. Bitset: subset ordering, bound is allowed mask.
    // BoundedUnsigned: natural ordering [0,bound]. Exact: no lattice/acyclic
    // only.
    struct Domain
    {
        DomainKind    kind  = DomainKind::Exact;
        std::uint64_t bound = 0;

        static constexpr Domain exact() noexcept
        {
            return {};
        }

        static constexpr Domain boolean() noexcept
        {
            return {DomainKind::Boolean, 1};
        }

        static constexpr Domain bits(
            std::uint64_t mask = ~std::uint64_t{0}
        ) noexcept
        {
            return {DomainKind::Bitset, mask};
        }

        static constexpr Domain bounded(std::uint64_t max) noexcept
        {
            return {DomainKind::BoundedUnsigned, max};
        }

        [[nodiscard]] constexpr bool valid() const noexcept
        {
            switch (kind)
            {
                case DomainKind::Exact:
                    return bound == 0;
                case DomainKind::Boolean:
                    return bound == 1;
                case DomainKind::Bitset:
                case DomainKind::BoundedUnsigned:
                    return true;
                default:
                    return false;
            }
        }

        [[nodiscard]] bool accepts(stream::Value const& v) const noexcept
        {
            switch (kind)
            {
                case DomainKind::Exact:
                {
                    auto t = v.get<stream::Value::Text>();
                    return !t || static_cast<bool>(*t);
                }
                case DomainKind::Boolean:
                    return v.get<bool>() != nullptr;
                case DomainKind::Bitset:
                {
                    auto n = v.get<std::uint64_t>();
                    return n && (*n & ~bound) == 0;
                }
                case DomainKind::BoundedUnsigned:
                {
                    auto n = v.get<std::uint64_t>();
                    return n && *n <= bound;
                }
                default:
                    return false;
            }
        }

        [[nodiscard]] stream::Value bottom() const noexcept
        {
            return kind == DomainKind::Boolean ? stream::Value::boolean(false)
                                               : stream::Value::u64(0);
        }

        [[nodiscard]] std::uint64_t number(stream::Value const& v) const
        {
            if (kind == DomainKind::Exact || !accepts(v))
            {
                throw Error(
                    ErrorCode::DomainViolation,
                    "SCC: lattice input outside domain"
                );
            }
            return kind == DomainKind::Boolean
                       ? static_cast<std::uint64_t>(*v.get<bool>())
                       : *v.get<std::uint64_t>();
        }

        [[nodiscard]] stream::Value value(std::uint64_t v) const
        {
            if (kind == DomainKind::Exact
                || (kind == DomainKind::Bitset ? (v & ~bound) != 0 : v > bound))
            {
                throw Error(
                    ErrorCode::DomainViolation,
                    "SCC: lattice result outside domain"
                );
            }
            return kind == DomainKind::Boolean ? stream::Value::boolean(v != 0)
                                               : stream::Value::u64(v);
        }

        [[nodiscard]] bool leq(
            stream::Value const& a,
            stream::Value const& b
        ) const
        {
            auto x = number(a), y = number(b);
            return kind == DomainKind::Bitset ? (x & ~y) == 0 : x <= y;
        }
    };
    enum class CyclePolicy : std::uint8_t
    {
        Reject,
        LeastFixedPoint
    };
    enum class Transfer : std::uint8_t
    {
        Custom,
        Join,
        Meet,
        SaturatingAdd,
        Constant
    };

    struct Equation
    {
        stream::Address output;
        Domain          domain    = Domain::exact();
        CyclePolicy     cycle     = CyclePolicy::Reject;
        Transfer        transfer  = Transfer::Custom;
        std::uint64_t   parameter = 0;  // join/meet seed, add delta, constant
        std::uint64_t   operation = 0;  // caller-defined pure custom handler
        // Internal inputs MUST be Available: an internal Final barrier is not
        // an algebraic input. External inputs retain their requested readiness.
        std::vector<stream::Dependency> inputs;
    };

    struct Metrics
    {
        std::size_t   components = 0, cyclic_components = 0;
        std::uint64_t evaluations = 0, input_reads = 0, notifications = 0,
                      updates = 0;
    };

    struct Solution
    {
        std::vector<stream::Value> values;
        Metrics                    metrics;
    };

    class System final
    {
        struct Ref
        {
            Index index;
            bool  external;
        };

        Limits                          limits_;
        std::vector<Equation>           equations_;
        std::vector<stream::Address>    outputs_;
        std::vector<stream::Dependency> external_;
        std::vector<std::size_t>        input_offsets_;
        std::vector<Ref>                refs_;
        // Optional only during construction. No mutable plan state after
        // return.
        std::optional<Topology> topology_;

        [[nodiscard]] static stream::Value builtin(
            Equation const&                eq,
            std::span<stream::Value const> inputs
        )
        {
            auto       x = eq.parameter;
            auto const d = eq.domain;
            for (auto const& input : inputs)
            {
                auto const y = d.number(input);
                switch (eq.transfer)
                {
                    case Transfer::Join:
                        x = d.kind == DomainKind::Bitset ? x | y
                                                         : std::max(x, y);
                        break;
                    case Transfer::Meet:
                        x = d.kind == DomainKind::Bitset ? x & y
                                                         : std::min(x, y);
                        break;
                    case Transfer::SaturatingAdd:
                        x += std::min(y, d.bound - x);
                        break;
                    case Transfer::Constant:
                        break;
                    default:
                        throw std::logic_error("SCC: invalid builtin");
                }
            }
            return d.value(x);
        }

        void validate_equation(Equation const& e, Index index) const
        {
            if (!e.domain.valid() || e.cycle > CyclePolicy::LeastFixedPoint
                || e.transfer > Transfer::Constant || !e.output.node
                || !stream::streaming_detail::valid(e.output.field))
            {
                throw Error(
                    ErrorCode::InvalidEquation,
                    "SCC: invalid equation",
                    index
                );
            }
            if (e.inputs.size() > limits_.max_inputs_per_equation)
            {
                throw Error(ErrorCode::Budget, "SCC: input arity limit", index);
            }
            if (e.transfer != Transfer::Custom)
            {
                if (e.domain.kind == DomainKind::Exact
                    || (e.transfer == Transfer::SaturatingAdd
                        && e.domain.kind != DomainKind::BoundedUnsigned)
                    || (e.transfer == Transfer::Constant && !e.inputs.empty()))
                {
                    throw Error(
                        ErrorCode::InvalidEquation,
                        "SCC: invalid builtin/domain",
                        index
                    );
                }
                (void)e.domain.value(e.parameter);
            }
        }

      public:

        explicit System(
            std::vector<Equation> equations,
            Limits                limits = {},
            std::stop_token       stop   = {}
        )
            : limits_(limits)
            , equations_(std::move(equations))
        {
            detail::stopped(stop);
            auto const n = equations_.size();
            if (!detail::fits_index(n) || n > limits_.max_vertices)
            {
                throw Error(ErrorCode::Budget, "SCC: equation count limit");
            }
            if (!n)
            {
                throw Error(
                    ErrorCode::InvalidEquation,
                    "SCC: empty equation system"
                );
            }
            std::map<stream::Address, Index> owned, external_index;
            outputs_.reserve(n);
            std::size_t total = 0;
            for (Index i = 0; i < n; ++i)
            {
                detail::stopped(stop);
                auto const& eq = equations_[i];
                validate_equation(eq, i);
                if (eq.inputs.size() > limits_.max_edges - total)
                {
                    throw Error(
                        ErrorCode::Budget,
                        "SCC: dependency count limit",
                        i
                    );
                }
                total += eq.inputs.size();
                if (!owned.emplace(eq.output, i).second)
                {
                    throw Error(
                        ErrorCode::InvalidEquation,
                        "SCC: duplicate output",
                        i
                    );
                }
                outputs_.push_back(eq.output);
            }
            refs_.reserve(total);
            input_offsets_.reserve(n + 1);
            input_offsets_.push_back(0);
            std::vector<Arc> arcs;
            arcs.reserve(total);
            for (Index i = 0; i < n; ++i)
            {
                std::set<stream::Address> seen;
                for (auto dep : equations_[i].inputs)
                {
                    detail::stopped(stop);
                    if (!dep.address.node
                        || !stream::streaming_detail::valid(dep.address.field)
                        || dep.required > stream::Requirement::Final
                        || !seen.insert(dep.address).second)
                    {
                        throw Error(
                            ErrorCode::InvalidEquation,
                            "SCC: invalid/duplicate input",
                            i
                        );
                    }
                    if (auto it = owned.find(dep.address); it != owned.end())
                    {
                        if (dep.required != stream::Requirement::Available)
                        {
                            throw Error(
                                ErrorCode::InternalFinalBarrier,
                                "SCC: internal Final barrier",
                                i
                            );
                        }
                        refs_.push_back({it->second, false});
                        arcs.push_back({it->second, i});
                    }
                    else
                    {
                        auto  it_external = external_index.find(dep.address);
                        Index index;
                        if (it_external == external_index.end())
                        {
                            if (external_.size() >= limits_.max_external
                                || !detail::fits_index(external_.size() + 1))
                            {
                                throw Error(
                                    ErrorCode::Budget,
                                    "SCC: external input limit",
                                    i
                                );
                            }
                            index = static_cast<Index>(external_.size());
                            external_.push_back(dep);
                            external_index.emplace(dep.address, index);
                        }
                        else
                        {
                            index = it_external->second;
                            if (dep.required == stream::Requirement::Final)
                            {
                                external_[index].required = dep.required;
                            }
                        }
                        refs_.push_back({index, true});
                    }
                }
                input_offsets_.push_back(refs_.size());
            }
            topology_.emplace(n, arcs, limits_, stop);
            for (Index c = 0; c < topology_->components(); ++c)
            {
                detail::stopped(stop);
                if (!topology_->cyclic(c))
                {
                    continue;
                }
                for (auto v : topology_->members(c))
                {
                    auto const& e = equations_[v];
                    if (e.cycle != CyclePolicy::LeastFixedPoint
                        || e.domain.kind == DomainKind::Exact
                        || stream::streaming_detail::syntax(
                            e.output.field.facet
                        )
                        || e.output.field.facet == stream::Facet::ScopeClosed
                        || e.output.field.facet == stream::Facet::ExportsClosed)
                    {
                        throw Error(
                            ErrorCode::ForbiddenCycle,
                            "SCC: recursive equation requires a finite lattice "
                            "and explicit opt-in",
                            v,
                            c,
                            topology_->witness_from(v, stop)
                        );
                    }
                }
            }
        }

        System(System const&)            = delete;
        System& operator=(System const&) = delete;
        System(System&&)                 = delete;
        System& operator=(System&&)      = delete;

        [[nodiscard]] Topology const& topology() const& noexcept
        {
            return *topology_;
        }

        Topology const& topology() const&& = delete;

        [[nodiscard]] std::span<Equation const> equations() const& noexcept
        {
            return equations_;
        }

        std::span<Equation const> equations() const&& = delete;

        [[nodiscard]] std::span<stream::Address const> outputs() const& noexcept
        {
            return outputs_;
        }

        std::span<stream::Address const> outputs() const&& = delete;

        [[nodiscard]] std::span<stream::Dependency const>
        external() const& noexcept
        {
            return external_;
        }

        std::span<stream::Dependency const> external() const&& = delete;

        // External reads are in external() order. Every custom handler must be
        // pure, deterministic, terminating, and monotone on cyclic domains.
        // Runtime checks detect descending updates, not all possible violations
        // of monotonicity.
        template <class Handler>
        [[nodiscard]] Solution solve(
            std::span<stream::Read const> external_reads,
            Handler&&                     handler,
            std::stop_token               stop = {}
        ) const
        {
            detail::stopped(stop);
            if (external_reads.size() != external_.size())
            {
                throw Error(
                    ErrorCode::WorkMismatch,
                    "SCC: external input arity"
                );
            }
            std::size_t live_text = 0;
            for (std::size_t i = 0; i < external_.size(); ++i)
            {
                detail::stopped(stop);
                auto const& r = external_reads[i];
                if (r.address != external_[i].address || !r.version
                    || (r.state != stream::Readiness::Available
                        && r.state != stream::Readiness::Final)
                    || (external_[i].required == stream::Requirement::Final
                        && !r.final()))
                {
                    throw Error(
                        ErrorCode::WorkMismatch,
                        "SCC: external input identity/readiness"
                    );
                }
                if (r.value.text_bytes() > limits_.max_value_text
                    || r.value.text_bytes()
                           > limits_.max_live_value_text - live_text)
                {
                    throw Error(
                        ErrorCode::Budget,
                        "SCC: external value size limit"
                    );
                }
                if (auto t = r.value.get<stream::Value::Text>(); t && !*t)
                {
                    throw Error(
                        ErrorCode::DomainViolation,
                        "SCC: moved-from external text"
                    );
                }
                live_text += r.value.text_bytes();
            }
            Solution result;
            auto&    values = result.values;
            auto&    m      = result.metrics;
            values.resize(equations_.size());
            auto const& topo = *topology_;
            m.components     = topo.components();
            std::vector<stream::Value> inputs;
            std::vector<Index>         queue;
            std::vector<std::uint8_t>  queued(equations_.size(), 0);
            auto                       eval = [&](Index v)
            {
                detail::stopped(stop);
                detail::charge(m.evaluations, 1, limits_.max_evaluations);
                auto const& eq    = equations_[v];
                auto const  start = input_offsets_[v],
                            end =
                                input_offsets_[static_cast<std::size_t>(v) + 1];
                detail::charge(
                    m.input_reads,
                    end - start,
                    limits_.max_input_reads
                );
                inputs.clear();
                inputs.reserve(end - start);
                for (auto i = start; i < end; ++i)
                {
                    detail::stopped(stop);
                    auto ref = refs_[i];
                    inputs.push_back(
                        ref.external ? external_reads[ref.index].value
                                     : values[ref.index]
                    );
                }
                auto next = eq.transfer == Transfer::Custom
                                ? std::invoke(
                                      handler,
                                      eq,
                                      std::span<stream::Value const>{inputs}
                                  )
                                : builtin(eq, inputs);
                detail::stopped(stop);
                if (!eq.domain.accepts(next))
                {
                    throw Error(
                        ErrorCode::DomainViolation,
                        "SCC: equation result outside domain",
                        v,
                        topo.component_of(v)
                    );
                }
                if (next.text_bytes() > limits_.max_value_text)
                {
                    throw Error(
                        ErrorCode::Budget,
                        "SCC: output value size limit",
                        v,
                        topo.component_of(v)
                    );
                }
                return next;
            };
            auto replace = [&](Index v, stream::Value next)
            {
                auto const retained = live_text - values[v].text_bytes();
                if (next.text_bytes() > limits_.max_live_value_text - retained)
                {
                    throw Error(
                        ErrorCode::Budget,
                        "SCC: aggregate text size limit",
                        v,
                        topo.component_of(v)
                    );
                }
                live_text = retained + next.text_bytes();
                values[v] = std::move(next);
            };
            for (std::size_t remaining = topo.components(); remaining;
                 --remaining)
            {
                detail::stopped(stop);
                auto const c       = static_cast<Index>(remaining - 1);
                auto const members = topo.members(c);
                if (!topo.cyclic(c))
                {
                    auto v    = members.front();
                    auto next = eval(v);
                    detail::charge(m.updates, 1, limits_.max_updates);
                    replace(v, std::move(next));
                    continue;
                }
                ++m.cyclic_components;
                // Ring worklist; at most one pending entry per member. All
                // start at bottom. No global passes, no recursion, no growing
                // history.
                queue.assign(members.begin(), members.end());
                std::size_t head = 0, tail = 0, count = queue.size();
                for (auto v : members)
                {
                    detail::stopped(stop);
                    values[v] = equations_[v].domain.bottom();
                    queued[v] = 1;
                }
                while (count)
                {
                    detail::stopped(stop);
                    auto const v = queue[head];
                    head         = (head + 1) % queue.size();
                    --count;
                    queued[v]         = 0;
                    auto       next   = eval(v);
                    auto const domain = equations_[v].domain;
                    if (!domain.leq(values[v], next))
                    {
                        throw Error(
                            ErrorCode::NonMonotone,
                            "SCC: descending recursive update",
                            v,
                            c
                        );
                    }
                    if (domain.leq(next, values[v]))
                    {
                        continue;
                    }
                    detail::charge(m.updates, 1, limits_.max_updates);
                    replace(v, std::move(next));
                    for (auto w : topo.successors(v))
                    {
                        detail::stopped(stop);
                        detail::charge(
                            m.notifications,
                            1,
                            limits_.max_notifications
                        );
                        if (topo.component_of(w) == c && !queued[w])
                        {
                            queue[tail] = w;
                            tail        = (tail + 1) % queue.size();
                            ++count;
                            queued[w] = 1;
                        }
                    }
                }
            }
            detail::stopped(stop);
            return result;
        }

        [[nodiscard]] Solution solve(
            std::span<stream::Read const> external_reads = {},
            std::stop_token               stop           = {}
        ) const
        {
            return solve(
                external_reads,
                [](Equation const&,
                   std::span<stream::Value const>) -> stream::Value
                {
                    throw Error(
                        ErrorCode::InvalidEquation,
                        "SCC: custom transfer has no handler"
                    );
                },
                stop
            );
        }
    };

    // One graph task owns all outputs. Existing DAG cycle/ownership checks are
    // unchanged. The compiler registers a recursive equation region explicitly;
    // arbitrary previously registered tasks are not retroactively merged.
    class Registration final
    {
        std::shared_ptr<System const> plan_;
        stream::TaskId                task_;
        std::uint64_t                 operation_;

        Registration(
            std::shared_ptr<System const> p,
            stream::TaskId                t,
            std::uint64_t                 op
        ) noexcept
            : plan_(std::move(p))
            , task_(t)
            , operation_(op)
        {}

      public:

        Registration(Registration const&)            = default;
        Registration& operator=(Registration const&) = default;

        [[nodiscard]] static Registration bind(
            stream::CompilationGraph&     graph,
            std::shared_ptr<System const> plan,
            std::uint64_t                 operation
        )
        {
            if (!plan)
            {
                throw std::invalid_argument("SCC: null plan");
            }
            auto id =
                graph.subscribe(operation, plan->external(), plan->outputs());
            return Registration(std::move(plan), id, operation);
        }

        [[nodiscard]] stream::TaskId task() const noexcept
        {
            return task_;
        }

        [[nodiscard]] bool matches(stream::Work const& work) const noexcept
        {
            return work.lease.task == task_ && work.operation == operation_;
        }

        [[nodiscard]] System const& plan() const& noexcept
        {
            return *plan_;
        }

        System const& plan() const&& = delete;

        void verify(
            stream::CompilationGraph const& graph,
            stream::Work const&             work
        ) const
        {
            if (!matches(work) || graph.session() != task_.session
                || work.outputs.size() != plan_->outputs().size()
                || !work.lease.attempt)
            {
                throw Error(
                    ErrorCode::WorkMismatch,
                    "SCC: wrong graph task/work"
                );
            }
            for (std::size_t i = 0; i < work.outputs.size(); ++i)
            {
                if (work.outputs[i].address != plan_->outputs()[i])
                {
                    throw Error(
                        ErrorCode::WorkMismatch,
                        "SCC: work output order"
                    );
                }
            }
        }
    };

    struct RunResult
    {
        stream::Delivery delivery;
        Metrics          metrics;
        bool             interrupted = false;
    };

    // Cancellation of local solving releases the lease for retry;
    // graph.cancel() is the separate permanent cancellation API. Never poison a
    // newer attempt with a stale solver failure. bad_alloc also releases the
    // lease for retry.
    inline stream::Delivery FailCurrent(
        stream::CompilationGraph& graph,
        stream::Lease             lease
    )
    {
        try
        {
            return graph.fail_current(lease);
        }
        catch (...)
        {
            (void)graph.release(lease);
            throw;
        }
    }

    template <class Handler>
    [[nodiscard]] RunResult Run(
        stream::CompilationGraph& graph,
        Registration const&       registration,
        stream::Work const&       work,
        Handler&&                 handler,
        std::stop_token           stop = {}
    )
    {
        registration.verify(graph, work);
        try
        {
            detail::stopped(stop);
            auto [status, canonical] = graph.leased_work(work.lease);
            if (status != stream::Delivery::Applied)
            {
                return {status, {}, false};
            }
            auto solution = registration.plan().solve(
                canonical->inputs,
                std::forward<Handler>(handler),
                stop
            );
            detail::stopped(stop);
            status = graph.commit_values(work.lease, solution.values);
            return {status, solution.metrics, false};
        }
        catch (Error const& e)
        {
            if (e.code() == ErrorCode::Cancelled)
            {
                auto const released = graph.release(work.lease);
                return {
                    released ? stream::Delivery::Cancelled
                             : stream::Delivery::InvalidLease,
                    {},
                    true
                };
            }
            auto status = FailCurrent(graph, work.lease);
            if (status != stream::Delivery::Applied)
            {
                return {status, {}, false};
            }
            throw;
        }
        catch (std::bad_alloc const&)
        {
            (void)graph.release(work.lease);
            throw;
        }
        catch (...)
        {
            auto status = FailCurrent(graph, work.lease);
            if (status != stream::Delivery::Applied)
            {
                return {status, {}, false};
            }
            throw;
        }
    }

    [[nodiscard]] inline RunResult Run(
        stream::CompilationGraph& graph,
        Registration const&       registration,
        stream::Work const&       work,
        std::stop_token           stop = {}
    )
    {
        return Run(
            graph,
            registration,
            work,
            [](Equation const&, std::span<stream::Value const>) -> stream::Value
            {
                throw Error(
                    ErrorCode::InvalidEquation,
                    "SCC: custom transfer has no handler"
                );
            },
            stop
        );
    }
}  // namespace light::ast::scc
