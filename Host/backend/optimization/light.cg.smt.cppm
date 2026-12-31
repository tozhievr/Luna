export module light.cg.smt;

import std;
export import light.cg.ir;
export import light.cg.mem2reg;

export namespace light::codegen
{
    namespace smt_detail
    {
        struct KnownBits
        {
            std::uint64_t zero = 0;
            std::uint64_t one  = 0;
            std::int64_t  smin = std::numeric_limits<std::int64_t>::min();
            std::int64_t  smax = std::numeric_limits<std::int64_t>::max();

            [[nodiscard]] constexpr bool is_nonneg() const noexcept
            {
                return smin >= 0 || ((zero & (1ull << 63)) != 0);
            }

            [[nodiscard]] constexpr bool is_const(
                std::uint64_t& out
            ) const noexcept
            {
                if ((zero | one) == ~0ull && (zero & one) == 0ull)
                {
                    out = one;
                    return true;
                }
                return false;
            }
        };

        [[nodiscard]] constexpr bool is_pow2_u64(
            std::uint64_t v,
            int&          shift
        ) noexcept
        {
            if (v == 0 || (v & (v - 1)) != 0)
            {
                return false;
            }
            int s = 0;
            while ((v >> s) > 1)
            {
                ++s;
            }
            shift = s;
            return true;
        }

        // Replace every use of `old_v` with `new_v` across `func`.
        inline void replace_all_uses(Func& func, ValueId old_v, ValueId new_v)
        {
            if (old_v == new_v)
            {
                return;
            }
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
        }

        inline ValueId emit_const_in_block(
            Func&        func,
            BlockId      b,
            std::size_t  insert_idx,
            Type         ty,
            std::int64_t val
        )
        {
            ValueId const dst = static_cast<ValueId>(func.values.size());
            InstId const  iid = static_cast<InstId>(func.insts.size());
            Inst          ins{};
            ins.op   = Op::IConst;
            ins.type = ty;
            ins.dst  = dst;
            ins.imm  = val;
            func.values.push_back({ty, iid});
            func.insts.push_back(ins);
            auto& bi = func.blocks[b].insts;
            if (insert_idx > bi.size())
            {
                insert_idx = bi.size();
            }
            bi.insert(
                bi.begin() + static_cast<std::ptrdiff_t>(insert_idx),
                iid
            );
            return dst;
        }

