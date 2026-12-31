export module light.cg.mem2reg;

import std;
export import light.cg.ir;

export namespace light::codegen
{
    namespace detail
    {
        inline constexpr std::uint32_t slot_phi = 1000u;

        template <typename Fn>
        inline void visit_slots(Func& func, Inst& inst, Fn&& fn)
        {
            switch (inst.op)
            {
                case Op::Add:
                case Op::Sub:
                case Op::Mul:
                case Op::SDiv:
                case Op::UDiv:
                case Op::SRem:
                case Op::URem:
                case Op::And:
                case Op::Or:
                case Op::Xor:
                case Op::Shl:
                case Op::LShr:
                case Op::AShr:
                case Op::FAdd:
                case Op::FSub:
                case Op::FMul:
                case Op::FDiv:
                case Op::ICmp:
                case Op::FCmp:
                case Op::Store:
                case Op::VStore:
                case Op::VStoreTrunc32:
                case Op::VAdd:
                case Op::VSub:
                case Op::VMul:
                case Op::VFAdd:
                case Op::VFSub:
                case Op::VFMul:
                case Op::VFDiv:
                case Op::UMulHi:
                case Op::VXor:
                case Op::VAnd:
                case Op::VOr:
                case Op::VCmpULe:
                case Op::VPsadbw:
                case Op::MemCpy:
                case Op::MemSet:
                case Op::Xchg:
                case Op::XAdd:
                    fn(inst.a, 0u);
                    fn(inst.b, 1u);
                    break;
                case Op::StackRestore:
                case Op::DynAlloca:
                case Op::FNeg:
                case Op::ZExt:
                case Op::SExt:
                case Op::Trunc:
                case Op::SIToFP:
                case Op::UIToFP:
                case Op::FPToSI:
                case Op::FPToUI:
                case Op::FPExt:
                case Op::FPTrunc:
                case Op::Bitcast:
                case Op::Load:
                case Op::VLoad:
                case Op::VLoadZExt32:
                case Op::PopCnt:
                case Op::VShl:
                case Op::VLShr:
                case Op::VSplat:
                case Op::VReduceAdd:
                case Op::VStepI32:
                case Op::CondBr:
                    fn(inst.a, 0u);
                    break;
                case Op::Cas:
                case Op::Select:
                    fn(inst.a, 0u);
                    fn(inst.b, 1u);
                    fn(inst.c, 2u);
                    break;
                case Op::Ret:
                    if (inst.a != invalid_id)
                    {
                        fn(inst.a, 0u);
                    }
                    break;
                case Op::Call:
                    if (inst.imm == -1)
                    {
                        fn(inst.a, 0u);
                    }
                    for (std::uint32_t i = 0; i < inst.c; ++i)
                    {
                        fn(func.operands[inst.b + i], 2u + i);
                    }
                    break;
                case Op::Phi:
                    for (std::uint32_t i = 0; i < inst.c; ++i)
                    {
                        fn(func.operands[inst.b + i * 2u], slot_phi);
                    }
                    break;
                default:
                    break;
            }
        }

        struct Mem2RegState
        {
            Func&                      func;
            std::uint32_t              vars    = 0;
            std::uint32_t              blocks  = 0;
            std::uint32_t              values0 = 0;
            std::uint32_t              insts0  = 0;
            std::vector<std::uint32_t> var_of;
            std::vector<Type>          var_type;
            std::vector<std::uint8_t>  var_ok;
            std::vector<std::uint32_t> var_undef;
            std::vector<std::uint32_t> pred_start;
            std::vector<std::uint32_t> pred_list;
            std::vector<std::uint32_t> last_store;
            std::vector<std::uint32_t> in_def;
            std::vector<std::uint32_t> repl;
            std::vector<std::uint8_t>  dead;
            std::vector<InstId>        phi_ids;
            std::vector<BlockId>       phi_block;
            std::vector<std::uint32_t> phi_var;

            [[nodiscard]] std::uint32_t find(std::uint32_t value) const noexcept
            {
                while (value < repl.size() && repl[value] != invalid_id)
                {
                    value = repl[value];
                }
                return value;
            }

            [[nodiscard]] std::uint32_t read_out(
                std::uint32_t var,
                std::uint32_t block
            )
            {
                std::uint32_t const stored = last_store[var * blocks + block];
                return stored != invalid_id ? stored : read_in(var, block);
            }

