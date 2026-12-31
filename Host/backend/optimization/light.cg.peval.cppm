export module light.cg.peval;

import std;
export import light.cg.ir;
export import light.cg.ir.interp;
export import light.cg.mem2reg;
export import light.cg.scev;

export namespace light::codegen
{
    struct PevalStats
    {
        std::size_t constant_calls_folded = 0;
        std::size_t lut_calls_specialized = 0;
    };

    namespace detail
    {
        [[nodiscard]] inline bool peval_const_arg(
            Func const&    func,
            ValueId        v,
            std::uint64_t& out
        ) noexcept
        {
            if (v >= func.values.size())
            {
                return false;
            }
            InstId const def = func.values[v].def;
            if (def >= func.insts.size())
            {
                return false;
            }
            Inst const& ins = func.insts[def];
            if (ins.op == Op::IConst || ins.op == Op::FConst)
            {
                out = static_cast<std::uint64_t>(ins.imm);
                return true;
            }
            if ((ins.op == Op::SExt || ins.op == Op::ZExt
                 || ins.op == Op::Trunc)
                && peval_const_arg(func, ins.a, out))
            {
                if (ins.op == Op::ZExt)
                {
                    Type const st = func.value_type(ins.a);
                    if (st == Type::I1)
                    {
                        out &= 1ull;
                    }
                    else if (st == Type::I8)
                    {
                        out &= 0xFFull;
                    }
                    else if (st == Type::I16)
                    {
                        out &= 0xFFFFull;
                    }
                    else if (st == Type::I32)
                    {
                        out &= 0xFFFFFFFFull;
                    }
                }
                return true;
            }
            return false;
        }

        // Prove that the unsigned value fits a small lookup table.
        [[nodiscard]] inline std::optional<std::uint32_t> small_unsigned_max(
            Func const& func,
            ValueId     v,
            unsigned&   fuel
        )
        {
            auto definition = [&](ValueId value) -> Inst const*
            {
                if (value >= func.values.size()
                    || func.values[value].def >= func.insts.size())
                {
                    return nullptr;
                }
                return &func.insts[func.values[value].def];
            };
            auto literal = [&](ValueId value) -> std::optional<std::uint32_t>
            {
                auto const* def = definition(value);
                if (!def || def->op != Op::IConst || def->imm < 0
                    || def->imm > 64 || (def->type == Type::I1 && def->imm > 1))
                {
                    return std::nullopt;
                }
                return static_cast<std::uint32_t>(def->imm);
            };
            auto const* inst = definition(v);
            if (!fuel || !inst || !is_int(inst->type))
            {
                return std::nullopt;
            }
            --fuel;
            switch (inst->op)
            {
                case Op::IConst:
                    return literal(v);
                case Op::And:
                {
                    auto bound = literal(inst->a);
                    return bound ? bound : literal(inst->b);
                }
                case Op::URem:
                {
                    auto divisor = literal(inst->b);
                    if (divisor && *divisor > 0)
                    {
                        return *divisor - 1;
                    }
                    return std::nullopt;
                }
                case Op::Select:
                {
                    auto yes = small_unsigned_max(func, inst->b, fuel);
                    auto no  = small_unsigned_max(func, inst->c, fuel);
                    if (yes && no)
                    {
                        return std::max(*yes, *no);
                    }
                    return std::nullopt;
                }
                case Op::Phi:
                {
                    if (inst->c == 0 || inst->c > 4)
                    {
                        return std::nullopt;
                    }
                    std::uint32_t max = 0;
                    for (std::uint32_t i = 0; i < inst->c; ++i)
                    {
                        auto bound = small_unsigned_max(
                            func,
                            func.operands[inst->b + i * 2],
                            fuel
                        );
                        if (!bound)
                        {
                            return std::nullopt;
                        }
                        max = std::max(max, *bound);
                    }
                    return max;
                }
                case Op::Trunc:
                    if (inst->type == Type::I1)
                    {
                        return 1;
                    }
                    [[fallthrough]];
                case Op::ZExt:
                    return small_unsigned_max(func, inst->a, fuel);
                case Op::SExt:
                {
                    auto bound = small_unsigned_max(func, inst->a, fuel);
                    if (bound
                        && (func.value_type(inst->a) != Type::I1
                            || *bound == 0))
                    {
                        return bound;
                    }
                    return std::nullopt;
                }
                default:
                    return std::nullopt;
            }
        }
    }  // namespace detail

