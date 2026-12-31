/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Liveness;

export namespace luna::skarn
{
    struct Coloring
    {
        Index finish[value_limit];
        Index weight[value_limit];
        bool spilled[value_limit];
        Index active[registers];
        Index owners[registers];

        auto Intervals(const Function& f, const Liveness& flow, const Order& order, Index k) noexcept -> void
        {
            const auto& block = f.cfg[k];
            for (Index i = 0; i < f.count; ++i)
            {
                if (flow.outgoing[i] & Bit(k)) finish[i] = 2 * block.end + 1;
                else
                {
                    finish[i] = f.info[i].block == k ? 2 * order.position[i] + 1 : 0;
                    for (Index j = flow.first[i]; j != none; j = flow.sites[j].next)
                    {
                        const auto& use = flow.sites[j];
                        if (use.block != k) continue;
                        Index at = 2 * flow.Position(f, use);
                        if (at > finish[i]) finish[i] = at;
                    }
                }
            }
        }

        auto Score(const Function& f, const Liveness& flow, Index id, Index k, Index pos,
                   bool alternative) const noexcept -> Word
        {
            if (flow.cheap[id]) return 1ull << 60;
            if (alternative) return finish[id];
            Word distance = flow.NextUse(f, id, k, pos) - pos;
            return distance * 1048576ull / weight[id];
        }

        auto Reduce(const Function& f, const Liveness& flow, const Order& order,
                    slice<const Instruction> ops, const Profile& profile, bool matched,
                    bool alternative) noexcept -> void
        {
            for (Index id = 0; id < f.count; ++id)
            {
                spilled[id] = !flow.allowed[id] || f.nodes[id].type == Type::Memory
                    || order.test[f.info[id].block] == id
                    || (ops[id].code == Code::Skip && f.nodes[id].op != Op::Param);
                weight[id] = 1;
                for (Index j = flow.first[id]; j != none; j = flow.sites[j].next)
                {
                    Word visits = matched ? profile.edges[flow.sites[j].block].total : 0ull;
                    weight[id] += 1 + static_cast<Index>(visits > 65535 ? 65535 : visits);
                }
            }
            for (Index n = 0; n < f.blocks; ++n)
            {
                Index k = flow.sequence[n];
                Intervals(f, flow, order, k);
                Index count = 0;
                for (Index i = 0; i < f.count; ++i)
                {
                    if (spilled[i] || !(flow.incoming[i] & Bit(k))) continue;
                    if (count < registers) active[count++] = i;
                    else spilled[i] = true;
                }
                const auto& b = f.cfg[k];
                for (Index pos = k ? b.first : 0; pos < b.end; ++pos)
                {
                    Index id = order.ids[pos];
                    Index kept = 0;
                    for (Index i = 0; i < count; ++i)
                    {
                        Index x = active[i];
                        if (finish[x] <= 2 * pos) continue;
                        if (ops[id].code == Code::Call && flow.cheap[x]) spilled[x] = true;
                        else active[kept++] = x;
                    }
                    count = kept;
                    if (spilled[id]) continue;
                    if (count < registers)
                    {
                        active[count++] = id;
                        continue;
                    }
                    Index victim = registers;
                    Word worst = Score(f, flow, id, k, pos, alternative);
                    for (Index i = 0; i < count; ++i)
                    {
                        Word cost = Score(f, flow, active[i], k, pos, alternative);
                        if (cost > worst)
                        {
                            worst = cost;
                            victim = i;
                        }
                    }
                    if (victim == registers) spilled[id] = true;
                    else
                    {
                        spilled[active[victim]] = true;
                        active[victim] = id;
                    }
                }
            }
        }

        auto Paint(const Function& f, const Liveness& flow, const Order& order,
                   slice<const Instruction> ops, slice<Index> locations, CallFrames& frames) noexcept -> void
        {
            for (Index n = 0; n < f.blocks; ++n)
            {
                Index k = flow.sequence[n];
                Intervals(f, flow, order, k);
                for (Index r = 0; r < registers; ++r) owners[r] = none;
                for (Index i = 0; i < f.count; ++i)
                    if (locations[i] < registers && (flow.incoming[i] & Bit(k))) owners[locations[i]] = i;
                const auto& b = f.cfg[k];
                for (Index pos = k ? b.first : 0; pos < b.end; ++pos)
                {
                    Index id = order.ids[pos];
                    Index occupied = 0;
                    for (Index r = 0; r < registers; ++r)
                        if (owners[r] != none && finish[owners[r]] > 2 * pos) occupied |= 1u << r;
                    if (ops[id].code == Code::Call) frames.GetRecord(f.nodes[id].b, occupied);
                    if (spilled[id]) continue;
                    Index colors = flow.allowed[id] & ~occupied;
                    if (!colors) continue;
                    Index preferred = flow.affinity[id];
                    if (preferred == none || locations[preferred] >= registers) preferred = ops[id].a;
                    Index r = preferred == none ? none : locations[preferred];
                    if (r >= registers || !(colors & (1u << r)))
                    {
                        r = 0;
                        while (!(colors & (1u << r))) ++r;
                    }
                    locations[id] = r;
                    owners[r] = id;
                }
            }
        }
    };
}