            [[nodiscard]] std::uint32_t read_in(
                std::uint32_t var,
                std::uint32_t block
            )
            {
                std::size_t const idx =
                    static_cast<std::size_t>(var) * blocks + block;
                std::uint32_t const count =
                    pred_start[block + 1u] - pred_start[block];
                if (in_def[idx] != invalid_id)
                {
                    return in_def[idx];
                }
                if (count == 0)
                {
                    in_def[idx] = var_undef[var];
                    return in_def[idx];
                }
                if (count == 1)
                {
                    std::uint32_t const val =
                        read_out(var, pred_list[pred_start[block]]);
                    in_def[idx] = val;
                    return val;
                }
                auto const id    = static_cast<InstId>(func.insts.size());
                auto const value = static_cast<ValueId>(func.values.size());
                Inst       phi{};
                phi.op   = Op::Phi;
                phi.type = var_type[var];
                phi.dst  = value;
                func.values.push_back(ValueInfo{var_type[var], id});
                func.insts.push_back(phi);
                if (dead.size() <= id)
                {
                    dead.resize(id + 1u, 0u);
                }
                if (repl.size() <= value)
                {
                    repl.resize(value + 1u, invalid_id);
                }
                phi_ids.push_back(id);
                phi_block.push_back(block);
                phi_var.push_back(var);
                in_def[idx] = value;

                std::vector<std::uint32_t> incoming(count);
                for (std::uint32_t i = 0; i < count; ++i)
                {
                    incoming[i] =
                        read_out(var, pred_list[pred_start[block] + i]);
                }
                auto const start =
                    static_cast<std::uint32_t>(func.operands.size());
                func.operands.reserve(func.operands.size() + count * 2u);
                for (std::uint32_t i = 0; i < count; ++i)
                {
                    func.operands.push_back(incoming[i]);
                    func.operands.push_back(pred_list[pred_start[block] + i]);
                }
                func.insts[id].b = start;
                func.insts[id].c = count;
                return value;
            }
        };
    }  // namespace detail

