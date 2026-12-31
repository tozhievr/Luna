export module light.cg.inline_pass;

import std;
export import light.cg.ir;
export import light.cg.mem2reg;

export namespace light::codegen
{
    // ---- Devirtualization ---------------------------------------------------
    // Resolves indirect calls whose callee traces back to a known function
    // symbol (via SymAddr, Bitcast chains, or Load from a constant RO global
    // with a DataReloc pointing to a function).
    inline bool devirtualize_function(Module const& module, Func& func)
    {
        bool changed        = false;
        auto resolve_callee = [&](ValueId v) -> SymbolId
        {
            for (int depth = 0; depth < 8; ++depth)
            {
                if (v >= func.values.size())
                {
                    return invalid_id;
                }
                Inst const& def = func.insts[func.values[v].def];
                if (def.op == Op::SymAddr)
                {
                    auto const sym = static_cast<SymbolId>(def.imm);
                    if (sym < module.symbols.size()
                        && module.symbols[sym].kind == SymKind::Func)
                    {
                        return sym;
                    }
                    return invalid_id;
                }
                if (def.op == Op::Bitcast)
                {
                    v = def.a;
                    continue;
                }
                if (def.op == Op::Load && def.type == Type::Ptr)
                {
                    // Check if loading from a constant RO global (e.g. vtable)
                    // at a known constant offset with a function DataReloc.
                    ValueId      base_v = def.a;
                    std::int64_t off    = def.imm;
                    for (int ad = 0; ad < 4 && base_v < func.values.size();
                         ++ad)
                    {
                        Inst const& adef = func.insts[func.values[base_v].def];
                        if (adef.op == Op::Bitcast)
                        {
                            base_v = adef.a;
                            continue;
                        }
                        if (adef.op == Op::Add)
                        {
                            Inst const& rhs =
                                func.insts[func.values[adef.b].def];
                            if (rhs.op == Op::IConst)
                            {
                                off += rhs.imm;
                                base_v = adef.a;
                                continue;
                            }
                        }
                        break;
                    }
                    if (base_v < func.values.size())
                    {
                        Inst const& sym_def =
                            func.insts[func.values[base_v].def];
                        if (sym_def.op == Op::SymAddr)
                        {
                            auto const gsym =
                                static_cast<SymbolId>(sym_def.imm);
                            if (gsym < module.symbols.size()
                                && module.symbols[gsym].defined
                                && module.symbols[gsym].kind == SymKind::Data
                                && module.symbols[gsym].section == DataSec::RO)
                            {
                                for (auto const& rel : module.relocs)
                                {
                                    if (rel.owner == gsym && !rel.pc32
                                        && static_cast<std::int64_t>(rel.offset)
                                               == off
                                        && rel.addend == 0
                                        && rel.target < module.symbols.size()
                                        && module.symbols[rel.target].kind
                                               == SymKind::Func)
                                    {
                                        return rel.target;
                                    }
                                }
                            }
                        }
                    }
                }
                return invalid_id;
            }
            return invalid_id;
        };

        for (auto& blk : func.blocks)
        {
            for (InstId id : blk.insts)
            {
                Inst& inst = func.insts[id];
                if (inst.op == Op::Call && inst.imm < 0)
                {
                    SymbolId const target = resolve_callee(inst.a);
                    if (target != invalid_id)
                    {
                        inst.imm = static_cast<std::int64_t>(target);
                        inst.a   = invalid_id;
                        changed  = true;
                    }
                }
            }
        }
        return changed;
    }

