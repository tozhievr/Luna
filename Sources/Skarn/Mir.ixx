/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Color;

export namespace luna::skarn
{
    struct Selected
    {
        Instruction ops[value_limit];
        Liveness flow;
        Order order;
        Tuning tune;
        Word headers;
        // Locations of last uses are doubled to distinguish reads from writes.
        Index last[value_limit];
        bool global[value_limit];

        auto Use(const Function& f, Index id, Index block, Index position) noexcept -> void
        {
            if (f.info[id].block != block) global[id] = true;
            if (last[id] < position) last[id] = position;
        }

        auto Lower(const Function& f, const Version& v, Tier tier, const AbiPlan& abi, Scheduler& scheduler, const Analysis& analysis) noexcept -> Error
        {
            for (Index i = 0; i < f.count; ++i)
            {
                auto& m = ops[i];
                m.code = Code::Skip;
                m.a = none;
                m.b = none;
                m.immediate = v.bits[i];

                const auto& n = f.nodes[i];
                global[i] = n.op == Op::Param;
                if (global[i] || !v.live[i] || n.op == Op::CallMemory) continue;
                m.code = v.known[i] ? Code::Mov : Select(n.op);
                if (m.code == Code::Skip) return Error::Unsupported;
                if (m.code == Code::Frame || m.code == Code::Mov || m.code == Code::Call) continue;
                if (n.op == Op::Load || n.op == Op::Store)
                {
                    m.a = v.rep[n.b];
                    if (n.op == Op::Store) m.b = v.rep[f.info[i].extra];
                }
                else
                {
                    m.a = v.rep[n.a];
                    m.b = v.rep[n.b];
                    // Initializers and named fields have proven in-range offsets.
                    // Keep checks for unknown or out-of-range indices.
                    if (n.op == Op::Element && f.info[i].extra != none)
                    {
                        m.code = Code::Address;
                        m.immediate = 1;
                    }
                    else if (n.op == Op::Element && v.known[m.b] && v.bits[m.b] < m.immediate)
                        m.immediate = 0;
                }
            }
            tune = scheduler.tune;
            headers = 0;
            order.Reset(f.count);
            if (tier >= Tier::T2 && !f.calls)
            {
                slice<Instruction> view;
                view.bind(ops);
                if (!scheduler.Run(f, v, view, order, abi.target)) return Error::InvalidMachine;
            }
            flow.enabled = tier >= Tier::T2;
            if (flow.enabled)
            {
                slice<const Instruction> selected;
                selected.bind(ops);
                flow.Build(f, v, analysis, order, selected, abi);
            }
            for (Index i = 0; i < f.count; ++i) last[i] = 2 * order.position[i] + 1;
            for (Index i = 0; i < f.count; ++i)
            {
                const auto& m = ops[i];
                Index pos = order.position[i] * 2;
                if (m.a != none) Use(f, m.a, f.info[i].block, pos);
                if (m.b != none) Use(f, m.b, f.info[i].block, pos);
            }
            for (Index i = 0; i < f.blocks; ++i)
            {
                const auto& b = f.cfg[i];
                if (b.term == Term::Return || b.term == Term::Branch) Use(f, v.rep[b.value], i, b.end * 2);
                for (unsigned k = 0; k < Successors(b.term); ++k)
                {
                    const auto& e = k ? b.no : b.yes;
                    if (analysis.dom[i] & Bit(e.target)) headers |= Bit(e.target);
                    for (unsigned j = 0; j < e.count; ++j) Use(f, v.rep[e.args[j]], i, b.end * 2);
                }
            }
            return Error::Ok;
        }
    };

    // Sequential copies are valid if no earlier destination destroys a
    // later source. Otherwise both emitters take a parallel snapshot.
    auto Direct(const Version& v, const Edge& e, Index base, slice<const Index> loc) noexcept -> bool
    {
        for (Index i = 0; i < e.count; ++i)
        {
            auto dest = loc[base + i];
            if (dest == none || dest == loc[v.rep[e.args[i]]]) continue;
            for (Index j = i + 1; j < e.count; ++j)
                if (dest == loc[v.rep[e.args[j]]]) return false;
        }
        return true;
    }

    struct Allocated
    {
        Index locations[value_limit];
        CallFrames frames;
        unsigned slots;
        unsigned spills;
        unsigned loop_registers;
        unsigned remats;

