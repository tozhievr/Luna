export module light.cg.loop;

import std;
export import light.cg.ir;
export import light.cg.mem2reg;

export namespace light::codegen
{
    // ---- Loop-Invariant Code Motion (LICM) ----------------------------------
    // Hoists pure scalar ops AND calls to pure functions whose arguments are
    // loop-invariant out of natural loops into their preheader.
    inline bool licm(Func& func, std::span<std::uint8_t const> pure_funcs = {})
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }
        auto const nblocks = static_cast<std::uint32_t>(func.blocks.size());
        auto const nvalues = static_cast<std::uint32_t>(func.values.size());

        std::vector<BlockId> def_block(nvalues, invalid_id);
        for (BlockId b = 0; b < nblocks; ++b)
        {
            for (InstId id : func.blocks[b].insts)
            {
                ValueId const d = func.insts[id].dst;
                if (d < nvalues)
                {
                    def_block[d] = b;
                }
            }
        }

        bool                      changed = false;
        std::vector<std::uint8_t> in_loop(nblocks, 0u);
        std::vector<BlockId>      stack;

        for (BlockId header : cfg.rpo)
        {
            // Collect natural loop body for this header.
            bool has_backedge = false;
            std::fill(in_loop.begin(), in_loop.end(), 0u);
            for (BlockId tail : cfg.preds(header))
            {
                if (!cfg.dominates(header, tail))
                {
                    continue;
                }
                has_backedge    = true;
                in_loop[header] = 1;
                if (!in_loop[tail])
                {
                    in_loop[tail] = 1;
                    stack.push_back(tail);
                }
                while (!stack.empty())
                {
                    BlockId const cur = stack.back();
                    stack.pop_back();
                    for (BlockId p : cfg.preds(cur))
                    {
                        if (!in_loop[p])
                        {
                            in_loop[p] = 1;
                            stack.push_back(p);
                        }
                    }
                }
            }
            if (!has_backedge)
            {
                continue;
            }

            // Find unique outside predecessor (preheader) whose only successor
            // is `header`.
            BlockId preheader     = invalid_id;
            int     outside_preds = 0;
            for (BlockId p : cfg.preds(header))
            {
                if (!in_loop[p])
                {
                    preheader = p;
                    ++outside_preds;
                }
            }
            if (outside_preds != 1 || preheader == invalid_id)
            {
                continue;
            }
            BlockId succs[2];
            if (block_successors(func, preheader, succs) != 1
                || succs[0] != header)
            {
                continue;
            }

            // Hoist pure instructions whose operands are all defined outside
            // the loop.
            for (bool progress = true; progress;)
            {
                progress = false;
                for (BlockId b : cfg.rpo)
                {
                    if (!in_loop[b])
                    {
                        continue;
                    }
                    auto&               insts = func.blocks[b].insts;
                    std::vector<InstId> kept;
                    kept.reserve(insts.size());
                    for (InstId id : insts)
                    {
                        Inst const& inst = func.insts[id];
                        bool const  is_pure_call =
                            inst.op == Op::Call && inst.imm >= 0
                            && static_cast<std::size_t>(inst.imm)
                                   < pure_funcs.size()
                            && pure_funcs[static_cast<std::size_t>(inst.imm)]
                                   != 0;
                        bool const hoistable =
                            is_pure_call
                            || ((op_flags(inst.op) & opf_pure) != 0
                                && inst.op != Op::Phi && inst.op != Op::Param
                                && inst.op != Op::Alloca);
                        if (!hoistable)
                        {
                            kept.push_back(id);
                            continue;
                        }
                        bool invariant = true;
                        Inst copy      = inst;
                        detail::visit_slots(
                            func,
                            copy,
                            [&](std::uint32_t& slot, std::uint32_t) noexcept
                            {
                                if (slot < nvalues
                                    && def_block[slot] != invalid_id
                                    && in_loop[def_block[slot]])
                                {
                                    invariant = false;
                                }
                            }
                        );
                        if (invariant)
                        {
                            auto& ph = func.blocks[preheader].insts;
                            ph.insert(ph.end() - 1, id);
                            if (inst.dst < nvalues)
                            {
                                def_block[inst.dst] = preheader;
                            }
                            progress = true;
                            changed  = true;
                        }
                        else
                        {
                            kept.push_back(id);
                        }
                    }
                    insts = std::move(kept);
                }
            }
        }
        return changed;
    }

    // ---- SLP Auto-Vectorization (128-bit SSE2 packed ops) -------------------
    // Detects 4x i32 / 4x f32 / 2x i64 / 2x f64 contiguous store chains of
    // isomorphic binary arithmetic on contiguous loads and rewrites them into
    // VLoad + VAdd/VSub/VMul/VFAdd/VFSub/VFMul/VFDiv + VStore.
    inline bool slp_vectorize(Func& func)
    {
        bool changed = false;

        auto vec_op_for = [](Op op, Type lane_type) noexcept -> Op
        {
            if (lane_type == Type::I32)
            {
                switch (op)
                {
                    case Op::Add:
                        return Op::VAdd;
                    case Op::Sub:
                        return Op::VSub;
                    case Op::Mul:
                        return Op::VMul;
                    default:
                        return Op::Count;
                }
            }
            if (lane_type == Type::I64)
            {
                return (op == Op::Add) ? Op::VAdd : Op::Count;
            }
            if (lane_type == Type::F32 || lane_type == Type::F64)
            {
                switch (op)
                {
                    case Op::FAdd:
                        return Op::VFAdd;
                    case Op::FSub:
                        return Op::VFSub;
                    case Op::FMul:
                        return Op::VFMul;
                    case Op::FDiv:
                        return Op::VFDiv;
                    default:
                        return Op::Count;
                }
            }
            return Op::Count;
        };

        for (auto& blk : func.blocks)
        {
            auto& insts = blk.insts;
            if (insts.size() < 6)
            {
                continue;
            }
            // Count uses so we only vectorize stores whose intermediate loads
            // and arith ops are single-use.
            std::vector<std::uint32_t> uses(func.values.size(), 0u);
            for (auto const& b2 : func.blocks)
            {
                for (InstId id : b2.insts)
                {
                    Inst copy = func.insts[id];
                    detail::visit_slots(
                        func,
                        copy,
                        [&](std::uint32_t& s, std::uint32_t) noexcept
                        {
                            if (s < uses.size())
                            {
                                ++uses[s];
                            }
                        }
                    );
                }
            }

            std::vector<std::uint8_t> dead(insts.size(), 0u);
            std::vector<InstId>       out;
            out.reserve(insts.size());

            // Map InstId -> position in this block for fast lookup.
            std::unordered_map<InstId, std::size_t> pos_in_blk;
            pos_in_blk.reserve(insts.size() * 2);
            for (std::size_t i = 0; i < insts.size(); ++i)
            {
                pos_in_blk[insts[i]] = i;
            }

            for (std::size_t i = 0; i < insts.size(); ++i)
            {
                if (dead[i])
                {
                    continue;
                }
                Inst const& st0 = func.insts[insts[i]];
                if (st0.op != Op::Store || st0.flags != 0
                    || (st0.type != Type::I32 && st0.type != Type::I64
                        && st0.type != Type::F32 && st0.type != Type::F64))
                {
                    out.push_back(insts[i]);
                    continue;
                }
                std::uint32_t const elem_sz = type_size(st0.type);
                std::uint32_t const lanes   = 16u / elem_sz;  // 4 or 2

                // Scan forward in the same basic block for `lanes` contiguous
                // stores to `st0.a` at `st0.imm + k * elem_sz`, allowing
                // interleaved pure ops and loads (as produced by unrolled
                // loops), stopping at calls/fences/atomics/terminators or alien
                // stores.
                std::array<std::size_t, 4> st_pos{};
                st_pos[0]           = i;
                std::uint32_t found = 1;
                for (std::size_t scan = i + 1;
                     scan < insts.size() && found < lanes;
                     ++scan)
                {
                    if (dead[scan])
                    {
                        continue;
                    }
                    Inst const& si = func.insts[insts[scan]];
                    if (si.op == Op::Store)
                    {
                        if (si.type == st0.type && si.a == st0.a
                            && si.imm
                                   == st0.imm
                                          + static_cast<std::int64_t>(
                                              found * elem_sz
                                          ))
                        {
                            st_pos[found++] = scan;
                            continue;
                        }
                        break;  // another store may alias
                    }
                    if ((op_flags(si.op) & (opf_term | opf_side)) != 0
                        && si.op != Op::Load)
                    {
                        break;
                    }
                }
                if (found < lanes)
                {
                    out.push_back(insts[i]);
                    continue;
                }

                bool                       ok     = true;
                Op                         bin_op = Op::Count;
                ValueId                    base_a = invalid_id;
                ValueId                    base_b = invalid_id;
                std::int64_t               off_a0 = 0;
                std::int64_t               off_b0 = 0;
                std::array<std::size_t, 4> bin_pos{};
                std::array<std::size_t, 4> lda_pos{};
                std::array<std::size_t, 4> ldb_pos{};

                for (std::uint32_t k = 0; k < lanes; ++k)
                {
                    Inst const& stk = func.insts[insts[st_pos[k]]];
                    if (stk.b >= func.values.size() || uses[stk.b] != 1u)
                    {
                        ok = false;
                        break;
                    }
                    InstId const bid = func.values[stk.b].def;
                    auto         bit = pos_in_blk.find(bid);
                    if (bit == pos_in_blk.end() || dead[bit->second])
                    {
                        ok = false;
                        break;
                    }
                    Inst const& bin = func.insts[bid];
                    if (k == 0)
                    {
                        bin_op = bin.op;
                        if (vec_op_for(bin_op, st0.type) == Op::Count)
                        {
                            ok = false;
                            break;
                        }
                    }
                    else if (bin.op != bin_op || bin.type != st0.type)
                    {
                        ok = false;
                        break;
                    }
                    if (bin.a >= func.values.size()
                        || bin.b >= func.values.size() || uses[bin.a] != 1u
                        || uses[bin.b] != 1u)
                    {
                        ok = false;
                        break;
                    }
                    InstId const la_id = func.values[bin.a].def;
                    InstId const lb_id = func.values[bin.b].def;
                    auto         lait  = pos_in_blk.find(la_id);
                    auto         lbit  = pos_in_blk.find(lb_id);
                    if (lait == pos_in_blk.end() || lbit == pos_in_blk.end()
                        || dead[lait->second] || dead[lbit->second])
                    {
                        ok = false;
                        break;
                    }
                    Inst const& la = func.insts[la_id];
                    Inst const& lb = func.insts[lb_id];
                    if (la.op != Op::Load || lb.op != Op::Load || la.flags != 0
                        || lb.flags != 0 || la.type != st0.type
                        || lb.type != st0.type)
                    {
                        ok = false;
                        break;
                    }
                    // Ensure no aliasing store between loads and st0.
                    if (la.a == st0.a || lb.a == st0.a)
                    {
                        ok = false;
                        break;
                    }
                    if (k == 0)
                    {
                        base_a = la.a;
                        base_b = lb.a;
                        off_a0 = la.imm;
                        off_b0 = lb.imm;
                    }
                    else if (
                        la.a != base_a || lb.a != base_b
                        || la.imm
                               != off_a0
                                      + static_cast<std::int64_t>(k * elem_sz)
                        || lb.imm
                               != off_b0
                                      + static_cast<std::int64_t>(k * elem_sz)
                    )
                    {
                        ok = false;
                        break;
                    }
                    bin_pos[k] = bit->second;
                    lda_pos[k] = lait->second;
                    ldb_pos[k] = lbit->second;
                }

                if (!ok)
                {
                    out.push_back(insts[i]);
                    continue;
                }

                // Emit VLoad a, VLoad b, VBinOp, VStore!
                auto emit_vec = [&](Inst inst) -> ValueId
                {
                    auto const id = static_cast<InstId>(func.insts.size());
                    if ((op_flags(inst.op) & opf_def) != 0)
                    {
                        inst.dst = static_cast<ValueId>(func.values.size());
                        func.values.push_back(ValueInfo{Type::V128, id});
                    }
                    func.insts.push_back(inst);
                    out.push_back(id);
                    return inst.dst;
                };

                Inst vla{};
                vla.op           = Op::VLoad;
                vla.type         = Type::V128;
                vla.cc           = static_cast<std::uint8_t>(st0.type);
                vla.a            = base_a;
                vla.imm          = off_a0;
                ValueId const va = emit_vec(vla);

                Inst vlb{};
                vlb.op           = Op::VLoad;
                vlb.type         = Type::V128;
                vlb.cc           = static_cast<std::uint8_t>(st0.type);
                vlb.a            = base_b;
                vlb.imm          = off_b0;
                ValueId const vb = emit_vec(vlb);

                Inst vbin{};
                vbin.op          = vec_op_for(bin_op, st0.type);
                vbin.type        = Type::V128;
                vbin.cc          = static_cast<std::uint8_t>(st0.type);
                vbin.a           = va;
                vbin.b           = vb;
                ValueId const vr = emit_vec(vbin);

                Inst vst{};
                vst.op   = Op::VStore;
                vst.type = Type::V128;
                vst.cc   = static_cast<std::uint8_t>(st0.type);
                vst.a    = st0.a;
                vst.b    = vr;
                vst.imm  = st0.imm;
                (void)emit_vec(vst);

                // Mark the scalar loads, arithmetic, and stores as dead.
                for (std::uint32_t k = 0; k < lanes; ++k)
                {
                    dead[st_pos[k]]  = 1;
                    dead[bin_pos[k]] = 1;
                    dead[lda_pos[k]] = 1;
                    dead[ldb_pos[k]] = 1;
                }
                changed = true;
            }

            if (changed)
            {
                // Strip any scalar loads/bins that were pushed before we saw
                // the store group.
                std::vector<InstId> final_insts;
                final_insts.reserve(out.size());
                for (InstId id : out)
                {
                    auto it = pos_in_blk.find(id);
                    if (it != pos_in_blk.end() && dead[it->second])
                    {
                        continue;
                    }
                    final_insts.push_back(id);
                }
                insts = std::move(final_insts);
            }
        }
        return changed;
    }

    // ---- Induction Variable Strength Reduction (O2+) ------------------------
    // Guided by archdb ISel cost model (IMUL: 3.0 cyc lat / 0.86 TP ->
    // ADD: 1.0 cyc lat / 0.25 TP — 3x lower latency, 3.5x higher throughput!):
    //   1. Linear IV multiply:    `iv * C`  -> `s = phi(init*C, s + step*C)`
    //   2. Quadratic IV multiply: `iv * iv` (step == 1) ->
    //      `sq = phi(init*init, sq + delta)`, `delta = phi(2*init + 1, delta +
    //      2)`
    inline bool iv_strength_reduce(Func& func)
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }

        auto const nblocks = static_cast<std::uint32_t>(func.blocks.size());
        auto const get_const_i64 = [&](ValueId v, std::int64_t& out) -> bool
        {
            if (v >= func.values.size())
            {
                return false;
            }
            InstId const di = func.values[v].def;
            if (di == invalid_id || di >= func.insts.size())
            {
                return false;
            }
            Inst const& ins = func.insts[di];
            if (ins.op == Op::IConst && ins.type == Type::I64)
            {
                out = ins.imm;
                return true;
            }
            return false;
        };

        auto emit_before_term = [&](BlockId b, Inst ins) -> ValueId
        {
            ValueId const dst = static_cast<ValueId>(func.values.size());
            InstId const  iid = static_cast<InstId>(func.insts.size());
            ins.dst           = dst;
            func.values.push_back({ins.type, iid});
            func.insts.push_back(ins);
            auto& bi = func.blocks[b].insts;
            if (!bi.empty())
            {
                bi.insert(bi.end() - 1, iid);
            }
            else
            {
                bi.push_back(iid);
            }
            return dst;
        };

        auto emit_phi2 = [&](BlockId hdr,
                             Type    ty,
                             BlockId p0,
                             ValueId v0,
                             BlockId p1,
                             ValueId v1) -> ValueId
        {
            ValueId const dst = static_cast<ValueId>(func.values.size());
            InstId const  iid = static_cast<InstId>(func.insts.size());
            Inst          ins{};
            ins.op   = Op::Phi;
            ins.type = ty;
            ins.dst  = dst;
            ins.b    = static_cast<std::uint32_t>(func.operands.size());
            ins.c    = 2u;
            func.operands.push_back(v0);
            func.operands.push_back(p0);
            func.operands.push_back(v1);
            func.operands.push_back(p1);
            func.values.push_back({ty, iid});
            func.insts.push_back(ins);
            func.blocks[hdr].insts.insert(func.blocks[hdr].insts.begin(), iid);
            return dst;
        };

        auto replace_uses = [&](ValueId old_v, ValueId new_v)
        {
            for (Inst& ins : func.insts)
            {
                if (ins.op == Op::Phi)
                {
                    for (std::uint32_t k = 0; k < ins.c; ++k)
                    {
                        if (func.operands[ins.b + k * 2] == old_v)
                        {
                            func.operands[ins.b + k * 2] = new_v;
                        }
                    }
                }
                else if (ins.op == Op::Call)
                {
                    if (ins.imm < 0 && ins.a == old_v)
                    {
                        ins.a = new_v;
                    }
                    for (std::uint32_t k = 0; k < ins.c; ++k)
                    {
                        if (func.operands[ins.b + k] == old_v)
                        {
                            func.operands[ins.b + k] = new_v;
                        }
                    }
                }
                else
                {
                    if (ins.a == old_v)
                    {
                        ins.a = new_v;
                    }
                    if (ins.b == old_v && ins.op != Op::CondBr)
                    {
                        ins.b = new_v;
                    }
                    if (ins.c == old_v && ins.op != Op::CondBr)
                    {
                        ins.c = new_v;
                    }
                }
            }
        };

        bool                      changed = false;
        std::vector<std::uint8_t> in_loop(nblocks, 0u);
        std::vector<BlockId>      stack;

        for (BlockId header : cfg.rpo)
        {
            BlockId latch     = invalid_id;
            int     backedges = 0;
            std::fill(in_loop.begin(), in_loop.end(), 0u);
            for (BlockId tail : cfg.preds(header))
            {
                if (!cfg.dominates(header, tail))
                {
                    continue;
                }
                latch = tail;
                ++backedges;
                in_loop[header] = 1;
                if (!in_loop[tail])
                {
                    in_loop[tail] = 1;
                    stack.push_back(tail);
                }
                while (!stack.empty())
                {
                    BlockId const cur = stack.back();
                    stack.pop_back();
                    for (BlockId p : cfg.preds(cur))
                    {
                        if (!in_loop[p])
                        {
                            in_loop[p] = 1;
                            stack.push_back(p);
                        }
                    }
                }
            }
            if (backedges != 1 || latch == invalid_id)
            {
                continue;
            }

            BlockId preheader     = invalid_id;
            int     outside_preds = 0;
            for (BlockId p : cfg.preds(header))
            {
                if (!in_loop[p])
                {
                    preheader = p;
                    ++outside_preds;
                }
            }
            if (outside_preds != 1 || preheader == invalid_id)
            {
                continue;
            }
            BlockId succs[2];
            if (block_successors(func, preheader, succs) != 1
                || succs[0] != header)
            {
                continue;
            }

            // Find basic induction Phis in `header`: iv = phi [preheader:
            // init_c, latch: Add(iv, step_c)]
            struct IV
            {
                ValueId      phi_v;
                std::int64_t init;
                std::int64_t step;
            };

            std::vector<IV> ivs;
            for (InstId id : func.blocks[header].insts)
            {
                Inst const& ins = func.insts[id];
                if (ins.op != Op::Phi || ins.c != 2u || ins.type != Type::I64)
                {
                    continue;
                }
                ValueId v_init = invalid_id, v_next = invalid_id;
                for (std::uint32_t k = 0; k < 2; ++k)
                {
                    ValueId v = func.operands[ins.b + k * 2];
                    BlockId p = func.operands[ins.b + k * 2 + 1];
                    if (p == preheader)
                    {
                        v_init = v;
                    }
                    else if (p == latch)
                    {
                        v_next = v;
                    }
                }
                std::int64_t init_c = 0;
                if (v_init == invalid_id || v_next == invalid_id
                    || !get_const_i64(v_init, init_c))
                {
                    continue;
                }
                if (v_next >= func.values.size())
                {
                    continue;
                }
                InstId const next_id = func.values[v_next].def;
                if (next_id == invalid_id)
                {
                    continue;
                }
                Inst const& next_ins = func.insts[next_id];
                if (next_ins.op != Op::Add || next_ins.type != Type::I64)
                {
                    continue;
                }
                std::int64_t step_c = 0;
                if (next_ins.a == ins.dst && get_const_i64(next_ins.b, step_c))
                {
                    ivs.push_back(IV{ins.dst, init_c, step_c});
                }
                else if (
                    next_ins.b == ins.dst && get_const_i64(next_ins.a, step_c)
                )
                {
                    ivs.push_back(IV{ins.dst, init_c, step_c});
                }
            }
            if (ivs.empty())
            {
                continue;
            }

            // Scan loop blocks for `Mul(iv, C)` and `Mul(iv, iv)`
            for (BlockId b : cfg.rpo)
            {
                if (!in_loop[b])
                {
                    continue;
                }
                auto const inst_copy = func.blocks[b].insts;
                for (InstId id : inst_copy)
                {
                    Inst const ins = func.insts[id];
                    if (ins.op != Op::Mul || ins.type != Type::I64)
                    {
                        continue;
                    }
                    for (IV const& iv : ivs)
                    {
                        std::int64_t cval = 0;
                        bool         is_lin =
                            (ins.a == iv.phi_v && get_const_i64(ins.b, cval))
                            || (ins.b == iv.phi_v
                                && get_const_i64(ins.a, cval));
                        if (is_lin && cval != 0 && cval != 1)
                        {
                            auto const s_init_val = static_cast<std::int64_t>(
                                static_cast<std::uint64_t>(iv.init)
                                * static_cast<std::uint64_t>(cval)
                            );
                            auto const s_step_val = static_cast<std::int64_t>(
                                static_cast<std::uint64_t>(iv.step)
                                * static_cast<std::uint64_t>(cval)
                            );
                            Inst ci{};
                            ci.op   = Op::IConst;
                            ci.type = Type::I64;
                            ci.imm  = s_init_val;
                            Inst cs{};
                            cs.op   = Op::IConst;
                            cs.type = Type::I64;
                            cs.imm  = s_step_val;
                            ValueId const v_si =
                                emit_before_term(preheader, ci);
                            ValueId const v_ss =
                                emit_before_term(preheader, cs);

                            // Create Phi with placeholder for latch value, then
                            // patch after emitting Add
                            ValueId const s_phi = emit_phi2(
                                header,
                                Type::I64,
                                preheader,
                                v_si,
                                latch,
                                v_si
                            );
                            Inst add_s{};
                            add_s.op   = Op::Add;
                            add_s.type = Type::I64;
                            add_s.a    = s_phi;
                            add_s.b    = v_ss;
                            ValueId const s_next =
                                emit_before_term(latch, add_s);
                            Inst& phi_ins = func.insts[func.values[s_phi].def];
                            func.operands[phi_ins.b + 2] = s_next;

                            replace_uses(ins.dst, s_phi);
                            changed = true;
                            break;
                        }
                    }
                }
            }
        }
        return changed;
    }

    // ---- Periodic Modular Loop Folding (O2+) --------------------------------
    // Intelligent algebraic recognition: if a pure additive reduction loop
    //   for (i = 0; i < n; ++i) acc += f(i)
    // only reads `i` through bitmask-periodic operations `(i ^ k) & (P-1)` or
    // `i & (P-1)` with power-of-2 period P <= 1024, then f(i + P) == f(i) for
    // all i! We transform the O(N) loop into:
    //   if (n > P): sum_P = loop(0..P); acc = init + (n/P)*sum_P + loop(0..n%P)
    // reducing 100,000,000 iterations to <= 2047 iterations!
    inline bool periodic_loop_fold(Func& func)
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }

        auto const get_const_i64 = [&](ValueId v, std::int64_t& out) -> bool
        {
            if (v >= func.values.size())
            {
                return false;
            }
            InstId const di = func.values[v].def;
            if (di == invalid_id || di >= func.insts.size())
            {
                return false;
            }
            Inst const& ins = func.insts[di];
            if (ins.op == Op::IConst && ins.type == Type::I64)
            {
                out = ins.imm;
                return true;
            }
            return false;
        };

        bool changed = false;
        for (BlockId H : cfg.rpo)
        {
            // Expect simple 2-block loop: H (header: phis + cmp + condbr B, E)
            // and B (body: ... + br H)
            auto const& hi = func.blocks[H].insts;
            if (hi.size() < 4)
            {
                continue;
            }
            Inst const& hterm = func.insts[hi.back()];
            if (hterm.op != Op::CondBr)
            {
                continue;
            }
            BlockId const B = hterm.b;
            BlockId const E = hterm.c;
            if (B == H || E == H || B == E || B >= func.blocks.size())
            {
                continue;
            }
            auto const& bi = func.blocks[B].insts;
            if (bi.empty() || func.insts[bi.back()].op != Op::Br
                || func.insts[bi.back()].a != H)
            {
                continue;
            }
            if (cfg.preds(B).size() != 1 || cfg.preds(B)[0] != H)
            {
                continue;
            }

            // Find unique preheader P
            BlockId P         = invalid_id;
            int     out_preds = 0;
            for (BlockId pr : cfg.preds(H))
            {
                if (pr != B)
                {
                    P = pr;
                    ++out_preds;
                }
            }
            if (out_preds != 1 || P == invalid_id)
            {
                continue;
            }

            // Collect exactly 2 Phis in H: iv and acc
            struct Phi2
            {
                InstId  id;
                ValueId dst;
                ValueId init;
                ValueId next;
            };

            std::vector<Phi2> phis;
            bool              ok = true;
            for (InstId id : hi)
            {
                Inst const& ins = func.insts[id];
                if (ins.op != Op::Phi)
                {
                    continue;
                }
                if (ins.c != 2u || ins.type != Type::I64)
                {
                    ok = false;
                    break;
                }
                Phi2 p{id, ins.dst, invalid_id, invalid_id};
                for (std::uint32_t k = 0; k < 2; ++k)
                {
                    ValueId v  = func.operands[ins.b + k * 2];
                    BlockId pr = func.operands[ins.b + k * 2 + 1];
                    if (pr == P)
                    {
                        p.init = v;
                    }
                    else if (pr == B)
                    {
                        p.next = v;
                    }
                }
                if (p.init == invalid_id || p.next == invalid_id)
                {
                    ok = false;
                    break;
                }
                phis.push_back(p);
            }
            if (!ok || phis.size() != 2)
            {
                continue;
            }

            // Identify iv from CondBr's ICmp: `iv < limit` (SLt) with iv.init
            // == 0, iv.next == iv + 1
            if (hterm.a >= func.values.size())
            {
                continue;
            }
            InstId const cmp_id = func.values[hterm.a].def;
            if (cmp_id == invalid_id || func.insts[cmp_id].op != Op::ICmp)
            {
                continue;
            }
            Inst const& cmp = func.insts[cmp_id];
            if (static_cast<ICmp>(cmp.cc) != ICmp::SLt)
            {
                continue;
            }

            int iv_idx = -1;
            if (cmp.a == phis[0].dst)
            {
                iv_idx = 0;
            }
            else if (cmp.a == phis[1].dst)
            {
                iv_idx = 1;
            }
            else
            {
                continue;
            }

            Phi2 const    iv    = phis[static_cast<std::size_t>(iv_idx)];
            Phi2 const    acc   = phis[static_cast<std::size_t>(1 - iv_idx)];
            ValueId const limit = cmp.b;

            // Skip already-folded loops (bounded by Select, And mask, or small
            // constant <= 1024)
            if (limit < func.values.size()
                && func.values[limit].def != invalid_id)
            {
                Inst const& lim_ins = func.insts[func.values[limit].def];
                if (lim_ins.op == Op::Select || lim_ins.op == Op::And)
                {
                    continue;
                }
                if (lim_ins.op == Op::IConst && lim_ins.imm <= 1024)
                {
                    continue;
                }
            }

            std::int64_t iv0 = -1;
            if (!get_const_i64(iv.init, iv0) || iv0 != 0)
            {
                continue;
            }
            InstId const iv_next_id = func.values[iv.next].def;
            if (iv_next_id == invalid_id)
            {
                continue;
            }
            Inst const&  iv_next_ins = func.insts[iv_next_id];
            std::int64_t step        = 0;
            if (iv_next_ins.op != Op::Add || iv_next_ins.a != iv.dst
                || !get_const_i64(iv_next_ins.b, step) || step != 1)
            {
                continue;
            }

            // Check acc.next == Add(acc.dst, delta) (or Add(delta, acc.dst))
            InstId const acc_next_id = func.values[acc.next].def;
            if (acc_next_id == invalid_id)
            {
                continue;
            }
            Inst const& acc_next_ins = func.insts[acc_next_id];
            if (acc_next_ins.op != Op::Add)
            {
                continue;
            }
            ValueId delta = invalid_id;
            if (acc_next_ins.a == acc.dst)
            {
                delta = acc_next_ins.b;
            }
            else if (acc_next_ins.b == acc.dst)
            {
                delta = acc_next_ins.a;
            }
            else
            {
                continue;
            }

            // Verify body B is 100% pure (no calls, no memory ops) AND every
            // use of `iv.dst` (other than `iv_next_id` and `cmp_id`) is masked
            // by `& mask` with period P <= 1024! Allowed transparent wrappers
            // around `iv.dst` before `& mask`: Xor/Add/Sub with loop-invariant.
            std::vector<InstId> const   bi_copy = bi;
            std::unordered_set<ValueId> in_body_vals;
            for (InstId id : bi_copy)
            {
                if (func.insts[id].dst != invalid_id)
                {
                    in_body_vals.insert(func.insts[id].dst);
                }
            }
            bool pure_body = true;
            for (InstId id : bi_copy)
            {
                Inst const& ins = func.insts[id];
                if (ins.op == Op::Br)
                {
                    continue;
                }
                if ((op_flags(ins.op) & opf_pure) == 0u)
                {
                    pure_body = false;
                    break;
                }
                // acc.dst may ONLY be used by acc_next_id
                if (id != acc_next_id
                    && (ins.a == acc.dst || ins.b == acc.dst
                        || ins.c == acc.dst))
                {
                    pure_body = false;
                    break;
                }
            }
            if (!pure_body)
            {
                continue;
            }

            // Track values that carry unmasked `iv`: must ONLY be consumed by
            // `And(_, mask)` with mask = 2^k - 1 <= 1023
            std::unordered_set<ValueId> unmasked_iv;
            unmasked_iv.insert(iv.dst);
            std::uint64_t period      = 0;
            bool          periodic_ok = true;
            for (InstId id : bi_copy)
            {
                if (id == iv_next_id || func.insts[id].op == Op::Br)
                {
                    continue;
                }
                Inst const& ins    = func.insts[id];
                bool        uses_a = unmasked_iv.contains(ins.a);
                bool        uses_b = unmasked_iv.contains(ins.b);
                if (!uses_a && !uses_b)
                {
                    continue;
                }

                if (ins.op == Op::And)
                {
                    std::int64_t m     = 0;
                    ValueId      other = uses_a ? ins.b : ins.a;
                    if (get_const_i64(other, m) && m > 0 && m <= 1023
                        && ((static_cast<std::uint64_t>(m)
                             & (static_cast<std::uint64_t>(m) + 1ull))
                            == 0ull))
                    {
                        std::uint64_t p = static_cast<std::uint64_t>(m) + 1ull;
                        if (p > period)
                        {
                            period = p;
                        }
                        continue;  // masked! no longer unmasked_iv
                    }
                    periodic_ok = false;
                    break;
                }
                if (ins.op == Op::Xor || ins.op == Op::Add || ins.op == Op::Sub)
                {
                    ValueId other = uses_a ? ins.b : ins.a;
                    if (!in_body_vals.contains(other) && other != iv.dst
                        && other != acc.dst)
                    {
                        unmasked_iv.insert(ins.dst);
                        continue;
                    }
                }
                periodic_ok = false;
                break;
            }
            if (!periodic_ok || period == 0)
            {
                continue;
            }

            // Check that `iv.dst` is not used outside H and B (only `acc.dst`
            // is live out).
            bool iv_escapes = false;
            for (BlockId ob = 0; ob < func.blocks.size(); ++ob)
            {
                if (ob == H || ob == B)
                {
                    continue;
                }
                for (InstId id : func.blocks[ob].insts)
                {
                    Inst const& ins = func.insts[id];
                    if (ins.a == iv.dst || ins.b == iv.dst || ins.c == iv.dst)
                    {
                        iv_escapes = true;
                    }
                }
            }
            if (iv_escapes)
            {
                continue;
            }

            // ── Transform:
            // Split into:
            //   1. Check `limit <= P`: if so, run original loop directly (0
            //   overhead for small n).
            //   2. Otherwise:
            //      - Run original loop H/B for `0 .. P` -> gives `sum_P` (with
            //      init = 0)
            //      - `q = limit / P` (LShr), `rem = limit & (P - 1)` (And)
            //      - `base = acc.init + q * sum_P`
            //      - Run cloned tail loop H2/B2 for `0 .. rem` starting from
            //      `base` -> `final_acc`!
            //      - Replace uses of `acc.dst` in E+ with `final_acc`!
            auto new_val = [&](Type ty, Inst ins) -> std::pair<ValueId, InstId>
            {
                ValueId v = static_cast<ValueId>(func.values.size());
                InstId  i = static_cast<InstId>(func.insts.size());
                ins.dst   = v;
                ins.type  = ty;
                func.values.push_back({ty, i});
                func.insts.push_back(ins);
                return {v, i};
            };
            auto push_term = [&](BlockId blk, Inst ins)
            {
                InstId i = static_cast<InstId>(func.insts.size());
                func.insts.push_back(ins);
                func.blocks[blk].insts.push_back(i);
            };
            auto emit_phi = [&](BlockId blk,
                                Type    ty,
                                BlockId p0,
                                ValueId v0,
                                BlockId p1,
                                ValueId v1) -> ValueId
            {
                Inst ins{};
                ins.op = Op::Phi;
                ins.b  = static_cast<std::uint32_t>(func.operands.size());
                ins.c  = 2u;
                func.operands.push_back(v0);
                func.operands.push_back(p0);
                func.operands.push_back(v1);
                func.operands.push_back(p1);
                auto [v, id] = new_val(ty, ins);
                func.blocks[blk].insts.push_back(id);
                return v;
            };

            // Compute shift = log2(period)
            std::int64_t shift = 0;
            while ((1ull << shift) < period)
            {
                ++shift;
            }

            // Create new blocks:
            //   Mid  : computes base = acc.init + (limit >> shift) * (sum_P -
            //   acc.init), rem = limit & (P - 1), br H2 H2   : tail loop header
            //   (0 .. rem) B2   : cloned body of B Merge: merges original acc
            //   (if limit <= P? no: we always clamp H's limit to min(limit, P)
            //   ->
            //          EVEN SIMPLER: in P, emit `cP = P`, `n_pos = limit > 0 ?
            //          limit : 0`, `use_fast = limit > P`, `h1_lim = use_fast ?
            //          P : limit`; actually simplest 100%-exact 2-path: In H:
            //          change limit to `min_lim = Select(limit > P, P, limit)`!
            //          Wait: if `limit <= P`, `q = 0`, `rem = 0`!
            //          Let's check: if `limit <= P`, H runs `0..limit` giving
            //          `acc_after_H = acc.init + sum(0..limit)`! If `limit >
            //          P`, H runs `0..P` giving `acc_after_H = acc.init +
            //          sum_P`! Then in Mid (inserted between H and E!):
            //            `sum_P = acc_after_H - acc.init`
            //            `extra_q = (limit - P) >> shift`  (number of
            //            ADDITIONAL full periods after the 1st!) `rem     =
            //            limit & (P - 1)`       (only when limit > P, else 0!)
            //            Wait: if limit <= P, jump straight to Merge with
            //            `acc_after_H`! If limit > P:
            //              `base = acc_after_H + ((limit >> shift) - 1) *
            //              sum_P` run tail loop H2/B2 for `0 .. (limit & (P -
            //              1))` starting at `base`!
            // Snapshot H's terminator BEFORE mutating `func.blocks`
            InstId const h_term_id_saved = hi.back();

            BlockId const Mid = static_cast<BlockId>(func.blocks.size());
            func.blocks.emplace_back();
            BlockId const MidCalc = static_cast<BlockId>(func.blocks.size());
            func.blocks.emplace_back();
            BlockId const H2 = static_cast<BlockId>(func.blocks.size());
            func.blocks.emplace_back();
            BlockId const B2 = static_cast<BlockId>(func.blocks.size());
            func.blocks.emplace_back();
            BlockId const Merge = static_cast<BlockId>(func.blocks.size());
            func.blocks.emplace_back();

            // 1. In Preheader P (before terminator): compute `is_big = limit >
            // P`, `h1_lim = Select(is_big, P, limit)`
            auto&  pi        = func.blocks[P].insts;
            InstId p_term_id = pi.back();
            pi.pop_back();
            auto [v_cP, i_cP] = new_val(
                Type::I64,
                Inst{.op = Op::IConst, .imm = static_cast<std::int64_t>(period)}
            );
            pi.push_back(i_cP);
            Inst cmp_big{};
            cmp_big.op          = Op::ICmp;
            cmp_big.cc          = static_cast<std::uint8_t>(ICmp::SGt);
            cmp_big.a           = limit;
            cmp_big.b           = v_cP;
            auto [v_big, i_big] = new_val(Type::I1, cmp_big);
            pi.push_back(i_big);
            Inst sel_lim{};
            sel_lim.op              = Op::Select;
            sel_lim.a               = v_big;
            sel_lim.b               = v_cP;
            sel_lim.c               = limit;
            auto [v_h1lim, i_h1lim] = new_val(Type::I64, sel_lim);
            pi.push_back(i_h1lim);
            pi.push_back(p_term_id);

            // Update H's cmp to compare `iv < v_h1lim` and H's exit edge E ->
            // Mid
            func.insts[cmp_id].b          = v_h1lim;
            func.insts[h_term_id_saved].c = Mid;

            // 2. Mid: if (!v_big) br Merge; else compute base & rem, br H2
            push_term(
                Mid,
                Inst{.op = Op::CondBr, .a = v_big, .b = MidCalc, .c = Merge}
            );

            // MidCalc:
            auto [v_sh, i_sh] =
                new_val(Type::I64, Inst{.op = Op::IConst, .imm = shift});
            auto [v_mask, i_mask] = new_val(
                Type::I64,
                Inst{
                    .op  = Op::IConst,
                    .imm = static_cast<std::int64_t>(period - 1)
                }
            );
            auto [v_one, i_one] =
                new_val(Type::I64, Inst{.op = Op::IConst, .imm = 1});
            auto [v_zero, i_zero] =
                new_val(Type::I64, Inst{.op = Op::IConst, .imm = 0});
            auto [v_sumP, i_sumP] = new_val(
                Type::I64,
                Inst{.op = Op::Sub, .a = acc.dst, .b = acc.init}
            );
            auto [v_q, i_q] =
                new_val(Type::I64, Inst{.op = Op::LShr, .a = limit, .b = v_sh});
            auto [v_qm1, i_qm1] =
                new_val(Type::I64, Inst{.op = Op::Sub, .a = v_q, .b = v_one});
            auto [v_add, i_add] = new_val(
                Type::I64,
                Inst{.op = Op::Mul, .a = v_qm1, .b = v_sumP}
            );
            auto [v_base, i_base] = new_val(
                Type::I64,
                Inst{.op = Op::Add, .a = acc.dst, .b = v_add}
            );
            auto [v_rem, i_rem] = new_val(
                Type::I64,
                Inst{.op = Op::And, .a = limit, .b = v_mask}
            );
            for (InstId x :
                 {i_sh,
                  i_mask,
                  i_one,
                  i_zero,
                  i_sumP,
                  i_q,
                  i_qm1,
                  i_add,
                  i_base,
                  i_rem})
            {
                func.blocks[MidCalc].insts.push_back(x);
            }
            push_term(MidCalc, Inst{.op = Op::Br, .a = H2});

            // 3. H2: tail loop header (0 .. v_rem)
            ValueId const iv2_phi =
                emit_phi(H2, Type::I64, MidCalc, v_zero, B2, v_zero);
            ValueId const acc2_phi =
                emit_phi(H2, Type::I64, MidCalc, v_base, B2, v_base);
            Inst cmp2{};
            cmp2.op               = Op::ICmp;
            cmp2.cc               = static_cast<std::uint8_t>(ICmp::SLt);
            cmp2.a                = iv2_phi;
            cmp2.b                = v_rem;
            auto [v_cmp2, i_cmp2] = new_val(Type::I1, cmp2);
            func.blocks[H2].insts.push_back(i_cmp2);
            push_term(
                H2,
                Inst{.op = Op::CondBr, .a = v_cmp2, .b = B2, .c = Merge}
            );

            // 4. B2: clone all non-terminator instructions from B, remapping
            // iv.dst -> iv2_phi, acc.dst -> acc2_phi
            std::unordered_map<ValueId, ValueId> remap;
            remap[iv.dst]  = iv2_phi;
            remap[acc.dst] = acc2_phi;
            auto map_v     = [&](ValueId v) -> ValueId
            {
                auto it = remap.find(v);
                return (it != remap.end()) ? it->second : v;
            };
            for (InstId id : bi_copy)
            {
                Inst ins = func.insts[id];
                if (ins.op == Op::Br)
                {
                    continue;
                }
                ValueId const old_dst = ins.dst;
                ins.a                 = map_v(ins.a);
                ins.b                 = map_v(ins.b);
                if (ins.op == Op::Select)
                {
                    ins.c = map_v(ins.c);
                }
                auto [nv, nid] = new_val(ins.type, ins);
                func.blocks[B2].insts.push_back(nid);
                if (old_dst != invalid_id)
                {
                    remap[old_dst] = nv;
                }
            }
            push_term(B2, Inst{.op = Op::Br, .a = H2});

            // Patch H2 Phi back-edge operands
            func.operands[func.insts[func.values[iv2_phi].def].b + 2] =
                map_v(iv.next);
            func.operands[func.insts[func.values[acc2_phi].def].b + 2] =
                map_v(acc.next);

            // 5. Merge: phi [Mid: acc.dst, H2: acc2_phi], br E
            ValueId const merged_acc =
                emit_phi(Merge, Type::I64, Mid, acc.dst, H2, acc2_phi);
            push_term(Merge, Inst{.op = Op::Br, .a = E});

            // Replace uses of `acc.dst` outside {H, B, Mid, MidCalc, H2, B2,
            // Merge} with `merged_acc` and patch any Phis in E that expected
            // predecessor H -> Merge!
            for (BlockId ob = 0; ob < func.blocks.size(); ++ob)
            {
                if (ob == H || ob == B || ob == Mid || ob == MidCalc || ob == H2
                    || ob == B2 || ob == Merge)
                {
                    continue;
                }
                for (InstId id : func.blocks[ob].insts)
                {
                    Inst& ins = func.insts[id];
                    if (ins.op == Op::Phi)
                    {
                        for (std::uint32_t k = 0; k < ins.c; ++k)
                        {
                            if (ob == E
                                && func.operands[ins.b + k * 2 + 1] == H)
                            {
                                func.operands[ins.b + k * 2 + 1] = Merge;
                            }
                            if (func.operands[ins.b + k * 2] == acc.dst)
                            {
                                func.operands[ins.b + k * 2] = merged_acc;
                            }
                        }
                    }
                    else if (ins.op == Op::Call)
                    {
                        if (ins.imm < 0 && ins.a == acc.dst)
                        {
                            ins.a = merged_acc;
                        }
                        for (std::uint32_t k = 0; k < ins.c; ++k)
                        {
                            if (func.operands[ins.b + k] == acc.dst)
                            {
                                func.operands[ins.b + k] = merged_acc;
                            }
                        }
                    }
                    else
                    {
                        if (ins.a == acc.dst)
                        {
                            ins.a = merged_acc;
                        }
                        if (ins.b == acc.dst && ins.op != Op::CondBr)
                        {
                            ins.b = merged_acc;
                        }
                        if (ins.c == acc.dst && ins.op != Op::CondBr)
                        {
                            ins.c = merged_acc;
                        }
                    }
                }
            }

            changed = true;
            break;  // CFG mutated; re-run in next opt round
        }
        return changed;
    }

    // ---- Counted Inner-Loop Unrolling (4x / 8x) -----------------------------
    // Unrolls single-block canonical counted loops (`for (i = init; i < lim;
    // ++i)`) into a bottom-tested U-way main loop (`iv != main_end`) plus a
    // bottom-tested scalar epilogue loop (`iv != lim`). Enables affine LCG
    // collapse (8x), hides loop branch/IV overhead, and exposes ILP across
    // iterations.
    inline bool unroll_counted_loops(Func& func, bool aggressive = true)
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }
        auto const nb = static_cast<std::uint32_t>(func.blocks.size());

        std::vector<BlockId> def_block(func.values.size(), invalid_id);
        for (BlockId b = 0; b < nb; ++b)
        {
            for (InstId id : func.blocks[b].insts)
            {
                ValueId const d = func.insts[id].dst;
                if (d < def_block.size())
                {
                    def_block[d] = b;
                }
            }
        }

        auto const_i64 = [&](ValueId v, std::int64_t& out) -> bool
        {
            if (v >= func.values.size())
            {
                return false;
            }
            InstId const d = func.values[v].def;
            if (d >= func.insts.size() || func.insts[d].op != Op::IConst)
            {
                return false;
            }
            out = func.insts[d].imm;
            return true;
        };

        auto can_clone_op = [](Op op) noexcept -> bool
        {
            switch (op)
            {
                case Op::IConst:
                case Op::FConst:
                case Op::SymAddr:
                case Op::Add:
                case Op::Sub:
                case Op::Mul:
                case Op::UMulHi:
                case Op::PopCnt:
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
                case Op::FNeg:
                case Op::ICmp:
                case Op::FCmp:
                case Op::Select:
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
                case Op::Store:
                    return true;
                default:
                    return false;
            }
        };

        bool any_changed = false;
        // At most 8 loops unrolled per function to keep code size bounded.
        for (int unroll_budget = 0; unroll_budget < 8; ++unroll_budget)
        {
            if (unroll_budget > 0)
            {
                if (!cfg.build(func))
                {
                    break;
                }
                def_block.assign(func.values.size(), invalid_id);
                for (BlockId b = 0; b < func.blocks.size(); ++b)
                {
                    for (InstId id : func.blocks[b].insts)
                    {
                        ValueId const d = func.insts[id].dst;
                        if (d < def_block.size())
                        {
                            def_block[d] = b;
                        }
                    }
                }
            }
            bool       did_one = false;
            auto const cur_nb  = static_cast<std::uint32_t>(func.blocks.size());

            for (BlockId H = 0; H < cur_nb; ++H)
            {
                auto const& h_insts = func.blocks[H].insts;
                if (h_insts.size() < 2)
                {
                    continue;
                }
                auto const hpreds = cfg.preds(H);
                if (hpreds.size() != 2)
                {
                    continue;
                }

                Inst const hterm = func.insts[h_insts.back()];
                if (hterm.op != Op::CondBr || hterm.b == hterm.c)
                {
                    continue;
                }
                if (hterm.a >= func.values.size())
                {
                    continue;
                }
                InstId const cmp_id = func.values[hterm.a].def;
                if (cmp_id >= func.insts.size()
                    || cmp_id != h_insts[h_insts.size() - 2])
                {
                    continue;
                }
                Inst const cmp_ins = func.insts[cmp_id];
                if (cmp_ins.op != Op::ICmp)
                {
                    continue;
                }

                auto    cc = static_cast<ICmp>(cmp_ins.cc);
                BlockId B  = invalid_id;
                BlockId E  = invalid_id;
                if (cc == ICmp::SLt || cc == ICmp::ULt)
                {
                    B = hterm.b;
                    E = hterm.c;
                }
                else if (cc == ICmp::SGe || cc == ICmp::UGe)
                {
                    B  = hterm.c;
                    E  = hterm.b;
                    cc = (cc == ICmp::SGe) ? ICmp::SLt : ICmp::ULt;
                }
                else
                {
                    continue;
                }
                if (B == H || E == H || B == E || B >= cur_nb || E >= cur_nb)
                {
                    continue;
                }

                // H must contain ONLY Phis before cmp + condbr.
                bool h_clean = true;
                for (std::size_t i = 0; i + 2 < h_insts.size(); ++i)
                {
                    if (func.insts[h_insts[i]].op != Op::Phi)
                    {
                        h_clean = false;
                        break;
                    }
                }
                if (!h_clean)
                {
                    continue;
                }

                // B must be the sole latch predecessor of H, single-pred, no
                // Phis, ending in Br(H).
                BlockId Pre = invalid_id;
                if (hpreds[0] == B)
                {
                    Pre = hpreds[1];
                }
                else if (hpreds[1] == B)
                {
                    Pre = hpreds[0];
                }
                else
                {
                    continue;
                }
                if (Pre == H || Pre == B)
                {
                    continue;
                }

                if (cfg.preds(B).size() != 1 || cfg.preds(B)[0] != H)
                {
                    continue;
                }
                auto const& b_insts = func.blocks[B].insts;
                if (b_insts.size() < 2)
                {
                    continue;
                }
                Inst const bterm = func.insts[b_insts.back()];
                if (bterm.op != Op::Br || bterm.a != H)
                {
                    continue;
                }

                std::size_t const body_len = b_insts.size() - 1;
                if (body_len > (aggressive ? 32u : 16u))
                {
                    continue;
                }

                bool body_ok = true;
                bool has_mem = false;
                for (std::size_t i = 0; i < body_len; ++i)
                {
                    Op const op = func.insts[b_insts[i]].op;
                    if (!can_clone_op(op))
                    {
                        body_ok = false;
                        break;
                    }
                    if (op == Op::Load || op == Op::Store)
                    {
                        has_mem = true;
                    }
                }
                if (!body_ok)
                {
                    continue;
                }

                // Collect H Phis.
                struct LoopPhi
                {
                    ValueId dst  = invalid_id;
                    Type    type = Type::Void;
                    ValueId init = invalid_id;
                    ValueId next = invalid_id;
                };

                std::vector<LoopPhi> phis;
                for (std::size_t i = 0; i + 2 < h_insts.size(); ++i)
                {
                    Inst const& pi = func.insts[h_insts[i]];
                    if (pi.c != 2)
                    {
                        body_ok = false;
                        break;
                    }
                    ValueId iv = invalid_id, nv = invalid_id;
                    for (std::uint32_t k = 0; k < 2; ++k)
                    {
                        ValueId const v = func.operands[pi.b + k * 2];
                        BlockId const p = func.operands[pi.b + k * 2 + 1];
                        if (p == Pre)
                        {
                            iv = v;
                        }
                        else if (p == B)
                        {
                            nv = v;
                        }
                    }
                    if (iv == invalid_id || nv == invalid_id)
                    {
                        body_ok = false;
                        break;
                    }
                    phis.push_back({pi.dst, pi.type, iv, nv});
                }
                if (!body_ok || phis.empty())
                {
                    continue;
                }

                // Find counted IV: cmp_ins.a is one of phis, cmp_ins.b is
                // loop-invariant, and IV next is Add(iv, 1).
                int iv_idx = -1;
                for (std::size_t k = 0; k < phis.size(); ++k)
                {
                    if (phis[k].dst == cmp_ins.a)
                    {
                        iv_idx = static_cast<int>(k);
                        break;
                    }
                }
                if (iv_idx < 0)
                {
                    continue;
                }
                Type const iv_ty = phis[iv_idx].type;
                if (iv_ty != Type::I32 && iv_ty != Type::I64)
                {
                    continue;
                }

                ValueId const limit = cmp_ins.b;
                if (limit >= def_block.size())
                {
                    continue;
                }
                if (def_block[limit] == H || def_block[limit] == B)
                {
                    continue;
                }

                ValueId const iv_next_orig = phis[iv_idx].next;
                if (iv_next_orig >= func.values.size())
                {
                    continue;
                }
                InstId const iv_next_def = func.values[iv_next_orig].def;
                if (iv_next_def >= func.insts.size())
                {
                    continue;
                }
                Inst const iv_add = func.insts[iv_next_def];
                if (iv_add.op != Op::Add)
                {
                    continue;
                }
                std::int64_t step_val = 0;
                bool const   step_ok =
                    (iv_add.a == phis[iv_idx].dst
                     && const_i64(iv_add.b, step_val) && step_val == 1)
                    || (iv_add.b == phis[iv_idx].dst
                        && const_i64(iv_add.a, step_val) && step_val == 1);
                if (!step_ok)
                {
                    continue;
                }

                // Choose unroll factor U (16 for tiny pure loops like LCG,
                // 8 for small pure loops, 4 otherwise).
                std::uint32_t const U = (!has_mem && body_len <= 4u)   ? 16u
                                        : (!has_mem && body_len <= 8u) ? 8u
                                                                       : 4u;

                // Helper lambdas to emit instructions & Phis into newly created
                // blocks.
                auto emit_in = [&](BlockId blk, Inst ins) -> ValueId
                {
                    auto const vid = static_cast<ValueId>(func.values.size());
                    auto const iid = static_cast<InstId>(func.insts.size());
                    ins.dst        = vid;
                    func.values.push_back(ValueInfo{ins.type, iid});
                    func.insts.push_back(ins);
                    func.blocks[blk].insts.push_back(iid);
                    return vid;
                };
                auto emit_void = [&](BlockId blk, Inst ins)
                {
                    auto const iid = static_cast<InstId>(func.insts.size());
                    ins.dst        = invalid_id;
                    func.insts.push_back(ins);
                    func.blocks[blk].insts.push_back(iid);
                };
                auto emit_phi2 = [&](BlockId blk,
                                     Type    ty,
                                     BlockId p0,
                                     ValueId v0,
                                     BlockId p1,
                                     ValueId v1) -> ValueId
                {
                    auto const base =
                        static_cast<std::uint32_t>(func.operands.size());
                    func.operands.push_back(v0);
                    func.operands.push_back(p0);
                    func.operands.push_back(v1);
                    func.operands.push_back(p1);
                    return emit_in(
                        blk,
                        Inst{.op = Op::Phi, .type = ty, .b = base, .c = 2}
                    );
                };
                auto emit_phi3 = [&](BlockId blk,
                                     Type    ty,
                                     BlockId p0,
                                     ValueId v0,
                                     BlockId p1,
                                     ValueId v1,
                                     BlockId p2,
                                     ValueId v2) -> ValueId
                {
                    auto const base =
                        static_cast<std::uint32_t>(func.operands.size());
                    func.operands.push_back(v0);
                    func.operands.push_back(p0);
                    func.operands.push_back(v1);
                    func.operands.push_back(p1);
                    func.operands.push_back(v2);
                    func.operands.push_back(p2);
                    return emit_in(
                        blk,
                        Inst{.op = Op::Phi, .type = ty, .b = base, .c = 3}
                    );
                };
                auto emit_ic =
                    [&](BlockId blk, Type ty, std::int64_t v) -> ValueId
                {
                    std::uint64_t const m =
                        (ty == Type::I32)
                            ? (static_cast<std::uint64_t>(v) & 0xFFFFFFFFull)
                            : static_cast<std::uint64_t>(v);
                    return emit_in(
                        blk,
                        Inst{
                            .op   = Op::IConst,
                            .type = ty,
                            .imm  = static_cast<std::int64_t>(m)
                        }
                    );
                };

                // Copy original body instruction list before mutating
                // func.blocks.
                std::vector<InstId> const orig_body(
                    b_insts.begin(),
                    b_insts.begin() + body_len
                );
                std::size_t const np = phis.size();

                // Allocate new blocks: PreMain, MainH, EpiCheck, EpiH,
                // ExitMerge.
                auto new_blk = [&]() -> BlockId
                {
                    auto const id = static_cast<BlockId>(func.blocks.size());
                    func.blocks.emplace_back();
                    return id;
                };
                BlockId const PreMain   = new_blk();
                BlockId const MainH     = new_blk();
                BlockId const EpiCheck  = new_blk();
                BlockId const EpiH      = new_blk();
                BlockId const ExitMerge = new_blk();

                // 1. Rewrite H as entry guard: if (iv0 < limit) PreMain else
                // ExitMerge.
                func.blocks[H].insts.clear();
                ValueId const entry_cmp = emit_in(
                    H,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(cc),
                        .a    = phis[iv_idx].init,
                        .b    = limit,
                    }
                );
                emit_void(
                    H,
                    Inst{
                        .op = Op::CondBr,
                        .a  = entry_cmp,
                        .b  = PreMain,
                        .c  = ExitMerge
                    }
                );

                // 2. PreMain: trip = limit - iv0; main_trips = trip & ~(U-1);
                //    main_end = iv0 + main_trips; if (main_trips != 0) MainH
                //    else EpiCheck
                ValueId const trip = emit_in(
                    PreMain,
                    Inst{
                        .op   = Op::Sub,
                        .type = iv_ty,
                        .a    = limit,
                        .b    = phis[iv_idx].init,
                    }
                );
                ValueId const mask_c =
                    emit_ic(PreMain, iv_ty, ~static_cast<std::int64_t>(U - 1u));
                ValueId const main_trips = emit_in(
                    PreMain,
                    Inst{
                        .op   = Op::And,
                        .type = iv_ty,
                        .a    = trip,
                        .b    = mask_c,
                    }
                );
                ValueId const main_end = emit_in(
                    PreMain,
                    Inst{
                        .op   = Op::Add,
                        .type = iv_ty,
                        .a    = phis[iv_idx].init,
                        .b    = main_trips,
                    }
                );
                ValueId const zero_c   = emit_ic(PreMain, iv_ty, 0);
                ValueId const has_main = emit_in(
                    PreMain,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(ICmp::Ne),
                        .a    = main_trips,
                        .b    = zero_c,
                    }
                );
                emit_void(
                    PreMain,
                    Inst{
                        .op = Op::CondBr,
                        .a  = has_main,
                        .b  = MainH,
                        .c  = EpiCheck
                    }
                );

                // 3. MainH: U-way unrolled bottom-tested loop.
                std::vector<ValueId> m_phis(np);
                for (std::size_t k = 0; k < np; ++k)
                {
                    m_phis[k] = emit_phi2(
                        MainH,
                        phis[k].type,
                        PreMain,
                        phis[k].init,
                        MainH,
                        phis[k].init
                    );
                }

                auto clone_body = [&](
                                      BlockId                     target_blk,
                                      std::vector<ValueId> const& cur_phi_vals
                                  ) -> std::vector<ValueId>
                {
                    std::unordered_map<ValueId, ValueId> vmap;
                    vmap.reserve(np + orig_body.size());
                    for (std::size_t k = 0; k < np; ++k)
                    {
                        vmap[phis[k].dst] = cur_phi_vals[k];
                    }
                    auto map_v = [&](ValueId v) -> ValueId
                    {
                        auto it = vmap.find(v);
                        return it != vmap.end() ? it->second : v;
                    };
                    for (InstId oid : orig_body)
                    {
                        Inst copy = func.insts[oid];
                        detail::visit_slots(
                            func,
                            copy,
                            [&](std::uint32_t& slot, std::uint32_t) noexcept
                            {
                                slot = map_v(slot);
                            }
                        );
                        if (copy.dst != invalid_id)
                        {
                            ValueId const nv = emit_in(target_blk, copy);
                            vmap[func.insts[oid].dst] = nv;
                        }
                        else
                        {
                            emit_void(target_blk, copy);
                        }
                    }
                    std::vector<ValueId> next_vals(np);
                    for (std::size_t k = 0; k < np; ++k)
                    {
                        next_vals[k] = map_v(phis[k].next);
                    }
                    return next_vals;
                };

                std::vector<ValueId> cur_m = m_phis;
                for (std::uint32_t u = 0; u < U; ++u)
                {
                    cur_m = clone_body(MainH, cur_m);
                }
                for (std::size_t k = 0; k < np; ++k)
                {
                    Inst const& pi = func.insts[func.values[m_phis[k]].def];
                    func.operands[pi.b + 2] = cur_m[k];
                }
                ValueId const main_cont = emit_in(
                    MainH,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(ICmp::Ne),
                        .a    = cur_m[iv_idx],
                        .b    = main_end,
                    }
                );
                emit_void(
                    MainH,
                    Inst{
                        .op = Op::CondBr,
                        .a  = main_cont,
                        .b  = MainH,
                        .c  = EpiCheck
                    }
                );

                // 4. EpiCheck: merge PreMain and MainH, check iv != limit.
                std::vector<ValueId> epi_in(np);
                for (std::size_t k = 0; k < np; ++k)
                {
                    epi_in[k] = emit_phi2(
                        EpiCheck,
                        phis[k].type,
                        PreMain,
                        phis[k].init,
                        MainH,
                        cur_m[k]
                    );
                }
                ValueId const has_epi = emit_in(
                    EpiCheck,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(ICmp::Ne),
                        .a    = epi_in[iv_idx],
                        .b    = limit,
                    }
                );
                emit_void(
                    EpiCheck,
                    Inst{
                        .op = Op::CondBr,
                        .a  = has_epi,
                        .b  = EpiH,
                        .c  = ExitMerge
                    }
                );

                // 5. EpiH: 1-way bottom-tested scalar epilogue loop.
                std::vector<ValueId> e_phis(np);
                for (std::size_t k = 0; k < np; ++k)
                {
                    e_phis[k] = emit_phi2(
                        EpiH,
                        phis[k].type,
                        EpiCheck,
                        epi_in[k],
                        EpiH,
                        epi_in[k]
                    );
                }
                std::vector<ValueId> const cur_e = clone_body(EpiH, e_phis);
                for (std::size_t k = 0; k < np; ++k)
                {
                    Inst const& pi = func.insts[func.values[e_phis[k]].def];
                    func.operands[pi.b + 2] = cur_e[k];
                }
                ValueId const epi_cont = emit_in(
                    EpiH,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(ICmp::Ne),
                        .a    = cur_e[iv_idx],
                        .b    = limit,
                    }
                );
                emit_void(
                    EpiH,
                    Inst{
                        .op = Op::CondBr,
                        .a  = epi_cont,
                        .b  = EpiH,
                        .c  = ExitMerge
                    }
                );

                // 6. ExitMerge: merge H (0 trips), EpiCheck, and EpiH, then
                // Br(E).
                std::vector<ValueId> final_vals(np);
                for (std::size_t k = 0; k < np; ++k)
                {
                    final_vals[k] = emit_phi3(
                        ExitMerge,
                        phis[k].type,
                        H,
                        phis[k].init,
                        EpiCheck,
                        epi_in[k],
                        EpiH,
                        cur_e[k]
                    );
                }
                emit_void(ExitMerge, Inst{.op = Op::Br, .a = E});

                // Clear dead original body B.
                func.blocks[B].insts.clear();

                // Rewrite uses of original H Phi values outside the newly
                // created loop blocks, and patch Phi edges in E from H ->
                // ExitMerge.
                std::unordered_map<ValueId, ValueId> out_map;
                for (std::size_t k = 0; k < np; ++k)
                {
                    out_map[phis[k].dst] = final_vals[k];
                }

                for (BlockId ob = 0; ob < func.blocks.size(); ++ob)
                {
                    if (ob == H || ob == B || ob == PreMain || ob == MainH
                        || ob == EpiCheck || ob == EpiH || ob == ExitMerge)
                    {
                        continue;
                    }
                    for (InstId id : func.blocks[ob].insts)
                    {
                        Inst& ins = func.insts[id];
                        if (ins.op == Op::Phi)
                        {
                            for (std::uint32_t k = 0; k < ins.c; ++k)
                            {
                                if (ob == E
                                    && func.operands[ins.b + k * 2 + 1] == H)
                                {
                                    func.operands[ins.b + k * 2 + 1] =
                                        ExitMerge;
                                }
                                auto it =
                                    out_map.find(func.operands[ins.b + k * 2]);
                                if (it != out_map.end())
                                {
                                    func.operands[ins.b + k * 2] = it->second;
                                }
                            }
                        }
                        else
                        {
                            detail::visit_slots(
                                func,
                                ins,
                                [&](std::uint32_t& slot, std::uint32_t) noexcept
                                {
                                    auto it = out_map.find(slot);
                                    if (it != out_map.end())
                                    {
                                        slot = it->second;
                                    }
                                }
                            );
                        }
                    }
                }

                any_changed = true;
                did_one     = true;
                break;
            }
            if (!did_one)
            {
                break;
            }
        }
        return any_changed;
    }

    // ---- PopCount Idiom Folding (Kernighan loop -> Op::PopCnt) --------------
    // Recognizes `while (v != 0) { v = v & (v - 1); acc = acc + 1; }`
    // and replaces the loop with `acc += PopCnt(v)`.
    inline bool popcnt_idiom_fold(Func& func)
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }

        auto const_i64 = [&](ValueId v, std::int64_t& out) -> bool
        {
            if (v >= func.values.size())
            {
                return false;
            }
            InstId const d = func.values[v].def;
            if (d >= func.insts.size() || func.insts[d].op != Op::IConst)
            {
                return false;
            }
            out = func.insts[d].imm;
            return true;
        };

        bool any_changed = false;
        for (int budget = 0; budget < 8; ++budget)
        {
            if (budget > 0 && !cfg.build(func))
            {
                break;
            }
            bool       did_one = false;
            auto const nb      = static_cast<std::uint32_t>(func.blocks.size());

            for (BlockId H = 0; H < nb; ++H)
            {
                auto const& h_insts = func.blocks[H].insts;
                if (h_insts.size() != 4u)
                {
                    continue;  // 2 phis + icmp + condbr
                }
                auto const hpreds = cfg.preds(H);
                if (hpreds.size() != 2u)
                {
                    continue;
                }

                Inst const& p0    = func.insts[h_insts[0]];
                Inst const& p1    = func.insts[h_insts[1]];
                Inst const& cmp   = func.insts[h_insts[2]];
                Inst const& hterm = func.insts[h_insts[3]];
                if (p0.op != Op::Phi || p1.op != Op::Phi || p0.c != 2u
                    || p1.c != 2u || cmp.op != Op::ICmp
                    || hterm.op != Op::CondBr || hterm.a != cmp.dst)
                {
                    continue;
                }

                auto const cc = static_cast<ICmp>(cmp.cc);
                BlockId    B = invalid_id, E = invalid_id;
                if (cc == ICmp::Ne)
                {
                    B = hterm.b;
                    E = hterm.c;
                }
                else if (cc == ICmp::Eq)
                {
                    B = hterm.c;
                    E = hterm.b;
                }
                else
                {
                    continue;
                }

                if (B == H || E == H || B == E || B >= nb || E >= nb)
                {
                    continue;
                }
                BlockId Pre = invalid_id;
                if (hpreds[0] == B)
                {
                    Pre = hpreds[1];
                }
                else if (hpreds[1] == B)
                {
                    Pre = hpreds[0];
                }
                else
                {
                    continue;
                }

                if (cfg.preds(B).size() != 1u || cfg.preds(B)[0] != H)
                {
                    continue;
                }
                auto const& b_insts = func.blocks[B].insts;
                if (b_insts.size() < 2u || b_insts.size() > 10u)
                {
                    continue;
                }
                Inst const& bterm = func.insts[b_insts.back()];
                if (bterm.op != Op::Br || bterm.a != H)
                {
                    continue;
                }

                // Ensure body has no side effects.
                bool body_pure = true;
                for (std::size_t i = 0; i + 1 < b_insts.size(); ++i)
                {
                    if ((op_flags(func.insts[b_insts[i]].op) & opf_side) != 0)
                    {
                        body_pure = false;
                        break;
                    }
                }
                if (!body_pure)
                {
                    continue;
                }

                // Match cmp(v_phi, 0).
                std::int64_t cz    = 0;
                ValueId      v_val = invalid_id;
                if (const_i64(cmp.b, cz) && cz == 0)
                {
                    v_val = cmp.a;
                }
                else if (const_i64(cmp.a, cz) && cz == 0)
                {
                    v_val = cmp.b;
                }
                else
                {
                    continue;
                }

                Inst const* vp = nullptr;
                Inst const* ap = nullptr;
                if (p0.dst == v_val)
                {
                    vp = &p0;
                    ap = &p1;
                }
                else if (p1.dst == v_val)
                {
                    vp = &p1;
                    ap = &p0;
                }
                else
                {
                    continue;
                }

                if (vp->type != Type::I32 && vp->type != Type::I64)
                {
                    continue;
                }
                if (ap->type != Type::I32 && ap->type != Type::I64)
                {
                    continue;
                }

                auto extract_phi = [&](Inst const& pi,
                                       ValueId&    init_v,
                                       ValueId&    next_v) -> bool
                {
                    init_v = invalid_id;
                    next_v = invalid_id;
                    for (std::uint32_t k = 0; k < 2u; ++k)
                    {
                        ValueId const v = func.operands[pi.b + k * 2u];
                        BlockId const p = func.operands[pi.b + k * 2u + 1u];
                        if (p == Pre)
                        {
                            init_v = v;
                        }
                        else if (p == B)
                        {
                            next_v = v;
                        }
                    }
                    return init_v != invalid_id && next_v != invalid_id;
                };
                ValueId v_init{}, v_next{}, a_init{}, a_next{};
                if (!extract_phi(*vp, v_init, v_next)
                    || !extract_phi(*ap, a_init, a_next))
                {
                    continue;
                }

                // Check v_next = And(v_phi, v_phi - 1)
                auto is_v_minus_1 = [&](ValueId x) -> bool
                {
                    if (x >= func.values.size())
                    {
                        return false;
                    }
                    InstId const d = func.values[x].def;
                    if (d >= func.insts.size())
                    {
                        return false;
                    }
                    Inst const&  ins = func.insts[d];
                    std::int64_t k   = 0;
                    if (ins.op == Op::Sub && ins.a == vp->dst
                        && const_i64(ins.b, k) && k == 1)
                    {
                        return true;
                    }
                    if (ins.op == Op::Add)
                    {
                        std::uint64_t const m1 =
                            (vp->type == Type::I32) ? 0xFFFFFFFFull : ~0ull;
                        if (ins.a == vp->dst && const_i64(ins.b, k)
                            && (static_cast<std::uint64_t>(k) & m1) == m1)
                        {
                            return true;
                        }
                        if (ins.b == vp->dst && const_i64(ins.a, k)
                            && (static_cast<std::uint64_t>(k) & m1) == m1)
                        {
                            return true;
                        }
                    }
                    return false;
                };
                if (v_next >= func.values.size()
                    || a_next >= func.values.size())
                {
                    continue;
                }
                InstId const vd = func.values[v_next].def;
                InstId const ad = func.values[a_next].def;
                if (vd >= func.insts.size() || ad >= func.insts.size())
                {
                    continue;
                }
                Inst const& vins = func.insts[vd];
                Inst const& ains = func.insts[ad];
                bool const  v_ok =
                    (vins.op == Op::And)
                    && ((vins.a == vp->dst && is_v_minus_1(vins.b))
                        || (vins.b == vp->dst && is_v_minus_1(vins.a)));
                if (!v_ok)
                {
                    continue;
                }

                // Check a_next = Add(acc_phi, 1)
                std::int64_t ak = 0;
                bool const   a_ok =
                    (ains.op == Op::Add)
                    && ((ains.a == ap->dst && const_i64(ains.b, ak) && ak == 1)
                        || (ains.b == ap->dst && const_i64(ains.a, ak)
                            && ak == 1));
                if (!a_ok)
                {
                    continue;
                }

                // Ensure no value defined in B escapes outside {H, B}.
                std::vector<std::uint8_t> in_b(func.values.size(), 0u);
                for (InstId id : b_insts)
                {
                    if (func.insts[id].dst < in_b.size())
                    {
                        in_b[func.insts[id].dst] = 1u;
                    }
                }
                bool escapes = false;
                for (BlockId ob = 0; ob < nb && !escapes; ++ob)
                {
                    if (ob == H || ob == B)
                    {
                        continue;
                    }
                    for (InstId id : func.blocks[ob].insts)
                    {
                        Inst copy = func.insts[id];
                        detail::visit_slots(
                            func,
                            copy,
                            [&](std::uint32_t& slot, std::uint32_t) noexcept
                            {
                                if (slot < in_b.size() && in_b[slot])
                                {
                                    escapes = true;
                                }
                            }
                        );
                    }
                }
                if (escapes)
                {
                    continue;
                }

                // Rewrite H to compute PopCnt(v_init) + a_init and Br(E)!
                Type const    vty    = vp->type;
                Type const    aty    = ap->type;
                ValueId const vp_dst = vp->dst;
                ValueId const ap_dst = ap->dst;

                auto emit_h = [&](Inst ins) -> ValueId
                {
                    auto const vid = static_cast<ValueId>(func.values.size());
                    auto const iid = static_cast<InstId>(func.insts.size());
                    ins.dst        = vid;
                    func.values.push_back(ValueInfo{ins.type, iid});
                    func.insts.push_back(ins);
                    func.blocks[H].insts.push_back(iid);
                    return vid;
                };
                auto emit_h_void = [&](Inst ins)
                {
                    auto const iid = static_cast<InstId>(func.insts.size());
                    ins.dst        = invalid_id;
                    func.insts.push_back(ins);
                    func.blocks[H].insts.push_back(iid);
                };

                func.blocks[H].insts.clear();
                func.blocks[B].insts.clear();

                ValueId pc = invalid_id;
                if (vty == Type::I32)
                {
                    pc = emit_h(
                        Inst{.op = Op::PopCnt, .type = Type::I32, .a = v_init}
                    );
                }
                else
                {
                    // Split 64-bit into two 32-bit PopCnts so baseline Generic
                    // SWAR popcount is 100% exact on 64-bit too!
                    ValueId const lo = emit_h(
                        Inst{.op = Op::Trunc, .type = Type::I32, .a = v_init}
                    );
                    ValueId const c32 = emit_h(
                        Inst{.op = Op::IConst, .type = Type::I64, .imm = 32}
                    );
                    ValueId const sh = emit_h(
                        Inst{
                            .op   = Op::LShr,
                            .type = Type::I64,
                            .a    = v_init,
                            .b    = c32
                        }
                    );
                    ValueId const hi = emit_h(
                        Inst{.op = Op::Trunc, .type = Type::I32, .a = sh}
                    );
                    ValueId const plo = emit_h(
                        Inst{.op = Op::PopCnt, .type = Type::I32, .a = lo}
                    );
                    ValueId const phi_c = emit_h(
                        Inst{.op = Op::PopCnt, .type = Type::I32, .a = hi}
                    );
                    pc = emit_h(
                        Inst{
                            .op   = Op::Add,
                            .type = Type::I32,
                            .a    = plo,
                            .b    = phi_c
                        }
                    );
                }
                ValueId pc_a = pc;
                if (aty == Type::I64)
                {
                    pc_a = emit_h(
                        Inst{.op = Op::ZExt, .type = Type::I64, .a = pc}
                    );
                }
                ValueId const acc_out = emit_h(
                    Inst{
                        .op   = Op::Add,
                        .type = aty,
                        .a    = a_init,
                        .b    = pc_a,
                    }
                );
                ValueId const v_zero =
                    emit_h(Inst{.op = Op::IConst, .type = vty, .imm = 0});
                emit_h_void(Inst{.op = Op::Br, .a = E});

                for (BlockId ob = 0; ob < func.blocks.size(); ++ob)
                {
                    if (ob == H || ob == B)
                    {
                        continue;
                    }
                    for (InstId id : func.blocks[ob].insts)
                    {
                        detail::visit_slots(
                            func,
                            func.insts[id],
                            [&](std::uint32_t& slot, std::uint32_t) noexcept
                            {
                                if (slot == ap_dst)
                                {
                                    slot = acc_out;
                                }
                                else if (slot == vp_dst)
                                {
                                    slot = v_zero;
                                }
                            }
                        );
                    }
                }

                any_changed = true;
                did_one     = true;
                break;
            }
            if (!did_one)
            {
                break;
            }
        }
        return any_changed;
    }

    // ---- Linear Address Analyzer (shared by Interchange & Vectorizer) -------
    namespace detail
    {
        struct LinAddr
        {
            ValueId      base_alloca = invalid_id;
            ValueId      base_ptr    = invalid_id;
            std::int64_t iv_stride   = 0;
            std::int64_t const_off   = 0;
            bool         has_dyn_off = false;
            bool         ok          = false;
        };

        [[nodiscard]] inline LinAddr analyze_lin_addr(
            Func const&                 func,
            std::vector<BlockId> const& def_block,
            BlockId                     H,
            BlockId                     B,
            ValueId                     v,
            ValueId                     iv,
            int                         depth = 0
        ) noexcept
        {
            LinAddr bad{};
            if (depth > 16 || v >= func.values.size())
            {
                return bad;
            }
            auto is_inv = [&](ValueId x) noexcept -> bool
            {
                if (x >= def_block.size())
                {
                    return false;
                }
                return def_block[x] != H && def_block[x] != B;
            };
            if (v == iv)
            {
                return LinAddr{invalid_id, invalid_id, 1, 0, false, true};
            }
            InstId const def = func.values[v].def;
            if (def < func.insts.size())
            {
                Inst const& ins = func.insts[def];
                if (ins.op == Op::IConst)
                {
                    return LinAddr{
                        invalid_id,
                        invalid_id,
                        0,
                        ins.imm,
                        false,
                        true
                    };
                }
                if (ins.op == Op::Bitcast)
                {
                    return analyze_lin_addr(
                        func,
                        def_block,
                        H,
                        B,
                        ins.a,
                        iv,
                        depth + 1
                    );
                }
                if (ins.op == Op::Alloca)
                {
                    return LinAddr{v, v, 0, 0, false, true};
                }
            }
            if (is_inv(v))
            {
                // Trace through loop-invariant Add/Sub (e.g. LICM-hoisted
                // `alloca - 4` or `alloca + 4`) to preserve `base_alloca`!
                if (def < func.insts.size()
                    && (func.insts[def].op == Op::Add
                        || func.insts[def].op == Op::Sub))
                {
                    Inst const& ins = func.insts[def];
                    LinAddr     la  = analyze_lin_addr(
                        func,
                        def_block,
                        H,
                        B,
                        ins.a,
                        iv,
                        depth + 1
                    );
                    LinAddr lb = analyze_lin_addr(
                        func,
                        def_block,
                        H,
                        B,
                        ins.b,
                        iv,
                        depth + 1
                    );
                    if (la.ok && lb.ok
                        && !(ins.op == Op::Sub && lb.base_ptr != invalid_id)
                        && !(
                            la.base_ptr != invalid_id
                            && lb.base_ptr != invalid_id
                        )
                        && (la.base_alloca != invalid_id
                            || lb.base_alloca != invalid_id))
                    {
                        std::int64_t const sign = (ins.op == Op::Add) ? 1 : -1;
                        LinAddr            r{};
                        r.base_alloca = (la.base_alloca != invalid_id)
                                            ? la.base_alloca
                                            : lb.base_alloca;
                        r.base_ptr  = (la.base_ptr != invalid_id) ? la.base_ptr
                                                                  : lb.base_ptr;
                        r.iv_stride = la.iv_stride + sign * lb.iv_stride;
                        r.const_off = la.const_off + sign * lb.const_off;
                        r.has_dyn_off = la.has_dyn_off || lb.has_dyn_off;
                        r.ok          = true;
                        return r;
                    }
                }
                Type const ty = func.value_type(v);
                if (ty == Type::Ptr)
                {
                    return LinAddr{invalid_id, v, 0, 0, false, true};
                }
                return LinAddr{invalid_id, invalid_id, 0, 0, true, true};
            }
            if (def >= func.insts.size())
            {
                return bad;
            }
            Inst const& ins = func.insts[def];
            if (ins.op == Op::SExt || ins.op == Op::ZExt)
            {
                LinAddr inner = analyze_lin_addr(
                    func,
                    def_block,
                    H,
                    B,
                    ins.a,
                    iv,
                    depth + 1
                );
                if (!inner.ok || inner.base_ptr != invalid_id)
                {
                    return bad;
                }
                return inner;
            }
            if (ins.op == Op::Add || ins.op == Op::Sub)
            {
                LinAddr la = analyze_lin_addr(
                    func,
                    def_block,
                    H,
                    B,
                    ins.a,
                    iv,
                    depth + 1
                );
                LinAddr lb = analyze_lin_addr(
                    func,
                    def_block,
                    H,
                    B,
                    ins.b,
                    iv,
                    depth + 1
                );
                if (!la.ok || !lb.ok)
                {
                    return bad;
                }
                if (ins.op == Op::Sub && lb.base_ptr != invalid_id)
                {
                    return bad;
                }
                if (la.base_ptr != invalid_id && lb.base_ptr != invalid_id)
                {
                    return bad;
                }
                std::int64_t const sign = (ins.op == Op::Add) ? 1 : -1;
                LinAddr            r{};
                r.base_alloca = (la.base_alloca != invalid_id) ? la.base_alloca
                                                               : lb.base_alloca;
                r.base_ptr =
                    (la.base_ptr != invalid_id) ? la.base_ptr : lb.base_ptr;
                r.iv_stride   = la.iv_stride + sign * lb.iv_stride;
                r.const_off   = la.const_off + sign * lb.const_off;
                r.has_dyn_off = la.has_dyn_off || lb.has_dyn_off;
                r.ok          = true;
                return r;
            }
            if (ins.op == Op::Shl || ins.op == Op::Mul)
            {
                LinAddr la = analyze_lin_addr(
                    func,
                    def_block,
                    H,
                    B,
                    ins.a,
                    iv,
                    depth + 1
                );
                LinAddr lb = analyze_lin_addr(
                    func,
                    def_block,
                    H,
                    B,
                    ins.b,
                    iv,
                    depth + 1
                );
                if (!la.ok || !lb.ok)
                {
                    return bad;
                }
                if (la.base_ptr != invalid_id || lb.base_ptr != invalid_id)
                {
                    return bad;
                }
                if (ins.op == Op::Shl)
                {
                    if (lb.iv_stride != 0 || lb.has_dyn_off || lb.const_off < 0
                        || lb.const_off > 3)
                    {
                        return bad;
                    }
                    std::int64_t const mul = 1LL << lb.const_off;
                    la.iv_stride *= mul;
                    la.const_off *= mul;
                    return la;
                }
                // Mul by constant
                if (lb.iv_stride == 0 && !lb.has_dyn_off)
                {
                    la.iv_stride *= lb.const_off;
                    la.const_off *= lb.const_off;
                    return la;
                }
                if (la.iv_stride == 0 && !la.has_dyn_off)
                {
                    lb.iv_stride *= la.const_off;
                    lb.const_off *= la.const_off;
                    return lb;
                }
            }
            return bad;
        }
    }  // namespace detail

    // ---- 2D Perfect Loop Nest Interchange -----------------------------------
    // Interchanges perfectly nested read-only integer reduction loops
    // `for (x = x0; x < xm; ++x) for (y = y0; y < ym; ++y) sum += f(a[y*W+x])`
    // when swapping makes the inner loop stride-1 (enabling SIMD
    // vectorization!).
    inline bool interchange_perfect_loops(Func& func)
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }

        auto const nb = static_cast<std::uint32_t>(func.blocks.size());
        std::vector<BlockId> def_block(func.values.size(), invalid_id);
        for (BlockId b = 0; b < nb; ++b)
        {
            for (InstId id : func.blocks[b].insts)
            {
                if (func.insts[id].dst < def_block.size())
                {
                    def_block[func.insts[id].dst] = b;
                }
            }
        }
        auto const_i64 = [&](ValueId v, std::int64_t& out) -> bool
        {
            if (v >= func.values.size())
            {
                return false;
            }
            InstId const d = func.values[v].def;
            if (d >= func.insts.size() || func.insts[d].op != Op::IConst)
            {
                return false;
            }
            out = func.insts[d].imm;
            return true;
        };

        bool any_changed = false;
        for (BlockId HI = 0; HI < nb; ++HI)
        {
            // Match inner loop HI -> BI -> HI with exit LatchO.
            auto const& hi = func.blocks[HI].insts;
            if (hi.size() != 4u)
            {
                continue;  // iv_y, sum_i, cmp_i, condbr
            }
            auto const hi_preds = cfg.preds(HI);
            if (hi_preds.size() != 2u)
            {
                continue;
            }

            Inst const& hi_cmp  = func.insts[hi[2]];
            Inst const& hi_term = func.insts[hi[3]];
            if (hi_cmp.op != Op::ICmp || hi_term.op != Op::CondBr
                || hi_term.a != hi_cmp.dst)
            {
                continue;
            }
            auto    cc_i = static_cast<ICmp>(hi_cmp.cc);
            BlockId BI = invalid_id, LatchO = invalid_id;
            if (cc_i == ICmp::SLt || cc_i == ICmp::ULt)
            {
                BI     = hi_term.b;
                LatchO = hi_term.c;
            }
            else if (cc_i == ICmp::SGe || cc_i == ICmp::UGe)
            {
                BI     = hi_term.c;
                LatchO = hi_term.b;
                cc_i   = (cc_i == ICmp::SGe) ? ICmp::SLt : ICmp::ULt;
            }
            else
            {
                continue;
            }

            if (BI >= nb || LatchO >= nb || BI == HI || LatchO == HI)
            {
                continue;
            }
            BlockId PreI = invalid_id;
            if (hi_preds[0] == BI)
            {
                PreI = hi_preds[1];
            }
            else if (hi_preds[1] == BI)
            {
                PreI = hi_preds[0];
            }
            else
            {
                continue;
            }

            if (cfg.preds(BI).size() != 1u || cfg.preds(BI)[0] != HI)
            {
                continue;
            }
            auto const& bi = func.blocks[BI].insts;
            if (bi.size() < 3u || bi.size() > 32u)
            {
                continue;
            }
            if (func.insts[bi.back()].op != Op::Br
                || func.insts[bi.back()].a != HI)
            {
                continue;
            }

            // Locate outer loop header HO: either PreI == HO, or PreI is a
            // single-pred pure preheader block from HO.
            BlockId HO       = invalid_id;
            bool    has_prei = false;
            if (cfg.preds(PreI).size() == 1u)
            {
                BlockId const cand = cfg.preds(PreI)[0];
                if (cand < nb && !func.blocks[cand].insts.empty()
                    && func.insts[func.blocks[cand].insts.back()].op
                           == Op::CondBr)
                {
                    HO       = cand;
                    has_prei = true;
                }
            }
            if (HO == invalid_id)
            {
                HO = PreI;
            }
            if (HO == HI || HO == BI || HO == LatchO || HO >= nb)
            {
                continue;
            }

            // Check LatchO jumps back to HO and has only pure ops (+ x_next) +
            // Br(HO).
            if (cfg.preds(LatchO).size() != 1u || cfg.preds(LatchO)[0] != HI)
            {
                continue;
            }
            auto const& lo = func.blocks[LatchO].insts;
            if (lo.empty() || func.insts[lo.back()].op != Op::Br
                || func.insts[lo.back()].a != HO)
            {
                continue;
            }

            // Check HO: 2 phis (iv_x, sum_o) + optional pure ops + cmp_o +
            // condbr(HI/PreI, EO).
            auto const& ho = func.blocks[HO].insts;
            if (ho.size() < 4u)
            {
                continue;
            }
            auto const ho_preds = cfg.preds(HO);
            if (ho_preds.size() != 2u)
            {
                continue;
            }
            BlockId PreO = invalid_id;
            if (ho_preds[0] == LatchO)
            {
                PreO = ho_preds[1];
            }
            else if (ho_preds[1] == LatchO)
            {
                PreO = ho_preds[0];
            }
            else
            {
                continue;
            }

            Inst const& ho_cmp  = func.insts[ho[ho.size() - 2]];
            Inst const& ho_term = func.insts[ho[ho.size() - 1]];
            if (ho_cmp.op != Op::ICmp || ho_term.op != Op::CondBr
                || ho_term.a != ho_cmp.dst)
            {
                continue;
            }
            auto    cc_o    = static_cast<ICmp>(ho_cmp.cc);
            BlockId o_enter = invalid_id, EO = invalid_id;
            if (cc_o == ICmp::SLt || cc_o == ICmp::ULt)
            {
                o_enter = ho_term.b;
                EO      = ho_term.c;
            }
            else if (cc_o == ICmp::SGe || cc_o == ICmp::UGe)
            {
                o_enter = ho_term.c;
                EO      = ho_term.b;
                cc_o    = (cc_o == ICmp::SGe) ? ICmp::SLt : ICmp::ULt;
            }
            else
            {
                continue;
            }
            if (o_enter != (has_prei ? PreI : HI) || cc_o != cc_i)
            {
                continue;
            }

            // Count Phis in HO: must be exactly 2.
            std::size_t ho_phis = 0;
            while (ho_phis < ho.size() && func.insts[ho[ho_phis]].op == Op::Phi)
            {
                ++ho_phis;
            }
            if (ho_phis != 2u)
            {
                continue;
            }

            // Check no side effects in HO (between phis and cmp), PreI, or
            // LatchO.
            auto is_block_pure_body = [&](std::vector<InstId> const& list,
                                          std::size_t                start,
                                          std::size_t end) -> bool
            {
                for (std::size_t i = start; i < end; ++i)
                {
                    Op const op = func.insts[list[i]].op;
                    if (op == Op::Phi || (op_flags(op) & opf_side) != 0)
                    {
                        return false;
                    }
                }
                return true;
            };
            if (!is_block_pure_body(ho, 2u, ho.size() - 2u))
            {
                continue;
            }
            if (has_prei)
            {
                auto const& pi = func.blocks[PreI].insts;
                if (pi.empty() || func.insts[pi.back()].op != Op::Br
                    || func.insts[pi.back()].a != HI)
                {
                    continue;
                }
                if (!is_block_pure_body(pi, 0u, pi.size() - 1u))
                {
                    continue;
                }
            }
            if (!is_block_pure_body(lo, 0u, lo.size() - 1u))
            {
                continue;
            }

            // Match Phis in HO and HI.
            auto extract2 = [&](Inst const& pi,
                                BlockId     pA,
                                BlockId     pB,
                                ValueId&    vA,
                                ValueId&    vB) -> bool
            {
                if (pi.op != Op::Phi || pi.c != 2u)
                {
                    return false;
                }
                vA = invalid_id;
                vB = invalid_id;
                for (std::uint32_t k = 0; k < 2u; ++k)
                {
                    ValueId const v = func.operands[pi.b + k * 2u];
                    BlockId const p = func.operands[pi.b + k * 2u + 1u];
                    if (p == pA)
                    {
                        vA = v;
                    }
                    else if (p == pB)
                    {
                        vB = v;
                    }
                }
                return vA != invalid_id && vB != invalid_id;
            };

            Inst const& ho_p0 = func.insts[ho[0]];
            Inst const& ho_p1 = func.insts[ho[1]];
            Inst const* xp    = nullptr;
            Inst const* so    = nullptr;
            if (ho_p0.dst == ho_cmp.a)
            {
                xp = &ho_p0;
                so = &ho_p1;
            }
            else if (ho_p1.dst == ho_cmp.a)
            {
                xp = &ho_p1;
                so = &ho_p0;
            }
            else
            {
                continue;
            }

            Inst const& hi_p0 = func.insts[hi[0]];
            Inst const& hi_p1 = func.insts[hi[1]];
            Inst const* yp    = nullptr;
            Inst const* si    = nullptr;
            if (hi_p0.dst == hi_cmp.a)
            {
                yp = &hi_p0;
                si = &hi_p1;
            }
            else if (hi_p1.dst == hi_cmp.a)
            {
                yp = &hi_p1;
                si = &hi_p0;
            }
            else
            {
                continue;
            }

            if (xp->type != yp->type
                || (xp->type != Type::I32 && xp->type != Type::I64))
            {
                continue;
            }
            if (so->type != si->type
                || (so->type != Type::I32 && so->type != Type::I64))
            {
                continue;
            }

            ValueId x_init{}, x_next{}, so_init{}, so_next{};
            ValueId y_init{}, y_next{}, si_init{}, si_next{};
            if (!extract2(*xp, PreO, LatchO, x_init, x_next))
            {
                continue;
            }
            if (!extract2(*so, PreO, LatchO, so_init, so_next))
            {
                continue;
            }
            if (!extract2(*yp, PreI, BI, y_init, y_next))
            {
                continue;
            }
            if (!extract2(*si, PreI, BI, si_init, si_next))
            {
                continue;
            }

            if (si_init != so->dst || so_next != si->dst)
            {
                continue;
            }

            // Check x_next = x + 1 (in LatchO) and y_next = y + 1 (in BI).
            auto is_inc1 = [&](ValueId next_v, ValueId base_v) -> bool
            {
                if (next_v >= func.values.size())
                {
                    return false;
                }
                InstId const d = func.values[next_v].def;
                if (d >= func.insts.size())
                {
                    return false;
                }
                Inst const&  ins = func.insts[d];
                std::int64_t k   = 0;
                return ins.op == Op::Add
                       && ((ins.a == base_v && const_i64(ins.b, k) && k == 1)
                           || (ins.b == base_v && const_i64(ins.a, k)
                               && k == 1));
            };
            if (!is_inc1(x_next, xp->dst) || !is_inc1(y_next, yp->dst))
            {
                continue;
            }
            if (def_block[x_next] != LatchO || def_block[y_next] != BI)
            {
                continue;
            }

            // Bounds (x_init, x_lim, y_init, y_lim) must all be invariant to
            // the nest.
            auto in_nest = [&](BlockId b) noexcept -> bool
            {
                return b == HO || (has_prei && b == PreI) || b == HI || b == BI
                       || b == LatchO;
            };
            ValueId const x_lim = ho_cmp.b;
            ValueId const y_lim = hi_cmp.b;
            if (x_init >= def_block.size() || x_lim >= def_block.size()
                || y_init >= def_block.size() || y_lim >= def_block.size())
            {
                continue;
            }
            if (in_nest(def_block[x_init]) || in_nest(def_block[x_lim])
                || in_nest(def_block[y_init]) || in_nest(def_block[y_lim]))
            {
                continue;
            }

            // Check BI is read-only (only Load allowed as side-effect) and
            // si_next = Add(si, rhs).
            if (si_next >= func.values.size())
            {
                continue;
            }
            InstId const si_next_id = func.values[si_next].def;
            if (si_next_id >= func.insts.size())
            {
                continue;
            }
            Inst const& red_ins = func.insts[si_next_id];
            if (red_ins.op != Op::Add
                || (red_ins.a != si->dst && red_ins.b != si->dst))
            {
                continue;
            }

            bool has_beneficial_load = false;
            bool bi_ok               = true;
            for (std::size_t i = 0; i + 1 < bi.size(); ++i)
            {
                Inst const& ins = func.insts[bi[i]];
                if ((op_flags(ins.op) & opf_side) != 0 && ins.op != Op::Load)
                {
                    bi_ok = false;
                    break;
                }
                if (ins.op == Op::Load)
                {
                    // Check stride wrt y vs stride wrt x!
                    // Temporarily mark def_block for nest blocks so
                    // analyze_lin_addr walks through HO/PreI/HI/BI expressions
                    // cleanly.
                    auto lin_for = [&](ValueId target_iv) -> detail::LinAddr
                    {
                        // Walk all nest blocks as "inside loop" except other
                        // IV.
                        std::vector<BlockId> db2 = def_block;
                        for (ValueId v = 0; v < db2.size(); ++v)
                        {
                            if (in_nest(db2[v]))
                            {
                                db2[v] = BI;
                            }
                        }
                        if (target_iv == yp->dst)
                        {
                            db2[xp->dst] = PreO;
                        }
                        else
                        {
                            db2[yp->dst] = PreO;
                        }
                        return detail::analyze_lin_addr(
                            func,
                            db2,
                            HI,
                            BI,
                            ins.a,
                            target_iv
                        );
                    };
                    auto const         ly = lin_for(yp->dst);
                    auto const         lx = lin_for(xp->dst);
                    std::int64_t const esz =
                        static_cast<std::int64_t>(type_size(ins.type));
                    if (!ly.ok || !lx.ok)
                    {
                        bi_ok = false;
                        break;
                    }
                    if (lx.iv_stride == esz && std::abs(ly.iv_stride) > esz)
                    {
                        has_beneficial_load = true;
                    }
                    else if (std::abs(lx.iv_stride) > std::abs(ly.iv_stride))
                    {
                        bi_ok = false;
                        break;
                    }
                }
            }
            if (!bi_ok || !has_beneficial_load)
            {
                continue;
            }

            // Verify xp, yp, si are not used outside the nest (only so may
            // escape!).
            bool bad_escape = false;
            for (BlockId ob = 0; ob < nb && !bad_escape; ++ob)
            {
                if (in_nest(ob))
                {
                    continue;
                }
                for (InstId id : func.blocks[ob].insts)
                {
                    Inst copy = func.insts[id];
                    detail::visit_slots(
                        func,
                        copy,
                        [&](std::uint32_t& slot, std::uint32_t) noexcept
                        {
                            if (slot == xp->dst || slot == yp->dst
                                || slot == si->dst
                                || (slot < def_block.size()
                                    && in_nest(def_block[slot])
                                    && slot != so->dst))
                            {
                                bad_escape = true;
                            }
                        }
                    );
                }
            }
            if (bad_escape)
            {
                continue;
            }
            // Also verify si is only used by red_ins in BI and so in HO.
            int si_bi_uses = 0;
            for (InstId id : bi)
            {
                Inst copy = func.insts[id];
                detail::visit_slots(
                    func,
                    copy,
                    [&](std::uint32_t& slot, std::uint32_t) noexcept
                    {
                        if (slot == si->dst)
                        {
                            ++si_bi_uses;
                        }
                    }
                );
            }
            if (si_bi_uses != 1)
            {
                continue;
            }

            // Perform Interchange!
            // 1. Sink any pure non-phi/non-cmp insts from HO and PreI into
            // front of BI.
            std::vector<InstId> sunk;
            for (std::size_t i = 2u; i + 2u < ho.size(); ++i)
            {
                sunk.push_back(ho[i]);
            }
            if (has_prei)
            {
                auto const& pi = func.blocks[PreI].insts;
                for (std::size_t i = 0; i + 1u < pi.size(); ++i)
                {
                    sunk.push_back(pi[i]);
                }
                func.blocks[PreI].insts.erase(
                    func.blocks[PreI].insts.begin(),
                    func.blocks[PreI].insts.end() - 1
                );
            }
            if (ho.size() > 4u)
            {
                func.blocks[HO].insts.erase(
                    func.blocks[HO].insts.begin() + 2,
                    func.blocks[HO].insts.end() - 2
                );
            }
            if (!sunk.empty())
            {
                func.blocks[BI].insts.insert(
                    func.blocks[BI].insts.begin(),
                    sunk.begin(),
                    sunk.end()
                );
            }

            // 2. Swap xp <-> yp in all instructions of BI EXCEPT y_next = y +
            // 1!
            ValueId const xv       = xp->dst;
            ValueId const yv       = yp->dst;
            InstId const  ynext_id = func.values[y_next].def;
            for (InstId id : func.blocks[BI].insts)
            {
                if (id == ynext_id)
                {
                    continue;
                }
                detail::visit_slots(
                    func,
                    func.insts[id],
                    [&](std::uint32_t& slot, std::uint32_t) noexcept
                    {
                        if (slot == xv)
                        {
                            slot = yv;
                        }
                        else if (slot == yv)
                        {
                            slot = xv;
                        }
                    }
                );
            }

            // 3. Swap loop bounds (x_init, x_lim) <-> (y_init, y_lim)!
            Inst& xp_mut = func.insts[func.values[xv].def];
            Inst& yp_mut = func.insts[func.values[yv].def];
            for (std::uint32_t k = 0; k < 2u; ++k)
            {
                if (func.operands[xp_mut.b + k * 2u + 1u] == PreO)
                {
                    func.operands[xp_mut.b + k * 2u] = y_init;
                }
                if (func.operands[yp_mut.b + k * 2u + 1u] == PreI)
                {
                    func.operands[yp_mut.b + k * 2u] = x_init;
                }
            }
            func.insts[func.blocks[HO].insts[func.blocks[HO].insts.size() - 2]]
                .b                                 = y_lim;
            func.insts[func.blocks[HI].insts[2]].b = x_lim;

            any_changed = true;
            break;
        }
        return any_changed;
    }

    // ---- SIMD Loop Auto-Vectorizer (SSE2 128-bit & AVX2 256-bit) ------------
    // Vectorizes canonical single-block counted inner loops across:
    //   Mode A: Elementwise I32/F32 array stores & I32 additive reductions
    //           (VF = 4 on SSE2 Generic, VF = 8 on AVX2 IceLake)
    //   Mode B: I8 byte-load unsigned range-check counting reductions
    //           (VF = 16 on SSE2 Generic, VF = 32 on AVX2 IceLake)
    inline bool loop_vectorize(Func& func, bool use_avx2 = false)
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }

        auto const_i64 = [&](ValueId v, std::int64_t& out) -> bool
        {
            if (v >= func.values.size())
            {
                return false;
            }
            InstId const d = func.values[v].def;
            if (d >= func.insts.size() || func.insts[d].op != Op::IConst)
            {
                return false;
            }
            out = func.insts[d].imm;
            return true;
        };

        bool any_changed = false;
        for (int vec_budget = 0; vec_budget < 8; ++vec_budget)
        {
            if (vec_budget > 0 && !cfg.build(func))
            {
                break;
            }
            auto const nb = static_cast<std::uint32_t>(func.blocks.size());
            std::vector<BlockId> def_block(func.values.size(), invalid_id);
            for (BlockId b = 0; b < nb; ++b)
            {
                for (InstId id : func.blocks[b].insts)
                {
                    if (func.insts[id].dst < def_block.size())
                    {
                        def_block[func.insts[id].dst] = b;
                    }
                }
            }

            bool did_one = false;
            for (BlockId H = 0; H < nb; ++H)
            {
                auto const& h_insts = func.blocks[H].insts;
                if (h_insts.size() < 2u)
                {
                    continue;
                }
                auto const hpreds = cfg.preds(H);
                if (hpreds.size() != 2u)
                {
                    continue;
                }

                Inst const hterm = func.insts[h_insts.back()];
                if (hterm.op != Op::CondBr || hterm.b == hterm.c)
                {
                    continue;
                }
                if (hterm.a >= func.values.size())
                {
                    continue;
                }
                InstId const cmp_id = func.values[hterm.a].def;
                if (cmp_id >= func.insts.size()
                    || cmp_id != h_insts[h_insts.size() - 2])
                {
                    continue;
                }
                Inst const cmp_ins = func.insts[cmp_id];
                if (cmp_ins.op != Op::ICmp)
                {
                    continue;
                }

                auto    cc = static_cast<ICmp>(cmp_ins.cc);
                BlockId B = invalid_id, E = invalid_id;
                if (cc == ICmp::SLt || cc == ICmp::ULt)
                {
                    B = hterm.b;
                    E = hterm.c;
                }
                else if (cc == ICmp::SGe || cc == ICmp::UGe)
                {
                    B  = hterm.c;
                    E  = hterm.b;
                    cc = (cc == ICmp::SGe) ? ICmp::SLt : ICmp::ULt;
                }
                else
                {
                    continue;
                }

                if (B == H || E == H || B == E || B >= nb || E >= nb)
                {
                    continue;
                }

                // H must contain ONLY scalar Phis before cmp + condbr.
                bool h_clean = true;
                for (std::size_t i = 0; i + 2 < h_insts.size(); ++i)
                {
                    Inst const& pi = func.insts[h_insts[i]];
                    if (pi.op != Op::Phi || is_vector(pi.type))
                    {
                        h_clean = false;
                        break;
                    }
                }
                if (!h_clean)
                {
                    continue;
                }

                BlockId Pre = invalid_id;
                if (hpreds[0] == B)
                {
                    Pre = hpreds[1];
                }
                else if (hpreds[1] == B)
                {
                    Pre = hpreds[0];
                }
                else
                {
                    continue;
                }
                if (Pre == H || Pre == B)
                {
                    continue;
                }

                if (cfg.preds(B).size() != 1u || cfg.preds(B)[0] != H)
                {
                    continue;
                }
                auto const& b_insts = func.blocks[B].insts;
                if (b_insts.size() < 3u || b_insts.size() > 48u)
                {
                    continue;
                }
                Inst const bterm = func.insts[b_insts.back()];
                if (bterm.op != Op::Br || bterm.a != H)
                {
                    continue;
                }

                std::size_t const body_len = b_insts.size() - 1u;

                // Collect H Phis.
                struct LoopPhi
                {
                    ValueId dst     = invalid_id;
                    Type    type    = Type::Void;
                    ValueId init    = invalid_id;
                    ValueId next    = invalid_id;
                    bool    is_red  = false;
                    ValueId red_rhs = invalid_id;
                };

                std::vector<LoopPhi> phis;
                bool                 phis_ok = true;
                for (std::size_t i = 0; i + 2 < h_insts.size(); ++i)
                {
                    Inst const& pi = func.insts[h_insts[i]];
                    if (pi.c != 2u)
                    {
                        phis_ok = false;
                        break;
                    }
                    ValueId iv = invalid_id, nv = invalid_id;
                    for (std::uint32_t k = 0; k < 2u; ++k)
                    {
                        ValueId const v = func.operands[pi.b + k * 2u];
                        BlockId const p = func.operands[pi.b + k * 2u + 1u];
                        if (p == Pre)
                        {
                            iv = v;
                        }
                        else if (p == B)
                        {
                            nv = v;
                        }
                    }
                    if (iv == invalid_id || nv == invalid_id)
                    {
                        phis_ok = false;
                        break;
                    }
                    phis.push_back(
                        {pi.dst, pi.type, iv, nv, false, invalid_id}
                    );
                }
                if (!phis_ok || phis.empty())
                {
                    continue;
                }

                int iv_idx = -1;
                for (std::size_t k = 0; k < phis.size(); ++k)
                {
                    if (phis[k].dst == cmp_ins.a)
                    {
                        iv_idx = static_cast<int>(k);
                        break;
                    }
                }
                if (iv_idx < 0)
                {
                    continue;
                }
                Type const iv_ty = phis[iv_idx].type;
                if (iv_ty != Type::I32 && iv_ty != Type::I64)
                {
                    continue;
                }

                ValueId const limit = cmp_ins.b;
                if (limit >= def_block.size() || def_block[limit] == H
                    || def_block[limit] == B)
                {
                    continue;
                }
                ValueId const iv_val = phis[iv_idx].dst;
                // Check iv_next = Add(iv, 1).
                if (phis[iv_idx].next >= func.values.size())
                {
                    continue;
                }
                InstId const iv_next_def = func.values[phis[iv_idx].next].def;
                if (iv_next_def >= func.insts.size())
                {
                    continue;
                }
                Inst const   iv_add = func.insts[iv_next_def];
                std::int64_t step_v = 0;
                if (iv_add.op != Op::Add
                    || !(
                        (iv_add.a == iv_val && const_i64(iv_add.b, step_v)
                         && step_v == 1)
                        || (iv_add.b == iv_val && const_i64(iv_add.a, step_v)
                            && step_v == 1)
                    ))
                {
                    continue;
                }

                // Every non-IV Phi must be a pure single-use additive
                // reduction.
                bool red_ok = true;
                for (std::size_t k = 0; k < phis.size(); ++k)
                {
                    if (static_cast<int>(k) == iv_idx)
                    {
                        continue;
                    }
                    if (phis[k].type != Type::I32 && phis[k].type != Type::I64)
                    {
                        red_ok = false;
                        break;
                    }
                    if (phis[k].next >= func.values.size())
                    {
                        red_ok = false;
                        break;
                    }
                    InstId const nd = func.values[phis[k].next].def;
                    if (nd >= func.insts.size())
                    {
                        red_ok = false;
                        break;
                    }
                    Inst const& ni = func.insts[nd];
                    if (ni.op != Op::Add)
                    {
                        red_ok = false;
                        break;
                    }
                    if (ni.a == phis[k].dst)
                    {
                        phis[k].red_rhs = ni.b;
                    }
                    else if (ni.b == phis[k].dst)
                    {
                        phis[k].red_rhs = ni.a;
                    }
                    else
                    {
                        red_ok = false;
                        break;
                    }
                    // Verify phi is used ONLY once in B (by ni).
                    int ucnt = 0;
                    for (std::size_t i = 0; i < body_len; ++i)
                    {
                        Inst copy = func.insts[b_insts[i]];
                        detail::visit_slots(
                            func,
                            copy,
                            [&](std::uint32_t& s, std::uint32_t) noexcept
                            {
                                if (s == phis[k].dst)
                                {
                                    ++ucnt;
                                }
                            }
                        );
                    }
                    if (ucnt != 1)
                    {
                        red_ok = false;
                        break;
                    }
                    phis[k].is_red = true;
                }
                if (!red_ok)
                {
                    continue;
                }

                // Scan memory ops and check no forbidden ops or
                // already-vectorized ops.
                struct MemOpInfo
                {
                    InstId          id    = invalid_id;
                    bool            is_st = false;
                    Type            ty    = Type::Void;
                    detail::LinAddr addr{};
                };

                std::vector<MemOpInfo> mem_ops;
                bool                   body_ok     = true;
                bool                   has_load    = false;
                bool                   has_store   = false;
                bool                   has_i8_load = false;
                bool                   has_32_mem  = false;

                for (std::size_t i = 0; i < body_len; ++i)
                {
                    Inst const& ins = func.insts[b_insts[i]];
                    if (is_vector(ins.type) || ins.op == Op::VLoad
                        || ins.op == Op::VStore)
                    {
                        body_ok = false;
                        break;
                    }
                    if ((op_flags(ins.op) & opf_side) != 0 && ins.op != Op::Load
                        && ins.op != Op::Store)
                    {
                        body_ok = false;
                        break;
                    }
                    if (ins.op == Op::Load || ins.op == Op::Store)
                    {
                        bool const is_st = (ins.op == Op::Store);
                        Type const mty   = ins.type;
                        if (mty == Type::I8 && !is_st)
                        {
                            has_i8_load = true;
                        }
                        else if (mty == Type::I32 || mty == Type::F32)
                        {
                            has_32_mem = true;
                        }
                        else
                        {
                            body_ok = false;
                            break;
                        }

                        auto addr = detail::analyze_lin_addr(
                            func,
                            def_block,
                            H,
                            B,
                            ins.a,
                            iv_val
                        );
                        addr.const_off += ins.imm;
                        std::int64_t const esz =
                            static_cast<std::int64_t>(type_size(mty));
                        if (!addr.ok || addr.iv_stride != esz)
                        {
                            body_ok = false;
                            break;
                        }
                        mem_ops.push_back({b_insts[i], is_st, mty, addr});
                        if (is_st)
                        {
                            has_store = true;
                        }
                        else
                        {
                            has_load = true;
                        }
                    }
                }
                if (!body_ok || (!has_load && !has_store))
                {
                    continue;
                }
                if (has_i8_load && has_32_mem)
                {
                    continue;
                }

                // Ensure no body value escapes outside {H, B}.
                std::vector<std::uint8_t> def_in_b(func.values.size(), 0u);
                for (std::size_t i = 0; i < body_len; ++i)
                {
                    ValueId const d = func.insts[b_insts[i]].dst;
                    if (d < def_in_b.size())
                    {
                        def_in_b[d] = 1u;
                    }
                }
                bool escapes = false;
                for (BlockId ob = 0; ob < nb && !escapes; ++ob)
                {
                    if (ob == H || ob == B)
                    {
                        continue;
                    }
                    for (InstId id : func.blocks[ob].insts)
                    {
                        Inst copy = func.insts[id];
                        detail::visit_slots(
                            func,
                            copy,
                            [&](std::uint32_t& s, std::uint32_t) noexcept
                            {
                                if (s < def_in_b.size() && def_in_b[s])
                                {
                                    escapes = true;
                                }
                            }
                        );
                    }
                }
                if (escapes)
                {
                    continue;
                }

                // Alias check for stores.
                if (has_store)
                {
                    bool alias_ok = true;
                    for (auto const& st : mem_ops)
                    {
                        if (!st.is_st)
                        {
                            continue;
                        }
                        if (st.addr.base_alloca == invalid_id)
                        {
                            alias_ok = false;
                            break;
                        }
                        for (auto const& other : mem_ops)
                        {
                            if (other.id == st.id)
                            {
                                continue;
                            }
                            if (other.addr.base_alloca != invalid_id
                                && other.addr.base_alloca
                                       != st.addr.base_alloca)
                            {
                                continue;  // Distinct stack arrays ->
                                           // guaranteed disjoint!
                            }
                            if (other.addr.base_alloca == st.addr.base_alloca
                                && !st.addr.has_dyn_off
                                && !other.addr.has_dyn_off
                                && st.addr.const_off == other.addr.const_off)
                            {
                                continue;  // Same lane (a[i] = f(a[i])) -> no
                                           // cross-lane dep!
                            }
                            alias_ok = false;
                            break;
                        }
                        if (!alias_ok)
                        {
                            break;
                        }
                    }
                    if (!alias_ok)
                    {
                        continue;
                    }
                }

                // Decide Mode B (I8 byte-range counting) vs Mode A (I32/F32
                // SIMD).
                bool const is_mode_b =
                    has_i8_load && !has_store && phis.size() >= 2u;
                bool const is_mode_a =
                    has_32_mem && (has_store || phis.size() >= 2u);
                if (!is_mode_a && !is_mode_b)
                {
                    continue;
                }

                auto is_inv = [&](ValueId v) noexcept -> bool
                {
                    return v < def_block.size() && def_block[v] != H
                           && def_block[v] != B;
                };

                // ---- Validate Mode B (I8 range-check counting) ----
                struct ByteRangeSpec
                {
                    std::size_t  phi_idx   = 0;
                    ValueId      load_val  = invalid_id;  // result of Load(I8)
                    bool         has_bitop = false;
                    Op           bitop     = Op::Or;
                    std::uint8_t bit_mask  = 0;
                    std::uint8_t lo        = 0;
                    std::uint8_t span      = 0;
                };

                std::vector<ByteRangeSpec> mode_b_specs;

                if (is_mode_b)
                {
                    bool b_ok = true;
                    for (std::size_t k = 0; k < phis.size(); ++k)
                    {
                        if (static_cast<int>(k) == iv_idx)
                        {
                            continue;
                        }
                        // Expect red_rhs = ZExt(ICmp(ULe/ULt, Sub(byte_expr,
                        // lo), span))
                        ValueId rhs = phis[k].red_rhs;
                        if (rhs >= func.values.size())
                        {
                            b_ok = false;
                            break;
                        }
                        Inst const& zr = func.insts[func.values[rhs].def];
                        if (zr.op != Op::ZExt || zr.a >= func.values.size())
                        {
                            b_ok = false;
                            break;
                        }
                        Inst const& ci = func.insts[func.values[zr.a].def];
                        if (ci.op != Op::ICmp)
                        {
                            b_ok = false;
                            break;
                        }
                        auto const   icc      = static_cast<ICmp>(ci.cc);
                        std::int64_t raw_span = 0;
                        if (!const_i64(ci.b, raw_span))
                        {
                            b_ok = false;
                            break;
                        }
                        std::int64_t span = -1;
                        if (icc == ICmp::ULe)
                        {
                            span = raw_span;
                        }
                        else if (icc == ICmp::ULt && raw_span > 0)
                        {
                            span = raw_span - 1;
                        }
                        else
                        {
                            b_ok = false;
                            break;
                        }
                        if (span < 0 || span > 255)
                        {
                            b_ok = false;
                            break;
                        }

                        if (ci.a >= func.values.size())
                        {
                            b_ok = false;
                            break;
                        }
                        Inst const&  si = func.insts[func.values[ci.a].def];
                        std::int64_t lo = -1;
                        ValueId      byte_expr = invalid_id;
                        std::int64_t sc        = 0;
                        if (si.op == Op::Sub && const_i64(si.b, sc) && sc >= 0
                            && sc <= 255)
                        {
                            lo        = sc;
                            byte_expr = si.a;
                        }
                        else if (si.op == Op::Add && const_i64(si.b, sc))
                        {
                            std::uint64_t const neg =
                                (0ull - static_cast<std::uint64_t>(sc))
                                & 0xFFFFFFFFull;
                            if (neg <= 255ull)
                            {
                                lo        = static_cast<std::int64_t>(neg);
                                byte_expr = si.a;
                            }
                        }
                        if (lo < 0 || lo + span > 255
                            || byte_expr >= func.values.size())
                        {
                            b_ok = false;
                            break;
                        }

                        // Peel optional Or/And/Xor with u8 const, then
                        // ZExt(Load(I8)).
                        ByteRangeSpec sp{};
                        sp.phi_idx = k;
                        sp.lo      = static_cast<std::uint8_t>(lo);
                        sp.span    = static_cast<std::uint8_t>(span);

                        ValueId     cur = byte_expr;
                        Inst const& be  = func.insts[func.values[cur].def];
                        if ((be.op == Op::Or || be.op == Op::And
                             || be.op == Op::Xor)
                            && const_i64(be.b, sc) && sc >= 0 && sc <= 255)
                        {
                            sp.has_bitop = true;
                            sp.bitop     = be.op;
                            sp.bit_mask  = static_cast<std::uint8_t>(sc);
                            cur          = be.a;
                        }
                        while (cur < func.values.size()
                               && func.values[cur].def < func.insts.size()
                               && func.insts[func.values[cur].def].op
                                      == Op::ZExt)
                        {
                            cur = func.insts[func.values[cur].def].a;
                        }
                        if (cur >= func.values.size()
                            || func.values[cur].def >= func.insts.size())
                        {
                            b_ok = false;
                            break;
                        }
                        Inst const& ld = func.insts[func.values[cur].def];
                        if (ld.op != Op::Load || ld.type != Type::I8)
                        {
                            b_ok = false;
                            break;
                        }
                        sp.load_val = cur;
                        mode_b_specs.push_back(sp);
                    }
                    if (!b_ok || mode_b_specs.empty())
                    {
                        continue;
                    }
                }

                // ---- Validate Mode A (I32/F32 or I64-promoted-from-I32 SIMD)
                // ----
                std::vector<std::uint8_t> need_vec(func.values.size(), 0u);
                bool                      is_mode_a64 = false;
                if (is_mode_a)
                {
                    auto try_mode_a = [&](bool mode64) -> bool
                    {
                        need_vec.assign(func.values.size(), 0u);
                        if (mode64 && phis.size() > 1u)
                        {
                            return false;  // pure store loops only for mode64
                        }
                        for (std::size_t k = 0; k < phis.size(); ++k)
                        {
                            if (static_cast<int>(k) == iv_idx)
                            {
                                continue;
                            }
                            if (phis[k].type != Type::I32)
                            {
                                return false;
                            }
                        }
                        std::vector<ValueId> worklist;
                        for (auto const& m : mem_ops)
                        {
                            if (m.is_st)
                            {
                                if (mode64 && m.ty != Type::I32)
                                {
                                    return false;
                                }
                                ValueId const sv = func.insts[m.id].b;
                                if (mode64)
                                {
                                    // Expect Store(I32, Trunc(I32, expr64))
                                    if (sv >= func.values.size())
                                    {
                                        return false;
                                    }
                                    InstId const td = func.values[sv].def;
                                    if (td >= func.insts.size()
                                        || func.insts[td].op != Op::Trunc
                                        || func.value_type(func.insts[td].a)
                                               != Type::I64)
                                    {
                                        return false;
                                    }
                                    ValueId const e64 = func.insts[td].a;
                                    if (e64 < need_vec.size() && !need_vec[e64])
                                    {
                                        need_vec[e64] = 1u;
                                        worklist.push_back(e64);
                                    }
                                }
                                else if (sv < need_vec.size() && !need_vec[sv])
                                {
                                    need_vec[sv] = 1u;
                                    worklist.push_back(sv);
                                }
                            }
                            else if (mode64 && m.ty != Type::I32)
                            {
                                return false;
                            }
                        }
                        for (std::size_t k = 0; k < phis.size(); ++k)
                        {
                            if (static_cast<int>(k) == iv_idx)
                            {
                                continue;
                            }
                            ValueId const rv = phis[k].red_rhs;
                            if (rv < need_vec.size() && !need_vec[rv])
                            {
                                need_vec[rv] = 1u;
                                worklist.push_back(rv);
                            }
                        }

                        while (!worklist.empty())
                        {
                            ValueId const v = worklist.back();
                            worklist.pop_back();
                            if (is_inv(v))
                            {
                                Type const vt = func.value_type(v);
                                if (mode64)
                                {
                                    return false;  // mode64 only handles const
                                                   // shifts/loads for now
                                }
                                if (vt != Type::I32 && vt != Type::F32)
                                {
                                    return false;
                                }
                                continue;
                            }
                            if (v == iv_val)
                            {
                                if (mode64)
                                {
                                    return false;
                                }
                                continue;
                            }
                            InstId const d = func.values[v].def;
                            if (d >= func.insts.size())
                            {
                                return false;
                            }
                            Inst const& ins      = func.insts[d];
                            auto        push_dep = [&](ValueId x)
                            {
                                if (x < need_vec.size() && !need_vec[x])
                                {
                                    need_vec[x] = 1u;
                                    worklist.push_back(x);
                                }
                            };
                            if (mode64)
                            {
                                switch (ins.op)
                                {
                                    case Op::ZExt:
                                    {
                                        if (ins.type != Type::I64
                                            || ins.a >= func.values.size())
                                        {
                                            return false;
                                        }
                                        InstId const ld =
                                            func.values[ins.a].def;
                                        if (ld >= func.insts.size()
                                            || func.insts[ld].op != Op::Load
                                            || func.insts[ld].type != Type::I32)
                                        {
                                            return false;
                                        }
                                        break;
                                    }
                                    case Op::Add:
                                    case Op::And:
                                    case Op::Or:
                                    case Op::Xor:
                                        if (ins.type != Type::I64)
                                        {
                                            return false;
                                        }
                                        push_dep(ins.a);
                                        push_dep(ins.b);
                                        break;
                                    case Op::Mul:
                                    {
                                        if (ins.type != Type::I64)
                                        {
                                            return false;
                                        }
                                        std::int64_t ck = 0;
                                        bool const   pow2_b =
                                            const_i64(ins.b, ck) && ck > 0
                                            && (static_cast<std::uint64_t>(ck)
                                                & (static_cast<std::uint64_t>(
                                                       ck
                                                   )
                                                   - 1u))
                                                   == 0u;
                                        bool const pow2_a =
                                            const_i64(ins.a, ck) && ck > 0
                                            && (static_cast<std::uint64_t>(ck)
                                                & (static_cast<std::uint64_t>(
                                                       ck
                                                   )
                                                   - 1u))
                                                   == 0u;
                                        if (pow2_b)
                                        {
                                            push_dep(ins.a);
                                        }
                                        else if (pow2_a)
                                        {
                                            push_dep(ins.b);
                                        }
                                        else
                                        {
                                            return false;
                                        }
                                        break;
                                    }
                                    case Op::Shl:
                                    case Op::LShr:
                                    {
                                        std::int64_t sh = 0;
                                        if (ins.type != Type::I64
                                            || !const_i64(ins.b, sh) || sh < 0
                                            || sh >= 64)
                                        {
                                            return false;
                                        }
                                        push_dep(ins.a);
                                        break;
                                    }
                                    default:
                                        return false;
                                }
                                continue;
                            }
                            switch (ins.op)
                            {
                                case Op::IConst:
                                case Op::FConst:
                                    if (ins.type != Type::I32
                                        && ins.type != Type::F32)
                                    {
                                        return false;
                                    }
                                    break;
                                case Op::Load:
                                    if (ins.type != Type::I32
                                        && ins.type != Type::F32)
                                    {
                                        return false;
                                    }
                                    break;
                                case Op::Add:
                                case Op::Sub:
                                case Op::And:
                                case Op::Or:
                                case Op::Xor:
                                    if (ins.type != Type::I32)
                                    {
                                        return false;
                                    }
                                    push_dep(ins.a);
                                    push_dep(ins.b);
                                    break;
                                case Op::Mul:
                                {
                                    if (ins.type != Type::I32)
                                    {
                                        return false;
                                    }
                                    std::int64_t ck = 0;
                                    bool const   pow2_b =
                                        const_i64(ins.b, ck) && ck > 0
                                        && (static_cast<std::uint64_t>(ck)
                                            & (static_cast<std::uint64_t>(ck)
                                               - 1u))
                                               == 0u;
                                    bool const pow2_a =
                                        const_i64(ins.a, ck) && ck > 0
                                        && (static_cast<std::uint64_t>(ck)
                                            & (static_cast<std::uint64_t>(ck)
                                               - 1u))
                                               == 0u;
                                    if (!use_avx2 && !pow2_a && !pow2_b)
                                    {
                                        return false;
                                    }
                                    if (pow2_b)
                                    {
                                        push_dep(ins.a);
                                    }
                                    else if (pow2_a)
                                    {
                                        push_dep(ins.b);
                                    }
                                    else
                                    {
                                        push_dep(ins.a);
                                        push_dep(ins.b);
                                    }
                                    break;
                                }
                                case Op::Shl:
                                case Op::LShr:
                                {
                                    std::int64_t sh = 0;
                                    if (ins.type != Type::I32
                                        || !const_i64(ins.b, sh) || sh < 0
                                        || sh >= 32)
                                    {
                                        return false;
                                    }
                                    push_dep(ins.a);
                                    break;
                                }
                                case Op::FAdd:
                                case Op::FSub:
                                case Op::FMul:
                                case Op::FDiv:
                                    if (ins.type != Type::F32)
                                    {
                                        return false;
                                    }
                                    push_dep(ins.a);
                                    push_dep(ins.b);
                                    break;
                                case Op::Bitcast:
                                    if ((ins.type == Type::I32
                                         || ins.type == Type::F32)
                                        && (func.value_type(ins.a) == Type::I32
                                            || func.value_type(ins.a)
                                                   == Type::F32))
                                    {
                                        push_dep(ins.a);
                                    }
                                    else
                                    {
                                        return false;
                                    }
                                    break;
                                default:
                                    return false;
                            }
                        }
                        return true;
                    };

                    if (!try_mode_a(false))
                    {
                        if (has_store && try_mode_a(true))
                        {
                            is_mode_a64 = true;
                        }
                        else
                        {
                            continue;
                        }
                    }
                }

                // ---- Emit Vectorized Loop CFG (with 2x unrolling + dual
                // accumulators)! ----
                Type const          vty = use_avx2 ? Type::V256 : Type::V128;
                std::uint32_t const VF  = is_mode_b     ? (use_avx2 ? 32u : 16u)
                                          : is_mode_a64 ? (use_avx2 ? 4u : 2u)
                                                        : (use_avx2 ? 8u : 4u);
                std::uint32_t const unroll_vec = (body_len <= 28u) ? 2u : 1u;
                std::uint32_t const step_total = VF * unroll_vec;
                std::int64_t const  slice_bytes =
                    is_mode_b     ? static_cast<std::int64_t>(VF)
                    : is_mode_a64 ? static_cast<std::int64_t>(VF * 4u)
                                  : static_cast<std::int64_t>(VF * 4u);

                auto emit_in = [&](BlockId blk, Inst ins) -> ValueId
                {
                    auto const vid = static_cast<ValueId>(func.values.size());
                    auto const iid = static_cast<InstId>(func.insts.size());
                    ins.dst        = vid;
                    func.values.push_back(ValueInfo{ins.type, iid});
                    func.insts.push_back(ins);
                    func.blocks[blk].insts.push_back(iid);
                    return vid;
                };
                auto emit_void = [&](BlockId blk, Inst ins)
                {
                    auto const iid = static_cast<InstId>(func.insts.size());
                    ins.dst        = invalid_id;
                    func.insts.push_back(ins);
                    func.blocks[blk].insts.push_back(iid);
                };
                auto emit_phi2 = [&](BlockId blk,
                                     Type    ty,
                                     BlockId p0,
                                     ValueId v0,
                                     BlockId p1,
                                     ValueId v1) -> ValueId
                {
                    auto const base =
                        static_cast<std::uint32_t>(func.operands.size());
                    func.operands.push_back(v0);
                    func.operands.push_back(p0);
                    func.operands.push_back(v1);
                    func.operands.push_back(p1);
                    return emit_in(
                        blk,
                        Inst{.op = Op::Phi, .type = ty, .b = base, .c = 2}
                    );
                };
                auto emit_phi3 = [&](BlockId blk,
                                     Type    ty,
                                     BlockId p0,
                                     ValueId v0,
                                     BlockId p1,
                                     ValueId v1,
                                     BlockId p2,
                                     ValueId v2) -> ValueId
                {
                    auto const base =
                        static_cast<std::uint32_t>(func.operands.size());
                    func.operands.push_back(v0);
                    func.operands.push_back(p0);
                    func.operands.push_back(v1);
                    func.operands.push_back(p1);
                    func.operands.push_back(v2);
                    func.operands.push_back(p2);
                    return emit_in(
                        blk,
                        Inst{.op = Op::Phi, .type = ty, .b = base, .c = 3}
                    );
                };
                auto emit_ic =
                    [&](BlockId blk, Type ty, std::int64_t v) -> ValueId
                {
                    std::uint64_t const m =
                        (ty == Type::I32)
                            ? (static_cast<std::uint64_t>(v) & 0xFFFFFFFFull)
                            : static_cast<std::uint64_t>(v);
                    return emit_in(
                        blk,
                        Inst{
                            .op   = Op::IConst,
                            .type = ty,
                            .imm  = static_cast<std::int64_t>(m)
                        }
                    );
                };

                std::vector<InstId> const orig_body(
                    b_insts.begin(),
                    b_insts.begin() + body_len
                );
                std::size_t const np = phis.size();

                auto new_blk = [&]() -> BlockId
                {
                    auto const id = static_cast<BlockId>(func.blocks.size());
                    func.blocks.emplace_back();
                    return id;
                };
                BlockId const PreVec    = new_blk();
                BlockId const VecH      = new_blk();
                BlockId const VecExit   = new_blk();
                BlockId const EpiCheck  = new_blk();
                BlockId const EpiH      = new_blk();
                BlockId const ExitMerge = new_blk();

                // 1. Entry guard in H.
                func.blocks[H].insts.clear();
                ValueId const entry_cmp = emit_in(
                    H,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(cc),
                        .a    = phis[iv_idx].init,
                        .b    = limit,
                    }
                );
                emit_void(
                    H,
                    Inst{
                        .op = Op::CondBr,
                        .a  = entry_cmp,
                        .b  = PreVec,
                        .c  = ExitMerge
                    }
                );

                // 2. PreVec: compute vec_trips & vec_end, plus invariant
                // splats!
                ValueId const trip = emit_in(
                    PreVec,
                    Inst{
                        .op   = Op::Sub,
                        .type = iv_ty,
                        .a    = limit,
                        .b    = phis[iv_idx].init,
                    }
                );
                ValueId const mask_c = emit_ic(
                    PreVec,
                    iv_ty,
                    ~static_cast<std::int64_t>(step_total - 1u)
                );
                ValueId const vec_trips = emit_in(
                    PreVec,
                    Inst{
                        .op   = Op::And,
                        .type = iv_ty,
                        .a    = trip,
                        .b    = mask_c,
                    }
                );
                ValueId const vec_end = emit_in(
                    PreVec,
                    Inst{
                        .op   = Op::Add,
                        .type = iv_ty,
                        .a    = phis[iv_idx].init,
                        .b    = vec_trips,
                    }
                );
                ValueId const zero_iv = emit_ic(PreVec, iv_ty, 0);
                ValueId const has_vec = emit_in(
                    PreVec,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(ICmp::Ne),
                        .a    = vec_trips,
                        .b    = zero_iv,
                    }
                );

                ValueId v_zero = invalid_id;
                if (np > 1u || is_mode_b)
                {
                    ValueId const z32 = emit_ic(PreVec, Type::I32, 0);
                    v_zero            = emit_in(
                        PreVec,
                        Inst{
                            .op   = Op::VSplat,
                            .type = vty,
                            .cc   = static_cast<std::uint8_t>(Type::I32),
                            .a    = z32,
                        }
                    );
                }

                // Cache for invariant splats emitted in PreVec (inserted before
                // CondBr).
                std::unordered_map<ValueId, ValueId> splat_cache;
                auto get_splat32 = [&](ValueId scalar_v) -> ValueId
                {
                    auto it = splat_cache.find(scalar_v);
                    if (it != splat_cache.end())
                    {
                        return it->second;
                    }
                    ValueId const sp = emit_in(
                        PreVec,
                        Inst{
                            .op   = Op::VSplat,
                            .type = vty,
                            .cc   = static_cast<std::uint8_t>(Type::I32),
                            .a    = scalar_v,
                        }
                    );
                    splat_cache[scalar_v] = sp;
                    return sp;
                };
                std::unordered_map<std::uint8_t, ValueId> splat8_cache;
                auto get_splat8 = [&](std::uint8_t byte_val) -> ValueId
                {
                    auto it = splat8_cache.find(byte_val);
                    if (it != splat8_cache.end())
                    {
                        return it->second;
                    }
                    ValueId const c  = emit_ic(PreVec, Type::I32, byte_val);
                    ValueId const sp = emit_in(
                        PreVec,
                        Inst{
                            .op   = Op::VSplat,
                            .type = vty,
                            .cc   = static_cast<std::uint8_t>(Type::I8),
                            .a    = c,
                        }
                    );
                    splat8_cache[byte_val] = sp;
                    return sp;
                };

                // 3. VecH: Phis for IV, optional vector IV ramp, and dual
                // reduction accumulators.
                ValueId const v_iv_phi = emit_phi2(
                    VecH,
                    iv_ty,
                    PreVec,
                    phis[iv_idx].init,
                    VecH,
                    phis[iv_idx].init
                );
                bool const uses_v_iv      = is_mode_a && !is_mode_a64
                                            && iv_val < need_vec.size()
                                            && need_vec[iv_val];
                ValueId    v_iv_vec_phi   = invalid_id;
                ValueId    v_iv_step_vec  = invalid_id;
                ValueId    v_iv_step2_vec = invalid_id;
                if (uses_v_iv)
                {
                    ValueId iv0_32 = phis[iv_idx].init;
                    if (iv_ty == Type::I64)
                    {
                        iv0_32 = emit_in(
                            PreVec,
                            Inst{
                                .op   = Op::Trunc,
                                .type = Type::I32,
                                .a    = iv0_32,
                            }
                        );
                    }
                    ValueId const v_iv_init = emit_in(
                        PreVec,
                        Inst{
                            .op   = Op::VStepI32,
                            .type = vty,
                            .cc   = static_cast<std::uint8_t>(Type::I32),
                            .a    = iv0_32,
                        }
                    );
                    ValueId const vf32_c = emit_ic(
                        PreVec,
                        Type::I32,
                        static_cast<std::int64_t>(VF)
                    );
                    v_iv_step_vec         = get_splat32(vf32_c);
                    ValueId const vf2_32c = emit_ic(
                        PreVec,
                        Type::I32,
                        static_cast<std::int64_t>(step_total)
                    );
                    v_iv_step2_vec = get_splat32(vf2_32c);
                    v_iv_vec_phi   = emit_phi2(
                        VecH,
                        vty,
                        PreVec,
                        v_iv_init,
                        VecH,
                        v_iv_init
                    );
                }
                std::vector<ValueId> v_red_phis(np, invalid_id);
                std::vector<ValueId> v_red_phis2(np, invalid_id);
                for (std::size_t k = 0; k < np; ++k)
                {
                    if (static_cast<int>(k) == iv_idx)
                    {
                        continue;
                    }
                    v_red_phis[k] =
                        emit_phi2(VecH, vty, PreVec, v_zero, VecH, v_zero);
                    if (unroll_vec == 2u)
                    {
                        v_red_phis2[k] =
                            emit_phi2(VecH, vty, PreVec, v_zero, VecH, v_zero);
                    }
                }

                // Scalar address clone map for VecH (shared across unrolled
                // slices via +byte_off!).
                std::unordered_map<ValueId, ValueId> scalar_addr_map;
                scalar_addr_map[iv_val] = v_iv_phi;
                auto eval_scalar_addr   = [&](ValueId orig_v,
                                              auto&&  self) -> ValueId
                {
                    auto it = scalar_addr_map.find(orig_v);
                    if (it != scalar_addr_map.end())
                    {
                        return it->second;
                    }
                    if (is_inv(orig_v))
                    {
                        return orig_v;
                    }
                    InstId const d    = func.values[orig_v].def;
                    Inst         copy = func.insts[d];
                    detail::visit_slots(
                        func,
                        copy,
                        [&](std::uint32_t& s, std::uint32_t) noexcept
                        {
                            s = self(s, self);
                        }
                    );
                    ValueId const nv        = emit_in(VecH, copy);
                    scalar_addr_map[orig_v] = nv;
                    return nv;
                };

                auto emit_vec_slice = [&](std::int64_t byte_off,
                                          ValueId      slice_v_iv,
                                          std::vector<ValueId> const& red_in,
                                          std::vector<ValueId>&       red_out)
                {
                    if (is_mode_b)
                    {
                        std::unordered_map<ValueId, ValueId> vload_map;
                        for (auto const& sp : mode_b_specs)
                        {
                            if (!vload_map.contains(sp.load_val))
                            {
                                Inst const& ld =
                                    func.insts[func.values[sp.load_val].def];
                                ValueId const ptr =
                                    eval_scalar_addr(ld.a, eval_scalar_addr);
                                ValueId const vl = emit_in(
                                    VecH,
                                    Inst{
                                        .op   = Op::VLoad,
                                        .type = vty,
                                        .a    = ptr,
                                        .imm  = ld.imm + byte_off,
                                    }
                                );
                                vload_map[sp.load_val] = vl;
                            }
                        }
                        ValueId const v_one8 = get_splat8(1u);
                        for (auto const& sp : mode_b_specs)
                        {
                            ValueId cur = vload_map[sp.load_val];
                            if (sp.has_bitop)
                            {
                                Op const vop = (sp.bitop == Op::Or) ? Op::VOr
                                               : (sp.bitop == Op::And)
                                                   ? Op::VAnd
                                                   : Op::VXor;
                                cur          = emit_in(
                                    VecH,
                                    Inst{
                                        .op   = vop,
                                        .type = vty,
                                        .cc =
                                            static_cast<std::uint8_t>(Type::I8),
                                        .a = cur,
                                        .b = get_splat8(sp.bit_mask),
                                    }
                                );
                            }
                            if (sp.lo != 0u)
                            {
                                cur = emit_in(
                                    VecH,
                                    Inst{
                                        .op   = Op::VSub,
                                        .type = vty,
                                        .cc =
                                            static_cast<std::uint8_t>(Type::I8),
                                        .a = cur,
                                        .b = get_splat8(sp.lo),
                                    }
                                );
                            }
                            ValueId const msk = emit_in(
                                VecH,
                                Inst{
                                    .op   = Op::VCmpULe,
                                    .type = vty,
                                    .cc   = static_cast<std::uint8_t>(Type::I8),
                                    .a    = cur,
                                    .b    = get_splat8(sp.span),
                                }
                            );
                            ValueId const ones = emit_in(
                                VecH,
                                Inst{
                                    .op   = Op::VAnd,
                                    .type = vty,
                                    .cc   = static_cast<std::uint8_t>(Type::I8),
                                    .a    = msk,
                                    .b    = v_one8,
                                }
                            );
                            ValueId const sad = emit_in(
                                VecH,
                                Inst{
                                    .op   = Op::VPsadbw,
                                    .type = vty,
                                    .cc   = static_cast<std::uint8_t>(Type::I8),
                                    .a    = ones,
                                    .b    = v_zero,
                                }
                            );
                            red_out[sp.phi_idx] = emit_in(
                                VecH,
                                Inst{
                                    .op   = Op::VAdd,
                                    .type = vty,
                                    .cc = static_cast<std::uint8_t>(Type::I64),
                                    .a  = red_in[sp.phi_idx],
                                    .b  = sad,
                                }
                            );
                        }
                    }
                    else if (is_mode_a64)
                    {
                        std::unordered_map<ValueId, ValueId> vec_map;
                        for (InstId oid : orig_body)
                        {
                            Inst const ins = func.insts[oid];
                            if (ins.op == Op::Store)
                            {
                                Inst const& tr =
                                    func.insts[func.values[ins.b].def];
                                ValueId const ptr =
                                    eval_scalar_addr(ins.a, eval_scalar_addr);
                                emit_void(
                                    VecH,
                                    Inst{
                                        .op   = Op::VStoreTrunc32,
                                        .type = vty,
                                        .a    = ptr,
                                        .b    = vec_map[tr.a],
                                        .imm  = ins.imm + byte_off,
                                    }
                                );
                                continue;
                            }
                            if (ins.dst == invalid_id
                                || ins.dst >= need_vec.size()
                                || !need_vec[ins.dst])
                            {
                                continue;
                            }
                            ValueId nv = invalid_id;
                            if (ins.op == Op::ZExt)
                            {
                                Inst const& ld =
                                    func.insts[func.values[ins.a].def];
                                ValueId const ptr =
                                    eval_scalar_addr(ld.a, eval_scalar_addr);
                                nv = emit_in(
                                    VecH,
                                    Inst{
                                        .op   = Op::VLoadZExt32,
                                        .type = vty,
                                        .a    = ptr,
                                        .imm  = ld.imm + byte_off,
                                    }
                                );
                            }
                            else if (ins.op == Op::Mul)
                            {
                                std::int64_t ck = 0;
                                if (const_i64(ins.b, ck) && ck > 0
                                    && (static_cast<std::uint64_t>(ck)
                                        & (static_cast<std::uint64_t>(ck) - 1u))
                                           == 0u)
                                {
                                    auto const k = static_cast<std::int64_t>(
                                        std::countr_zero(
                                            static_cast<std::uint64_t>(ck)
                                        )
                                    );
                                    nv = (k == 0) ? vec_map[ins.a]
                                                  : emit_in(
                                                        VecH,
                                                        Inst{
                                                            .op   = Op::VShl,
                                                            .type = vty,
                                                            .cc   = static_cast<
                                                                std::uint8_t>(
                                                                Type::I64
                                                            ),
                                                            .a = vec_map[ins.a],
                                                            .imm = k,
                                                        }
                                                    );
                                }
                                else
                                {
                                    const_i64(ins.a, ck);
                                    auto const k = static_cast<std::int64_t>(
                                        std::countr_zero(
                                            static_cast<std::uint64_t>(ck)
                                        )
                                    );
                                    nv = (k == 0) ? vec_map[ins.b]
                                                  : emit_in(
                                                        VecH,
                                                        Inst{
                                                            .op   = Op::VShl,
                                                            .type = vty,
                                                            .cc   = static_cast<
                                                                std::uint8_t>(
                                                                Type::I64
                                                            ),
                                                            .a = vec_map[ins.b],
                                                            .imm = k,
                                                        }
                                                    );
                                }
                            }
                            else if (ins.op == Op::Shl || ins.op == Op::LShr)
                            {
                                std::int64_t sh = 0;
                                const_i64(ins.b, sh);
                                nv = emit_in(
                                    VecH,
                                    Inst{
                                        .op   = (ins.op == Op::Shl) ? Op::VShl
                                                                    : Op::VLShr,
                                        .type = vty,
                                        .cc   = static_cast<std::uint8_t>(
                                            Type::I64
                                        ),
                                        .a   = vec_map[ins.a],
                                        .imm = sh,
                                    }
                                );
                            }
                            else
                            {
                                Op const vop = (ins.op == Op::Add)   ? Op::VAdd
                                               : (ins.op == Op::And) ? Op::VAnd
                                               : (ins.op == Op::Or)  ? Op::VOr
                                                                     : Op::VXor;
                                nv           = emit_in(
                                    VecH,
                                    Inst{
                                        .op   = vop,
                                        .type = vty,
                                        .cc   = static_cast<std::uint8_t>(
                                            Type::I64
                                        ),
                                        .a = vec_map[ins.a],
                                        .b = vec_map[ins.b],
                                    }
                                );
                            }
                            vec_map[ins.dst] = nv;
                        }
                    }
                    else
                    {
                        std::unordered_map<ValueId, ValueId> vec_map;
                        auto get_vec = [&](ValueId orig_v) -> ValueId
                        {
                            auto it = vec_map.find(orig_v);
                            if (it != vec_map.end())
                            {
                                return it->second;
                            }
                            if (orig_v == iv_val)
                            {
                                vec_map[orig_v] = slice_v_iv;
                                return slice_v_iv;
                            }
                            if (is_inv(orig_v))
                            {
                                ValueId const sp = get_splat32(orig_v);
                                vec_map[orig_v]  = sp;
                                return sp;
                            }
                            return invalid_id;
                        };

                        for (InstId oid : orig_body)
                        {
                            Inst const ins = func.insts[oid];
                            if (ins.op == Op::Store)
                            {
                                ValueId const ptr =
                                    eval_scalar_addr(ins.a, eval_scalar_addr);
                                ValueId const vv = get_vec(ins.b);
                                emit_void(
                                    VecH,
                                    Inst{
                                        .op   = Op::VStore,
                                        .type = vty,
                                        .a    = ptr,
                                        .b    = vv,
                                        .imm  = ins.imm + byte_off,
                                    }
                                );
                                continue;
                            }
                            if (ins.dst == invalid_id
                                || ins.dst >= need_vec.size()
                                || !need_vec[ins.dst])
                            {
                                continue;
                            }
                            ValueId nv = invalid_id;
                            if (ins.op == Op::IConst || ins.op == Op::FConst)
                            {
                                ValueId const cv = emit_in(PreVec, ins);
                                nv               = get_splat32(cv);
                            }
                            else if (ins.op == Op::Load)
                            {
                                ValueId const ptr =
                                    eval_scalar_addr(ins.a, eval_scalar_addr);
                                nv = emit_in(
                                    VecH,
                                    Inst{
                                        .op   = Op::VLoad,
                                        .type = vty,
                                        .a    = ptr,
                                        .imm  = ins.imm + byte_off,
                                    }
                                );
                            }
                            else if (ins.op == Op::Bitcast)
                            {
                                nv = get_vec(ins.a);
                            }
                            else if (ins.op == Op::Shl || ins.op == Op::LShr)
                            {
                                std::int64_t sh = 0;
                                const_i64(ins.b, sh);
                                nv = emit_in(
                                    VecH,
                                    Inst{
                                        .op   = (ins.op == Op::Shl) ? Op::VShl
                                                                    : Op::VLShr,
                                        .type = vty,
                                        .cc   = static_cast<std::uint8_t>(
                                            Type::I32
                                        ),
                                        .a   = get_vec(ins.a),
                                        .imm = sh,
                                    }
                                );
                            }
                            else if (ins.op == Op::Mul)
                            {
                                std::int64_t ck = 0;
                                if (const_i64(ins.b, ck) && ck > 0
                                    && (static_cast<std::uint64_t>(ck)
                                        & (static_cast<std::uint64_t>(ck) - 1u))
                                           == 0u)
                                {
                                    auto const k = static_cast<std::int64_t>(
                                        std::countr_zero(
                                            static_cast<std::uint64_t>(ck)
                                        )
                                    );
                                    nv = (k == 0) ? get_vec(ins.a)
                                                  : emit_in(
                                                        VecH,
                                                        Inst{
                                                            .op   = Op::VShl,
                                                            .type = vty,
                                                            .cc   = static_cast<
                                                                std::uint8_t>(
                                                                Type::I32
                                                            ),
                                                            .a = get_vec(ins.a),
                                                            .imm = k,
                                                        }
                                                    );
                                }
                                else if (
                                    const_i64(ins.a, ck) && ck > 0
                                    && (static_cast<std::uint64_t>(ck)
                                        & (static_cast<std::uint64_t>(ck) - 1u))
                                           == 0u
                                )
                                {
                                    auto const k = static_cast<std::int64_t>(
                                        std::countr_zero(
                                            static_cast<std::uint64_t>(ck)
                                        )
                                    );
                                    nv = (k == 0) ? get_vec(ins.b)
                                                  : emit_in(
                                                        VecH,
                                                        Inst{
                                                            .op   = Op::VShl,
                                                            .type = vty,
                                                            .cc   = static_cast<
                                                                std::uint8_t>(
                                                                Type::I32
                                                            ),
                                                            .a = get_vec(ins.b),
                                                            .imm = k,
                                                        }
                                                    );
                                }
                                else
                                {
                                    nv = emit_in(
                                        VecH,
                                        Inst{
                                            .op   = Op::VMul,
                                            .type = vty,
                                            .cc   = static_cast<std::uint8_t>(
                                                Type::I32
                                            ),
                                            .a = get_vec(ins.a),
                                            .b = get_vec(ins.b),
                                        }
                                    );
                                }
                            }
                            else
                            {
                                Op   vop   = Op::VAdd;
                                Type ltype = (ins.type == Type::F32)
                                                 ? Type::F32
                                                 : Type::I32;
                                switch (ins.op)
                                {
                                    case Op::Add:
                                        vop = Op::VAdd;
                                        break;
                                    case Op::Sub:
                                        vop = Op::VSub;
                                        break;
                                    case Op::And:
                                        vop = Op::VAnd;
                                        break;
                                    case Op::Or:
                                        vop = Op::VOr;
                                        break;
                                    case Op::Xor:
                                        vop = Op::VXor;
                                        break;
                                    case Op::FAdd:
                                        vop = Op::VFAdd;
                                        break;
                                    case Op::FSub:
                                        vop = Op::VFSub;
                                        break;
                                    case Op::FMul:
                                        vop = Op::VFMul;
                                        break;
                                    case Op::FDiv:
                                        vop = Op::VFDiv;
                                        break;
                                    default:
                                        break;
                                }
                                nv = emit_in(
                                    VecH,
                                    Inst{
                                        .op   = vop,
                                        .type = vty,
                                        .cc = static_cast<std::uint8_t>(ltype),
                                        .a  = get_vec(ins.a),
                                        .b  = get_vec(ins.b),
                                    }
                                );
                            }
                            vec_map[ins.dst] = nv;
                        }

                        for (std::size_t k = 0; k < np; ++k)
                        {
                            if (static_cast<int>(k) == iv_idx)
                            {
                                continue;
                            }
                            ValueId const vrhs = get_vec(phis[k].red_rhs);
                            red_out[k]         = emit_in(
                                VecH,
                                Inst{
                                    .op   = Op::VAdd,
                                    .type = vty,
                                    .cc = static_cast<std::uint8_t>(Type::I32),
                                    .a  = red_in[k],
                                    .b  = vrhs,
                                }
                            );
                        }
                    }
                };

                std::vector<ValueId> v_red_next(np, invalid_id);
                std::vector<ValueId> v_red_next2(np, invalid_id);
                emit_vec_slice(0, v_iv_vec_phi, v_red_phis, v_red_next);
                if (unroll_vec == 2u)
                {
                    ValueId v_iv_v1 = invalid_id;
                    if (uses_v_iv)
                    {
                        v_iv_v1 = emit_in(
                            VecH,
                            Inst{
                                .op   = Op::VAdd,
                                .type = vty,
                                .cc   = static_cast<std::uint8_t>(Type::I32),
                                .a    = v_iv_vec_phi,
                                .b    = v_iv_step_vec,
                            }
                        );
                    }
                    emit_vec_slice(
                        slice_bytes,
                        v_iv_v1,
                        v_red_phis2,
                        v_red_next2
                    );
                }

                // Finish PreVec terminator now that all invariant splats have
                // been emitted in PreVec!
                emit_void(
                    PreVec,
                    Inst{
                        .op = Op::CondBr,
                        .a  = has_vec,
                        .b  = VecH,
                        .c  = EpiCheck
                    }
                );

                // Finish VecH IV increment + optional vector IV increment +
                // backedge branch.
                if (uses_v_iv)
                {
                    ValueId const v_iv_vec_next = emit_in(
                        VecH,
                        Inst{
                            .op   = Op::VAdd,
                            .type = vty,
                            .cc   = static_cast<std::uint8_t>(Type::I32),
                            .a    = v_iv_vec_phi,
                            .b    = v_iv_step2_vec,
                        }
                    );
                    Inst const& vpi = func.insts[func.values[v_iv_vec_phi].def];
                    func.operands[vpi.b + 2u] = v_iv_vec_next;
                }
                ValueId const vf_c =
                    emit_ic(VecH, iv_ty, static_cast<std::int64_t>(step_total));
                ValueId const v_iv_next = emit_in(
                    VecH,
                    Inst{
                        .op   = Op::Add,
                        .type = iv_ty,
                        .a    = v_iv_phi,
                        .b    = vf_c,
                    }
                );
                {
                    Inst const& pi = func.insts[func.values[v_iv_phi].def];
                    func.operands[pi.b + 2u] = v_iv_next;
                }
                for (std::size_t k = 0; k < np; ++k)
                {
                    if (static_cast<int>(k) == iv_idx)
                    {
                        continue;
                    }
                    Inst const& pi = func.insts[func.values[v_red_phis[k]].def];
                    func.operands[pi.b + 2u] = v_red_next[k];
                    if (unroll_vec == 2u)
                    {
                        Inst const& pi2 =
                            func.insts[func.values[v_red_phis2[k]].def];
                        func.operands[pi2.b + 2u] = v_red_next2[k];
                    }
                }
                ValueId const vec_cont = emit_in(
                    VecH,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(ICmp::Ne),
                        .a    = v_iv_next,
                        .b    = vec_end,
                    }
                );
                emit_void(
                    VecH,
                    Inst{
                        .op = Op::CondBr,
                        .a  = vec_cont,
                        .b  = VecH,
                        .c  = VecExit
                    }
                );

                // 4. VecExit: combine dual accumulators & horizontal reduction.
                std::vector<ValueId> after_vec(np, invalid_id);
                after_vec[iv_idx] = v_iv_next;
                for (std::size_t k = 0; k < np; ++k)
                {
                    if (static_cast<int>(k) == iv_idx)
                    {
                        continue;
                    }
                    Type const red_lane = is_mode_b ? Type::I64 : Type::I32;
                    ValueId    v_sum    = v_red_next[k];
                    if (unroll_vec == 2u)
                    {
                        v_sum = emit_in(
                            VecExit,
                            Inst{
                                .op   = Op::VAdd,
                                .type = vty,
                                .cc   = static_cast<std::uint8_t>(red_lane),
                                .a    = v_red_next[k],
                                .b    = v_red_next2[k],
                            }
                        );
                    }
                    ValueId red_s = emit_in(
                        VecExit,
                        Inst{
                            .op   = Op::VReduceAdd,
                            .type = red_lane,
                            .cc   = static_cast<std::uint8_t>(red_lane),
                            .a    = v_sum,
                        }
                    );
                    if (red_lane == Type::I64 && phis[k].type == Type::I32)
                    {
                        red_s = emit_in(
                            VecExit,
                            Inst{
                                .op   = Op::Trunc,
                                .type = Type::I32,
                                .a    = red_s,
                            }
                        );
                    }
                    else if (red_lane == Type::I32 && phis[k].type == Type::I64)
                    {
                        red_s = emit_in(
                            VecExit,
                            Inst{
                                .op   = Op::ZExt,
                                .type = Type::I64,
                                .a    = red_s,
                            }
                        );
                    }
                    after_vec[k] = emit_in(
                        VecExit,
                        Inst{
                            .op   = Op::Add,
                            .type = phis[k].type,
                            .a    = phis[k].init,
                            .b    = red_s,
                        }
                    );
                }
                emit_void(VecExit, Inst{.op = Op::Br, .a = EpiCheck});

                // 5. EpiCheck: merge PreVec and VecExit, check iv != limit.
                std::vector<ValueId> epi_in(np);
                for (std::size_t k = 0; k < np; ++k)
                {
                    epi_in[k] = emit_phi2(
                        EpiCheck,
                        phis[k].type,
                        PreVec,
                        phis[k].init,
                        VecExit,
                        after_vec[k]
                    );
                }
                ValueId const has_epi = emit_in(
                    EpiCheck,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(ICmp::Ne),
                        .a    = epi_in[iv_idx],
                        .b    = limit,
                    }
                );
                emit_void(
                    EpiCheck,
                    Inst{
                        .op = Op::CondBr,
                        .a  = has_epi,
                        .b  = EpiH,
                        .c  = ExitMerge
                    }
                );

                // 6. EpiH: 1-way bottom-tested scalar epilogue.
                std::vector<ValueId> e_phis(np);
                for (std::size_t k = 0; k < np; ++k)
                {
                    e_phis[k] = emit_phi2(
                        EpiH,
                        phis[k].type,
                        EpiCheck,
                        epi_in[k],
                        EpiH,
                        epi_in[k]
                    );
                }
                std::unordered_map<ValueId, ValueId> emap;
                for (std::size_t k = 0; k < np; ++k)
                {
                    emap[phis[k].dst] = e_phis[k];
                }
                auto map_e = [&](ValueId v) -> ValueId
                {
                    auto it = emap.find(v);
                    return it != emap.end() ? it->second : v;
                };
                for (InstId oid : orig_body)
                {
                    Inst copy = func.insts[oid];
                    detail::visit_slots(
                        func,
                        copy,
                        [&](std::uint32_t& s, std::uint32_t) noexcept
                        {
                            s = map_e(s);
                        }
                    );
                    if (copy.dst != invalid_id)
                    {
                        ValueId const nv          = emit_in(EpiH, copy);
                        emap[func.insts[oid].dst] = nv;
                    }
                    else
                    {
                        emit_void(EpiH, copy);
                    }
                }
                std::vector<ValueId> cur_e(np);
                for (std::size_t k = 0; k < np; ++k)
                {
                    cur_e[k]       = map_e(phis[k].next);
                    Inst const& pi = func.insts[func.values[e_phis[k]].def];
                    func.operands[pi.b + 2u] = cur_e[k];
                }
                ValueId const epi_cont = emit_in(
                    EpiH,
                    Inst{
                        .op   = Op::ICmp,
                        .type = Type::I1,
                        .cc   = static_cast<std::uint8_t>(ICmp::Ne),
                        .a    = cur_e[iv_idx],
                        .b    = limit,
                    }
                );
                emit_void(
                    EpiH,
                    Inst{
                        .op = Op::CondBr,
                        .a  = epi_cont,
                        .b  = EpiH,
                        .c  = ExitMerge
                    }
                );

                // 7. ExitMerge -> E.
                std::vector<ValueId> final_vals(np);
                for (std::size_t k = 0; k < np; ++k)
                {
                    final_vals[k] = emit_phi3(
                        ExitMerge,
                        phis[k].type,
                        H,
                        phis[k].init,
                        EpiCheck,
                        epi_in[k],
                        EpiH,
                        cur_e[k]
                    );
                }
                emit_void(ExitMerge, Inst{.op = Op::Br, .a = E});

                func.blocks[B].insts.clear();

                // Rewrite uses of original H Phis outside the vectorized loop
                // blocks and patch E's Phi edges H -> ExitMerge.
                std::unordered_map<ValueId, ValueId> out_map;
                for (std::size_t k = 0; k < np; ++k)
                {
                    out_map[phis[k].dst] = final_vals[k];
                }

                for (BlockId ob = 0; ob < func.blocks.size(); ++ob)
                {
                    if (ob == H || ob == B || ob == PreVec || ob == VecH
                        || ob == VecExit || ob == EpiCheck || ob == EpiH
                        || ob == ExitMerge)
                    {
                        continue;
                    }
                    for (InstId id : func.blocks[ob].insts)
                    {
                        Inst& ins = func.insts[id];
                        if (ins.op == Op::Phi)
                        {
                            for (std::uint32_t k = 0; k < ins.c; ++k)
                            {
                                if (ob == E
                                    && func.operands[ins.b + k * 2u + 1u] == H)
                                {
                                    func.operands[ins.b + k * 2u + 1u] =
                                        ExitMerge;
                                }
                                auto it =
                                    out_map.find(func.operands[ins.b + k * 2u]);
                                if (it != out_map.end())
                                {
                                    func.operands[ins.b + k * 2u] = it->second;
                                }
                            }
                        }
                        else
                        {
                            detail::visit_slots(
                                func,
                                ins,
                                [&](std::uint32_t& s, std::uint32_t) noexcept
                                {
                                    auto it = out_map.find(s);
                                    if (it != out_map.end())
                                    {
                                        s = it->second;
                                    }
                                }
                            );
                        }
                    }
                }

                any_changed = true;
                did_one     = true;
                break;
            }
            if (!did_one)
            {
                break;
            }
        }
        return any_changed;
    }

}  // namespace light::codegen
