// Bounded CFG liveness and interference coloring. Conservative identity
// fallback.
export module light.sema.coloring;
import std;

export namespace light::sema::coloring
{
    inline constexpr auto none = std::numeric_limits<std::uint32_t>::max();

    struct Flow
    {
        std::vector<std::uint32_t> uses;
        std::uint32_t              def = none, first = none, second = none;
        std::uint8_t               suspend = 0;
    };  // 1: before, 2: after definition

    struct Limits
    {
        std::size_t   words = 2'000'000;
        std::uint64_t work  = 20'000'000;
    };

    struct Plan
    {
        std::vector<std::uint32_t> colors;
        std::uint32_t              physical = 0;
        bool                       analyzed = false;

        [[nodiscard]] std::uint32_t physical_of(std::uint32_t logical) const
        {
            return analyzed ? colors.at(logical) : logical;
        }

        std::map<std::uint32_t, std::vector<std::uint32_t>> saved;
    };

    inline Plan identity(std::uint32_t n)
    {
        Plan p;
        p.physical = n;
        return p;
    }

    inline Plan color(
        std::uint32_t         n,
        std::uint32_t         pinned,
        std::span<Flow const> flow,
        Limits                lim = {}
    )
    {
        if (!n || pinned > n || flow.empty() || flow.size() >= none)
        {
            throw std::invalid_argument("invalid coloring graph");
        }
        auto fallback = [&]
        {
            return identity(n);
        };
        auto w = (std::size_t(n) + 63) / 64;
        auto m = flow.size();
        if (w > lim.words || m > lim.words / w || n > lim.words / w
            || m * w > lim.words - n * w)
        {
            return fallback();
        }
        std::uint64_t fuel  = lim.work;
        auto          spend = [&](std::uint64_t v)
        {
            if (v > fuel)
            {
                return false;
            }
            fuel -= v;
            return true;
        };
        std::vector<std::vector<std::uint32_t>> pred(m);
        for (std::uint32_t i = 0; i < m; ++i)
        {
            auto& f = flow[i];
            if (f.def != none && f.def >= n)
            {
                throw std::invalid_argument("invalid coloring definition");
            }
            if (f.suspend > 2)
            {
                throw std::invalid_argument("invalid suspension");
            }
            if (!spend(f.uses.size() + 1))
            {
                return fallback();
            }
            for (auto r : f.uses)
            {
                if (r >= n)
                {
                    throw std::invalid_argument("invalid coloring use");
                }
            }
            for (auto s : {f.first, f.second})
            {
                if (s != none)
                {
                    if (s >= m)
                    {
                        throw std::invalid_argument(
                            "invalid coloring successor"
                        );
                    }
                    pred[s].push_back(i);
                }
            }
        }
        std::vector<std::uint64_t> in(m * w), adj(std::size_t(n) * w), tmp(w);
        auto                       row = [&](auto& v, std::size_t i)
        {
            return std::span<std::uint64_t>(v).subspan(i * w, w);
        };
        auto set = [](auto a, std::uint32_t r)
        {
            a[r / 64] |= std::uint64_t{1} << (r % 64);
        };
        auto clear = [](auto a, std::uint32_t r)
        {
            a[r / 64] &= ~(std::uint64_t{1} << (r % 64));
        };
        auto out = [&](Flow const& f)
        {
            std::ranges::fill(tmp, 0);
            for (auto s : {f.first, f.second})
            {
                if (s != none)
                {
                    auto r = row(in, s);
                    for (std::size_t j = 0; j < w; ++j)
                    {
                        tmp[j] |= r[j];
                    }
                }
            }
        };
        std::deque<std::uint32_t> q;
        std::vector<bool>         queued(m, true);
        for (std::size_t i = m; i; --i)
        {
            q.push_back(std::uint32_t(i - 1));
        }
        while (!q.empty())
        {
            auto i = q.front();
            q.pop_front();
            queued[i] = false;
            auto& f   = flow[i];
            if (!spend(4 * w + f.uses.size() + pred[i].size() + 1))
            {
                return fallback();
            }
            out(f);
            if (f.def != none)
            {
                clear(std::span(tmp), f.def);
            }
            for (auto r : f.uses)
            {
                set(std::span(tmp), r);
            }
            auto r = row(in, i);
            if (std::ranges::equal(r, tmp))
            {
                continue;
            }
            std::ranges::copy(tmp, r.begin());
            for (auto p : pred[i])
            {
                if (!queued[p])
                {
                    queued[p] = true;
                    q.push_back(p);
                }
            }
        }
        auto each = [&](auto bits, auto fn)
        {
            for (std::size_t j = 0; j < w; ++j)
            {
                auto b = bits[j];
                while (b)
                {
                    auto r = std::uint32_t(j * 64 + std::countr_zero(b));
                    if (!spend(1) || !fn(r))
                    {
                        return false;
                    }
                    b &= b - 1;
                }
            }
            return true;
        };
        auto edge = [&](std::uint32_t a, std::uint32_t b)
        {
            if (a != b)
            {
                set(row(adj, a), b);
                set(row(adj, b), a);
            }
            return true;
        };
        // Values live before entry include uninitialized values. They must not
        // share storage even on malformed bytecode paths.
        auto entry = row(in, 0);
        if (!each(
                entry,
                [&](auto a)
                {
                    return each(
                        entry,
                        [&](auto b)
                        {
                            return edge(a, b);
                        }
                    );
                }
            ))
        {
            return fallback();
        }
        for (std::size_t i = 0; i < m; ++i)
        {
            auto& f = flow[i];
            if (!spend(4 * w + 1))
            {
                return fallback();
            }
            out(f);
            if (f.def != none
                && !each(
                    std::span(tmp),
                    [&](auto r)
                    {
                        return edge(f.def, r);
                    }
                ))
            {
                return fallback();
            }
        }
        Plan p     = identity(n);
        p.physical = pinned;
        std::vector<std::uint32_t> assigned(n, none), marks(n, none);
        for (std::uint32_t i = 0; i < pinned; ++i)
        {
            assigned[i] = i;
        }
        // Prefix reserved for ABI parameters and contiguous operand windows.
        for (std::uint32_t i = pinned; i < n; ++i)
        {
            if (!spend(w + 1))
            {
                return fallback();
            }
            if (!each(
                    row(adj, i),
                    [&](auto r)
                    {
                        if (assigned[r] != none)
                        {
                            marks[assigned[r]] = i;
                        }
                        return true;
                    }
                ))
            {
                return fallback();
            }
            auto c = pinned;
            while (c < p.physical && marks[c] == i)
            {
                if (!spend(1))
                {
                    return fallback();
                }
                ++c;
            }
            assigned[i] = c;
            if (c == p.physical)
            {
                ++p.physical;
            }
        }
        p.colors   = std::move(assigned);
        p.physical = std::max(1u, p.physical);
        p.analyzed = true;
        for (std::uint32_t i = 0; i < m; ++i)
        {
            if (flow[i].suspend)
            {
                if (!spend(4 * w + 1))
                {
                    return fallback();
                }
                if (flow[i].suspend == 1)
                {
                    std::ranges::copy(row(in, i), tmp.begin());
                }
                else
                {
                    out(flow[i]);
                    if (flow[i].def != none)
                    {
                        clear(std::span(tmp), flow[i].def);
                    }
                }
                auto& v = p.saved[i];
                if (!each(
                        std::span(tmp),
                        [&](auto r)
                        {
                            v.push_back(p.colors[r]);
                            return true;
                        }
                    ))
                {
                    return fallback();
                }
                std::ranges::sort(v);
                v.erase(std::unique(v.begin(), v.end()), v.end());
            }
        }
        return p;
    }
}  // namespace light::sema::coloring