    // ---- Tail-Call Optimization (self-recursion to loop) --------------------
    inline bool tail_call_optimize(Func& func)
    {
        if (func.blocks.empty() || func.variadic)
        {
            return false;
        }
        // Bail if the function uses alloca / dynalloca / stacksave / vaarea.
        for (auto const& blk : func.blocks)
        {
            for (InstId id : blk.insts)
            {
                Op const op = func.insts[id].op;
                if (op == Op::Alloca || op == Op::DynAlloca
                    || op == Op::StackSave || op == Op::StackRestore
                    || op == Op::VAArea)
                {
                    return false;
                }
            }
        }

        // Find self-tail-call blocks: penultimate inst is Call to func.symbol
        // with matching arg count, last inst is Ret of call's dst (or void).
        std::vector<BlockId> tail_blocks;
        for (BlockId b = 0; b < func.blocks.size(); ++b)
        {
            auto const& insts = func.blocks[b].insts;
            if (insts.size() < 2)
            {
                continue;
            }
            Inst const& call_inst = func.insts[insts[insts.size() - 2]];
            Inst const& ret_inst  = func.insts[insts.back()];
            if (call_inst.op != Op::Call
                || call_inst.imm != static_cast<std::int64_t>(func.symbol)
                || call_inst.c != func.param_count
                || (call_inst.flags & call_variadic) != 0)
            {
                continue;
            }
            if (ret_inst.op != Op::Ret)
            {
                continue;
            }
            bool const match_ret =
                (func.ret_type == Type::Void && ret_inst.a == invalid_id)
                || (func.ret_type != Type::Void && ret_inst.a == call_inst.dst);
            if (!match_ret)
            {
                continue;
            }
            tail_blocks.push_back(b);
        }
        if (tail_blocks.empty())
        {
            return false;
        }

        // Create loop header block (moves all non-PARAM insts of b0 into it).
        auto const header = static_cast<BlockId>(func.blocks.size());
        func.blocks.emplace_back();

        std::vector<InstId> entry_params;
        std::vector<InstId> moved_body;
        for (InstId id : func.blocks[0].insts)
        {
            if (func.insts[id].op == Op::Param)
            {
                entry_params.push_back(id);
            }
            else
            {
                moved_body.push_back(id);
            }
        }

        // Rewrite any existing phis that referenced b0 to reference header.
        for (BlockId b = 1; b < header; ++b)
        {
            for (InstId id : func.blocks[b].insts)
            {
                Inst& inst = func.insts[id];
                if (inst.op != Op::Phi)
                {
                    break;
                }
                for (std::uint32_t p = 0; p < inst.c; ++p)
                {
                    if (func.operands[inst.b + p * 2u + 1u] == 0)
                    {
                        func.operands[inst.b + p * 2u + 1u] = header;
                    }
                }
            }
        }
        for (BlockId& tb : tail_blocks)
        {
            if (tb == 0)
            {
                tb = header;
            }
        }

        // Create a Phi in `header` for each parameter.
        std::vector<ValueId> param_phis(func.param_count, invalid_id);
        std::vector<InstId>  header_insts;
        header_insts.reserve(func.param_count + moved_body.size());
        for (std::uint32_t i = 0; i < func.param_count; ++i)
        {
            auto const phi_val = static_cast<ValueId>(func.values.size());
            auto const phi_id  = static_cast<InstId>(func.insts.size());
            Type const ptype   = func.value_type(i);
            Inst       phi{};
            phi.op   = Op::Phi;
            phi.type = ptype;
            phi.dst  = phi_val;
            phi.b    = static_cast<std::uint32_t>(func.operands.size());
            phi.c    = 1u;
            func.operands.push_back(i);  // incoming from b0: original param
            func.operands.push_back(0u);
            func.values.push_back(ValueInfo{ptype, phi_id});
            func.insts.push_back(phi);
            param_phis[i] = phi_val;
            header_insts.push_back(phi_id);
        }
        header_insts
            .insert(header_insts.end(), moved_body.begin(), moved_body.end());
        func.blocks[header].insts = std::move(header_insts);

        // Terminate b0 with `br header`.
        auto const br_id = static_cast<InstId>(func.insts.size());
        Inst       br{};
        br.op = Op::Br;
        br.a  = header;
        func.insts.push_back(br);
        entry_params.push_back(br_id);
        func.blocks[0].insts = std::move(entry_params);

        // Rewrite all uses of param i (in blocks >= 1) to param_phis[i].
        for (BlockId b = 1; b < func.blocks.size(); ++b)
        {
            for (InstId id : func.blocks[b].insts)
            {
                Inst& inst = func.insts[id];
                if (b == header && inst.op == Op::Phi)
                {
                    continue;
                }
                detail::visit_slots(
                    func,
                    inst,
                    [&](std::uint32_t& slot, std::uint32_t) noexcept
                    {
                        if (slot < func.param_count)
                        {
                            slot = param_phis[slot];
                        }
                    }
                );
            }
        }

        // Convert each tail call + ret into phi incoming + `br header`.
        for (BlockId tb : tail_blocks)
        {
            auto&                insts     = func.blocks[tb].insts;
            InstId const         call_id   = insts[insts.size() - 2];
            Inst const           call_copy = func.insts[call_id];
            std::vector<ValueId> new_args(func.param_count);
            for (std::uint32_t i = 0; i < func.param_count; ++i)
            {
                new_args[i] = func.operands[call_copy.b + i];
            }
            for (std::uint32_t i = 0; i < func.param_count; ++i)
            {
                func.phi_add_incoming(param_phis[i], new_args[i], tb);
            }
            // Replace call + ret with br header.
            insts.pop_back();  // drop ret
            Inst& term = func.insts[call_id];
            term       = Inst{};
            term.op    = Op::Br;
            term.a     = header;
        }
        return true;
    }

