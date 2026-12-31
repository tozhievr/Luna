/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Parser.Forest;

export namespace luna::parse
{
    enum class Evidence : unsigned { Unknown, Proven, Refuted, Conflict };
    enum class Resolution : unsigned { Unique, Pending, Ambiguous, Rejected, Conflict, Limit, Invalid };

    auto Both(Evidence a, Evidence b) noexcept -> Evidence
    {
        unsigned x = static_cast<unsigned>(a);
        unsigned y = static_cast<unsigned>(b);
        return static_cast<Evidence>((x & y & 1u) | ((x | y) & 2u));
    }

    auto Either(Evidence a, Evidence b) noexcept -> Evidence
    {
        unsigned x = static_cast<unsigned>(a);
        unsigned y = static_cast<unsigned>(b);
        return static_cast<Evidence>(((x | y) & 1u) | (x & y & 2u));
    }

    struct Selection
    {
        Index node = none;
        Index edge = none;
    };

    struct Decision
    {
        Resolution state = Resolution::Invalid;
        Index node = none;
        slice<const Index> choices;
    };

    struct KeepAmbiguous
    {
        template <class Engine, class Facts>
        auto Choose(const Forest&, Index, const Engine&, Facts&) const noexcept -> Index
        {
            return none;
        }
    };

    // Indexed by state. The arrays belong to the consumer, so the same
    // forest can be resolved against distinct semantic snapshots.
    struct Solver
    {
        slice<Index> choice;
        slice<Index> work;
        slice<unsigned> values;
        slice<const Selection> selections;

        template <class C, class W, class V>
        auto Bind(C& selected, W& queue, V& evidence) noexcept -> void
        {
            choice.bind(selected);
            work.bind(queue);
            values.bind(evidence);
        }

        template <class Facts>
        auto Evaluate(const Forest& forest, Index node, Index edge, Facts& facts) const noexcept -> Evidence
        {
            const auto& alt = forest.alternatives[edge];
            Evidence result = Evidence::Proven;
            if (alt.left != none) result = Both(result, static_cast<Evidence>(values[alt.left] & 3u));
            if (alt.right != none) result = Both(result, static_cast<Evidence>(values[alt.right] & 3u));
            if (alt.GetPredicate() != Predicate::None && forest.states[node].Next() == none)
                result = Both(result, facts(alt.GetPredicate(), forest.GetRange(node)));
            return result;
        }

        auto Enqueue(Index id, Index& size) noexcept -> void
        {
            if (id == none || (values[id] & 4u)) return;
            values[id] |= 4u;
            work[size++] = id;
        }

        // Least fixed point in the four-valued information order. No
        // recursive C++ calls, including for cyclic nullable productions.
        template <class Facts>
        auto Resolve(const Forest& forest, Facts& facts, std::uint64_t budget = 8000000) noexcept -> Decision
        {
            KeepAmbiguous policy{};
            return ResolveWith(forest, facts, policy, budget);
        }

        template <class Facts, class Policy>
        auto ResolveWith(const Forest& forest, Facts& facts, Policy& policy,
                         std::uint64_t budget = 8000000) noexcept -> Decision
        {
            Decision out{};
            if (forest.root == none) return out;
            auto n = forest.states.size();
            out.state = Resolution::Limit;
            if (choice.size() < n || work.size() < n || values.size() < n) return out;
            for (Index i = 0; i < n; ++i)
            {
                values[i] = 0;
                choice[i] = none;
            }
            for (Index j = 0; j < selections.size(); ++j)
            {
                const auto& pick = selections[j];
                if (pick.node >= n || pick.edge == none || choice[pick.node] != none) return Decision{};
                Index e = forest.states[pick.node].first;
                while (e != none && e != pick.edge)
                {
                    if (!budget) return out;
                    --budget;
                    e = forest.alternatives[e].next;
                }
                if (e == none) return Decision{};
                choice[pick.node] = e;
            }
            Index count = 0;
            Enqueue(forest.root, count);
            for (Index i = 0; i < count; ++i)
            {
                for (Index e = forest.states[work[i]].first; e != none; e = forest.alternatives[e].next)
                {
                    if (!budget) return out;
                    --budget;
                    Index pick = choice[work[i]];
                    if (pick != none && pick != e) continue;
                    Enqueue(forest.alternatives[e].left, count);
                    Enqueue(forest.alternatives[e].right, count);
                }
            }
            bool changed = true;
            while (changed)
            {
                changed = false;
                for (Index j = count; j; --j)
                {
                    Index i = work[j - 1];
                    Evidence v = Evidence::Refuted;
                    for (Index e = forest.states[i].first; e != none; e = forest.alternatives[e].next)
                    {
                        if (!budget) return out;
                        --budget;
                        if (choice[i] != none && choice[i] != e) continue;
                        v = Either(v, Evaluate(forest, i, e, facts));
                    }
                    if ((values[i] & 3u) != static_cast<unsigned>(v))
                    {
                        values[i] = 4u | static_cast<unsigned>(v);
                        changed = true;
                    }
                }
            }
            for (Index i = 0; i < count; ++i) values[work[i]] &= 3u;
            count = 0;
            Enqueue(forest.root, count);
            out.state = Resolution::Unique;
            for (Index j = 0; j < count; ++j)
            {
                Index i = work[j];
                Index pick = choice[i];
                Index viable = 0;
                bool pending = false;
                for (Index e = forest.states[i].first; e != none; e = forest.alternatives[e].next)
                {
                    if (pick != none && pick != e) continue;
                    Evidence v = Evaluate(forest, i, e, facts);
                    if (v == Evidence::Conflict)
                    {
                        out.node = i;
                        out.state = Resolution::Conflict;
                        return out;
                    }
                    if (v == Evidence::Refuted) continue;
                    ++viable;
                    choice[i] = e;
                    if (v == Evidence::Unknown) pending = true;
                }
                if (!viable)
                {
                    out.node = i;
                    out.state = Resolution::Rejected;
                    return out;
                }
                if (viable > 1)
                {
                    // A proven branch preserves the fixed point. Follow its
                    // children immediately, without solving the forest again.
                    Index selected = policy.Choose(forest, i, *this, facts);
                    if (selected != none)
                    {
                        Index edge = forest.states[i].first;
                        while (edge != none && edge != selected) edge = forest.alternatives[edge].next;
                        if (edge == none) return Decision{};
                    }
                    if (selected == none || Evaluate(forest, i, selected, facts) != Evidence::Proven)
                    {
                        out.node = i;
                        out.state = Resolution::Ambiguous;
                        continue;
                    }
                    choice[i] = selected;
                    pending = false;
                }
                if (pending && out.state == Resolution::Unique)
                {
                    out.node = i;
                    out.state = Resolution::Pending;
                }
                Enqueue(forest.alternatives[choice[i]].left, count);
                Enqueue(forest.alternatives[choice[i]].right, count);
            }
            if (out.state != Resolution::Ambiguous)
                for (Index j = 0; j < selections.size(); ++j)
                    if (!(values[selections[j].node] & 4u)) return Decision{};
            if (out.state == Resolution::Unique) out.choices.prefix(choice, n);
            return out;
        }
    };
}
