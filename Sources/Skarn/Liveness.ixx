/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Schedule;

export namespace luna::skarn
{
    constexpr Index registers = 6;
    constexpr Index all_colors = (1u << registers) - 1;
    constexpr Index read_limit = use_limit + call_limit * signature_limit;

    // Above all frame locations, including parallel copy scratch slots.
    constexpr Index remat_base = 65536;
    auto Rematerialized(Index location) noexcept -> bool
    {
        return location >= remat_base && location < remat_base + value_limit;
    }

    struct ReadSite
    {
        Index id;
        Index at;
        Index block;
        Index next;
        Index operand;
    };

    struct Liveness
    {
        Word outgoing[value_limit];
        Word incoming[value_limit];
        Index first[value_limit];
        Index reads[value_limit + block_limit];
        ReadSite sites[read_limit];
        bool cheap[value_limit];
        Index allowed[value_limit];
        Index affinity[value_limit];
        Index depth[block_limit];
        Index sequence[block_limit];
        Index count;
        bool enabled;

        auto Read(const Function& f, Index id, Index at, Index block) noexcept -> void
        {
            if (id == none || f.nodes[id].type == Type::Memory) return;
            if (f.info[id].block != block) incoming[id] |= Bit(block);
            sites[count] = ReadSite{id, at, block, first[id], reads[at]};
            first[id] = count;
            reads[at] = count++;
        }

        auto Build(const Function& f, const Version& v, const Analysis& a, const Order& order,
                   slice<const Instruction> ops, const AbiPlan& abi) noexcept -> void
        {
            count = 0;
            for (Index i = 0; i < f.count; ++i)
            {
                incoming[i] = 0;
                outgoing[i] = 0;
                first[i] = none;
                affinity[i] = none;
                reads[i] = none;
                cheap[i] = !a.secret[i] && ops[i].code == Code::Mov && ops[i].immediate <= 2147483647ull;
                allowed[i] = all_colors;
                if (i < f.inputs && f.nodes[i].type != Type::Memory)
                {
                    Index color = abi.inputs[i].color;
                    allowed[i] = color == none ? 0u : 1u << color;
                }
            }
            for (Index k = 0; k < f.blocks; ++k)
            {
                reads[value_limit + k] = none;
                Index d = 0;
                for (Word dom = a.dom[k]; dom; dom &= dom - 1) ++d;
                depth[k] = d;
                Index j = k;
                while (j && depth[sequence[j - 1]] > d)
                {
                    sequence[j] = sequence[j - 1];
                    --j;
                }
                sequence[j] = k;
                const auto& b = f.cfg[k];
                for (Index pos = b.first + b.params; pos < b.end; ++pos)
                {
                    Index id = order.ids[pos];
                    const auto& op = ops[id];
                    Read(f, op.a, pos, k);
                    Read(f, op.b, pos, k);
                    if (op.code != Code::Call) continue;
                    const auto& site = f.sites[f.nodes[id].b];
                    Index clobbered = 0;
                    for (Index i = 0; i < site.count; ++i)
                    {
                        Index src = v.rep[site.args[i]];
                        Read(f, src, pos, k);
                        // Argument setup is sequential. A source must survive
                        // all earlier argument moves, including repeated uses.
                        allowed[src] &= ~clobbered;
                        Index color = abi.arguments[i].color;
                        if (color != none) clobbered |= 1u << color;
                    }
                }
                if (b.term == Term::Return || (b.term == Term::Branch && order.test[k] == none))
                    Read(f, v.rep[b.value], value_limit + k, k);
                for (Index n = 0; n < Successors(b.term); ++n)
                {
                    const auto& edge = n ? b.no : b.yes;
                    for (Index i = 0; i < edge.count; ++i)
                    {
                        Index src = v.rep[edge.args[i]];
                        Index dst = f.cfg[edge.target].first + i;
                        Read(f, src, value_limit + k, k);
                        if (affinity[dst] == none) affinity[dst] = src;
                        if (affinity[src] == none) affinity[src] = dst;
                    }
                }
            }
            // A use of a block argument belongs to its predecessor edge.
            // Stop propagation at the definition, even on a back edge.
            for (Index id = 0; id < f.count; ++id)
            {
                Word seen = Bit(f.info[id].block);
                Word pending = incoming[id];
                while (pending)
                {
                    for (Index k = 0; k < f.blocks; ++k)
                    {
                        if (!(pending & Bit(k))) continue;
                        seen |= Bit(k);
                        outgoing[id] |= a.preds[k];
                        pending = (pending | a.preds[k]) & ~seen;
                    }
                }
                incoming[id] = seen & ~Bit(f.info[id].block);
            }
        }