    inline bool mem2reg(Func& func)
    {
        auto const nblocks = static_cast<std::uint32_t>(func.blocks.size());
        if (nblocks == 0)
        {
            return true;
        }
        detail::Mem2RegState m{func};
        m.blocks  = nblocks;
        m.values0 = static_cast<std::uint32_t>(func.values.size());
        m.insts0  = static_cast<std::uint32_t>(func.insts.size());
        m.var_of.assign(m.values0 + 1u, invalid_id);

        for (InstId id : func.blocks[0].insts)
        {
            Inst const& inst = func.insts[id];
            if (inst.op == Op::Alloca && inst.dst != invalid_id)
            {
                m.var_of[inst.dst] = m.vars++;
            }
        }
        if (m.vars == 0
            || static_cast<std::uint64_t>(m.vars) * nblocks > (1ull << 23))
        {
            return true;
        }

        std::size_t const total = static_cast<std::size_t>(m.vars) * nblocks;
        m.var_type.assign(m.vars, Type::Void);
        m.var_ok.assign(m.vars, 1u);
        m.var_undef.assign(m.vars, invalid_id);
        m.last_store.assign(total, invalid_id);
        m.in_def.assign(total, invalid_id);
        m.repl.assign(m.values0 + total + m.vars, invalid_id);
        m.dead.assign(m.insts0 + total + 2u * m.vars + 1u, 0u);
        m.pred_start.assign(nblocks + 2u, 0u);

        // Disqualify allocas used by anything other than whole-object
        // offset-0 load/store of a single scalar type.
        for (std::uint32_t b = 0; b < nblocks; ++b)
        {
            for (InstId ins_id : func.blocks[b].insts)
            {
                Inst& inst = func.insts[ins_id];
                detail::visit_slots(
                    func,
                    inst,
                    [&](std::uint32_t& slot, std::uint32_t index)
                    {
                        if (slot >= m.values0 || m.var_of[slot] == invalid_id)
                        {
                            return;
                        }
                        std::uint32_t const var = m.var_of[slot];
                        if (inst.op == Op::Load && index == 0 && inst.imm == 0
                            && inst.flags == 0)
                        {
                            if (m.var_type[var] == Type::Void)
                            {
                                m.var_type[var] = inst.type;
                            }
                            else if (m.var_type[var] != inst.type)
                            {
                                m.var_ok[var] = 0;
                            }
                            return;
                        }
                        if (inst.op == Op::Store && index == 0 && inst.imm == 0
                            && inst.flags == 0
                            && func.value_type(inst.b) == inst.type)
                        {
                            if (m.var_type[var] == Type::Void)
                            {
                                m.var_type[var] = inst.type;
                            }
                            else if (m.var_type[var] != inst.type)
                            {
                                m.var_ok[var] = 0;
                            }
                            return;
                        }
                        m.var_ok[var] = 0;
                    }
                );
            }
        }

        std::uint32_t promoted = 0;
        for (std::uint32_t v = 0; v < m.vars; ++v)
        {
            promoted += m.var_ok[v];
        }
        if (promoted == 0)
        {
            return true;
        }

        // Reachability and predecessors; bail if entry is a branch target.
        std::vector<std::uint8_t>  reachable(nblocks, 0u);
        std::vector<std::uint32_t> stack;
        stack.reserve(nblocks);
        stack.push_back(0);
        reachable[0] = 1;
        while (!stack.empty())
        {
            BlockId const b = stack.back();
            stack.pop_back();
            auto const& blk = func.blocks[b];
            if (blk.insts.empty())
            {
                continue;
            }
            Inst const&   term = func.insts[blk.insts.back()];
            BlockId       succ[2];
            std::uint32_t n = 0;
            if (term.op == Op::Br)
            {
                succ[n++] = term.a;
            }
            else if (term.op == Op::CondBr)
            {
                succ[n++] = term.b;
                if (term.c != term.b)
                {
                    succ[n++] = term.c;
                }
            }
            for (std::uint32_t k = 0; k < n; ++k)
            {
                if (succ[k] == 0)
                {
                    return true;
                }
                if (succ[k] < nblocks)
                {
                    ++m.pred_start[succ[k] + 1u];
                    if (!reachable[succ[k]])
                    {
                        reachable[succ[k]] = 1;
                        stack.push_back(succ[k]);
                    }
                }
            }
        }

        for (std::uint32_t b = 0; b < nblocks; ++b)
        {
            m.pred_start[b + 1u] += m.pred_start[b];
        }
        m.pred_list.resize(m.pred_start[nblocks]);
        std::vector<std::uint32_t> fill(
            m.pred_start.begin(),
            m.pred_start.begin() + nblocks
        );
        for (std::uint32_t b = 0; b < nblocks; ++b)
        {
            auto const& blk = func.blocks[b];
            if (!reachable[b] || blk.insts.empty())
            {
                continue;
            }
            Inst const& term = func.insts[blk.insts.back()];
            if (term.op == Op::Br && term.a < nblocks)
            {
                m.pred_list[fill[term.a]++] = b;
            }
            else if (term.op == Op::CondBr)
            {
                if (term.b < nblocks)
                {
                    m.pred_list[fill[term.b]++] = b;
                }
                if (term.c != term.b && term.c < nblocks)
                {
                    m.pred_list[fill[term.c]++] = b;
                }
            }
        }

        // Zero constants for uninitialized reads.
        for (std::uint32_t v = 0; v < m.vars; ++v)
        {
            Type const type = m.var_type[v];
            if (!m.var_ok[v] || type == Type::Void)
            {
                m.var_undef[v] = invalid_id;
                continue;
            }
            Inst inst{};
            inst.op           = is_float(type) ? Op::FConst : Op::IConst;
            inst.type         = type;
            inst.dst          = static_cast<ValueId>(func.values.size());
            auto const ins_id = static_cast<InstId>(func.insts.size());
            m.var_undef[v]    = inst.dst;
            func.values.push_back(ValueInfo{type, ins_id});
            func.insts.push_back(inst);
            if (m.dead.size() <= ins_id)
            {
                m.dead.resize(ins_id + 1u, 0u);
            }
            m.dead[ins_id] = 0;
        }

        // Last store of each variable per block.
        for (std::uint32_t b = 0; b < nblocks; ++b)
        {
            for (InstId ins_id : func.blocks[b].insts)
            {
                Inst const& inst = func.insts[ins_id];
                if (inst.op == Op::Store && inst.a < m.values0
                    && m.var_of[inst.a] != invalid_id
                    && m.var_ok[m.var_of[inst.a]])
                {
                    m.last_store
                        [static_cast<std::size_t>(m.var_of[inst.a]) * nblocks
                         + b] = inst.b;
                }
            }
        }

        // Walk blocks: loads become reaching definitions.
        std::vector<std::uint32_t> run(m.vars, invalid_id);
        for (std::uint32_t b = 0; b < nblocks; ++b)
        {
            std::fill(run.begin(), run.end(), invalid_id);
            std::size_t const count = func.blocks[b].insts.size();
            for (std::size_t i = 0; i < count; ++i)
            {
                InstId const id   = func.blocks[b].insts[i];
                Inst const   inst = func.insts[id];
                if (inst.op == Op::Alloca && inst.dst < m.values0
                    && m.var_of[inst.dst] != invalid_id
                    && m.var_ok[m.var_of[inst.dst]])
                {
                    m.dead[id] = 1;
                }
                else if (
                    (inst.op == Op::Load || inst.op == Op::Store)
                    && inst.a < m.values0 && m.var_of[inst.a] != invalid_id
                    && m.var_ok[m.var_of[inst.a]]
                )
                {
                    std::uint32_t const var = m.var_of[inst.a];
                    m.dead[id]              = 1;
                    if (inst.op == Op::Store)
                    {
                        run[var] = inst.b;
                    }
                    else
                    {
                        std::uint32_t const val = (run[var] != invalid_id)
                                                      ? run[var]
                                                      : m.read_in(var, b);
                        m.repl[inst.dst]        = val;
                    }
                }
            }
        }

        // Remove trivial phis.
        for (bool changed = true; changed;)
        {
            changed = false;
            for (std::size_t p = 0; p < m.phi_ids.size(); ++p)
            {
                if (m.dead[m.phi_ids[p]])
                {
                    continue;
                }
                Inst const&   phi     = func.insts[m.phi_ids[p]];
                std::uint32_t same    = invalid_id;
                bool          trivial = true;
                for (std::uint32_t i = 0; i < phi.c && trivial; ++i)
                {
                    std::uint32_t const val =
                        m.find(func.operands[phi.b + i * 2u]);
                    if (val == phi.dst)
                    {
                        continue;
                    }
                    if (same == invalid_id)
                    {
                        same = val;
                    }
                    else if (same != val)
                    {
                        trivial = false;
                    }
                }
                if (trivial)
                {
                    m.repl[phi.dst] =
                        (same != invalid_id) ? same : m.var_undef[m.phi_var[p]];
                    m.dead[m.phi_ids[p]] = 1;
                    changed              = true;
                }
            }
        }

        // Rebuild block instruction lists.
        for (std::uint32_t b = 0; b < nblocks; ++b)
        {
            auto&               blk = func.blocks[b];
            std::vector<InstId> rebuilt;
            rebuilt.reserve(blk.insts.size() + 4u);
            bool undefs_done = (b != 0);
            for (std::size_t p = 0; p < m.phi_ids.size(); ++p)
            {
                if (m.phi_block[p] == b && !m.dead[m.phi_ids[p]])
                {
                    rebuilt.push_back(m.phi_ids[p]);
                }
            }
            for (InstId id : blk.insts)
            {
                if (!undefs_done && func.insts[id].op != Op::Param)
                {
                    for (std::uint32_t v = 0; v < m.vars; ++v)
                    {
                        if (m.var_undef[v] != invalid_id)
                        {
                            rebuilt.push_back(func.values[m.var_undef[v]].def);
                        }
                    }
                    undefs_done = true;
                }
                if (id < m.insts0 && m.dead[id])
                {
                    continue;
                }
                rebuilt.push_back(id);
            }
            if (!undefs_done)
            {
                for (std::uint32_t v = 0; v < m.vars; ++v)
                {
                    if (m.var_undef[v] != invalid_id)
                    {
                        rebuilt.push_back(func.values[m.var_undef[v]].def);
                    }
                }
            }
            blk.insts = std::move(rebuilt);
        }

        // Rewrite uses of removed values.
        for (std::uint32_t b = 0; b < nblocks; ++b)
        {
            for (InstId id : func.blocks[b].insts)
            {
                detail::visit_slots(
                    func,
                    func.insts[id],
                    [&](std::uint32_t& slot, std::uint32_t)
                    {
                        slot = m.find(slot);
                    }
                );
            }
        }
        return true;
    }

}  // namespace light::codegen