        // ── Engine 1: Known-Bits & Signed-Interval Abstract Domain ─────────
        inline std::vector<KnownBits> compute_known_bits(
            Func const& func,
            CFG const&  cfg
        )
        {
            std::vector<KnownBits> kb(func.values.size());
            for (int iter = 0; iter < 3; ++iter)
            {
                for (BlockId b : cfg.rpo)
                {
                    for (InstId id : func.blocks[b].insts)
                    {
                        Inst const& ins = func.insts[id];
                        if (ins.dst >= kb.size())
                        {
                            continue;
                        }
                        KnownBits res{};
                        switch (ins.op)
                        {
                            case Op::IConst:
                            {
                                auto u   = static_cast<std::uint64_t>(ins.imm);
                                res.one  = u;
                                res.zero = ~u;
                                std::int64_t sv = ins.imm;
                                if (ins.type == Type::I8)
                                {
                                    sv = static_cast<std::int8_t>(u);
                                }
                                else if (ins.type == Type::I16)
                                {
                                    sv = static_cast<std::int16_t>(u);
                                }
                                else if (ins.type == Type::I32)
                                {
                                    sv = static_cast<std::int32_t>(u);
                                }
                                else if (ins.type == Type::I1)
                                {
                                    sv = static_cast<std::int64_t>(u & 1ull);
                                }
                                res.smin = sv;
                                res.smax = sv;
                                break;
                            }
                            case Op::And:
                            {
                                auto const& a = kb[ins.a];
                                auto const& c = kb[ins.b];
                                res.zero      = a.zero | c.zero;
                                res.one       = a.one & c.one;
                                if ((res.zero & (1ull << 63)) != 0)
                                {
                                    res.smin =
                                        static_cast<std::int64_t>(res.one);
                                    res.smax =
                                        static_cast<std::int64_t>(~res.zero);
                                }
                                break;
                            }
                            case Op::Or:
                            {
                                auto const& a = kb[ins.a];
                                auto const& c = kb[ins.b];
                                res.one       = a.one | c.one;
                                res.zero      = a.zero & c.zero;
                                if ((res.zero & (1ull << 63)) != 0)
                                {
                                    res.smin =
                                        static_cast<std::int64_t>(res.one);
                                    res.smax =
                                        static_cast<std::int64_t>(~res.zero);
                                }
                                break;
                            }
                            case Op::Xor:
                            {
                                auto const& a = kb[ins.a];
                                auto const& c = kb[ins.b];
                                res.zero = (a.zero & c.zero) | (a.one & c.one);
                                res.one  = (a.zero & c.one) | (a.one & c.zero);
                                if ((res.zero & (1ull << 63)) != 0)
                                {
                                    res.smin =
                                        static_cast<std::int64_t>(res.one);
                                    res.smax =
                                        static_cast<std::int64_t>(~res.zero);
                                }
                                break;
                            }
                            case Op::LShr:
                            {
                                std::uint64_t sh = 0;
                                if (kb[ins.b].is_const(sh) && sh < 64)
                                {
                                    auto const&   a = kb[ins.a];
                                    std::uint64_t top_z =
                                        (sh == 0) ? 0ull : (~0ull << (64 - sh));
                                    res.zero = (a.zero >> sh) | top_z;
                                    res.one  = (a.one >> sh);
                                    if (sh > 0 || a.is_nonneg())
                                    {
                                        res.smin =
                                            static_cast<std::int64_t>(res.one);
                                        res.smax = static_cast<std::int64_t>(
                                            ~res.zero
                                        );
                                    }
                                }
                                break;
                            }
                            case Op::AShr:
                            {
                                std::uint64_t sh = 0;
                                if (kb[ins.b].is_const(sh) && sh < 64)
                                {
                                    auto const& a = kb[ins.a];
                                    if (a.is_nonneg())
                                    {
                                        std::uint64_t top_z =
                                            (sh == 0) ? 0ull
                                                      : (~0ull << (64 - sh));
                                        res.zero = (a.zero >> sh) | top_z;
                                        res.one  = (a.one >> sh);
                                        res.smin = a.smin >> sh;
                                        res.smax = a.smax >> sh;
                                    }
                                }
                                break;
                            }
                            case Op::Shl:
                            {
                                std::uint64_t sh = 0;
                                if (kb[ins.b].is_const(sh) && sh < 64)
                                {
                                    auto const&   a = kb[ins.a];
                                    std::uint64_t low_z =
                                        (sh == 0) ? 0ull
                                                  : ((1ull << sh) - 1ull);
                                    res.zero = (a.zero << sh) | low_z;
                                    res.one  = (a.one << sh);
                                }
                                break;
                            }
                            case Op::ZExt:
                            {
                                std::uint32_t const src_bits =
                                    type_size(func.values[ins.a].type) * 8u;
                                if (src_bits < 64)
                                {
                                    res.zero =
                                        kb[ins.a].zero | (~0ull << src_bits);
                                    res.one  = kb[ins.a].one
                                               & ((1ull << src_bits) - 1ull);
                                    res.smin = 0;
                                    res.smax = static_cast<std::int64_t>(
                                        (1ull << src_bits) - 1ull
                                    );
                                }
                                break;
                            }
                            case Op::Phi:
                            {
                                if (ins.c > 0)
                                {
                                    res.zero = ~0ull;
                                    res.one  = ~0ull;
                                    res.smin = std::numeric_limits<
                                        std::int64_t>::max();
                                    res.smax = std::numeric_limits<
                                        std::int64_t>::min();
                                    for (std::uint32_t k = 0; k < ins.c; ++k)
                                    {
                                        ValueId const v =
                                            func.operands[ins.b + k * 2];
                                        if (v < kb.size())
                                        {
                                            res.zero &= kb[v].zero;
                                            res.one &= kb[v].one;
                                            res.smin =
                                                std::min(res.smin, kb[v].smin);
                                            res.smax =
                                                std::max(res.smax, kb[v].smax);
                                        }
                                    }
                                }
                                break;
                            }
                            default:
                                break;
                        }
                        kb[ins.dst] = res;
                    }
                }
            }
            return kb;
        }

