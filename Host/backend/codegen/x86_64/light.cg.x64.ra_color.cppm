export module light.cg.x64.ra_color;

import std;
export import light.cg.x64;
export import light.cg.x64.ra;

export namespace light::codegen::x64
{
    // Chaitin-Briggs graph-coloring register allocator (used at O2/O3).
    // Builds an exact interference graph from backward instruction-level
    // liveness, tracks fixed physical-register interferences (calls, idiv,
    // shifts, ABI args), simplifies low-degree nodes first, picks minimum
    // (use_weight / degree) spill candidates, and assigns registers with
    // copy-coalescing bias.
    inline bool allocate_graph_coloring(X64Context& context, MFunc& func)
    {
        auto const block_count = static_cast<std::uint32_t>(func.blocks.size());
        auto const vreg_count  = static_cast<std::uint32_t>(func.vregs.size());
        if (vreg_count == 0 || vreg_count > 4096u)
        {
            // Fall back to linear scan for huge functions to keep compile time
            // strictly linear.
            return allocate(context, func);
        }

        for (auto& v : func.vregs)
        {
            v.assigned   = -1;
            v.spill_slot = -1;
            v.hint       = noreg;
        }

        // 1. Block-level liveness over virtual registers.
        std::vector<detail::RABlockSets> sets(block_count);
        for (auto& s : sets)
        {
            s.use.reset_size(vreg_count);
            s.def.reset_size(vreg_count);
            s.live_in.reset_size(vreg_count);
            s.live_out.reset_size(vreg_count);
        }
        std::vector<std::uint64_t> use_weight(vreg_count, 1u);

        for (std::uint32_t block : func.layout)
        {
            auto&         bs      = sets[block];
            MBlock const& machine = func.blocks[block];
            // Approximate the frequency of spill traffic without a profile.
            auto const weight = 1u << (3u * std::min(machine.loop_depth, 4u));
            for (MInst const& inst : machine.insts)
            {
                detail::for_each_reg(
                    inst,
                    [&](std::uint32_t reg, bool is_def, bool is_use) noexcept
                    {
                        if (!is_virtual(reg))
                        {
                            return;
                        }
                        std::uint32_t const idx = reg - vreg_base;
                        use_weight[idx] += weight;
                        if (is_use && !bs.def.test(idx))
                        {
                            bs.use.set(idx);
                        }
                        if (is_def)
                        {
                            bs.def.set(idx);
                        }
                    }
                );
            }
        }
        for (bool changed = true; changed;)
        {
            changed = false;
            for (std::size_t pos = func.layout.size(); pos-- > 0;)
            {
                std::uint32_t const block   = func.layout[pos];
                MBlock const&       machine = func.blocks[block];
                auto&               bs      = sets[block];
                for (std::uint32_t s = 0; s < machine.succ_count; ++s)
                {
                    changed |=
                        bs.live_out.union_with(sets[machine.succs[s]].live_in);
                }
                changed |= bs.live_in.union_with(bs.use);
                changed |= bs.live_in.union_minus(bs.live_out, bs.def);
            }
        }

        // 2. Build interference graph:
        //    - adj[u]: bitset of interfering vregs of same class
        //    - phys_conflict[u]: bitmask of physical registers u cannot use
        std::vector<BitSet> adj(vreg_count);
        for (auto& bs : adj)
        {
            bs.reset_size(vreg_count);
        }
        std::vector<std::uint32_t> phys_conflict(vreg_count, 0u);
        std::vector<std::uint32_t> live_vregs;
        live_vregs.reserve(64);

        auto add_edge = [&](std::uint32_t u, std::uint32_t v) noexcept
        {
            if (u != v && func.vregs[u].is_xmm == func.vregs[v].is_xmm)
            {
                adj[u].set(v);
                adj[v].set(u);
            }
        };

        for (std::uint32_t block : func.layout)
        {
            BitSet        live_v = sets[block].live_out;
            std::uint32_t live_p = 0u;
            auto const&   insts  = func.blocks[block].insts;

            for (std::size_t i = insts.size(); i-- > 0;)
            {
                MInst const& inst = insts[i];

                // Collect defs and uses of this instruction.
                std::uint32_t                def_p = inst.imp_defs;
                std::uint32_t                use_p = inst.imp_uses;
                std::array<std::uint32_t, 4> def_v{};
                std::uint32_t                def_vc = 0;
                std::array<std::uint32_t, 6> use_v{};
                std::uint32_t                use_vc = 0;

                detail::for_each_reg(
                    inst,
                    [&](std::uint32_t reg, bool is_def, bool is_use) noexcept
                    {
                        if (is_virtual(reg))
                        {
                            std::uint32_t const idx = reg - vreg_base;
                            if (is_def && def_vc < def_v.size())
                            {
                                def_v[def_vc++] = idx;
                            }
                            if (is_use && use_vc < use_v.size())
                            {
                                use_v[use_vc++] = idx;
                            }
                        }
                        else if (reg < phys_count)
                        {
                            if (is_def)
                            {
                                def_p |= reg_mask(reg);
                            }
                            if (is_use)
                            {
                                use_p |= reg_mask(reg);
                            }
                        }
                    }
                );

                // Every def interferes with every currently live register
                // (except the source of a pure register-to-register copy).
                bool const is_copy = ((inst.op == MOp::MOV && inst.width == 8)
                                      || inst.op == MOp::MOVAPS)
                                     && inst.ops[0].kind == OKind::Reg
                                     && inst.ops[1].kind == OKind::Reg;
                std::uint32_t const copy_src =
                    is_copy ? inst.ops[1].reg : noreg;

                live_vregs.clear();
                detail::for_each_set_bit(
                    live_v,
                    [&](std::uint32_t id)
                    {
                        live_vregs.push_back(id);
                    }
                );

                for (std::uint32_t d = 0; d < def_vc; ++d)
                {
                    std::uint32_t const u = def_v[d];
                    // Interfere with live physical regs (except copy_src).
                    std::uint32_t pm = live_p | def_p;
                    if (is_copy && copy_src < phys_count)
                    {
                        pm &= ~reg_mask(copy_src);
                    }
                    phys_conflict[u] |= pm;

                    // Interfere with all other defs of this instruction.
                    for (std::uint32_t d2 = d + 1u; d2 < def_vc; ++d2)
                    {
                        add_edge(u, def_v[d2]);
                    }
                    // Interfere with all live vregs (except copy_src).
                    for (std::uint32_t lv : live_vregs)
                    {
                        if (is_copy && is_virtual(copy_src)
                            && lv == copy_src - vreg_base)
                        {
                            continue;
                        }
                        add_edge(u, lv);
                    }
                    live_v.reset(u);
                }

                // Physical defs interfere with all remaining live vregs.
                if (def_p != 0)
                {
                    for (std::uint32_t lv : live_vregs)
                    {
                        if (!live_v.test(lv))
                        {
                            continue;
                        }
                        phys_conflict[lv] |= def_p;
                    }
                    live_p &= ~def_p;
                }

                // Add uses to live sets.
                for (std::uint32_t u = 0; u < use_vc; ++u)
                {
                    live_v.set(use_v[u]);
                }
                live_p |= use_p;
                if (live_p != 0)
                {
                    for (std::uint32_t u = 0; u < use_vc; ++u)
                    {
                        std::uint32_t pm = live_p;
                        if (is_copy && copy_src < phys_count)
                        {
                            pm &= ~reg_mask(copy_src);
                        }
                        phys_conflict[use_v[u]] |= pm;
                    }
                }

                // Record copy hints for coalescing bias during coloring.
                if (is_copy)
                {
                    std::uint32_t const r0 = inst.ops[0].reg;
                    std::uint32_t const r1 = inst.ops[1].reg;
                    if (is_virtual(r0)
                        && func.vregs[r0 - vreg_base].hint == noreg)
                    {
                        func.vregs[r0 - vreg_base].hint = r1;
                    }
                    if (is_virtual(r1)
                        && func.vregs[r1 - vreg_base].hint == noreg)
                    {
                        func.vregs[r1 - vreg_base].hint = r0;
                    }
                }
            }
        }

        // 3. Chaitin-Briggs simplify & select stack.
        std::array<std::uint32_t, 16> gpr_cands{};
        std::array<std::uint32_t, 16> xmm_cands{};
        std::uint32_t const           gpr_k =
            detail::candidate_registers(*func.abi, false, gpr_cands);
        std::uint32_t const xmm_k =
            detail::candidate_registers(*func.abi, true, xmm_cands);

        std::vector<std::uint32_t> degree(vreg_count, 0u);
        std::vector<std::uint8_t>  removed(vreg_count, 0u);
        for (std::uint32_t u = 0; u < vreg_count; ++u)
        {
            std::uint32_t deg = 0;
            for (std::uint64_t w : adj[u].words())
            {
                deg += static_cast<std::uint32_t>(std::popcount(w));
            }
            degree[u] = deg;
        }

        std::vector<std::uint32_t> select_stack;
        select_stack.reserve(vreg_count);

        for (std::uint32_t remaining = vreg_count; remaining > 0; --remaining)
        {
            std::uint32_t pick = invalid_id;
            // First try to find a trivially colorable node (degree < K).
            for (std::uint32_t u = 0; u < vreg_count; ++u)
            {
                if (removed[u])
                {
                    continue;
                }
                std::uint32_t const k = func.vregs[u].is_xmm ? xmm_k : gpr_k;
                if (degree[u] < k)
                {
                    pick = u;
                    break;
                }
            }
            // Otherwise pick minimum spill-cost node (use_weight / degree).
            if (pick == invalid_id)
            {
                double best_score = std::numeric_limits<double>::infinity();
                for (std::uint32_t u = 0; u < vreg_count; ++u)
                {
                    if (removed[u])
                    {
                        continue;
                    }
                    double const score = static_cast<double>(use_weight[u])
                                         / static_cast<double>(degree[u] + 1u);
                    if (score < best_score)
                    {
                        best_score = score;
                        pick       = u;
                    }
                }
            }
            removed[pick] = 1;
            select_stack.push_back(pick);
            detail::for_each_set_bit(
                adj[pick],
                [&](std::uint32_t nb) noexcept
                {
                    if (!removed[nb] && degree[nb] > 0)
                    {
                        --degree[nb];
                    }
                }
            );
        }

        // 4. Pop stack and assign colors (copy-hint biased).
        for (std::size_t idx = select_stack.size(); idx-- > 0;)
        {
            std::uint32_t const  u    = select_stack[idx];
            VReg&                vreg = func.vregs[u];
            std::uint32_t const* cands =
                vreg.is_xmm ? xmm_cands.data() : gpr_cands.data();
            std::uint32_t const k = vreg.is_xmm ? xmm_k : gpr_k;

            std::uint32_t forbidden = phys_conflict[u];
            detail::for_each_set_bit(
                adj[u],
                [&](std::uint32_t nb) noexcept
                {
                    if (func.vregs[nb].assigned >= 0)
                    {
                        forbidden |= reg_mask(
                            static_cast<std::uint32_t>(func.vregs[nb].assigned)
                        );
                    }
                }
            );

            std::uint32_t chosen = noreg;
            // Try copy hint first for zero-cost coalescing!
            if (vreg.hint != noreg)
            {
                std::uint32_t h = vreg.hint;
                if (is_virtual(h))
                {
                    VReg const& other = func.vregs[h - vreg_base];
                    h = (other.assigned >= 0)
                            ? static_cast<std::uint32_t>(other.assigned)
                            : noreg;
                }
                if (h != noreg && h < phys_count && is_xmm(h) == vreg.is_xmm
                    && (forbidden & reg_mask(h)) == 0)
                {
                    for (std::uint32_t c = 0; c < k; ++c)
                    {
                        if (cands[c] == h)
                        {
                            chosen = h;
                            break;
                        }
                    }
                }
            }
            for (std::uint32_t c = 0; chosen == noreg && c < k; ++c)
            {
                if ((forbidden & reg_mask(cands[c])) == 0)
                {
                    chosen = cands[c];
                }
            }
            if (chosen == noreg)
            {
                vreg.assigned   = -1;
                vreg.spill_slot = static_cast<std::int32_t>(
                    vreg.is_ymm   ? func.new_slot(32, 32)
                    : vreg.is_xmm ? func.new_slot(16, 16)
                                  : func.new_slot(8, 8)
                );
            }
            else
            {
                vreg.assigned = static_cast<std::int32_t>(chosen);
            }
        }

        // 5. Rewrite instructions and compute used callee-saved mask.
        std::uint32_t used_mask = 0;
        for (std::uint32_t block : func.layout)
        {
            MBlock&            machine = func.blocks[block];
            std::vector<MInst> rewritten;
            rewritten.reserve(machine.insts.size());
            for (MInst const& inst : machine.insts)
            {
                detail::rewrite_inst(func, rewritten, inst);
            }
            machine.insts = std::move(rewritten);
            for (MInst const& inst : machine.insts)
            {
                detail::for_each_reg(
                    inst,
                    [&](std::uint32_t reg, bool is_def, bool) noexcept
                    {
                        if (is_def && reg < phys_count)
                        {
                            used_mask |= reg_mask(reg);
                        }
                    }
                );
                used_mask |= inst.imp_defs;
            }
        }
        func.used_callee_saved = used_mask & func.abi->callee_saved;
        return true;
    }

}  // namespace light::codegen::x64