    // ---- Function Inlining --------------------------------------------------
    namespace detail
    {
        [[nodiscard]] inline std::uint32_t inline_cost_of(
            Func const& fn
        ) noexcept
        {
            if (fn.variadic || fn.blocks.empty())
            {
                return invalid_id;
            }
            std::uint32_t cost = 0;
            for (auto const& blk : fn.blocks)
            {
                for (InstId id : blk.insts)
                {
                    Op const op = fn.insts[id].op;
                    if (op == Op::DynAlloca || op == Op::StackSave
                        || op == Op::StackRestore || op == Op::VAArea)
                    {
                        return invalid_id;
                    }
                    if (op == Op::Param || op == Op::IConst || op == Op::FConst
                        || op == Op::Br || op == Op::Ret)
                    {
                        continue;
                    }
                    cost += (op == Op::Call) ? 6u : 1u;
                }
            }
            return cost;
        }

        inline bool inline_call_site(
            Func&       caller,
            BlockId     call_block,
            std::size_t call_pos,
            Func const& callee
        )
        {
            InstId const call_id   = caller.blocks[call_block].insts[call_pos];
            Inst const   call_inst = caller.insts[call_id];
            if (call_inst.c != callee.param_count)
            {
                return false;
            }

            // Copy call arguments before mutating caller.operands.
            std::vector<ValueId> call_args(call_inst.c);
            for (std::uint32_t i = 0; i < call_inst.c; ++i)
            {
                call_args[i] = caller.operands[call_inst.b + i];
            }

            // Split call_block after call_pos into cont_block.
            auto const cont_block = static_cast<BlockId>(caller.blocks.size());
            caller.blocks.emplace_back();
            {
                auto& orig = caller.blocks[call_block].insts;
                caller.blocks[cont_block].insts.assign(
                    orig.begin() + static_cast<std::ptrdiff_t>(call_pos + 1),
                    orig.end()
                );
                orig.resize(call_pos);
                if (call_block == 0)
                {
                    // Lowering can append fixed-size slots after a call in
                    // the entry block. Splitting must preserve their placement.
                    auto& tail = caller.blocks[cont_block].insts;
                    std::erase_if(tail, [&](InstId id) {
                        if (caller.insts[id].op != Op::Alloca)
                            return false;
                        orig.push_back(id);
                        return true;
                    });
                }
            }

            // Update any Phis in successor blocks that referenced call_block ->
            // cont_block.
            {
                BlockId       succs[2];
                std::uint32_t ns = block_successors(caller, cont_block, succs);
                for (std::uint32_t s = 0; s < ns; ++s)
                {
                    if (succs[s] >= caller.blocks.size())
                    {
                        continue;
                    }
                    for (InstId id : caller.blocks[succs[s]].insts)
                    {
                        Inst& inst = caller.insts[id];
                        if (inst.op != Op::Phi)
                        {
                            break;
                        }
                        for (std::uint32_t p = 0; p < inst.c; ++p)
                        {
                            if (caller.operands[inst.b + p * 2u + 1u]
                                == call_block)
                            {
                                caller.operands[inst.b + p * 2u + 1u] =
                                    cont_block;
                            }
                        }
                    }
                }
            }

            // Allocate cloned blocks for callee.
            std::vector<BlockId> blk_map(callee.blocks.size(), invalid_id);
            for (std::size_t b = 0; b < callee.blocks.size(); ++b)
            {
                blk_map[b] = static_cast<BlockId>(caller.blocks.size());
                caller.blocks.emplace_back();
            }

            // Branch from call_block to cloned callee entry.
            {
                auto const br_id = static_cast<InstId>(caller.insts.size());
                Inst       br{};
                br.op = Op::Br;
                br.a  = blk_map[0];
                caller.insts.push_back(br);
                caller.blocks[call_block].insts.push_back(br_id);
            }

            // Map callee values -> caller values.
            std::vector<ValueId> val_map(callee.values.size(), invalid_id);
            for (std::uint32_t i = 0; i < callee.param_count; ++i)
            {
                val_map[i] = call_args[i];
            }

            // First pass: allocate new value IDs for all non-param callee defs.
            for (std::size_t b = 0; b < callee.blocks.size(); ++b)
            {
                for (InstId cid : callee.blocks[b].insts)
                {
                    Inst const& cinst = callee.insts[cid];
                    if (cinst.op == Op::Param || cinst.dst == invalid_id)
                    {
                        continue;
                    }
                    auto const new_v =
                        static_cast<ValueId>(caller.values.size());
                    val_map[cinst.dst] = new_v;
                    caller.values.push_back(ValueInfo{cinst.type, invalid_id});
                }
            }

            auto map_val = [&](ValueId v) noexcept -> ValueId
            {
                return (v < val_map.size() && val_map[v] != invalid_id)
                           ? val_map[v]
                           : v;
            };

            struct RetEdge
            {
                ValueId val;
                BlockId from;
            };

            std::vector<RetEdge> ret_edges;

            // Second pass: clone instructions.
            for (std::size_t b = 0; b < callee.blocks.size(); ++b)
            {
                BlockId const dst_blk = blk_map[b];
                for (InstId cid : callee.blocks[b].insts)
                {
                    Inst cinst = callee.insts[cid];
                    if (cinst.op == Op::Param)
                    {
                        continue;
                    }
                    if (cinst.op == Op::Ret)
                    {
                        if (cinst.a != invalid_id)
                        {
                            ret_edges.push_back(
                                RetEdge{map_val(cinst.a), dst_blk}
                            );
                        }
                        auto const br_id =
                            static_cast<InstId>(caller.insts.size());
                        Inst br{};
                        br.op = Op::Br;
                        br.a  = cont_block;
                        caller.insts.push_back(br);
                        caller.blocks[dst_blk].insts.push_back(br_id);
                        continue;
                    }

                    // Remap operands.
                    if (cinst.op == Op::Call)
                    {
                        auto const start =
                            static_cast<std::uint32_t>(caller.operands.size());
                        for (std::uint32_t i = 0; i < cinst.c; ++i)
                        {
                            caller.operands.push_back(
                                map_val(callee.operands[cinst.b + i])
                            );
                        }
                        cinst.b = start;
                        if (cinst.imm < 0)
                        {
                            cinst.a = map_val(cinst.a);
                        }
                    }
                    else if (cinst.op == Op::Phi)
                    {
                        auto const start =
                            static_cast<std::uint32_t>(caller.operands.size());
                        for (std::uint32_t p = 0; p < cinst.c; ++p)
                        {
                            caller.operands.push_back(
                                map_val(callee.operands[cinst.b + p * 2u])
                            );
                            caller.operands.push_back(
                                blk_map[callee.operands[cinst.b + p * 2u + 1u]]
                            );
                        }
                        cinst.b = start;
                    }
                    else if (cinst.op == Op::Br)
                    {
                        cinst.a = blk_map[cinst.a];
                    }
                    else if (cinst.op == Op::CondBr)
                    {
                        cinst.a = map_val(cinst.a);
                        cinst.b = blk_map[cinst.b];
                        cinst.c = blk_map[cinst.c];
                    }
                    else
                    {
                        visit_slots(
                            caller,
                            cinst,
                            [&](std::uint32_t& slot, std::uint32_t) noexcept
                            {
                                slot = map_val(slot);
                            }
                        );
                    }

                    auto const new_id =
                        static_cast<InstId>(caller.insts.size());
                    if (cinst.dst != invalid_id)
                    {
                        cinst.dst                    = val_map[cinst.dst];
                        caller.values[cinst.dst].def = new_id;
                    }
                    caller.insts.push_back(cinst);

                    if (cinst.op == Op::Alloca)
                    {
                        // Hoist callee alloca into caller entry block (before
                        // its terminator).
                        auto& entry = caller.blocks[0].insts;
                        if (!entry.empty()
                            && (op_flags(caller.insts[entry.back()].op)
                                & opf_term)
                                   != 0)
                        {
                            entry.insert(entry.end() - 1, new_id);
                        }
                        else
                        {
                            entry.push_back(new_id);
                        }
                    }
                    else
                    {
                        caller.blocks[dst_blk].insts.push_back(new_id);
                    }
                }
            }

            // Connect return value(s) to call_inst.dst.
            if (call_inst.dst != invalid_id && !ret_edges.empty())
            {
                ValueId replacement = invalid_id;
                if (ret_edges.size() == 1)
                {
                    replacement = ret_edges[0].val;
                }
                else
                {
                    auto const phi_val =
                        static_cast<ValueId>(caller.values.size());
                    auto const phi_id =
                        static_cast<InstId>(caller.insts.size());
                    Inst phi{};
                    phi.op   = Op::Phi;
                    phi.type = call_inst.type;
                    phi.dst  = phi_val;
                    phi.b = static_cast<std::uint32_t>(caller.operands.size());
                    phi.c = static_cast<std::uint32_t>(ret_edges.size());
                    for (auto const& re : ret_edges)
                    {
                        caller.operands.push_back(re.val);
                        caller.operands.push_back(re.from);
                    }
                    caller.values.push_back(ValueInfo{call_inst.type, phi_id});
                    caller.insts.push_back(phi);
                    caller.blocks[cont_block].insts.insert(
                        caller.blocks[cont_block].insts.begin(),
                        phi_id
                    );
                    replacement = phi_val;
                }
                // Rewrite all uses of call_inst.dst -> replacement.
                for (auto& blk : caller.blocks)
                {
                    for (InstId id : blk.insts)
                    {
                        visit_slots(
                            caller,
                            caller.insts[id],
                            [&](std::uint32_t& slot, std::uint32_t) noexcept
                            {
                                if (slot == call_inst.dst)
                                {
                                    slot = replacement;
                                }
                            }
                        );
                    }
                }
            }
            return true;
        }
    }  // namespace detail