        // ── Engine 2: Exact 4-Variable Boolean/Bitwise SAT Prover ──────────
        // Evaluates a pure bitwise DAG (`And`, `Or`, `Xor`, `IConst(0/-1)`)
        // over
        // <= 4 leaf values to its exact 16-bit truth table and collapses it to
        // a constant (`0` / `-1`), a single leaf (`v_i`), or a single 2-op
        // gate!
        struct BoolDag
        {
            ValueId leaves[4]{invalid_id, invalid_id, invalid_id, invalid_id};
            int     n_leaves  = 0;
            int     ops_count = 0;

            static constexpr std::uint16_t kLeafTT[4] =
                {0xAAAAu, 0xCCCCu, 0xF0F0u, 0xFF00u};

            int add_leaf(ValueId v) noexcept
            {
                for (int i = 0; i < n_leaves; ++i)
                {
                    if (leaves[i] == v)
                    {
                        return i;
                    }
                }
                if (n_leaves >= 4)
                {
                    return -1;
                }
                leaves[n_leaves] = v;
                return n_leaves++;
            }

            bool eval(Func const& func, ValueId v, int depth, std::uint16_t& tt)
            {
                if (depth > 8 || v >= func.values.size())
                {
                    return false;
                }
                InstId const di = func.values[v].def;
                if (di == invalid_id || di >= func.insts.size())
                {
                    int idx = add_leaf(v);
                    if (idx < 0)
                    {
                        return false;
                    }
                    tt = kLeafTT[idx];
                    return true;
                }
                Inst const& ins = func.insts[di];
                if (ins.op == Op::IConst)
                {
                    if (ins.imm == 0)
                    {
                        tt = 0x0000u;
                        return true;
                    }
                    if (ins.imm == -1)
                    {
                        tt = 0xFFFFu;
                        return true;
                    }
                    int idx = add_leaf(v);
                    if (idx < 0)
                    {
                        return false;
                    }
                    tt = kLeafTT[idx];
                    return true;
                }
                if (ins.op == Op::And || ins.op == Op::Or || ins.op == Op::Xor)
                {
                    ++ops_count;
                    std::uint16_t ta = 0, tb = 0;
                    if (!eval(func, ins.a, depth + 1, ta))
                    {
                        return false;
                    }
                    if (!eval(func, ins.b, depth + 1, tb))
                    {
                        return false;
                    }
                    if (ins.op == Op::And)
                    {
                        tt = static_cast<std::uint16_t>(ta & tb);
                    }
                    else if (ins.op == Op::Or)
                    {
                        tt = static_cast<std::uint16_t>(ta | tb);
                    }
                    else
                    {
                        tt = static_cast<std::uint16_t>(ta ^ tb);
                    }
                    return true;
                }
                int idx = add_leaf(v);
                if (idx < 0)
                {
                    return false;
                }
                tt = kLeafTT[idx];
                return true;
            }
        };

        // ── Engine 3: Symbolic Linear Algebra Normalizer (c0 + Σ ci * vi) ──
        struct AffineExpr
        {
            std::int64_t                                  c0 = 0;
            std::vector<std::pair<ValueId, std::int64_t>> terms;
            int                                           ops_count = 0;

            void add_term(ValueId v, std::int64_t coeff)
            {
                if (coeff == 0)
                {
                    return;
                }
                for (auto& [tv, tc] : terms)
                {
                    if (tv == v)
                    {
                        tc = static_cast<std::int64_t>(
                            static_cast<std::uint64_t>(tc)
                            + static_cast<std::uint64_t>(coeff)
                        );
                        return;
                    }
                }
                terms.emplace_back(v, coeff);
            }

            void compact()
            {
                std::erase_if(
                    terms,
                    [](auto const& p)
                    {
                        return p.second == 0;
                    }
                );
            }

