// Syntax-only evidence equations. No name lookup or type checking takes place
// here.
export module light.parser.conditions;
import std;
export import light.parser.cfg;
import light.ast.scc;

export namespace light::parser::generalized
{
    using Index                 = std::uint32_t;
    inline constexpr Index none = std::numeric_limits<Index>::max();
    enum class Evidence : std::uint8_t
    {
        Unknown  = 0,
        Proven   = 1,
        Refuted  = 2,
        Conflict = 3
    };

    constexpr bool proof(Evidence e) noexcept
    {
        return (static_cast<unsigned>(e) & 1u) != 0;
    }

    constexpr bool refutation(Evidence e) noexcept
    {
        return (static_cast<unsigned>(e) & 2u) != 0;
    }

    constexpr Evidence evidence(bool p, bool r) noexcept
    {
        return static_cast<Evidence>(
            static_cast<unsigned>(p) | (static_cast<unsigned>(r) << 1)
        );
    }

    constexpr Evidence negate(Evidence e) noexcept
    {
        return evidence(refutation(e), proof(e));
    }

    constexpr Evidence all(Evidence a, Evidence b) noexcept
    {
        return evidence(proof(a) && proof(b), refutation(a) || refutation(b));
    }

    constexpr Evidence any(Evidence a, Evidence b) noexcept
    {
        return evidence(proof(a) || proof(b), refutation(a) && refutation(b));
    }

    struct SignedCondition
    {
        Index       id;
        bool        negative = false;
        friend auto operator<=>(
            SignedCondition const&,
            SignedCondition const&
        ) = default;
    };
    enum class Formula : std::uint8_t
    {
        Input,
        All,
        Any
    };

    struct EvidenceLimits
    {
        std::size_t   variables = 400'000, edges = 1'600'000, arity = 65'536;
        std::uint64_t evaluations = 8'000'000, reads = 64'000'000;
    };

    struct EvidenceResult
    {
        std::vector<Evidence> values;
        std::size_t           components = 0, cyclic_components = 0;
        std::uint64_t         evaluations = 0, input_reads = 0;
    };

    // A variable has a positive and a negative evidence rail. Both rails start
    // at bottom, and negative references swap rails, rather than applying a
    // non-monotone Boolean NOT. An ungrounded cycle proves nothing.
    class EvidenceNetwork final
    {
        struct Equation
        {
            Formula                      form  = Formula::Input;
            Evidence                     input = Evidence::Unknown;
            // A packed rule has at most two children and one predicate.
            // Keep those edges inline. Wider disjunctions own their storage.
            using Small = std::array<SignedCondition, 3>;
            std::uint8_t count{};
            std::variant<Small, std::vector<SignedCondition>> inputs{Small{}};

            std::span<SignedCondition const> deps() const noexcept
            {
                if (auto small = std::get_if<Small>(&inputs))
                    return std::span(*small).first(count);
                return std::get<std::vector<SignedCondition>>(inputs);
            }
        };

        EvidenceLimits        limits_;
        std::vector<Equation> equations_;
        std::size_t           edges_ = 0;

        void valid(Index i) const
        {
            if (i >= equations_.size())
            {
                throw std::out_of_range("Light syntax condition ID");
            }
        }

        static void stop(std::stop_token const& s)
        {
            if (s.stop_requested())
            {
                throw std::runtime_error(
                    "Light syntax condition solve cancelled"
                );
            }
        }

      public:

        // Roll back an append that did not modify pre-existing equations.
        void rollback_append(std::size_t n) noexcept
        {
            while (equations_.size() > n)
            {
                edges_ -= equations_.back().deps().size();
                equations_.pop_back();
            }
        }

        explicit EvidenceNetwork(EvidenceLimits l = {})
            : limits_(l)
        {
            if (!l.variables || l.variables >= none || !l.edges || !l.arity
                || !l.evaluations || !l.reads)
            {
                throw std::invalid_argument("invalid evidence limits");
            }
        }

        [[nodiscard]] Index variable(Evidence e = Evidence::Unknown)
        {
            if (e > Evidence::Conflict)
            {
                throw std::invalid_argument("invalid evidence");
            }
            if (equations_.size() >= limits_.variables)
            {
                throw std::length_error("condition variable budget");
            }
            auto id = static_cast<Index>(equations_.size());
            equations_.emplace_back().input = e;
            return id;
        }

        void set(Index i, Evidence e)
        {
            valid(i);
            if (e > Evidence::Conflict || equations_[i].form != Formula::Input)
            {
                throw std::invalid_argument("condition is not an input");
            }
            equations_[i].input = e;
        }

        void define(Index i, Formula f, std::span<SignedCondition const> deps)
        {
            valid(i);
            if (f != Formula::All && f != Formula::Any)
            {
                throw std::invalid_argument("invalid condition formula");
            }
            if (deps.size() > limits_.arity
                || deps.size()
                       > limits_.edges - (edges_ - equations_[i].deps().size()))
            {
                throw std::length_error("condition edge budget");
            }
            for (auto d : deps)
            {
                valid(d.id);
            }
            Equation replacement;
            replacement.form = f;
            if (deps.size() <= std::tuple_size_v<Equation::Small>)
            {
                auto& small = std::get<Equation::Small>(replacement.inputs);
                auto end = std::copy(deps.begin(), deps.end(), small.begin());
                std::sort(small.begin(), end);
                replacement.count = static_cast<std::uint8_t>(
                    std::unique(small.begin(), end) - small.begin()
                );
            }
            else
            {
                std::vector<SignedCondition> owned(deps.begin(), deps.end());
                std::ranges::sort(owned);
                owned.erase(std::unique(owned.begin(), owned.end()), owned.end());
                replacement.inputs = std::move(owned);
            }
            edges_ = edges_ - equations_[i].deps().size() + replacement.deps().size();
            equations_[i] = std::move(replacement);
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return equations_.size();
        }

