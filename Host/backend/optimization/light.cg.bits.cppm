export module light.cg.bits;
import std;
import light.cg.ir;
import light.cg.mem2reg;

export namespace light::codegen::detail
{
    // Add, subtract and multiply modulo 2^k only depend on the low k
    // input bits. Propagate the required width backwards, including across
    // loop-carried phi nodes. Unknown consumers require the full value.
    inline bool remove_redundant_masks(Func& f)
    {
        std::vector<unsigned> needed(f.values.size());
        std::vector<ValueId>  pending;
        auto                  require_bits = [&](ValueId v, unsigned bits)
        {
            if (v < needed.size() && needed[v] < bits)
            {
                needed[v] = bits;
                pending.push_back(v);
            }
        };
        auto mask = [&](Inst const& i) -> std::uint64_t
        {
            if (i.op != Op::And || i.b >= f.values.size())
            {
                return ~0ull;
            }
            auto def = f.values[i.b].def;
            if (def >= f.insts.size() || f.insts[def].op != Op::IConst)
            {
                return ~0ull;
            }
            return f.insts[def].imm;
        };
        auto propagate = [&](Inst& i, unsigned bits)
        {
            switch (i.op)
            {
                case Op::And:
                    require_bits(
                        i.a,
                        std::min(bits, unsigned(std::bit_width(mask(i))))
                    );
                    require_bits(i.b, bits);
                    return;
                case Op::Add:
                case Op::Sub:
                case Op::Mul:
                case Op::Or:
                case Op::Xor:
                    require_bits(i.a, bits);
                    require_bits(i.b, bits);
                    return;
                case Op::Phi:
                    visit_slots(
                        f,
                        i,
                        [&](auto& slot, auto)
                        {
                            require_bits(slot, bits);
                        }
                    );
                    return;
                default:
                    visit_slots(
                        f,
                        i,
                        [&](auto& slot, auto)
                        {
                            require_bits(slot, 64);
                        }
                    );
            }
        };
        for (auto& block : f.blocks)
        {
            for (auto id : block.insts)
            {
                if (auto& i = f.insts[id];
                    i.dst == invalid_id || (op_flags(i.op) & opf_side))
                {
                    propagate(i, 64);
                }
            }
        }
        while (!pending.empty())
        {
            auto v = pending.back();
            pending.pop_back();
            auto def = f.values[v].def;
            if (def < f.insts.size())
            {
                propagate(f.insts[def], needed[v]);
            }
        }
        std::vector<ValueId> replacement(f.values.size(), invalid_id);
        bool                 changed = false;
        for (auto& block : f.blocks)
        {
            for (auto id : block.insts)
            {
                auto& i = f.insts[id];
                if (i.op != Op::And || !is_int(i.type) || i.dst == invalid_id)
                {
                    continue;
                }
                auto bits = needed[i.dst];
                if (bits && bits < 64 && std::countr_one(mask(i)) >= int(bits))
                {
                    // Only constants can be removed, never a variable mask.
                    auto def = f.values[i.b].def;
                    if (def < f.insts.size() && f.insts[def].op == Op::IConst)
                    {
                        replacement[i.dst] = i.a;
                        changed            = true;
                    }
                }
            }
        }
        if (changed)
        {
            for (auto& block : f.blocks)
            {
                for (auto id : block.insts)
                {
                    visit_slots(
                        f,
                        f.insts[id],
                        [&](auto& v, auto)
                        {
                            while (v < replacement.size()
                                   && replacement[v] != invalid_id)
                            {
                                v = replacement[v];
                            }
                        }
                    );
                }
            }
        }
        return changed;
    }
}  // namespace light::codegen::detail