            bool build(
                Func const&  func,
                ValueId      v,
                std::int64_t scale,
                int          depth
            )
            {
                if (depth > 8 || terms.size() > 16 || v >= func.values.size())
                {
                    return false;
                }
                InstId const di = func.values[v].def;
                if (di == invalid_id || di >= func.insts.size())
                {
                    add_term(v, scale);
                    return true;
                }
                Inst const& ins = func.insts[di];
                if (ins.type != Type::I64 && ins.type != Type::I32)
                {
                    add_term(v, scale);
                    return true;
                }
                if (ins.op == Op::IConst)
                {
                    c0 = static_cast<std::int64_t>(
                        static_cast<std::uint64_t>(c0)
                        + static_cast<std::uint64_t>(ins.imm)
                              * static_cast<std::uint64_t>(scale)
                    );
                    return true;
                }
                if (ins.op == Op::Add)
                {
                    ++ops_count;
                    return build(func, ins.a, scale, depth + 1)
                           && build(func, ins.b, scale, depth + 1);
                }
                if (ins.op == Op::Sub)
                {
                    ++ops_count;
                    return build(func, ins.a, scale, depth + 1)
                           && build(
                               func,
                               ins.b,
                               static_cast<std::int64_t>(
                                   -static_cast<std::uint64_t>(scale)
                               ),
                               depth + 1
                           );
                }
                if (ins.op == Op::Mul)
                {
                    auto is_c = [&](ValueId x, std::int64_t& cv) -> bool
                    {
                        if (x >= func.values.size())
                        {
                            return false;
                        }
                        InstId d = func.values[x].def;
                        if (d != invalid_id && func.insts[d].op == Op::IConst)
                        {
                            cv = func.insts[d].imm;
                            return true;
                        }
                        return false;
                    };
                    std::int64_t cv = 0;
                    if (is_c(ins.b, cv))
                    {
                        ++ops_count;
                        return build(
                            func,
                            ins.a,
                            static_cast<std::int64_t>(
                                static_cast<std::uint64_t>(scale)
                                * static_cast<std::uint64_t>(cv)
                            ),
                            depth + 1
                        );
                    }
                    if (is_c(ins.a, cv))
                    {
                        ++ops_count;
                        return build(
                            func,
                            ins.b,
                            static_cast<std::int64_t>(
                                static_cast<std::uint64_t>(scale)
                                * static_cast<std::uint64_t>(cv)
                            ),
                            depth + 1
                        );
                    }
                }
                add_term(v, scale);
                return true;
            }
        };

        // ── Engine 4: Path-Sensitive Difference-Logic SMT (x - y <= c) ─────
        struct DiffConstraint
        {
            ValueId      x;
            ValueId      y;  // x - y <= bound  (e.g. a < b => a - b <= -1)
            std::int64_t bound;
        };

        // Check if `x - y <= target_bound` is implied by `facts` via shortest
        // path.
        inline bool diff_implies(
            std::vector<DiffConstraint> const& facts,
            ValueId                            x,
            ValueId                            y,
            std::int64_t                       target_bound
        )
        {
            if (x == y)
            {
                return 0 <= target_bound;
            }
            // BFS/Bellman-Ford up to 4 hops (handles transitive chains a < b <
            // c < d)
            std::vector<std::pair<ValueId, std::int64_t>> dist;
            dist.emplace_back(x, 0);
            for (int step = 0; step < 4; ++step)
            {
                bool relaxed = false;
                for (auto const& f : facts)
                {
                    for (std::size_t i = 0; i < dist.size(); ++i)
                    {
                        if (dist[i].first == f.x)
                        {
                            // x - f.x <= dist[i].second  AND  f.x - f.y <=
                            // f.bound
                            // => x - f.y <= dist[i].second + f.bound
                            std::int64_t const nd = dist[i].second + f.bound;
                            if (f.y == y && nd <= target_bound)
                            {
                                return true;
                            }
                            bool found = false;
                            for (auto& d : dist)
                            {
                                if (d.first == f.y)
                                {
                                    found = true;
                                    if (nd < d.second)
                                    {
                                        d.second = nd;
                                        relaxed  = true;
                                    }
                                    break;
                                }
                            }
                            if (!found && dist.size() < 32)
                            {
                                dist.emplace_back(f.y, nd);
                                relaxed = true;
                            }
                        }
                    }
                }
                if (!relaxed)
                {
                    break;
                }
            }
            return false;
        }
    }  // namespace smt_detail