    inline bool inline_module(
        Module&       module,
        std::uint32_t cost_threshold,
        bool          aggressive = false
    )
    {
        bool any_changed = false;
        // Count call sites per callee symbol for single-caller bonus.
        std::vector<std::uint32_t> call_counts(module.symbols.size(), 0u);
        for (auto const& fn : module.funcs)
        {
            for (auto const& blk : fn->blocks)
            {
                for (InstId id : blk.insts)
                {
                    Inst const& inst = fn->insts[id];
                    if (inst.op == Op::Call && inst.imm >= 0
                        && static_cast<std::size_t>(inst.imm)
                               < call_counts.size())
                    {
                        ++call_counts[static_cast<std::size_t>(inst.imm)];
                    }
                }
            }
        }

        std::uint32_t const limit =
            aggressive ? cost_threshold * 2u : cost_threshold;

        // Phase 1: Recursive self-inlining (1 level of recursion unrolling for
        // small self-recursive functions like divide-and-conquer / tree
        // walks!). Snapshot the original body first so every direct self-call
        // expands by exactly 1 level, cutting dynamic call/ret overhead by
        // 2x-3x!
        for (std::size_t fi = 0; fi < module.funcs.size(); ++fi)
        {
            Func& caller = *module.funcs[fi];
            if (caller.variadic || caller.blocks.empty())
            {
                continue;
            }
            std::uint32_t const self_cost = detail::inline_cost_of(caller);
            if (self_cost > (aggressive ? 64u : 48u))
            {
                continue;
            }

            // Count direct self-calls; require 1..4 self-calls and no Alloca.
            std::uint32_t self_calls = 0;
            bool          has_alloca = false;
            for (auto const& blk : caller.blocks)
            {
                for (InstId id : blk.insts)
                {
                    Inst const& ins = caller.insts[id];
                    if (ins.op == Op::Alloca || ins.op == Op::DynAlloca)
                    {
                        has_alloca = true;
                        break;
                    }
                    if (ins.op == Op::Call
                        && ins.imm == static_cast<std::int64_t>(caller.symbol)
                        && (ins.flags & call_variadic) == 0)
                    {
                        ++self_calls;
                    }
                }
                if (has_alloca)
                {
                    break;
                }
            }
            if (has_alloca || self_calls == 0u || self_calls > 4u)
            {
                continue;
            }

            Func const snapshot = caller;
            for (std::uint32_t s = 0; s < self_calls; ++s)
            {
                bool did_site = false;
                for (BlockId b = 0; b < caller.blocks.size() && !did_site; ++b)
                {
                    for (std::size_t pos = 0;
                         pos < caller.blocks[b].insts.size();
                         ++pos)
                    {
                        Inst const& ins =
                            caller.insts[caller.blocks[b].insts[pos]];
                        if (ins.op == Op::Call
                            && ins.imm
                                   == static_cast<std::int64_t>(caller.symbol)
                            && (ins.flags & call_variadic) == 0)
                        {
                            // Only inline calls that existed in the original
                            // snapshot (their InstId < snapshot.insts.size())
                            // so we expand strictly 1 level!
                            if (caller.blocks[b].insts[pos]
                                < snapshot.insts.size())
                            {
                                if (detail::inline_call_site(
                                        caller,
                                        b,
                                        pos,
                                        snapshot
                                    ))
                                {
                                    did_site    = true;
                                    any_changed = true;
                                    break;
                                }
                            }
                        }
                    }
                }
                if (!did_site)
                {
                    break;
                }
            }
        }

        // Phase 2: Inter-procedural inlining across callers.
        for (std::size_t fi = 0; fi < module.funcs.size(); ++fi)
        {
            Func& caller = *module.funcs[fi];
            if (caller.insts.size() > (aggressive ? 4096u : 1536u))
            {
                continue;
            }
            bool inlined_in_fn = true;
            for (int round = 0; round < (aggressive ? 8 : 4) && inlined_in_fn;
                 ++round)
            {
                inlined_in_fn = false;
                for (BlockId b = 0; b < caller.blocks.size() && !inlined_in_fn;
                     ++b)
                {
                    for (std::size_t pos = 0;
                         pos < caller.blocks[b].insts.size();
                         ++pos)
                    {
                        Inst const& inst =
                            caller.insts[caller.blocks[b].insts[pos]];
                        if (inst.op != Op::Call || inst.imm < 0
                            || (inst.flags & call_variadic) != 0)
                        {
                            continue;
                        }
                        auto const sym = static_cast<SymbolId>(inst.imm);
                        if (sym == caller.symbol)
                        {
                            continue;  // no direct self-inlining
                        }
                        Func const* callee = module.function_of(sym);
                        if (callee == nullptr || callee == &caller)
                        {
                            continue;
                        }
                        // Skip self-recursive callees in Phase 2 (Phase 1
                        // already self-unrolled them; repeatedly inlining a
                        // recursive body into callers causes exponential code
                        // growth).
                        bool callee_self_rec = false;
                        for (auto const& cblk : callee->blocks)
                        {
                            for (InstId cid : cblk.insts)
                            {
                                Inst const& ci = callee->insts[cid];
                                if (ci.op == Op::Call
                                    && ci.imm == static_cast<std::int64_t>(sym))
                                {
                                    callee_self_rec = true;
                                    break;
                                }
                            }
                            if (callee_self_rec)
                            {
                                break;
                            }
                        }
                        if (callee_self_rec)
                        {
                            continue;
                        }
                        std::uint32_t const cost =
                            detail::inline_cost_of(*callee);
                        bool const single_caller =
                            (sym < call_counts.size() && call_counts[sym] == 1u
                             && module.symbols[sym].binding == Binding::Local);
                        std::uint32_t const eff_limit =
                            single_caller ? (limit * 2u) : limit;
                        if (cost <= eff_limit)
                        {
                            if (detail::inline_call_site(
                                    caller,
                                    b,
                                    pos,
                                    *callee
                                ))
                            {
                                inlined_in_fn = true;
                                any_changed   = true;
                                break;
                            }
                        }
                    }
                }
            }
        }
        return any_changed;
    }

}  // namespace light::codegen