        void reserve(std::size_t variables)
        {
            if (variables > limits_.variables)
                throw std::length_error("condition variable budget");
            equations_.reserve(variables);
        }

      private:

        // Most parse forests are DAGs. Produce a dependency-first order with
        // an explicit stack. A back edge discards only the order, before any
        // evidence is evaluated or any read/evaluation budget is consumed.
        bool dependency_order(std::vector<Index>& order, std::stop_token cancel) const
        {
            enum class Mark : std::uint8_t { New, Active, Done };
            struct Frame
            {
                Index vertex;
                std::size_t next{};
            };
            std::vector<Mark> marks(size());
            std::vector<Frame> stack;
            order.reserve(size());
            for (Index i = 0; i < size(); ++i)
            {
                if (marks[i] != Mark::New) continue;
                marks[i] = Mark::Active;
                stack.push_back({i});
                while (!stack.empty())
                {
                    stop(cancel);
                    auto& frame = stack.back();
                    auto deps = equations_[frame.vertex].deps();
                    if (frame.next == deps.size())
                    {
                        marks[frame.vertex] = Mark::Done;
                        order.push_back(frame.vertex);
                        stack.pop_back();
                        continue;
                    }
                    auto child = deps[frame.next++].id;
                    if (child >= size()) return false;
                    if (marks[child] == Mark::Active) return false;
                    if (marks[child] == Mark::Done) continue;
                    marks[child] = Mark::Active;
                    stack.push_back({child});
                }
            }
            return true;
        }

      public:

        // Automatic SCC compilation. Iterate components in dependency order;
        // only changed prerequisites notify an equation in the same SCC.
        [[nodiscard]] EvidenceResult solve(
            std::stop_token cancellation = {}
        ) const
        {
            namespace sc = ast::scc;
            stop(cancellation);
            auto const           n = equations_.size();
            EvidenceResult out;
            out.values.resize(n);
            auto tick = [&](std::uint64_t& used, std::uint64_t max)
            {
                if (used >= max)
                {
                    throw std::length_error("condition solve work budget");
                }
                ++used;
            };
            auto evaluate = [&](Index v)
            {
                tick(out.evaluations, limits_.evaluations);
                auto const& e    = equations_[v];
                Evidence    next = e.input;
                if (e.form != Formula::Input)
                {
                    next = e.form == Formula::All ? Evidence::Proven
                                                  : Evidence::Refuted;
                    for (auto d : e.deps())
                    {
                        tick(out.input_reads, limits_.reads);
                        auto x = out.values[d.id];
                        if (d.negative)
                        {
                            x = negate(x);
                        }
                        next = e.form == Formula::All ? all(next, x)
                                                      : any(next, x);
                    }
                }
                return next;
            };
            {
                std::vector<Index> order;
                if (dependency_order(order, cancellation))
                {
                    out.components = n;
                    for (auto v : order)
                    {
                        stop(cancellation);
                        out.values[v] = evaluate(v);
                    }
                    return out;
                }
            }
            std::vector<sc::Arc> arcs;
            arcs.reserve(edges_);
            for (Index i = 0; i < n; ++i)
            {
                stop(cancellation);
                for (auto d : equations_[i].deps())
                {
                    arcs.push_back({d.id, i});
                }
            }
            sc::Limits tl;
            tl.max_vertices = limits_.variables;
            tl.max_edges    = limits_.edges;
            sc::Topology   topology(n, arcs, tl, cancellation);
            out.components = topology.components();
            std::vector<std::uint8_t> queued(n);
            std::deque<Index>         work;
            for (std::size_t c = topology.components(); c > 0;)
            {
                --c;
                stop(cancellation);
                auto ci = static_cast<Index>(c);
                if (topology.cyclic(ci))
                {
                    ++out.cyclic_components;
                }
                for (auto v : topology.members(ci))
                {
                    work.push_back(v);
                    queued[v] = 1;
                }
                while (!work.empty())
                {
                    stop(cancellation);
                    auto v = work.front();
                    work.pop_front();
                    queued[v] = 0;
                    auto next = evaluate(v);
                    auto const old = out.values[v];
                    if ((static_cast<unsigned>(old)
                         & static_cast<unsigned>(next))
                        != static_cast<unsigned>(old))
                    {
                        throw std::logic_error(
                            "non-monotone evidence equation"
                        );
                    }
                    if (old == next)
                    {
                        continue;
                    }
                    out.values[v] = next;
                    for (auto w : topology.successors(v))
                    {
                        if (topology.component_of(w) == ci && !queued[w])
                        {
                            work.push_back(w);
                            queued[w] = 1;
                        }
                    }
                }
            }
            return out;
        }
    };
}  // namespace light::parser::generalized
