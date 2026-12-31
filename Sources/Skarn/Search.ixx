/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Fabric;

export namespace luna::skarn
{
    constexpr Index search_limit = 24;
    constexpr Index exact_limit = 10;
    constexpr Index beam_width = 8;

    struct Choice
    {
        Index mask;
        Index cost;
        Index previous;
        Index last;
    };

    // A state denotes an order ideal of the local dependency DAG. Future
    // costs depend only on that set, so prefixes with the same mask merge.
    struct Search
    {
        Index dependencies[search_limit];
        Index users[search_limit];
        Index priority[search_limit];
        Index answer[search_limit];
        Choice states[1 << exact_limit];
        Index size;
        Index budget;

        auto Step(Index mask, Index id, Index pos) const noexcept -> Index
        {
            unsigned live = 0;
            for (Index i = 0; i < size; ++i)
                if ((mask & (1u << i)) && (users[i] & ~mask)) ++live;
            return 8 * live * live + priority[id] * pos;
        }

        auto Exact() noexcept -> Index
        {
            Index end = 1u << size;
            states[0].cost = 0;
            for (Index i = 1; i < end; ++i) states[i].cost = none;
            for (Index mask = 0; mask + 1 < end; ++mask)
            {
                if (states[mask].cost == none) continue;
                Index pos = 0;
                for (Index x = mask; x; x &= x - 1) ++pos;
                for (Index i = 0; i < size; ++i)
                {
                    if ((mask & (1u << i)) || (dependencies[i] & ~mask)) continue;
                    if (!budget) return none;
                    --budget;
                    Index next = mask | (1u << i);
                    Index score = states[mask].cost + Step(next, i, pos);
                    if (score < states[next].cost) states[next] = Choice{next, score, mask, i};
                }
            }
            Index current = end - 1;
            if (states[current].cost == none) return none;
            for (Index j = size; j; --j)
            {
                answer[j - 1] = states[current].last;
                current = states[current].previous;
            }
            return states[end - 1].cost;
        }

        auto Beam() noexcept -> Index
        {
            states[0] = Choice{0, 0, 0, 0};
            Index count = 1;
            for (Index pos = 0; pos < size; ++pos)
            {
                Index base = (pos + 1) * beam_width;
                Index kept = 0;
                for (Index j = 0; j < count; ++j)
                {
                    Index parent = pos * beam_width + j;
                    Index mask = states[parent].mask;
                    for (Index i = 0; i < size; ++i)
                    {
                        if ((mask & (1u << i)) || (dependencies[i] & ~mask)) continue;
                        if (!budget) return none;
                        --budget;
                        Index next = mask | (1u << i);
                        Index score = states[parent].cost + Step(next, i, pos);
                        Index slot = kept;
                        for (Index k = 0; k < kept; ++k)
                            if (states[base + k].mask == next) slot = k;
                        if (slot < kept && states[base + slot].cost <= score) continue;
                        if (slot == beam_width)
                        {
                            --slot;
                            if (states[base + slot].cost <= score) continue;
                        }
                        else if (slot == kept) ++kept;
                        while (slot && states[base + slot - 1].cost > score)
                        {
                            states[base + slot] = states[base + slot - 1];
                            --slot;
                        }
                        states[base + slot] = Choice{next, score, parent, i};
                    }
                }
                if (!kept) return none;
                count = kept;
            }
            Index current = size * beam_width;
            for (Index j = size; j; --j)
            {
                answer[j - 1] = states[current].last;
                current = states[current].previous;
            }
            return states[size * beam_width].cost;
        }

        auto Solve() noexcept -> Index
        {
            if (!size || size > search_limit) return none;
            return size <= exact_limit ? Exact() : Beam();
        }
    };
}
