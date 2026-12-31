/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Interpreter;

export namespace luna::skarn
{
    struct Observed
    {
        Word hits = 0;
        Word total = 0;
    };

    struct Predicted
    {
        Word mean = 0;
        Word variance = 0;
    };

    // Beta posterior, fixed point with denominator 65536. Bounds on
    // counters also bound the intermediate products for the variance.
    auto Posterior(Observed edge, unsigned prior, unsigned strength) noexcept -> Predicted
    {
        Predicted p{};
        if (prior > 65536 || strength > 65536 || edge.total > 0xffffffffull || edge.hits > edge.total)
            return p;
        Word n = strength + edge.total;
        if (!n) return p;
        p.mean = (edge.hits * 65536ull + static_cast<Word>(prior) * strength) / n;
        p.variance = p.mean * (65536 - p.mean) / (n + 1);
        return p;
    }

    auto Combine(Word hash, Word value) noexcept -> Word { return (hash ^ value) * 1099511628211ull; }

    // Structural identity for matching counters to the verified CFG.
    // Authentication of persisted records happens in the host.
    auto Identity(const Function& f) noexcept -> Word
    {
        Word h = Combine(14695981039346656037ull, f.inputs);
        if (f.result != Type::I64) h = Combine(h, static_cast<unsigned>(f.result));
        for (unsigned i = 0; i < f.name.size(); ++i) h = Combine(h, static_cast<unsigned>(f.name[i]));
        for (Index i = 0; i < f.count; ++i)
        {
            const auto& n = f.nodes[i];
            h = Combine(h, static_cast<unsigned>(n.op));
            h = Combine(h, static_cast<unsigned>(n.type));
            h = Combine(h, n.flags);
            h = Combine(h, f.info[i].immediate);
            h = Combine(h, f.info[i].secret);
            if (n.op == Op::Call)
            {
                auto name = f.sites[n.b].symbol;
                for (unsigned j = 0; j < name.size(); ++j) h = Combine(h, static_cast<unsigned>(name[j]));
            }
            for (unsigned k = 0; k < Arity(f, i); ++k) h = Combine(h, Operand(f, i, k));
        }
        for (Index i = 0; i < f.blocks; ++i)
        {
            const auto& b = f.cfg[i];
            h = Combine(h, b.first);
            h = Combine(h, b.params);
            h = Combine(h, b.end);
            h = Combine(h, static_cast<unsigned>(b.term));
            h = Combine(h, b.value);
            if (!b.tokens) h = Combine(h, none);
            for (Index j = 0; j < b.tokens; ++j) h = Combine(h, b.memory[j]);
            for (unsigned k = 0; k < Successors(b.term); ++k)
            {
                const auto& e = k ? b.no : b.yes;
                h = Combine(h, e.target);
                h = Combine(h, e.count);
                for (unsigned j = 0; j < e.count; ++j) h = Combine(h, e.args[j]);
            }
        }
        return h;
    }

    struct Profile
    {
        Word key = 0;
        unsigned blocks = 0;
        Observed edges[block_limit];

        // Each completed call enters once and returns once. Validate all
        // internal flow equations before accepting a frozen counter set.
        auto Consistent(const Function& f) const noexcept -> bool
        {
            if (!blocks || blocks > block_limit || blocks != f.blocks || key != Identity(f)) return false;
            Word incoming[block_limit]{};
            Word exits = 0;
            for (Index i = 0; i < blocks; ++i)
            {
                const auto& b = f.cfg[i];
                const auto& e = edges[i];
                if (e.total > 0xffffffffull || e.hits > e.total) return false;
                if (b.term == Term::Branch)
                {
                    incoming[b.yes.target] += e.hits;
                    incoming[b.no.target] += e.total - e.hits;
                }
                else if (b.term == Term::Jump)
                {
                    if (e.hits != e.total) return false;
                    incoming[b.yes.target] += e.total;
                }
                else if (b.term == Term::Return)
                {
                    if (e.hits) return false;
                    exits += e.total;
                }
                else if (e.total) return false;
            }
            if (!exits) return false;
            incoming[0] += exits;
            for (Index i = 0; i < blocks; ++i)
                if (incoming[i] != edges[i].total) return false;
            return true;
        }

        auto Capture(const Function& f, const Machine& m) noexcept -> bool
        {
            if (!f.blocks || f.blocks > block_limit || f.count > value_limit) return false;
            for (Index i = 0; i < f.blocks; ++i)
                if (m.taken[i] > m.visits[i] || m.visits[i] > 0xffffffffull) return false;
            key = Identity(f);
            blocks = f.blocks;
            for (Index i = 0; i < blocks; ++i)
            {
                edges[i].hits = m.taken[i];
                edges[i].total = m.visits[i];
            }
            return true;
        }

        auto Merge(const Profile& sample) noexcept -> bool
        {
            if (sample.key != key || sample.blocks != blocks || !blocks || blocks > block_limit) return false;
            for (Index i = 0; i < blocks; ++i)
            {
                const auto& a = edges[i];
                const auto& b = sample.edges[i];
                if (a.hits > a.total || b.hits > b.total || a.total > 0xffffffffull
                    || b.total > 0xffffffffull - a.total) return false;
            }
            for (Index i = 0; i < blocks; ++i)
            {
                edges[i].hits += sample.edges[i].hits;
                edges[i].total += sample.edges[i].total;
            }
            return true;
        }
    };

    struct Layout
    {
        bool matched = false;
        bool invert[block_limit];
        Predicted probability[block_limit];

        auto GetPlan(const Function& f, const Profile& profile, const Analysis& analysis, bool optimize) noexcept -> void
        {
            matched = optimize && profile.blocks == f.blocks && Identity(f) == profile.key;
            for (Index i = 0; i < f.blocks; ++i)
            {
                invert[i] = false;
                const auto& b = f.cfg[i];
                if (b.term != Term::Branch) continue;
                unsigned prior = 32768;
                if (analysis.dom[i] & Bit(b.yes.target)) prior = 57344;
                else if (analysis.dom[i] & Bit(b.no.target)) prior = 8192;
                Observed counts{};
                if (matched && profile.edges[i].hits <= profile.edges[i].total
                    && profile.edges[i].total <= 0xffffffffull) counts = profile.edges[i];
                probability[i] = Posterior(counts, prior, 4);
                invert[i] = optimize && probability[i].mean < 32768;
            }
        }
    };
}