        auto Position(const Function& f, const ReadSite& site) const noexcept -> Index
        {
            return site.at < value_limit ? site.at : f.cfg[site.block].end;
        }

        auto NextUse(const Function& f, Index id, Index block, Index pos) const noexcept -> Index
        {
            Index next = value_limit + 1;
            for (Index j = first[id]; j != none; j = sites[j].next)
            {
                if (sites[j].block != block) continue;
                Index at = Position(f, sites[j]);
                if (at > pos && at < next) next = at;
            }
            return next;
        }
    };

    struct CallFrames
    {
        Index masks[call_limit];
        Index width;

        auto Reset(Index calls) noexcept -> void
        {
            width = 0;
            for (Index i = 0; i < calls; ++i) masks[i] = 0;
        }

        auto GetRecord(Index site, Index mask) noexcept -> void
        {
            masks[site] = mask;
            Index count = 0;
            for (; mask; mask &= mask - 1) ++count;
            if (width < count) width = count;
        }
    };

    struct RegisterState
    {
        Index owner[registers];

        auto Add(Index id, Index r) noexcept -> bool
        {
            if (r >= registers) return r != none;
            if (owner[r] != none && owner[r] != id) return false;
            owner[r] = id;
            return true;
        }

        auto Check(const Function& f, const Liveness& flow, const Order& order,
                   slice<const Instruction> ops, slice<const Index> locations, const CallFrames& frames) noexcept -> bool
        {
            Index width = 0;
            // Check backwards, independently of allocation intervals and
            // spill scores. Every read must see its unique defining value.
            for (Index k = 0; k < f.blocks; ++k)
            {
                for (Index r = 0; r < registers; ++r) owner[r] = none;
                for (Index i = 0; i < f.count; ++i)
                    if ((flow.outgoing[i] & Bit(k)) && !Add(i, locations[i])) return false;
                const auto& b = f.cfg[k];
                Index begin = k ? b.first : 0;
                for (Index end = b.end + 1; end > begin; --end)
                {
                    Index pos = end - 1;
                    Index at = value_limit + k;
                    if (pos < b.end)
                    {
                        at = pos;
                        Index id = order.ids[pos];
                        Index r = locations[id];
                        if (r < registers)
                        {
                            if (!(flow.allowed[id] & (1u << r))) return false;
                            if (owner[r] != none && owner[r] != id) return false;
                            owner[r] = none;
                        }
                        if (ops[id].code == Code::Call)
                        {
                            Index mask = 0;
                            Index count = 0;
                            for (Index j = 0; j < registers; ++j)
                            {
                                if (owner[j] == none) continue;
                                mask |= 1u << j;
                                ++count;
                            }
                            if (frames.masks[f.nodes[id].b] != mask) return false;
                            if (count > width) width = count;
                        }
                    }
                    for (Index j = flow.reads[at]; j != none; j = flow.sites[j].operand)
                    {
                        Index id = flow.sites[j].id;
                        if (!Add(id, locations[id])) return false;
                    }
                }
                for (Index i = 0; i < f.count; ++i)
                    if ((flow.incoming[i] & Bit(k)) && locations[i] < registers
                        && owner[locations[i]] != i) return false;
            }
            return width == frames.width;
        }
    };
}