    // Bounded compile-time partial evaluation & LUT specialization (adapted
    // from klang-cpp2 `hir_optimizer_evaluate.inc`):
    //  - Constant Call Folding (O2+): pure direct calls with all-constant
    //    arguments are evaluated via the bounded MIR interpreter and replaced
    //    with `IConst` / `FConst`.
    //  - Domain-Bounded RO LUT Specialization (O3): pure direct calls where a
    //    single argument has a proven small unsigned domain are
    //    precomputed into a read-only table in `DataSec::RO` and replaced with
    //    a single O(1) indexed load!
    inline bool evaluate_pure_calls(
        Module&                       module,
        Func&                         func,
        std::span<std::uint8_t const> pure_funcs,
        bool                          allow_lut,
        PevalStats*                   stats = nullptr
    )
    {
        bool                              changed = false;
        static std::atomic<std::uint64_t> lut_counter{0};

        for (BlockId b = 0; b < func.blocks.size(); ++b)
        {
            auto& insts = func.blocks[b].insts;
            for (std::size_t idx = 0; idx < insts.size(); ++idx)
            {
                InstId const id   = insts[idx];
                Inst const   orig = func.insts[id];
                if (orig.op != Op::Call || orig.dst == invalid_id
                    || orig.imm < 0)
                {
                    continue;
                }
                auto const sym = static_cast<SymbolId>(orig.imm);
                if (sym >= pure_funcs.size() || !pure_funcs[sym]
                    || sym >= module.symbols.size()
                    || module.symbols[sym].func_index == invalid_id)
                {
                    continue;
                }
                if (!is_int(orig.type) && !is_float(orig.type))
                {
                    continue;
                }

                // Avoid evaluating tiny self-recursive calls into infinite
                // loops; interp_run already enforces a step limit (10M), and we
                // also cap callee size so compile time stays snappy.
                Func const* callee = module.function_of(sym);
                if (!callee || callee->insts.size() > 256)
                {
                    continue;
                }

                std::vector<std::uint64_t> args(orig.c, 0ull);
                bool                       all_const = true;
                int                        lut_arg   = -1;
                std::uint32_t              lut_count = 0;

                for (std::uint32_t k = 0; k < orig.c; ++k)
                {
                    ValueId const av = func.operands[orig.b + k];
                    if (detail::peval_const_arg(func, av, args[k]))
                    {
                        continue;
                    }
                    all_const = false;
                    if (allow_lut && lut_arg < 0 && is_int(orig.type))
                    {
                        unsigned fuel = 64;
                        auto bound = detail::small_unsigned_max(func, av, fuel);
                        if (bound && *bound < 64)
                        {
                            lut_arg   = static_cast<int>(k);
                            lut_count = *bound + 1;
                            continue;
                        }
                    }
                    lut_arg = -2;  // ineligible for LUT
                    break;
                }

                // 1. Constant Call Folding.
                if (all_const)
                {
                    std::uint64_t out_val = 0;
                    if (interp_run(
                            module,
                            sym,
                            args,
                            &out_val,
                            nullptr,
                            nullptr
                        ))
                    {
                        Inst& ins = func.insts[id];
                        ins.op = is_float(orig.type) ? Op::FConst : Op::IConst;
                        ins.a  = 0;
                        ins.b  = 0;
                        ins.c  = 0;
                        ins.flags = 0;
                        ins.imm   = static_cast<std::int64_t>(out_val);
                        changed   = true;
                        if (stats)
                        {
                            ++stats->constant_calls_folded;
                        }
                    }
                    continue;
                }

                // 2. Domain-Bounded RO LUT Specialization (O3).
                if (lut_arg >= 0)
                {
                    std::uint32_t const count = lut_count;
                    std::uint32_t const elem_bytes =
                        std::max<std::uint32_t>(type_size(orig.type), 1u);
                    std::vector<std::uint8_t> table_bytes(
                        static_cast<std::size_t>(count) * elem_bytes,
                        0u
                    );
                    bool ok = true;
                    for (std::uint32_t key = 0; key < count; ++key)
                    {
                        args[static_cast<std::size_t>(lut_arg)] = key;
                        std::uint64_t res                       = 0;
                        if (!interp_run(
                                module,
                                sym,
                                args,
                                &res,
                                nullptr,
                                nullptr
                            ))
                        {
                            ok = false;
                            break;
                        }
                        std::memcpy(
                            table_bytes.data()
                                + static_cast<std::size_t>(key) * elem_bytes,
                            &res,
                            elem_bytes
                        );
                    }
                    if (!ok)
                    {
                        continue;
                    }

                    // Emit read-only LUT into DataSec::RO.
                    std::string const lut_name = std::format(
                        "__light_lut_{}",
                        lut_counter.fetch_add(1, std::memory_order_relaxed) + 1
                    );
                    SymbolId const lut_sym = module.add_data(
                        lut_name,
                        static_cast<std::uint32_t>(table_bytes.size()),
                        elem_bytes >= 8 ? 8u : 4u,
                        table_bytes.data(),
                        DataSec::RO,
                        Binding::Local
                    );
                    if (lut_sym == invalid_id)
                    {
                        continue;
                    }

                    // Replace the Call instruction in-place by splicing:
                    //   idx64      = zero-extend the bounded argument
                    //   byte_off   = idx64 * elem_bytes
                    //   base_ptr   = symaddr lut_sym
                    //   base_i64   = bitcast i64 base_ptr
                    //   elem_i64   = add base_i64, byte_off
                    //   elem_ptr   = bitcast ptr elem_i64
                    //   (reuse orig's dst!) load orig.type elem_ptr, 0
                    std::vector<InstId> prefix;
                    auto                make_inst = [&](Inst ni) -> ValueId
                    {
                        auto const nid = static_cast<InstId>(func.insts.size());
                        ni.dst = static_cast<ValueId>(func.values.size());
                        func.values.push_back(ValueInfo{ni.type, nid});
                        func.insts.push_back(ni);
                        prefix.push_back(nid);
                        return ni.dst;
                    };

                    ValueId const bounded_v =
                        func.operands
                            [orig.b + static_cast<std::uint32_t>(lut_arg)];
                    Type const index_type = func.value_type(bounded_v);
                    ValueId    idx64      = bounded_v;
                    if (index_type != Type::I64)
                    {
                        Inst z{};
                        z.op   = Op::ZExt;
                        z.type = Type::I64;
                        z.a    = bounded_v;
                        idx64  = make_inst(z);
                    }

                    ValueId off64 = idx64;
                    if (elem_bytes > 1)
                    {
                        std::int64_t sh = 0;
                        while ((1u << sh) < elem_bytes)
                        {
                            ++sh;
                        }
                        Inst sc{};
                        sc.op       = Op::IConst;
                        sc.type     = Type::I64;
                        sc.imm      = sh;
                        ValueId shv = make_inst(sc);

                        Inst sl{};
                        sl.op   = Op::Shl;
                        sl.type = Type::I64;
                        sl.a    = idx64;
                        sl.b    = shv;
                        off64   = make_inst(sl);
                    }

                    Inst sa{};
                    sa.op            = Op::SymAddr;
                    sa.type          = Type::Ptr;
                    sa.imm           = lut_sym;
                    ValueId base_ptr = make_inst(sa);

                    Inst bp{};
                    bp.op            = Op::Bitcast;
                    bp.type          = Type::I64;
                    bp.a             = base_ptr;
                    ValueId base_i64 = make_inst(bp);

                    Inst ad{};
                    ad.op            = Op::Add;
                    ad.type          = Type::I64;
                    ad.a             = base_i64;
                    ad.b             = off64;
                    ValueId elem_i64 = make_inst(ad);

                    Inst ep{};
                    ep.op            = Op::Bitcast;
                    ep.type          = Type::Ptr;
                    ep.a             = elem_i64;
                    ValueId elem_ptr = make_inst(ep);

                    // Rewrite `id` in-place to `Load orig.type elem_ptr, 0`
                    // preserving `orig.dst`!
                    Inst& ld = func.insts[id];
                    ld.op    = Op::Load;
                    ld.type  = orig.type;
                    ld.a     = elem_ptr;
                    ld.b     = 0;
                    ld.c     = 0;
                    ld.flags = 0;
                    ld.imm   = 0;

                    insts.insert(
                        insts.begin() + static_cast<std::ptrdiff_t>(idx),
                        prefix.begin(),
                        prefix.end()
                    );
                    idx += prefix.size();
                    changed = true;
                    if (stats)
                    {
                        ++stats->lut_calls_specialized;
                    }
                }
            }
        }
        return changed;
    }

}  // namespace light::codegen
