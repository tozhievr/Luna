/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Mir;

export namespace luna::skarn
{
    struct Features
    {
        unsigned count[4];
    };

    struct Snapshot
    {
        int weight[4]{};
        Word samples = 0;

        auto CorrectionQ8(const Features& x) const noexcept -> std::int64_t
        {
            // Frozen Q8 parameters. No floating point in the compilation path.
            std::int64_t correction = 0;
            for (unsigned i = 0; i < 4; ++i)
            {
                if (weight[i] < -4096 || weight[i] > 4096) return 0;
                correction += static_cast<std::int64_t>(weight[i]) * x.count[i];
            }
            return correction;
        }

        auto Predict(const Features& x, Word base = 0) const noexcept -> Predicted
        {
            auto correction = CorrectionQ8(x);
            Predicted result{};
            Word magnitude = static_cast<Word>(correction < 0 ? -correction : correction) / 256;
            if (correction >= 0) result.mean = base + magnitude;
            else result.mean = magnitude < base ? base - magnitude : 0ull;
            result.variance = samples ? magnitude / samples : 0ull;
            return result;
        }
    };

    struct CostModel
    {
        unsigned ready[value_limit];

        auto Measure(const Function& f, const Selected& m, const Allocated& a,
                     const Layout& layout, const Profile& profile, const Snapshot& snapshot) noexcept -> Word
        {
            Word cost = 8ull * a.slots;
            for (Index i = 0; i < f.inputs; ++i) ready[i] = 0;
            for (Index k = 0; k < f.blocks; ++k)
            {
                const auto& b = f.cfg[k];
                Features x{};
                Pressure ports{};
                unsigned critical = 0;
                for (Index pos = b.first; pos < b.end; ++pos)
                {
                    Index i = m.order.ids[pos];
                    ready[i] = 0;
                    const auto& op = m.ops[i];
                    if (op.code == Code::Skip || Rematerialized(a.locations[i])) continue;
                    ++x.count[0];
                    if (op.code == Code::Call)
                    {
                        for (Index mask = a.frames.masks[f.nodes[i].b]; mask; mask &= mask - 1)
                        {
                            ++x.count[1];
                            ++x.count[2];
                        }
                    }
                    unsigned start = 0;
                    for (unsigned j = 0; j < 2; ++j)
                    {
                        Index id = op.a;
                        if (j) id = op.b;
                        if (id == none) continue;
                        unsigned latency = 0;
                        if (id >= b.first) latency = ready[id];
                        if (Rematerialized(a.locations[id]))
                        {
                            ++x.count[0];
                            latency = 1;
                        }
                        else if (a.locations[id] >= registers)
                        {
                            ++x.count[1];
                            latency += 4;
                        }
                        if (latency > start) start = latency;
                    }
                    if (a.locations[i] != none && a.locations[i] >= registers) ++x.count[2];
                    unsigned cycles = m.tune.Latency(op.code);
                    if (m.tune.cpu) ports.Add(m.tune.Get(m.tune.GetForm(op.code)));
                    if (cycles > 1) ++x.count[3];
                    ready[i] = start + cycles;
                    if (ready[i] > critical) critical = ready[i];
                }
                unsigned pressure = (x.count[1] + 1) / 2 + x.count[2];
                unsigned frontend = (x.count[0] + x.count[1] + x.count[2] + 3) / 4;
                if (critical < ports.peak) critical = ports.peak;
                if (critical < (ports.work + 3) / 4) critical = (ports.work + 3) / 4;
                if (critical < pressure) critical = pressure;
                if (critical < frontend) critical = frontend;
                Word visits = 1;
                if (layout.matched && profile.edges[k].total < 0xffffffffull)
                    visits += profile.edges[k].total;
                auto predicted = snapshot.Predict(x, critical);
                cost += visits * (predicted.mean + predicted.variance) + pressure;
            }
            return cost;
        }
    };

    struct Strategy
    {
        CostModel model;
        Allocated candidate;
        Snapshot snapshot;
        Word baseline;
        Word alternative;
        bool evicted;
        // 0 evaluates verified candidates, 1 and 2 replay a prior decision.
        unsigned replay = 0;
        unsigned decision = 0;

        auto Choose(const Function& f, const Selected& m, const Layout& layout, const Profile& profile,
                    Tier tier, Allocated& allocation) noexcept -> Error
        {
            allocation.Allocate(f, m, tier, profile, layout.matched);
            if (!allocation.Verify(f, m)) return Error::InvalidMachine;
            baseline = 0;
            alternative = 0;
            evicted = false;
            decision = 0;
            if (replay > 2) return Error::InvalidMachine;
            if (tier < Tier::T2 || !allocation.spills || (tier == Tier::T2 && !layout.matched)) return replay ? Error::InvalidMachine : Error::Ok;
            candidate.Allocate(f, m, tier, profile, layout.matched, true);
            if (!candidate.Verify(f, m)) return Error::InvalidMachine;
            if (!replay)
            {
                baseline = model.Measure(f, m, allocation, layout, profile, snapshot);
                alternative = model.Measure(f, m, candidate, layout, profile, snapshot);
            }
            decision = replay ? replay : alternative < baseline ? 2u : 1u;
            if (decision == 2)
            {
                allocation.frames.width = candidate.frames.width;
                for (Index i = 0; i < f.calls; ++i) allocation.frames.masks[i] = candidate.frames.masks[i];
                allocation.loop_registers = candidate.loop_registers;
                allocation.remats = candidate.remats;
                allocation.slots = candidate.slots;
                allocation.spills = candidate.spills;
                for (Index i = 0; i < f.count; ++i) allocation.locations[i] = candidate.locations[i];
                evicted = true;
            }
            return Error::Ok;
        }
    };
}