    // ---- Native SMT & Symbolic Algebra Optimization Pass (O2+) -------------
    inline bool smt_optimize_function(Func& func)
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }

        bool       changed = false;
        auto const kb      = smt_detail::compute_known_bits(func, cfg);

        // Pass A: Bitvector Known-Bits + Boolean 4-var SAT + Symbolic Affine
        // Algebra
        for (BlockId b : cfg.rpo)
        {
            auto const insts_copy = func.blocks[b].insts;
            for (std::size_t idx = 0; idx < insts_copy.size(); ++idx)
            {
                InstId const id  = insts_copy[idx];
                Inst&        ins = func.insts[id];
                if (ins.dst == invalid_id)
                {
                    continue;
                }

                // 1. Non-negative SDiv / SRem by power-of-2 -> LShr / And
                // (14-cyc idiv -> 0.25-cyc!)
                if ((ins.op == Op::SDiv || ins.op == Op::SRem)
                    && ins.type == Type::I64)
                {
                    std::uint64_t c  = 0;
                    int           sh = 0;
                    if (kb[ins.a].is_nonneg() && kb[ins.b].is_const(c)
                        && smt_detail::is_pow2_u64(c, sh))
                    {
                        if (ins.op == Op::SDiv)
                        {
                            ValueId const vsh = smt_detail::emit_const_in_block(
                                func,
                                b,
                                idx,
                                Type::I64,
                                sh
                            );
                            ins.op = Op::LShr;
                            ins.b  = vsh;
                        }
                        else
                        {
                            ValueId const vmask =
                                smt_detail::emit_const_in_block(
                                    func,
                                    b,
                                    idx,
                                    Type::I64,
                                    static_cast<std::int64_t>(c - 1)
                                );
                            ins.op = Op::And;
                            ins.b  = vmask;
                        }
                        changed = true;
                        continue;
                    }
                }

                // 2. Known-Bits redundant mask / zero-collapse / AShr->LShr
                if (ins.op == Op::And)
                {
                    std::uint64_t mask = 0;
                    if (kb[ins.b].is_const(mask))
                    {
                        if ((~mask & ~kb[ins.a].zero) == 0ull)
                        {
                            smt_detail::replace_all_uses(func, ins.dst, ins.a);
                            changed = true;
                            continue;
                        }
                        if ((mask & ~kb[ins.a].zero) == 0ull)
                        {
                            ValueId z = smt_detail::emit_const_in_block(
                                func,
                                b,
                                idx,
                                ins.type,
                                0
                            );
                            smt_detail::replace_all_uses(func, ins.dst, z);
                            changed = true;
                            continue;
                        }
                    }
                }
                if (ins.op == Op::AShr && ins.type == Type::I64
                    && kb[ins.a].is_nonneg())
                {
                    ins.op  = Op::LShr;
                    changed = true;
                }

                // 3. Exact 4-variable Boolean/Bitwise SAT Prover (De Morgan,
                // Absorption, Consensus, XOR cancel)
                if (ins.op == Op::And || ins.op == Op::Or || ins.op == Op::Xor)
                {
                    smt_detail::BoolDag dag{};
                    std::uint16_t       tt = 0;
                    if (dag.eval(func, ins.dst, 0, tt) && dag.ops_count >= 2)
                    {
                        if (tt == 0x0000u || tt == 0xFFFFu)
                        {
                            ValueId cv = smt_detail::emit_const_in_block(
                                func,
                                b,
                                idx,
                                ins.type,
                                tt == 0 ? 0 : -1
                            );
                            smt_detail::replace_all_uses(func, ins.dst, cv);
                            changed = true;
                            continue;
                        }
                        bool simplified = false;
                        for (int li = 0; li < dag.n_leaves; ++li)
                        {
                            if (tt == smt_detail::BoolDag::kLeafTT[li])
                            {
                                smt_detail::replace_all_uses(
                                    func,
                                    ins.dst,
                                    dag.leaves[li]
                                );
                                changed    = true;
                                simplified = true;
                                break;
                            }
                        }
                        if (simplified)
                        {
                            continue;
                        }
                        // Check if equivalent to a single 2-input gate (v_i op
                        // v_j)
                        for (int i = 0; i < dag.n_leaves && !simplified; ++i)
                        {
                            for (int j = i + 1; j < dag.n_leaves && !simplified;
                                 ++j)
                            {
                                auto const ti = smt_detail::BoolDag::kLeafTT[i];
                                auto const tj = smt_detail::BoolDag::kLeafTT[j];
                                if (tt == static_cast<std::uint16_t>(ti & tj))
                                {
                                    ins.op     = Op::And;
                                    ins.a      = dag.leaves[i];
                                    ins.b      = dag.leaves[j];
                                    changed    = true;
                                    simplified = true;
                                }
                                else if (
                                    tt == static_cast<std::uint16_t>(ti | tj)
                                )
                                {
                                    ins.op     = Op::Or;
                                    ins.a      = dag.leaves[i];
                                    ins.b      = dag.leaves[j];
                                    changed    = true;
                                    simplified = true;
                                }
                                else if (
                                    tt == static_cast<std::uint16_t>(ti ^ tj)
                                )
                                {
                                    ins.op     = Op::Xor;
                                    ins.a      = dag.leaves[i];
                                    ins.b      = dag.leaves[j];
                                    changed    = true;
                                    simplified = true;
                                }
                            }
                        }
                        if (simplified)
                        {
                            continue;
                        }
                    }
                }

                // 4. Symbolic Affine Linear Algebra Simplifier (`(a+b)-a -> b`,
                // `3*x + 5*x -> x << 3`, etc.)
                if ((ins.op == Op::Add || ins.op == Op::Sub
                     || ins.op == Op::Mul)
                    && (ins.type == Type::I64 || ins.type == Type::I32))
                {
                    smt_detail::AffineExpr ae{};
                    if (ae.build(func, ins.dst, 1, 0) && ae.ops_count >= 2)
                    {
                        ae.compact();
                        if (ae.terms.empty())
                        {
                            ValueId cv = smt_detail::emit_const_in_block(
                                func,
                                b,
                                idx,
                                ins.type,
                                ae.c0
                            );
                            smt_detail::replace_all_uses(func, ins.dst, cv);
                            changed = true;
                            continue;
                        }
                        if (ae.terms.size() == 1 && ae.c0 == 0)
                        {
                            auto const [v, coeff] = ae.terms[0];
                            if (coeff == 1)
                            {
                                smt_detail::replace_all_uses(func, ins.dst, v);
                                changed = true;
                                continue;
                            }
                            int sh = 0;
                            if (coeff > 1
                                && smt_detail::is_pow2_u64(
                                    static_cast<std::uint64_t>(coeff),
                                    sh
                                ))
                            {
                                ValueId vsh = smt_detail::emit_const_in_block(
                                    func,
                                    b,
                                    idx,
                                    ins.type,
                                    sh
                                );
                                ins.op  = Op::Shl;
                                ins.a   = v;
                                ins.b   = vsh;
                                changed = true;
                                continue;
                            }
                        }
                    }
                }
            }
        }

        // Pass B: Path-Sensitive Difference-Logic SMT (`a < b && b < c => a <
        // c`) Collect single-predecessor branch constraints along dominating
        // edges.
        std::vector<std::vector<smt_detail::DiffConstraint>> block_facts(
            func.blocks.size()
        );
        for (BlockId b : cfg.rpo)
        {
            if (b != 0 && cfg.idom[b] != invalid_id
                && cfg.idom[b] < block_facts.size())
            {
                block_facts[b] = block_facts[cfg.idom[b]];
            }
            // If `b` has a unique predecessor `p` ending in CondBr(ICmp),
            // assert branch fact!
            auto const preds = cfg.preds(b);
            if (preds.size() == 1)
            {
                BlockId const p  = preds[0];
                auto const&   pi = func.blocks[p].insts;
                if (!pi.empty() && func.insts[pi.back()].op == Op::CondBr)
                {
                    Inst const& br            = func.insts[pi.back()];
                    bool const  is_true_edge  = (br.b == b && br.c != b);
                    bool const  is_false_edge = (br.c == b && br.b != b);
                    if ((is_true_edge || is_false_edge)
                        && br.a < func.values.size())
                    {
                        InstId const ci = func.values[br.a].def;
                        if (ci != invalid_id && func.insts[ci].op == Op::ICmp)
                        {
                            Inst const& cmp  = func.insts[ci];
                            auto        pred = static_cast<ICmp>(cmp.cc);
                            if (is_false_edge)
                            {
                                switch (pred)
                                {
                                    case ICmp::SLt:
                                        pred = ICmp::SGe;
                                        break;
                                    case ICmp::SLe:
                                        pred = ICmp::SGt;
                                        break;
                                    case ICmp::SGt:
                                        pred = ICmp::SLe;
                                        break;
                                    case ICmp::SGe:
                                        pred = ICmp::SLt;
                                        break;
                                    case ICmp::Eq:
                                        pred = ICmp::Ne;
                                        break;
                                    case ICmp::Ne:
                                        pred = ICmp::Eq;
                                        break;
                                    default:
                                        break;
                                }
                            }
                            if (pred == ICmp::SLt)
                            {
                                block_facts[b].push_back({cmp.a, cmp.b, -1});
                            }
                            else if (pred == ICmp::SLe)
                            {
                                block_facts[b].push_back({cmp.a, cmp.b, 0});
                            }
                            else if (pred == ICmp::SGt)
                            {
                                block_facts[b].push_back({cmp.b, cmp.a, -1});
                            }
                            else if (pred == ICmp::SGe)
                            {
                                block_facts[b].push_back({cmp.b, cmp.a, 0});
                            }
                            else if (pred == ICmp::Eq)
                            {
                                block_facts[b].push_back({cmp.a, cmp.b, 0});
                                block_facts[b].push_back({cmp.b, cmp.a, 0});
                            }
                        }
                    }
                }
            }

            if (block_facts[b].empty())
            {
                continue;
            }

            // Simplify any ICmp in block `b` that is proven ALWAYS TRUE or
            // ALWAYS FALSE!
            auto const insts_copy = func.blocks[b].insts;
            for (std::size_t idx = 0; idx < insts_copy.size(); ++idx)
            {
                InstId const id  = insts_copy[idx];
                Inst const&  ins = func.insts[id];
                if (ins.op != Op::ICmp)
                {
                    continue;
                }
                auto const pred   = static_cast<ICmp>(ins.cc);
                int        proven = -1;  // -1 = unknown, 0 = false, 1 = true
                if (pred == ICmp::SLt)
                {
                    if (smt_detail::diff_implies(
                            block_facts[b],
                            ins.a,
                            ins.b,
                            -1
                        ))
                    {
                        proven = 1;
                    }
                    else if (
                        smt_detail::diff_implies(
                            block_facts[b],
                            ins.b,
                            ins.a,
                            0
                        )
                    )
                    {
                        proven = 0;
                    }
                }
                else if (pred == ICmp::SLe)
                {
                    if (smt_detail::diff_implies(
                            block_facts[b],
                            ins.a,
                            ins.b,
                            0
                        ))
                    {
                        proven = 1;
                    }
                    else if (
                        smt_detail::diff_implies(
                            block_facts[b],
                            ins.b,
                            ins.a,
                            -1
                        )
                    )
                    {
                        proven = 0;
                    }
                }
                else if (pred == ICmp::SGt)
                {
                    if (smt_detail::diff_implies(
                            block_facts[b],
                            ins.b,
                            ins.a,
                            -1
                        ))
                    {
                        proven = 1;
                    }
                    else if (
                        smt_detail::diff_implies(
                            block_facts[b],
                            ins.a,
                            ins.b,
                            0
                        )
                    )
                    {
                        proven = 0;
                    }
                }
                else if (pred == ICmp::SGe)
                {
                    if (smt_detail::diff_implies(
                            block_facts[b],
                            ins.b,
                            ins.a,
                            0
                        ))
                    {
                        proven = 1;
                    }
                    else if (
                        smt_detail::diff_implies(
                            block_facts[b],
                            ins.a,
                            ins.b,
                            -1
                        )
                    )
                    {
                        proven = 0;
                    }
                }
                else if (pred == ICmp::Eq)
                {
                    if (smt_detail::diff_implies(
                            block_facts[b],
                            ins.a,
                            ins.b,
                            0
                        )
                        && smt_detail::diff_implies(
                            block_facts[b],
                            ins.b,
                            ins.a,
                            0
                        ))
                    {
                        proven = 1;
                    }
                    else if (
                        smt_detail::diff_implies(
                            block_facts[b],
                            ins.a,
                            ins.b,
                            -1
                        )
                        || smt_detail::diff_implies(
                            block_facts[b],
                            ins.b,
                            ins.a,
                            -1
                        )
                    )
                    {
                        proven = 0;
                    }
                }
                if (proven >= 0)
                {
                    ValueId cv = smt_detail::emit_const_in_block(
                        func,
                        b,
                        idx,
                        ins.type,
                        proven
                    );
                    smt_detail::replace_all_uses(func, ins.dst, cv);
                    changed = true;
                }
            }
        }

        return changed;
    }

}  // namespace light::codegen