        auto Allocate(const Function& f, const Selected& m, Tier tier, const Profile& profile,
                      bool matched, bool alternative = false) noexcept -> void
        {
            frames.Reset(f.calls);
            slots = 0;
            spills = 0;
            loop_registers = 0;
            remats = 0;
            for (Index i = 0; i < f.count; ++i) locations[i] = none;
            if (m.flow.enabled)
            {
                Coloring colors{};
                slice<const Instruction> ops;
                ops.bind(m.ops);
                slice<Index> loc;
                loc.bind(locations);
                colors.Reduce(f, m.flow, m.order, ops, profile, matched, alternative);
                colors.Paint(f, m.flow, m.order, ops, loc, frames);
                Index mask = 0;
                for (Index i = 0; i < f.count; ++i)
                    if (locations[i] < registers && (m.headers & Bit(f.info[i].block))
                        && f.nodes[i].op == Op::Param) mask |= 1u << locations[i];
                for (; mask; mask &= mask - 1) ++loop_registers;
            }
            else if (tier == Tier::T1 && !f.calls)
            {
                Index until[registers]{};
                for (Index pos = 0; pos < f.count; ++pos)
                {
                    Index i = m.order.ids[pos];
                    if (m.global[i] || f.nodes[i].type == Type::Memory || m.ops[i].code == Code::Skip) continue;
                    Index r = 0;
                    while (r < registers && until[r] > 2 * pos) ++r;
                    if (r == registers) continue;
                    locations[i] = r;
                    until[r] = m.last[i];
                }
            }
            // Number slots only after the last possible eviction.
            for (Index i = 0; i < f.count; ++i)
            {
                if (f.nodes[i].type == Type::Memory || m.order.test[f.info[i].block] == i
                    || (m.ops[i].code == Code::Skip && f.nodes[i].op != Op::Param)) continue;
                if (locations[i] == none)
                {
                    if (m.flow.enabled && m.flow.cheap[i])
                    {
                        locations[i] = remat_base + i;
                        ++remats;
                        continue;
                    }
                    locations[i] = registers + slots++;
                    if (!m.global[i]) ++spills;
                }
            }
            slots += frames.width;
        }

        auto Verify(const Function& f, const Selected& m) const noexcept -> bool
        {
            Index literals = 0;
            if (loop_registers > registers) return false;
            Index until[registers]{};
            for (Index pos = 0; pos < f.count; ++pos)
            {
                Index i = m.order.ids[pos];
                if (i >= f.count || m.order.position[i] != pos || f.info[i].block != f.info[pos].block) return false;
                const auto& op = m.ops[i];
                if ((Pinned(op.code) || f.nodes[i].op == Op::Param) && i != pos) return false;
                if (op.a != none && (op.a >= f.count || m.order.position[op.a] >= pos || m.last[op.a] < 2 * pos)) return false;
                if (op.b != none && (op.b >= f.count || m.order.position[op.b] >= pos || m.last[op.b] < 2 * pos)) return false;
                Index r = locations[i];
                if (r >= registers) continue;
                if (m.flow.enabled) continue;
                if (m.global[i] || until[r] > 2 * pos) return false;
                until[r] = m.last[i];
            }
            unsigned next = registers;
            for (Index i = 0; i < f.count; ++i)
            {
                const auto& op = m.ops[i];
                if (op.a != none && (op.a >= i || locations[op.a] == none)) return false;
                if (op.b != none && (op.b >= i || locations[op.b] == none)) return false;
                Index r = locations[i];
                if (f.nodes[i].type == Type::Memory || m.order.test[f.info[i].block] == i
                    || (op.code == Code::Skip && f.nodes[i].op != Op::Param))
                {
                    if (r != none) return false;
                }
                else if (Rematerialized(r))
                {
                    if (r != remat_base + i || !m.flow.enabled || !m.flow.cheap[i]
                        || op.code != Code::Mov || op.immediate > 2147483647ull) return false;
                    ++literals;
                }
                else if (r >= registers)
                {
                    if (r != next++) return false;
                }
            }
            if (literals != remats || next + frames.width != registers + slots) return false;
            if (!m.flow.enabled)
            {
                for (Index i = 0; i < f.calls; ++i)
                    if (frames.masks[i]) return false;
                return frames.width == 0;
            }
            RegisterState state{};
            slice<const Index> loc;
            slice<const Instruction> ops;
            loc.bind(locations);
            ops.bind(m.ops);
            return state.Check(f, m.flow, m.order, ops, loc, frames);
        }
    };
}
