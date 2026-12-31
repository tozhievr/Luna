export module light.cg.opt;

import std;
import light.cg.bits;
export import light.cg.ir;
export import light.cg.mem2reg;
export import light.cg.inline_pass;
export import light.cg.loop;
export import light.cg.smt;
export import light.cg.scev;
export import light.cg.peval;
export import light.cg.analysis;
export import light.cg.x64.archdb;

export namespace light::codegen
{
    enum class OptLevel : std::uint8_t
    {
        O0 = 0,
        O1 = 1,
        O2 = 2,
        O3 = 3,
    };

    namespace detail
    {
        [[nodiscard]] constexpr std::uint64_t opt_mask(
            Type          type,
            std::uint64_t value
        ) noexcept
        {
            switch (type)
            {
                case Type::I1:
                    return value & 1ull;
                case Type::I8:
                    return value & 0xFFull;
                case Type::I16:
                    return value & 0xFFFFull;
                case Type::I32:
                    return value & 0xFFFFFFFFull;
                default:
                    return value;
            }
        }

        [[nodiscard]] constexpr std::int64_t opt_sext(
            Type          type,
            std::uint64_t value
        ) noexcept
        {
            switch (type)
            {
                case Type::I1:
                    return (value & 1ull) ? -1 : 0;
                case Type::I8:
                    return static_cast<std::int8_t>(value);
                case Type::I16:
                    return static_cast<std::int16_t>(value);
                case Type::I32:
                    return static_cast<std::int32_t>(value);
                default:
                    return static_cast<std::int64_t>(value);
            }
        }

        [[nodiscard]] inline Inst const* opt_const(
            Func const& func,
            ValueId     value
        ) noexcept
        {
            if (value >= func.values.size())
            {
                return nullptr;
            }
            InstId const def = func.values[value].def;
            if (def >= func.insts.size())
            {
                return nullptr;
            }
            Inst const& inst = func.insts[def];
            return inst.op == Op::IConst ? &inst : nullptr;
        }

        [[nodiscard]] inline Inst const* opt_fconst(
            Func const& func,
            ValueId     value
        ) noexcept
        {
            if (value >= func.values.size())
            {
                return nullptr;
            }
            InstId const def = func.values[value].def;
            if (def >= func.insts.size())
            {
                return nullptr;
            }
            Inst const& inst = func.insts[def];
            return inst.op == Op::FConst ? &inst : nullptr;
        }

        inline void apply_replacements(
            Func&                       func,
            std::vector<ValueId> const& repl
        ) noexcept
        {
            auto resolve = [&](ValueId v) noexcept -> ValueId
            {
                int guard = 0;
                while (v < repl.size() && repl[v] != invalid_id && ++guard < 64)
                {
                    v = repl[v];
                }
                return v;
            };
            for (auto& blk : func.blocks)
            {
                for (InstId id : blk.insts)
                {
                    visit_slots(
                        func,
                        func.insts[id],
                        [&](std::uint32_t& slot, std::uint32_t) noexcept
                        {
                            slot = resolve(slot);
                        }
                    );
                }
            }
        }

        inline void opt_drop_phi_edge(
            Func&   func,
            BlockId target,
            BlockId from
        ) noexcept
        {
            if (target >= func.blocks.size())
            {
                return;
            }
            for (InstId id : func.blocks[target].insts)
            {
                Inst& inst = func.insts[id];
                if (inst.op != Op::Phi)
                {
                    // SCCP may have folded an earlier phi to a constant
                    // while rewriting the backedge of this same block.
                    continue;
                }
                std::uint32_t kept = 0;
                for (std::uint32_t pair = 0; pair < inst.c; ++pair)
                {
                    std::uint32_t const val = func.operands[inst.b + pair * 2u];
                    std::uint32_t const blk =
                        func.operands[inst.b + pair * 2u + 1u];
                    if (blk == from)
                    {
                        continue;
                    }
                    func.operands[inst.b + kept * 2u]      = val;
                    func.operands[inst.b + kept * 2u + 1u] = blk;
                    ++kept;
                }
                inst.c = kept;
            }
        }

        // Constant folding + algebraic identities + strength reduction.
        inline bool opt_fold_or_simplify(
            Func&                 func,
            Inst&                 inst,
            std::vector<ValueId>& repl
        ) noexcept
        {
            Type const type = inst.type;

            // Bitcast from integer constant to float constant -> FConst
            // (unlocks float constant folding and FDiv->FMul strength
            // reduction!).
            if (inst.op == Op::Bitcast && is_float(type))
            {
                if (Inst const* ca = opt_const(func, inst.a))
                {
                    Type const from = func.value_type(inst.a);
                    if (type_size(from) == type_size(type))
                    {
                        inst.op  = Op::FConst;
                        inst.a   = 0;
                        inst.imm = (type == Type::F32)
                                       ? static_cast<std::int64_t>(
                                             static_cast<std::uint32_t>(ca->imm)
                                         )
                                       : ca->imm;
                        return true;
                    }
                }
            }

            // Float constant folding.
            if (inst.op == Op::FAdd || inst.op == Op::FSub
                || inst.op == Op::FMul || inst.op == Op::FDiv)
            {
                Inst const* fa = opt_fconst(func, inst.a);
                Inst const* fb = opt_fconst(func, inst.b);
                if (fa != nullptr && fb != nullptr)
                {
                    if (type == Type::F32)
                    {
                        float const a = std::bit_cast<float>(
                            static_cast<std::uint32_t>(fa->imm)
                        );
                        float const b = std::bit_cast<float>(
                            static_cast<std::uint32_t>(fb->imm)
                        );
                        float const r = inst.op == Op::FAdd   ? a + b
                                        : inst.op == Op::FSub ? a - b
                                        : inst.op == Op::FMul ? a * b
                                                              : a / b;
                        inst.op       = Op::FConst;
                        inst.imm      = static_cast<std::int64_t>(
                            std::bit_cast<std::uint32_t>(r)
                        );
                        return true;
                    }
                    if (type == Type::F64)
                    {
                        double const a = std::bit_cast<double>(fa->imm);
                        double const b = std::bit_cast<double>(fb->imm);
                        double const r = inst.op == Op::FAdd   ? a + b
                                         : inst.op == Op::FSub ? a - b
                                         : inst.op == Op::FMul ? a * b
                                                               : a / b;
                        inst.op        = Op::FConst;
                        inst.imm       = std::bit_cast<std::int64_t>(r);
                        return true;
                    }
                }
                return false;
            }
            if (inst.op == Op::FNeg)
            {
                if (Inst const* fa = opt_fconst(func, inst.a))
                {
                    inst.op  = Op::FConst;
                    inst.imm = (type == Type::F32)
                                   ? static_cast<std::int64_t>(
                                         static_cast<std::uint64_t>(fa->imm)
                                         ^ 0x80000000ull
                                     )
                                   : static_cast<std::int64_t>(
                                         static_cast<std::uint64_t>(fa->imm)
                                         ^ 0x8000'0000'0000'0000ull
                                     );
                    return true;
                }
                return false;
            }

            // Algebraic identities (non-constant operands).
            if (inst.dst != invalid_id && inst.dst < repl.size())
            {
                Inst const* ca = opt_const(func, inst.a);
                Inst const* cb = opt_const(func, inst.b);
                switch (inst.op)
                {
                    case Op::Add:
                        if (cb != nullptr && cb->imm == 0)
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        if (ca != nullptr && ca->imm == 0)
                        {
                            repl[inst.dst] = inst.b;
                            return true;
                        }
                        break;
                    case Op::Sub:
                        if (cb != nullptr && cb->imm == 0)
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        if (inst.a == inst.b && type != Type::Ptr)
                        {
                            inst.op  = Op::IConst;
                            inst.imm = 0;
                            return true;
                        }
                        break;
                    case Op::Mul:
                        if ((cb != nullptr && cb->imm == 0)
                            || (ca != nullptr && ca->imm == 0))
                        {
                            inst.op  = Op::IConst;
                            inst.imm = 0;
                            return true;
                        }
                        if (cb != nullptr && cb->imm == 1)
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        if (ca != nullptr && ca->imm == 1)
                        {
                            repl[inst.dst] = inst.b;
                            return true;
                        }
                        break;
                    case Op::And:
                        if ((cb != nullptr && cb->imm == 0)
                            || (ca != nullptr && ca->imm == 0))
                        {
                            inst.op  = Op::IConst;
                            inst.imm = 0;
                            return true;
                        }
                        if (inst.a == inst.b)
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        if (cb != nullptr
                            && opt_mask(
                                   type,
                                   static_cast<std::uint64_t>(cb->imm)
                               ) == opt_mask(type, ~0ull))
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        break;
                    case Op::Or:
                        if (cb != nullptr && cb->imm == 0)
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        if (ca != nullptr && ca->imm == 0)
                        {
                            repl[inst.dst] = inst.b;
                            return true;
                        }
                        if (inst.a == inst.b)
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        break;
                    case Op::Xor:
                        if (cb != nullptr && cb->imm == 0)
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        if (ca != nullptr && ca->imm == 0)
                        {
                            repl[inst.dst] = inst.b;
                            return true;
                        }
                        if (inst.a == inst.b && type != Type::Ptr)
                        {
                            inst.op  = Op::IConst;
                            inst.imm = 0;
                            return true;
                        }
                        break;
                    case Op::Shl:
                    case Op::LShr:
                    case Op::AShr:
                        if (cb != nullptr && cb->imm == 0)
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        break;
                    case Op::SDiv:
                    case Op::UDiv:
                        if (cb != nullptr && cb->imm == 1)
                        {
                            repl[inst.dst] = inst.a;
                            return true;
                        }
                        break;
                    case Op::SRem:
                    case Op::URem:
                        if (cb != nullptr && cb->imm == 1)
                        {
                            inst.op  = Op::IConst;
                            inst.imm = 0;
                            return true;
                        }
                        break;
                    case Op::Select:
                        if (inst.b == inst.c)
                        {
                            repl[inst.dst] = inst.b;
                            return true;
                        }
                        if (ca != nullptr)
                        {
                            repl[inst.dst] = (ca->imm & 1) ? inst.b : inst.c;
                            return true;
                        }
                        break;
                    case Op::ICmp:
                        if (inst.a == inst.b)
                        {
                            auto const cc = static_cast<ICmp>(inst.cc);
                            bool const res =
                                (cc == ICmp::Eq || cc == ICmp::SLe
                                 || cc == ICmp::SGe || cc == ICmp::ULe
                                 || cc == ICmp::UGe);
                            inst.op  = Op::IConst;
                            inst.imm = res ? 1 : 0;
                            return true;
                        }
                        // Simplify `icmp ne (zext/sext x_i1), 0` -> `x_i1`,
                        // eliminating redundant `setcc + movzx + test + jne`
                        // chains!
                        if (cb != nullptr && cb->imm == 0
                            && inst.cc == static_cast<std::uint8_t>(ICmp::Ne)
                            && inst.a < func.values.size())
                        {
                            InstId const adef = func.values[inst.a].def;
                            if (adef < func.insts.size())
                            {
                                Inst const& ains = func.insts[adef];
                                if ((ains.op == Op::ZExt || ains.op == Op::SExt)
                                    && ains.a < func.values.size()
                                    && func.value_type(ains.a) == Type::I1)
                                {
                                    repl[inst.dst] = ains.a;
                                    return true;
                                }
                            }
                        }
                        break;
                    case Op::Trunc:
                        if (inst.a < func.values.size())
                        {
                            InstId const adef = func.values[inst.a].def;
                            if (adef < func.insts.size())
                            {
                                Inst const& ains = func.insts[adef];
                                if (ains.op == Op::ZExt || ains.op == Op::SExt)
                                {
                                    Type const src_ty = func.value_type(ains.a);
                                    if (src_ty == type)
                                    {
                                        repl[inst.dst] = ains.a;
                                        return true;
                                    }
                                    if (type_size(type) < type_size(src_ty)
                                        || (type == Type::I1
                                            && src_ty != Type::I1))
                                    {
                                        inst.a = ains.a;
                                        return true;
                                    }
                                    if (type_size(type) > type_size(src_ty)
                                        || (src_ty == Type::I1
                                            && type == Type::I8))
                                    {
                                        inst.op = ains.op;
                                        inst.a  = ains.a;
                                        return true;
                                    }
                                }
                                else if (ains.op == Op::Trunc)
                                {
                                    inst.a = ains.a;
                                    return true;
                                }
                            }
                        }
                        break;
                    case Op::ZExt:
                        if (inst.a < func.values.size())
                        {
                            InstId const adef = func.values[inst.a].def;
                            if (adef < func.insts.size())
                            {
                                Inst const& ains = func.insts[adef];
                                if (ains.op == Op::ZExt)
                                {
                                    inst.a = ains.a;
                                    return true;
                                }
                                if (ains.op == Op::Trunc
                                    && func.value_type(ains.a) == type
                                    && ains.a < func.values.size())
                                {
                                    Type const          mid_ty = ains.type;
                                    std::uint64_t const mid_mask =
                                        opt_mask(mid_ty, ~0ull);
                                    InstId const xdef = func.values[ains.a].def;
                                    if (xdef < func.insts.size())
                                    {
                                        Inst const& xins = func.insts[xdef];
                                        bool        known_zext = false;
                                        if (xins.op == Op::ZExt
                                            && opt_mask(
                                                   func.value_type(xins.a),
                                                   ~0ull
                                               ) <= mid_mask)
                                        {
                                            known_zext = true;
                                        }
                                        else if (xins.op == Op::And)
                                        {
                                            if (Inst const* mc =
                                                    opt_const(func, xins.b))
                                            {
                                                if (opt_mask(
                                                        type,
                                                        static_cast<
                                                            std::uint64_t>(
                                                            mc->imm
                                                        )
                                                    )
                                                    <= mid_mask)
                                                {
                                                    known_zext = true;
                                                }
                                            }
                                        }
                                        if (known_zext)
                                        {
                                            repl[inst.dst] = ains.a;
                                            return true;
                                        }
                                    }
                                }
                            }
                        }
                        break;
                    case Op::SExt:
                        if (inst.a < func.values.size())
                        {
                            InstId const adef = func.values[inst.a].def;
                            if (adef < func.insts.size())
                            {
                                Inst const& ains = func.insts[adef];
                                if (ains.op == Op::SExt)
                                {
                                    inst.a = ains.a;
                                    return true;
                                }
                                if (ains.op == Op::Trunc
                                    && func.value_type(ains.a) == type
                                    && ains.a < func.values.size())
                                {
                                    InstId const xdef = func.values[ains.a].def;
                                    if (xdef < func.insts.size())
                                    {
                                        Inst const& xins = func.insts[xdef];
                                        if (xins.op == Op::SExt
                                            && type_size(
                                                   func.value_type(xins.a)
                                               ) <= type_size(ains.type)
                                            && func.value_type(xins.a)
                                                   != Type::I1)
                                        {
                                            repl[inst.dst] = ains.a;
                                            return true;
                                        }
                                    }
                                }
                            }
                        }
                        break;
                    default:
                        break;
                }
            }

            // Integer constant folding.
            Inst const* ca           = nullptr;
            Inst const* cb           = nullptr;
            Type        operand_type = Type::Void;
            bool        is_unary     = false;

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
                case Op::ICmp:
                    ca           = opt_const(func, inst.a);
                    cb           = opt_const(func, inst.b);
                    operand_type = func.value_type(inst.a);
                    break;
                case Op::ZExt:
                case Op::SExt:
                case Op::Trunc:
                    ca           = opt_const(func, inst.a);
                    operand_type = func.value_type(inst.a);
                    is_unary     = true;
                    break;
                default:
                    return false;
            }
            if (ca == nullptr || (!is_unary && cb == nullptr))
            {
                return false;
            }
            if (operand_type == Type::Ptr)
            {
                return false;
            }
            std::uint64_t const a =
                opt_mask(operand_type, static_cast<std::uint64_t>(ca->imm));
            std::uint64_t const b =
                cb != nullptr ? opt_mask(
                                    operand_type,
                                    static_cast<std::uint64_t>(cb->imm)
                                )
                              : 0ull;
            std::uint64_t out = 0;

            switch (inst.op)
            {
                case Op::Add:
                    out = a + b;
                    break;
                case Op::Sub:
                    out = a - b;
                    break;
                case Op::Mul:
                    out = a * b;
                    break;
                case Op::UDiv:
                    if (b == 0)
                    {
                        return false;
                    }
                    out = a / b;
                    break;
                case Op::URem:
                    if (b == 0)
                    {
                        return false;
                    }
                    out = a % b;
                    break;
                case Op::SDiv:
                {
                    std::int64_t const sa = opt_sext(operand_type, a);
                    std::int64_t const sb = opt_sext(operand_type, b);
                    if (sb == 0
                        || (sa == std::numeric_limits<std::int64_t>::min()
                            && sb == -1))
                    {
                        return false;
                    }
                    out = static_cast<std::uint64_t>(sa / sb);
                    break;
                }
                case Op::SRem:
                {
                    std::int64_t const sa = opt_sext(operand_type, a);
                    std::int64_t const sb = opt_sext(operand_type, b);
                    if (sb == 0
                        || (sa == std::numeric_limits<std::int64_t>::min()
                            && sb == -1))
                    {
                        return false;
                    }
                    out = static_cast<std::uint64_t>(sa % sb);
                    break;
                }
                case Op::And:
                    out = a & b;
                    break;
                case Op::Or:
                    out = a | b;
                    break;
                case Op::Xor:
                    out = a ^ b;
                    break;
                case Op::Shl:
                case Op::LShr:
                case Op::AShr:
                {
                    std::uint64_t const width =
                        static_cast<std::uint64_t>(type_size(operand_type))
                        * 8u;
                    if (operand_type == Type::I1 || b >= width)
                    {
                        return false;
                    }
                    out = inst.op == Op::Shl ? (a << b)
                          : inst.op == Op::LShr
                              ? (a >> b)
                              : static_cast<std::uint64_t>(
                                    opt_sext(operand_type, a) >> b
                                );
                    break;
                }
                case Op::ZExt:
                case Op::Trunc:
                    out = a;
                    break;
                case Op::SExt:
                    out = static_cast<std::uint64_t>(opt_sext(operand_type, a));
                    break;
                case Op::ICmp:
                {
                    std::int64_t const sa = opt_sext(operand_type, a);
                    std::int64_t const sb = opt_sext(operand_type, b);
                    switch (static_cast<ICmp>(inst.cc))
                    {
                        case ICmp::Eq:
                            out = (a == b);
                            break;
                        case ICmp::Ne:
                            out = (a != b);
                            break;
                        case ICmp::SLt:
                            out = (sa < sb);
                            break;
                        case ICmp::SLe:
                            out = (sa <= sb);
                            break;
                        case ICmp::SGt:
                            out = (sa > sb);
                            break;
                        case ICmp::SGe:
                            out = (sa >= sb);
                            break;
                        case ICmp::ULt:
                            out = (a < b);
                            break;
                        case ICmp::ULe:
                            out = (a <= b);
                            break;
                        case ICmp::UGt:
                            out = (a > b);
                            break;
                        default:
                            out = (a >= b);
                            break;
                    }
                    break;
                }
                default:
                    return false;
            }
            inst.op  = Op::IConst;
            inst.imm = static_cast<std::int64_t>(opt_mask(type, out));
            return true;
        }

        // Iterative Dead Code Elimination.
        inline bool dce(Func& func)
        {
            bool                       changed = false;
            std::vector<std::uint32_t> uses(func.values.size(), 0u);
            for (bool progress = true; progress;)
            {
                progress = false;
                std::fill(uses.begin(), uses.end(), 0u);
                for (auto const& blk : func.blocks)
                {
                    for (InstId id : blk.insts)
                    {
                        Inst copy = func.insts[id];
                        visit_slots(
                            func,
                            copy,
                            [&](std::uint32_t& slot, std::uint32_t) noexcept
                            {
                                if (slot < uses.size())
                                {
                                    ++uses[slot];
                                }
                            }
                        );
                    }
                }
                for (auto& blk : func.blocks)
                {
                    std::vector<InstId> kept;
                    kept.reserve(blk.insts.size());
                    for (InstId id : blk.insts)
                    {
                        Inst const& inst = func.insts[id];
                        if (inst.op != Op::Param && inst.dst != invalid_id
                            && inst.dst < uses.size() && uses[inst.dst] == 0u
                            && (op_flags(inst.op) & opf_pure) != 0)
                        {
                            progress = true;
                            changed  = true;
                            continue;
                        }
                        kept.push_back(id);
                    }
                    if (kept.size() != blk.insts.size())
                    {
                        blk.insts = std::move(kept);
                    }
                }
            }
            return changed;
        }

        // Split objects whose addresses are used only for fixed, disjoint
        // scalar accesses. VM cell offsets survive as pointer bitcasts and
        // adds.
        inline bool split_local_aggregates(Module& module, Func& func)
        {
            if (func.blocks.empty())
            {
                return false;
            }
            std::vector<InstId> objects;
            for (InstId id : func.blocks[0].insts)
            {
                Inst const& inst = func.insts[id];
                if (inst.op == Op::Alloca && inst.imm > 1
                    && inst.imm <= std::numeric_limits<std::uint32_t>::max())
                {
                    objects.push_back(id);
                }
            }
            if (objects.empty())
            {
                return false;
            }

            struct Use
            {
                InstId        inst;
                std::uint32_t operand;
            };

            std::vector<std::vector<Use>> uses(func.values.size());
            for (auto const& block : func.blocks)
            {
                for (InstId id : block.insts)
                {
                    visit_slots(
                        func,
                        func.insts[id],
                        [&](ValueId value, std::uint32_t slot)
                        {
                            if (value < uses.size())
                            {
                                uses[value].push_back({id, slot});
                            }
                        }
                    );
                }
            }

            struct Field
            {
                Type    type;
                ValueId slot = invalid_id;
            };

            bool changed = false;
            for (InstId id : objects)
            {
                Inst const object = func.insts[id];
                std::vector<std::pair<ValueId, std::uint32_t>> addresses{
                    {object.dst, 0}
                };
                std::vector<std::pair<InstId, std::uint32_t>> accesses;
                std::map<std::uint32_t, Field>                fields;
                bool                                          safe = true;
                for (std::size_t i = 0; safe && i < addresses.size(); ++i)
                {
                    auto const [value, offset] = addresses[i];
                    for (Use const& use : uses[value])
                    {
                        Inst const& inst = func.insts[use.inst];
                        if (use.operand == 0 && inst.op == Op::Bitcast
                            && ((inst.type == Type::Ptr
                                 && func.value_type(value) == Type::I64)
                                || (inst.type == Type::I64
                                    && func.value_type(value) == Type::Ptr)))
                        {
                            addresses.emplace_back(inst.dst, offset);
                            continue;
                        }
                        if (inst.type == Type::I64
                            && (inst.op == Op::Add || inst.op == Op::Sub))
                        {
                            Inst const* delta = opt_const(
                                func,
                                use.operand == 0 ? inst.b : inst.a
                            );
                            if (delta
                                && (inst.op == Op::Add || use.operand == 0))
                            {
                                auto relative =
                                    static_cast<__int128>(delta->imm);
                                auto next = offset
                                            + (inst.op == Op::Sub ? -relative
                                                                  : relative);
                                if (next >= 0 && next <= object.imm)
                                {
                                    addresses.emplace_back(
                                        inst.dst,
                                        static_cast<std::uint32_t>(next)
                                    );
                                    continue;
                                }
                            }
                        }

                        auto begin = static_cast<__int128>(offset) + inst.imm;
                        auto size  = type_size(inst.type);
                        if (use.operand != 0
                            || (inst.op != Op::Load && inst.op != Op::Store)
                            || inst.flags || !size || is_vector(inst.type)
                            || begin < 0 || begin + size > object.imm)
                        {
                            safe = false;
                            break;
                        }
                        auto pos   = static_cast<std::uint32_t>(begin);
                        auto field = fields.lower_bound(pos);
                        if (field != fields.end() && field->first == pos)
                        {
                            safe = field->second.type == inst.type;
                        }
                        else
                        {
                            safe =
                                fields.size() < 32
                                && (field == fields.end()
                                    || begin + size <= field->first)
                                && (field == fields.begin()
                                    || std::prev(field)->first
                                               + type_size(
                                                   std::prev(field)->second.type
                                               )
                                           <= pos);
                            if (safe)
                            {
                                fields
                                    .emplace_hint(field, pos, Field{inst.type});
                            }
                        }
                        if (!safe)
                        {
                            break;
                        }
                        accesses.emplace_back(use.inst, pos);
                    }
                }
                if (!safe || fields.empty()
                    || (fields.size() == 1 && fields.begin()->first == 0
                        && addresses.size() == 1))
                {
                    continue;
                }
                Builder builder(module, func);
                for (auto& [offset, field] : fields)
                {
                    auto size  = type_size(field.type);
                    field.slot = builder.alloca_in_entry(size, size);
                }
                for (auto const& [access, offset] : accesses)
                {
                    func.insts[access].a   = fields.at(offset).slot;
                    func.insts[access].imm = 0;
                }
                changed = true;
            }
            return changed;
        }

        // Expose direct loads/stores of locals to mem2reg when lowering through
        // integer VM cells produced a pointer-to-bits-to-pointer round trip.
        inline bool simplify_bitcast_round_trips(Func& func)
        {
            std::vector<ValueId> repl;
            for (auto const& block : func.blocks)
            {
                for (InstId id : block.insts)
                {
                    Inst const& cast = func.insts[id];
                    if (cast.op != Op::Bitcast || cast.a >= func.values.size())
                    {
                        continue;
                    }
                    InstId const def = func.values[cast.a].def;
                    if (def >= func.insts.size())
                    {
                        continue;
                    }
                    Inst const& inner = func.insts[def];
                    if (inner.op == Op::Bitcast
                        && func.value_type(inner.a) == cast.type)
                    {
                        if (repl.empty())
                        {
                            repl.resize(func.values.size(), invalid_id);
                        }
                        repl[cast.dst] = inner.a;
                    }
                }
            }
            if (repl.empty())
            {
                return false;
            }
            apply_replacements(func, repl);
            dce(func);
            return true;
        }

        // Simplify trivial phis and prune edges from unreachable blocks.
        inline bool cleanup_phis(Func& func)
        {
            CFG cfg;
            if (!cfg.build(func))
            {
                return false;
            }
            std::vector<ValueId> repl(func.values.size(), invalid_id);
            bool                 changed = false;

            for (BlockId b : cfg.rpo)
            {
                std::vector<InstId> kept;
                kept.reserve(func.blocks[b].insts.size());
                for (InstId id : func.blocks[b].insts)
                {
                    Inst& inst = func.insts[id];
                    if (inst.op != Op::Phi)
                    {
                        kept.push_back(id);
                        continue;
                    }
                    // Strip unreachable incoming edges.
                    std::uint32_t k = 0;
                    for (std::uint32_t p = 0; p < inst.c; ++p)
                    {
                        ValueId const val = func.operands[inst.b + p * 2u];
                        BlockId const from =
                            func.operands[inst.b + p * 2u + 1u];
                        if (from >= func.blocks.size()
                            || cfg.rpo_index[from] == invalid_id)
                        {
                            continue;
                        }
                        func.operands[inst.b + k * 2u]      = val;
                        func.operands[inst.b + k * 2u + 1u] = from;
                        ++k;
                    }
                    if (k != inst.c)
                    {
                        inst.c  = k;
                        changed = true;
                    }
                    // Check if trivial (all non-self incoming values
                    // identical).
                    ValueId same    = invalid_id;
                    bool    trivial = true;
                    for (std::uint32_t p = 0; p < inst.c; ++p)
                    {
                        ValueId const val = func.operands[inst.b + p * 2u];
                        if (val == inst.dst)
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
                            break;
                        }
                    }
                    if (trivial && same != invalid_id)
                    {
                        repl[inst.dst] = same;
                        changed        = true;
                        continue;
                    }
                    kept.push_back(id);
                }
                func.blocks[b].insts = std::move(kept);
            }
            if (changed)
            {
                apply_replacements(func, repl);
            }
            return changed;
        }

        // Global Value Numbering / CSE across the dominator tree.
        struct ArgRead
        {
            ValueId       argument;
            std::uint64_t begin;
            std::uint64_t end;
        };

        // A direct callee can read a fixed range of one pointer argument.
        // Reject operations with effects outside that range, including calls.
        inline std::optional<ArgRead> summarize_arg_read(Func const& callee)
        {
            std::optional<ArgRead> result;
            for (auto const& block : callee.blocks)
            {
                for (InstId id : block.insts)
                {
                    Inst const& inst = callee.insts[id];
                    if (inst.op == Op::Load)
                    {
                        if (inst.a >= callee.param_count || inst.imm < 0
                            || inst.flags || !is_int(inst.type)
                            || callee.value_type(inst.a) != Type::Ptr
                            || (result && result->argument != inst.a))
                        {
                            return std::nullopt;
                        }
                        auto begin = static_cast<std::uint64_t>(inst.imm);
                        auto end   = begin + type_size(inst.type);
                        if (result)
                        {
                            result->begin = std::min(result->begin, begin);
                            result->end   = std::max(result->end, end);
                        }
                        else
                        {
                            result = ArgRead{inst.a, begin, end};
                        }
                    }
                    else if (
                        inst.op != Op::Br && inst.op != Op::CondBr
                        && inst.op != Op::Ret
                        && ((op_flags(inst.op) & opf_pure) == 0
                            || !(is_int(inst.type) || inst.type == Type::Ptr)
                            || inst.op == Op::Alloca || inst.op == Op::SymAddr)
                    )
                    {
                        return std::nullopt;
                    }
                }
            }
            return result;
        }

        // Reuse completed calls within one block. A known store may retain an
        // entry only when both accessed ranges are proven disjoint.
        inline bool reuse_readonly_calls(Module const& module, Func& func)
        {
            struct CachedCall
            {
                ValueId value;
                ArgRead memory;
            };

            auto in_stack_object = [&](ArgRead const& range)
            {
                if (range.argument >= func.values.size())
                {
                    return false;
                }
                auto def = func.values[range.argument].def;
                return def < func.insts.size()
                       && func.insts[def].op == Op::Alloca
                       && func.insts[def].imm > 0
                       && range.end <= static_cast<std::uint64_t>(
                              func.insts[def].imm
                          );
            };

            std::unordered_map<SymbolId, std::optional<ArgRead>> summaries;
            std::vector<ValueId>                                 replacements;
            for (auto& block : func.blocks)
            {
                std::map<std::pair<SymbolId, std::vector<ValueId>>, CachedCall>
                    calls;
                std::erase_if(
                    block.insts,
                    [&](InstId id)
                    {
                        Inst const& inst = func.insts[id];
                        if (inst.op == Op::Call && inst.imm >= 0
                            && inst.flags == 0)
                        {
                            auto sym = static_cast<SymbolId>(inst.imm);
                            auto [entry, inserted] = summaries.try_emplace(sym);
                            if (inserted && sym != func.symbol
                                && sym < module.symbols.size()
                                && module.symbols[sym].binding != Binding::Weak)
                            {
                                if (auto const* callee =
                                        module.function_of(sym);
                                    callee && !callee->variadic)
                                {
                                    entry->second = summarize_arg_read(*callee);
                                }
                            }
                            if (entry->second
                                && entry->second->argument < inst.c
                                && inst.dst != invalid_id)
                            {
                                auto args     = std::span(func.operands)
                                                    .subspan(inst.b, inst.c);
                                auto read     = *entry->second;
                                read.argument = args[read.argument];
                                auto [old, unique] = calls.try_emplace(
                                    std::pair{
                                        sym,
                                        std::vector<ValueId>(
                                            args.begin(),
                                            args.end()
                                        )
                                    },
                                    CachedCall{inst.dst, read}
                                );
                                if (unique)
                                {
                                    return false;
                                }
                                if (replacements.empty())
                                {
                                    replacements.resize(
                                        func.values.size(),
                                        invalid_id
                                    );
                                }
                                replacements[inst.dst] = old->second.value;
                                return true;
                            }
                        }

                        if (inst.op == Op::Store && inst.flags == 0
                            && inst.imm >= 0)
                        {
                            auto begin = static_cast<std::uint64_t>(inst.imm);
                            ArgRead write{
                                inst.a,
                                begin,
                                begin + type_size(inst.type)
                            };
                            if (in_stack_object(write))
                            {
                                std::erase_if(
                                    calls,
                                    [&](auto const& saved)
                                    {
                                        auto const& read = saved.second.memory;
                                        return !in_stack_object(read)
                                               || (read.argument
                                                       == write.argument
                                                   && read.begin < write.end
                                                   && write.begin < read.end);
                                    }
                                );
                                return false;
                            }
                        }
                        if ((op_flags(inst.op) & opf_side) != 0
                            && inst.op != Op::Load)
                        {
                            calls.clear();
                        }
                        return false;
                    }
                );
            }
            if (replacements.empty())
            {
                return false;
            }
            apply_replacements(func, replacements);
            return true;
        }

        inline bool gvn(
            Func&                         func,
            std::span<std::uint8_t const> pure_funcs = {}
        )
        {
            CFG cfg;
            if (!cfg.build(func))
            {
                return false;
            }

            struct ExprKey
            {
                Op            op;
                Type          type;
                std::uint8_t  cc;
                std::uint32_t a;
                std::uint32_t b;
                std::uint32_t c;
                std::int64_t  imm;

                bool operator==(ExprKey const&) const = default;
            };

            struct ExprHash
            {
                std::size_t operator()(ExprKey const& k) const noexcept
                {
                    std::uint64_t h =
                        static_cast<std::uint64_t>(k.op)
                        ^ (static_cast<std::uint64_t>(k.type) << 8)
                        ^ (static_cast<std::uint64_t>(k.cc) << 16);
                    auto mix = [&](std::uint64_t x) noexcept
                    {
                        h ^= x + 0x9e37'79b9'7f4a'7c15ull + (h << 6) + (h >> 2);
                    };
                    mix(k.a);
                    mix(k.b);
                    mix(k.c);
                    mix(static_cast<std::uint64_t>(k.imm));
                    return static_cast<std::size_t>(h);
                }
            };

            struct PureCallKey
            {
                std::int64_t         callee;
                Type                 type;
                std::vector<ValueId> args;

                bool operator==(PureCallKey const&) const = default;
            };

            struct PureCallHash
            {
                std::size_t operator()(PureCallKey const& k) const noexcept
                {
                    std::uint64_t h =
                        static_cast<std::uint64_t>(k.callee)
                        ^ (static_cast<std::uint64_t>(k.type) << 32);
                    for (ValueId a : k.args)
                    {
                        h ^= static_cast<std::uint64_t>(a)
                             + 0x9e37'79b9'7f4a'7c15ull + (h << 6) + (h >> 2);
                    }
                    return static_cast<std::size_t>(h);
                }
            };

            auto is_commutative = [](Op op) noexcept -> bool
            {
                return op == Op::Add || op == Op::Mul || op == Op::And
                       || op == Op::Or || op == Op::Xor || op == Op::FAdd
                       || op == Op::FMul;
            };

            // Build dominator tree children lists.
            std::vector<std::vector<BlockId>> dom_children(func.blocks.size());
            for (BlockId b : cfg.rpo)
            {
                if (b != 0 && cfg.idom[b] < func.blocks.size())
                {
                    dom_children[cfg.idom[b]].push_back(b);
                }
            }

            std::unordered_map<ExprKey, ValueId, ExprHash>         table;
            std::unordered_map<PureCallKey, ValueId, PureCallHash> call_table;
            std::vector<ValueId> repl(func.values.size(), invalid_id);
            bool                 changed = false;

            auto resolve = [&](ValueId v) noexcept -> ValueId
            {
                int guard = 0;
                while (v < repl.size() && repl[v] != invalid_id && ++guard < 64)
                {
                    v = repl[v];
                }
                return v;
            };

            auto walk = [&](auto& self, BlockId b) -> void
            {
                std::vector<ExprKey>     inserted;
                std::vector<PureCallKey> inserted_calls;
                for (InstId id : func.blocks[b].insts)
                {
                    Inst const& inst = func.insts[id];
                    if (inst.dst == invalid_id)
                    {
                        continue;
                    }
                    // Deduplicate repeated calls to pure functions with
                    // identical arguments in dominating blocks (CSE of pure
                    // calls).
                    if (inst.op == Op::Call && inst.imm >= 0
                        && static_cast<std::size_t>(inst.imm)
                               < pure_funcs.size()
                        && pure_funcs[static_cast<std::size_t>(inst.imm)] != 0)
                    {
                        PureCallKey ck{};
                        ck.callee = inst.imm;
                        ck.type   = inst.type;
                        ck.args.reserve(inst.c);
                        for (std::uint32_t k = 0; k < inst.c; ++k)
                        {
                            ck.args.push_back(
                                resolve(func.operands[inst.b + k])
                            );
                        }
                        auto cit = call_table.find(ck);
                        if (cit != call_table.end())
                        {
                            repl[inst.dst] = cit->second;
                            changed        = true;
                        }
                        else
                        {
                            call_table.emplace(ck, inst.dst);
                            inserted_calls.push_back(std::move(ck));
                        }
                        continue;
                    }
                    if ((op_flags(inst.op) & opf_pure) == 0
                        || inst.op == Op::Phi || inst.op == Op::Param
                        || inst.op == Op::Alloca || inst.op == Op::IConst
                        || inst.op == Op::FConst || inst.op == Op::SymAddr)
                    {
                        continue;
                    }
                    std::uint32_t a    = resolve(inst.a);
                    std::uint32_t b_op = resolve(inst.b);
                    std::uint32_t c    = resolve(inst.c);
                    if (is_commutative(inst.op) && a > b_op)
                    {
                        std::swap(a, b_op);
                    }
                    ExprKey
                         key{inst.op, inst.type, inst.cc, a, b_op, c, inst.imm};
                    auto it = table.find(key);
                    if (it != table.end())
                    {
                        repl[inst.dst] = it->second;
                        changed        = true;
                    }
                    else
                    {
                        table.emplace(key, inst.dst);
                        inserted.push_back(key);
                    }
                }
                for (BlockId child : dom_children[b])
                {
                    self(self, child);
                }
                for (auto const& k : inserted)
                {
                    table.erase(k);
                }
                for (auto const& ck : inserted_calls)
                {
                    call_table.erase(ck);
                }
            };

            walk(walk, 0);
            if (changed)
            {
                apply_replacements(func, repl);
            }
            return changed;
        }

        // Merge linear A -> B edges (when A ends in unconditional Br B and B's
        // sole reachable predecessor is A) so collapsed inner loops immediately
        // expose outer nested loops to SCEV!
        inline bool merge_linear_blocks(Func& func)
        {
            bool any = false;
            for (int iter = 0; iter < 16; ++iter)
            {
                std::size_t const nb = func.blocks.size();
                if (nb < 2)
                {
                    break;
                }

                // Reachability from block 0.
                std::vector<std::uint8_t> reach(nb, 0u);
                std::vector<BlockId>      work{0};
                reach[0] = 1u;
                while (!work.empty())
                {
                    BlockId const cur = work.back();
                    work.pop_back();
                    if (func.blocks[cur].insts.empty())
                    {
                        continue;
                    }
                    Inst const& t = func.insts[func.blocks[cur].insts.back()];
                    if (t.op == Op::Br && t.a < nb && !reach[t.a])
                    {
                        reach[t.a] = 1u;
                        work.push_back(t.a);
                    }
                    else if (t.op == Op::CondBr)
                    {
                        if (t.b < nb && !reach[t.b])
                        {
                            reach[t.b] = 1u;
                            work.push_back(t.b);
                        }
                        if (t.c < nb && !reach[t.c])
                        {
                            reach[t.c] = 1u;
                            work.push_back(t.c);
                        }
                    }
                }

                // Count reachable predecessors of each block.
                std::vector<std::uint32_t> pred_cnt(nb, 0u);
                for (BlockId b = 0; b < nb; ++b)
                {
                    if (!reach[b] || func.blocks[b].insts.empty())
                    {
                        continue;
                    }
                    Inst const& t = func.insts[func.blocks[b].insts.back()];
                    if (t.op == Op::Br && t.a < nb)
                    {
                        ++pred_cnt[t.a];
                    }
                    else if (t.op == Op::CondBr)
                    {
                        if (t.b < nb)
                        {
                            ++pred_cnt[t.b];
                        }
                        if (t.c < nb)
                        {
                            ++pred_cnt[t.c];
                        }
                    }
                }

                bool merged_one = false;
                for (BlockId a = 0; a < nb; ++a)
                {
                    if (!reach[a] || func.blocks[a].insts.empty())
                    {
                        continue;
                    }
                    Inst const& ta = func.insts[func.blocks[a].insts.back()];
                    if (ta.op != Op::Br)
                    {
                        continue;
                    }
                    BlockId const b = ta.a;
                    if (b == 0 || b == a || b >= nb || pred_cnt[b] != 1u)
                    {
                        continue;
                    }
                    if (func.blocks[b].insts.empty())
                    {
                        continue;
                    }

                    // Ensure B has no Phi instructions (run cleanup_phis
                    // first).
                    bool has_phi = false;
                    for (InstId id : func.blocks[b].insts)
                    {
                        if (func.insts[id].op == Op::Phi)
                        {
                            has_phi = true;
                            break;
                        }
                    }
                    if (has_phi)
                    {
                        continue;
                    }

                    // Remove A's Br to B and splice B's instructions into A.
                    func.blocks[a].insts.pop_back();
                    func.blocks[a].insts.insert(
                        func.blocks[a].insts.end(),
                        func.blocks[b].insts.begin(),
                        func.blocks[b].insts.end()
                    );
                    func.blocks[b].insts.clear();

                    // Update any Phi in successors of B that referenced B -> A.
                    for (BlockId s = 0; s < nb; ++s)
                    {
                        if (!reach[s])
                        {
                            continue;
                        }
                        for (InstId id : func.blocks[s].insts)
                        {
                            Inst& ins = func.insts[id];
                            if (ins.op != Op::Phi)
                            {
                                continue;
                            }
                            for (std::uint32_t k = 0; k < ins.c; ++k)
                            {
                                if (func.operands[ins.b + k * 2 + 1] == b)
                                {
                                    func.operands[ins.b + k * 2 + 1] = a;
                                }
                            }
                        }
                    }
                    merged_one = true;
                    any        = true;
                    break;
                }
                if (!merged_one)
                {
                    break;
                }
            }

            // Compact unreachable blocks so verifier & isel never see
            // dead/empty blocks.
            std::size_t const nb = func.blocks.size();
            if (nb > 1)
            {
                std::vector<std::uint8_t> reach(nb, 0u);
                std::vector<BlockId>      work{0};
                reach[0] = 1u;
                while (!work.empty())
                {
                    BlockId const cur = work.back();
                    work.pop_back();
                    if (func.blocks[cur].insts.empty())
                    {
                        continue;
                    }
                    Inst const& t = func.insts[func.blocks[cur].insts.back()];
                    if (t.op == Op::Br && t.a < nb && !reach[t.a])
                    {
                        reach[t.a] = 1u;
                        work.push_back(t.a);
                    }
                    else if (t.op == Op::CondBr)
                    {
                        if (t.b < nb && !reach[t.b])
                        {
                            reach[t.b] = 1u;
                            work.push_back(t.b);
                        }
                        if (t.c < nb && !reach[t.c])
                        {
                            reach[t.c] = 1u;
                            work.push_back(t.c);
                        }
                    }
                }
                std::vector<BlockId> remap(nb, invalid_id);
                BlockId              next_id = 0;
                for (BlockId b = 0; b < nb; ++b)
                {
                    if (reach[b])
                    {
                        remap[b] = next_id++;
                    }
                }
                if (next_id < nb)
                {
                    decltype(func.blocks) compacted(next_id);
                    for (BlockId b = 0; b < nb; ++b)
                    {
                        if (remap[b] != invalid_id)
                        {
                            compacted[remap[b]] = std::move(func.blocks[b]);
                        }
                    }
                    func.blocks = std::move(compacted);
                    for (auto& blk : func.blocks)
                    {
                        for (InstId id : blk.insts)
                        {
                            Inst& ins = func.insts[id];
                            if (ins.op == Op::Br && ins.a < nb)
                            {
                                ins.a = remap[ins.a];
                            }
                            else if (ins.op == Op::CondBr)
                            {
                                if (ins.b < nb)
                                {
                                    ins.b = remap[ins.b];
                                }
                                if (ins.c < nb)
                                {
                                    ins.c = remap[ins.c];
                                }
                            }
                            else if (ins.op == Op::Phi)
                            {
                                std::uint32_t kept = 0;
                                for (std::uint32_t k = 0; k < ins.c; ++k)
                                {
                                    ValueId const v =
                                        func.operands[ins.b + k * 2];
                                    BlockId const p =
                                        func.operands[ins.b + k * 2 + 1];
                                    if (p < nb && remap[p] != invalid_id)
                                    {
                                        func.operands[ins.b + kept * 2] = v;
                                        func.operands[ins.b + kept * 2 + 1] =
                                            remap[p];
                                        ++kept;
                                    }
                                }
                                ins.c = kept;
                            }
                        }
                    }
                    any = true;
                }
            }
            return any;
        }

        // ---- 32-bit Narrowing, Strength Reduction & Reassociation -----------
        struct U32Magic
        {
            std::uint32_t multiplier = 0;
            std::uint32_t shift      = 0;
            bool          add_flag   = false;
            bool          valid      = false;
        };

        [[nodiscard]] inline U32Magic compute_u32_magic(
            std::uint32_t d
        ) noexcept
        {
            U32Magic out{};
            if (d < 3u || (d & (d - 1u)) == 0u)
            {
                return out;
            }
            std::uint64_t const two32 = 1ull << 32;
            std::uint64_t const nc    = (two32 - 1ull) - ((two32 - d) % d);
            std::uint64_t       q     = two32 / d;
            std::uint64_t       r     = two32 % d;
            for (std::uint32_t p = 32u; p <= 63u; ++p)
            {
                std::uint64_t const delta = d - r;
                std::uint64_t const two_p = 1ull << p;
                if (two_p > nc * delta)
                {
                    std::uint64_t const m = q + 1u;
                    if (m < two32)
                    {
                        out.multiplier = static_cast<std::uint32_t>(m);
                        out.shift      = p;
                        out.add_flag   = false;
                        out.valid      = true;
                        return out;
                    }
                    if (p > 32u && (m - two32) < two32)
                    {
                        out.multiplier = static_cast<std::uint32_t>(m - two32);
                        out.shift      = p - 32u;
                        out.add_flag   = true;
                        out.valid      = true;
                        return out;
                    }
                }
                q <<= 1;
                r <<= 1;
                if (r >= d)
                {
                    r -= d;
                    ++q;
                }
            }
            return out;
        }

        inline bool strength_reduce_and_narrow(Func& func)
        {
            bool changed = false;

            std::vector<std::uint32_t> uses(func.values.size(), 0u);
            for (auto const& blk : func.blocks)
            {
                for (InstId id : blk.insts)
                {
                    Inst copy = func.insts[id];
                    visit_slots(
                        func,
                        copy,
                        [&](std::uint32_t& slot, std::uint32_t) noexcept
                        {
                            if (slot < uses.size())
                            {
                                ++uses[slot];
                            }
                        }
                    );
                }
            }

            std::vector<ValueId> repl(func.values.size(), invalid_id);
            bool                 has_repl = false;

            auto record_repl = [&](ValueId from, ValueId to)
            {
                if (from >= repl.size())
                {
                    repl.resize(from + 1, invalid_id);
                }
                repl[from] = to;
                has_repl   = true;
                changed    = true;
            };

            auto is_zext32_val = [&](ValueId        v,
                                     ValueId&       inner,
                                     std::uint64_t& imm_out,
                                     bool&          is_imm) -> bool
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
                if (ins.op == Op::ZExt && func.value_type(ins.a) == Type::I32)
                {
                    inner  = ins.a;
                    is_imm = false;
                    return true;
                }
                if (ins.op == Op::IConst
                    && static_cast<std::uint64_t>(ins.imm) <= 0xFFFFFFFFull)
                {
                    imm_out = static_cast<std::uint64_t>(ins.imm);
                    is_imm  = true;
                    return true;
                }
                return false;
            };

            auto is_sext32_val = [&](ValueId       v,
                                     ValueId&      inner,
                                     std::int64_t& imm_out,
                                     bool&         is_imm) -> bool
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
                if (ins.op == Op::SExt && func.value_type(ins.a) == Type::I32)
                {
                    inner  = ins.a;
                    is_imm = false;
                    return true;
                }
                if (ins.op == Op::IConst
                    && ins.imm >= std::numeric_limits<std::int32_t>::min()
                    && ins.imm <= std::numeric_limits<std::int32_t>::max())
                {
                    imm_out = ins.imm;
                    is_imm  = true;
                    return true;
                }
                return false;
            };

            for (BlockId b = 0; b < func.blocks.size(); ++b)
            {
                std::vector<InstId> out;
                out.reserve(func.blocks[b].insts.size() + 8);

                auto emit = [&](Inst ins) -> ValueId
                {
                    auto const vid = static_cast<ValueId>(func.values.size());
                    auto const iid = static_cast<InstId>(func.insts.size());
                    ins.dst        = vid;
                    func.values.push_back(ValueInfo{ins.type, iid});
                    func.insts.push_back(ins);
                    out.push_back(iid);
                    return vid;
                };

                auto emit_iconst = [&](Type ty, std::int64_t imm) -> ValueId
                {
                    return emit(
                        Inst{
                            .op   = Op::IConst,
                            .type = ty,
                            .imm  = static_cast<std::int64_t>(
                                opt_mask(ty, static_cast<std::uint64_t>(imm))
                            ),
                        }
                    );
                };

                auto emit_fconst = [&](Type ty, std::int64_t bits) -> ValueId
                {
                    return emit(
                        Inst{
                            .op   = Op::FConst,
                            .type = ty,
                            .imm  = bits,
                        }
                    );
                };

                auto get_low32 = [&](ValueId v) -> ValueId
                {
                    if (v < func.values.size())
                    {
                        InstId const def = func.values[v].def;
                        if (def < func.insts.size())
                        {
                            Inst const& ins = func.insts[def];
                            if ((ins.op == Op::ZExt || ins.op == Op::SExt)
                                && func.value_type(ins.a) == Type::I32)
                            {
                                return ins.a;
                            }
                            if (ins.op == Op::IConst)
                            {
                                return emit_iconst(Type::I32, ins.imm);
                            }
                        }
                    }
                    return emit(
                        Inst{.op = Op::Trunc, .type = Type::I32, .a = v}
                    );
                };

                for (InstId id : func.blocks[b].insts)
                {
                    Inst const inst = func.insts[id];
                    if (inst.dst == invalid_id)
                    {
                        out.push_back(id);
                        continue;
                    }

                    // 1a. Trunc(I32, op_i64(a, b)) -> op_i32(low32(a),
                    // low32(b))
                    if (inst.op == Op::Trunc && inst.type == Type::I32
                        && inst.a < func.values.size())
                    {
                        InstId const adef = func.values[inst.a].def;
                        if (adef < func.insts.size())
                        {
                            Inst const ains = func.insts[adef];
                            bool const narrowable_op =
                                ains.type == Type::I64
                                && (ains.op == Op::Add || ains.op == Op::Sub
                                    || ains.op == Op::Mul || ains.op == Op::And
                                    || ains.op == Op::Or || ains.op == Op::Xor
                                    || ains.op == Op::Shl);
                            bool shl_ok = true;
                            if (ains.op == Op::Shl)
                            {
                                Inst const* sc = opt_const(func, ains.b);
                                shl_ok =
                                    (sc != nullptr && sc->imm >= 0
                                     && sc->imm < 32);
                            }
                            bool const cheap_to_narrow =
                                narrowable_op && shl_ok
                                && ((inst.a < uses.size() && uses[inst.a] == 1u)
                                    || ains.op != Op::Mul);
                            if (cheap_to_narrow)
                            {
                                ValueId const la = get_low32(ains.a);
                                ValueId const lb = get_low32(ains.b);
                                ValueId const nv = emit(
                                    Inst{
                                        .op   = ains.op,
                                        .type = Type::I32,
                                        .a    = la,
                                        .b    = lb,
                                    }
                                );
                                record_repl(inst.dst, nv);
                                continue;
                            }
                        }
                    }

                    // 1b. LShr/AShr on I64 of ZExt/SExt I32 with const < 32
                    if ((inst.op == Op::LShr || inst.op == Op::AShr)
                        && inst.type == Type::I64)
                    {
                        Inst const* sc = opt_const(func, inst.b);
                        if (sc != nullptr && sc->imm >= 0 && sc->imm < 32)
                        {
                            ValueId       inner{};
                            std::uint64_t uimm   = 0;
                            std::int64_t  simm   = 0;
                            bool          is_imm = false;
                            if (inst.op == Op::LShr
                                && is_zext32_val(inst.a, inner, uimm, is_imm)
                                && !is_imm)
                            {
                                ValueId const c32 =
                                    emit_iconst(Type::I32, sc->imm);
                                ValueId const sh = emit(
                                    Inst{
                                        .op   = Op::LShr,
                                        .type = Type::I32,
                                        .a    = inner,
                                        .b    = c32,
                                    }
                                );
                                ValueId const ext = emit(
                                    Inst{
                                        .op   = Op::ZExt,
                                        .type = Type::I64,
                                        .a    = sh,
                                    }
                                );
                                record_repl(inst.dst, ext);
                                continue;
                            }
                            if (inst.op == Op::AShr
                                && is_sext32_val(inst.a, inner, simm, is_imm)
                                && !is_imm)
                            {
                                ValueId const c32 =
                                    emit_iconst(Type::I32, sc->imm);
                                ValueId const sh = emit(
                                    Inst{
                                        .op   = Op::AShr,
                                        .type = Type::I32,
                                        .a    = inner,
                                        .b    = c32,
                                    }
                                );
                                ValueId const ext = emit(
                                    Inst{
                                        .op   = Op::SExt,
                                        .type = Type::I64,
                                        .a    = sh,
                                    }
                                );
                                record_repl(inst.dst, ext);
                                continue;
                            }
                        }
                    }

                    // 1c. UDiv/URem on I64 where both operands fit in u32 ->
                    //     32-bit UDiv/URem (3x-5x faster div r32 + enables
                    //     magic-multiply reduction!)
                    if ((inst.op == Op::UDiv || inst.op == Op::URem)
                        && inst.type == Type::I64)
                    {
                        ValueId       ia{}, ib{};
                        std::uint64_t ua = 0, ub = 0;
                        bool          ca = false, cb = false;
                        if (is_zext32_val(inst.a, ia, ua, ca)
                            && is_zext32_val(inst.b, ib, ub, cb)
                            && (!cb || ub != 0u))
                        {
                            ValueId const a32 =
                                ca ? emit_iconst(
                                         Type::I32,
                                         static_cast<std::int64_t>(ua)
                                     )
                                   : ia;
                            ValueId const b32 =
                                cb ? emit_iconst(
                                         Type::I32,
                                         static_cast<std::int64_t>(ub)
                                     )
                                   : ib;
                            ValueId const q32 = emit(
                                Inst{
                                    .op   = inst.op,
                                    .type = Type::I32,
                                    .a    = a32,
                                    .b    = b32,
                                }
                            );
                            ValueId const ext = emit(
                                Inst{
                                    .op   = Op::ZExt,
                                    .type = Type::I64,
                                    .a    = q32,
                                }
                            );
                            record_repl(inst.dst, ext);
                            continue;
                        }
                    }

                    // 1d. SDiv/SRem on I64 of SExt I32 with safe const divisor
                    if ((inst.op == Op::SDiv || inst.op == Op::SRem)
                        && inst.type == Type::I64)
                    {
                        ValueId      ia{}, ib{};
                        std::int64_t sa = 0, sb = 0;
                        bool         ca = false, cb = false;
                        if (is_sext32_val(inst.a, ia, sa, ca)
                            && is_sext32_val(inst.b, ib, sb, cb) && cb
                            && sb != 0 && sb != -1)
                        {
                            ValueId const a32 =
                                ca ? emit_iconst(Type::I32, sa) : ia;
                            ValueId const b32 = emit_iconst(Type::I32, sb);
                            ValueId const q32 = emit(
                                Inst{
                                    .op   = inst.op,
                                    .type = Type::I32,
                                    .a    = a32,
                                    .b    = b32,
                                }
                            );
                            ValueId const ext = emit(
                                Inst{
                                    .op   = Op::SExt,
                                    .type = Type::I64,
                                    .a    = q32,
                                }
                            );
                            record_repl(inst.dst, ext);
                            continue;
                        }
                    }

                    // 1e. ICmp on I64 of two sext32 or two zext32 -> ICmp I32
                    if (inst.op == Op::ICmp
                        && func.value_type(inst.a) == Type::I64)
                    {
                        ValueId      ia{}, ib{};
                        std::int64_t sa = 0, sb = 0;
                        bool         ca = false, cb = false;
                        if (is_sext32_val(inst.a, ia, sa, ca)
                            && is_sext32_val(inst.b, ib, sb, cb)
                            && (!ca || !cb))
                        {
                            ValueId const a32 =
                                ca ? emit_iconst(Type::I32, sa) : ia;
                            ValueId const b32 =
                                cb ? emit_iconst(Type::I32, sb) : ib;
                            ValueId const nc = emit(
                                Inst{
                                    .op   = Op::ICmp,
                                    .type = Type::I1,
                                    .cc   = inst.cc,
                                    .a    = a32,
                                    .b    = b32,
                                }
                            );
                            record_repl(inst.dst, nc);
                            continue;
                        }
                        std::uint64_t ua = 0, ub = 0;
                        if (is_zext32_val(inst.a, ia, ua, ca)
                            && is_zext32_val(inst.b, ib, ub, cb)
                            && (!ca || !cb))
                        {
                            auto cc = static_cast<ICmp>(inst.cc);
                            if (cc == ICmp::SLt)
                            {
                                cc = ICmp::ULt;
                            }
                            else if (cc == ICmp::SLe)
                            {
                                cc = ICmp::ULe;
                            }
                            else if (cc == ICmp::SGt)
                            {
                                cc = ICmp::UGt;
                            }
                            else if (cc == ICmp::SGe)
                            {
                                cc = ICmp::UGe;
                            }
                            ValueId const a32 =
                                ca ? emit_iconst(
                                         Type::I32,
                                         static_cast<std::int64_t>(ua)
                                     )
                                   : ia;
                            ValueId const b32 =
                                cb ? emit_iconst(
                                         Type::I32,
                                         static_cast<std::int64_t>(ub)
                                     )
                                   : ib;
                            ValueId const nc = emit(
                                Inst{
                                    .op   = Op::ICmp,
                                    .type = Type::I1,
                                    .cc   = static_cast<std::uint8_t>(cc),
                                    .a    = a32,
                                    .b    = b32,
                                }
                            );
                            record_repl(inst.dst, nc);
                            continue;
                        }
                    }

                    // 1f. And/Or/Xor(I64, zext32(a), u32_const | zext32(b))
                    //     -> ZExt(Op(I32, a, b))
                    if ((inst.op == Op::And || inst.op == Op::Or
                         || inst.op == Op::Xor)
                        && inst.type == Type::I64)
                    {
                        ValueId       ia{}, ib{};
                        std::uint64_t ua = 0, ub = 0;
                        bool          ca = false, cb = false;
                        if (is_zext32_val(inst.a, ia, ua, ca)
                            && is_zext32_val(inst.b, ib, ub, cb)
                            && (!ca || !cb))
                        {
                            ValueId const a32 =
                                ca ? emit_iconst(
                                         Type::I32,
                                         static_cast<std::int64_t>(ua)
                                     )
                                   : ia;
                            ValueId const b32 =
                                cb ? emit_iconst(
                                         Type::I32,
                                         static_cast<std::int64_t>(ub)
                                     )
                                   : ib;
                            ValueId const op32 = emit(
                                Inst{
                                    .op   = inst.op,
                                    .type = Type::I32,
                                    .a    = a32,
                                    .b    = b32,
                                }
                            );
                            ValueId const ext = emit(
                                Inst{
                                    .op   = Op::ZExt,
                                    .type = Type::I64,
                                    .a    = op32,
                                }
                            );
                            record_repl(inst.dst, ext);
                            continue;
                        }
                    }

                    // 1f2. Add(I64, zext32(And(I32, x, mask)), c) where
                    //      mask + c <= 0xFFFFFFFF -> ZExt(Add(I32, ..., c))
                    if (inst.op == Op::Add && inst.type == Type::I64)
                    {
                        ValueId       ia{};
                        std::uint64_t ua = 0;
                        bool          ca = false;
                        Inst const*   cb = opt_const(func, inst.b);
                        if (cb != nullptr
                            && static_cast<std::uint64_t>(cb->imm)
                                   <= 0xFFFFFFFFull
                            && is_zext32_val(inst.a, ia, ua, ca) && !ca
                            && ia < func.values.size())
                        {
                            InstId const def_ia = func.values[ia].def;
                            if (def_ia < func.insts.size()
                                && func.insts[def_ia].op == Op::And)
                            {
                                Inst const* msk =
                                    opt_const(func, func.insts[def_ia].b);
                                if (msk != nullptr)
                                {
                                    std::uint64_t const mv =
                                        static_cast<std::uint64_t>(msk->imm)
                                        & 0xFFFFFFFFull;
                                    std::uint64_t const cv =
                                        static_cast<std::uint64_t>(cb->imm);
                                    if (mv + cv <= 0xFFFFFFFFull)
                                    {
                                        ValueId const c32 =
                                            emit_iconst(Type::I32, cb->imm);
                                        ValueId const ad = emit(
                                            Inst{
                                                .op   = Op::Add,
                                                .type = Type::I32,
                                                .a    = ia,
                                                .b    = c32,
                                            }
                                        );
                                        ValueId const ext = emit(
                                            Inst{
                                                .op   = Op::ZExt,
                                                .type = Type::I64,
                                                .a    = ad,
                                            }
                                        );
                                        record_repl(inst.dst, ext);
                                        continue;
                                    }
                                }
                            }
                        }
                    }

                    // 1f3. And(I64, x, 0xFFFFFFFF) -> ZExt(I64, Trunc(I32, x))
                    if (inst.op == Op::And && inst.type == Type::I64)
                    {
                        Inst const* cb = opt_const(func, inst.b);
                        if (cb != nullptr
                            && static_cast<std::uint64_t>(cb->imm)
                                   == 0xFFFFFFFFull)
                        {
                            ValueId const t32 = emit(
                                Inst{
                                    .op   = Op::Trunc,
                                    .type = Type::I32,
                                    .a    = inst.a,
                                }
                            );
                            ValueId const ext = emit(
                                Inst{
                                    .op   = Op::ZExt,
                                    .type = Type::I64,
                                    .a    = t32,
                                }
                            );
                            record_repl(inst.dst, ext);
                            continue;
                        }
                    }

                    // 1g. SIToFP(sext32(a)) -> SIToFP(a)
                    if (inst.op == Op::SIToFP
                        && func.value_type(inst.a) == Type::I64)
                    {
                        ValueId      ia{};
                        std::int64_t sa = 0;
                        bool         ca = false;
                        if (is_sext32_val(inst.a, ia, sa, ca) && !ca)
                        {
                            ValueId const fp = emit(
                                Inst{
                                    .op   = Op::SIToFP,
                                    .type = inst.type,
                                    .a    = ia,
                                }
                            );
                            record_repl(inst.dst, fp);
                            continue;
                        }
                    }

                    // 2. Exact unsigned constant UDiv / URem strength reduction
                    if ((inst.op == Op::UDiv || inst.op == Op::URem)
                        && (inst.type == Type::I32 || inst.type == Type::I64))
                    {
                        if (Inst const* cb = opt_const(func, inst.b))
                        {
                            std::uint64_t const d = opt_mask(
                                inst.type,
                                static_cast<std::uint64_t>(cb->imm)
                            );
                            if (d >= 2u && (d & (d - 1u)) == 0u)
                            {
                                ValueId const res =
                                    (inst.op == Op::UDiv)
                                        ? emit(
                                              Inst{
                                                  .op   = Op::LShr,
                                                  .type = inst.type,
                                                  .a    = inst.a,
                                                  .b    = emit_iconst(
                                                      inst.type,
                                                      static_cast<std::int64_t>(
                                                          std::countr_zero(d)
                                                      )
                                                  ),
                                              }
                                          )
                                        : emit(
                                              Inst{
                                                  .op   = Op::And,
                                                  .type = inst.type,
                                                  .a    = inst.a,
                                                  .b    = emit_iconst(
                                                      inst.type,
                                                      static_cast<std::int64_t>(
                                                          d - 1u
                                                      )
                                                  ),
                                              }
                                          );
                                record_repl(inst.dst, res);
                                continue;
                            }
                            if (inst.type == Type::I32 && d >= 3u
                                && d <= 0xFFFFFFFFull)
                            {
                                // Prefer 64-bit `imul + shr` when an exact u32
                                // multiplier M < 2^32 exists without
                                // add-overflow:
                                //   q = (uint64_t(x) * M) >> p
                                // Uses 3-cycle `imul r64` on ANY register (no
                                // RAX/RDX bottleneck -> parallelizes across
                                // unrolled iterations!). Fallback to `UMulHi`
                                // otherwise.
                                std::uint64_t fast_m = 0;
                                std::uint32_t fast_p = 0;
                                for (std::uint32_t p = 32u; p <= 63u; ++p)
                                {
                                    std::uint64_t const pow2 = 1ull << p;
                                    std::uint64_t const q    = pow2 / d;
                                    std::uint64_t const r    = pow2 % d;
                                    if (r == 0u)
                                    {
                                        break;
                                    }
                                    std::uint64_t const m   = q + 1ull;
                                    std::uint64_t const err = d - r;
                                    if (m <= 0xFFFFFFFFull
                                        && static_cast<unsigned __int128>(err)
                                                   * 0xFFFFFFFFull
                                               < static_cast<unsigned __int128>(
                                                   pow2
                                               ))
                                    {
                                        fast_m = m;
                                        fast_p = p;
                                        break;
                                    }
                                }

                                ValueId const x64 = emit(
                                    Inst{
                                        .op   = Op::ZExt,
                                        .type = Type::I64,
                                        .a    = inst.a,
                                    }
                                );
                                ValueId q32 = invalid_id;
                                if (fast_m != 0u)
                                {
                                    ValueId const m64 = emit_iconst(
                                        Type::I64,
                                        static_cast<std::int64_t>(fast_m)
                                    );
                                    ValueId const prod = emit(
                                        Inst{
                                            .op   = Op::Mul,
                                            .type = Type::I64,
                                            .a    = x64,
                                            .b    = m64,
                                        }
                                    );
                                    ValueId const sh = emit(
                                        Inst{
                                            .op   = Op::LShr,
                                            .type = Type::I64,
                                            .a    = prod,
                                            .b    = emit_iconst(
                                                Type::I64,
                                                static_cast<std::int64_t>(
                                                    fast_p
                                                )
                                            ),
                                        }
                                    );
                                    q32 = emit(
                                        Inst{
                                            .op   = Op::Trunc,
                                            .type = Type::I32,
                                            .a    = sh,
                                        }
                                    );
                                }
                                else
                                {
                                    std::uint64_t const magic64 =
                                        ((~0ull) / d) + 1ull;
                                    ValueId const m64 = emit_iconst(
                                        Type::I64,
                                        static_cast<std::int64_t>(magic64)
                                    );
                                    ValueId const hi = emit(
                                        Inst{
                                            .op   = Op::UMulHi,
                                            .type = Type::I64,
                                            .a    = x64,
                                            .b    = m64,
                                        }
                                    );
                                    q32 = emit(
                                        Inst{
                                            .op   = Op::Trunc,
                                            .type = Type::I32,
                                            .a    = hi,
                                        }
                                    );
                                }
                                ValueId res = q32;
                                if (inst.op == Op::URem)
                                {
                                    ValueId const qd = emit(
                                        Inst{
                                            .op   = Op::Mul,
                                            .type = Type::I32,
                                            .a    = q32,
                                            .b    = emit_iconst(
                                                Type::I32,
                                                static_cast<std::int64_t>(d)
                                            ),
                                        }
                                    );
                                    res = emit(
                                        Inst{
                                            .op   = Op::Sub,
                                            .type = Type::I32,
                                            .a    = inst.a,
                                            .b    = qd,
                                        }
                                    );
                                }
                                record_repl(inst.dst, res);
                                continue;
                            }
                        }
                    }

                    // 3. Signed constant SDiv by power of 2 -> bias + AShr
                    if (inst.op == Op::SDiv
                        && (inst.type == Type::I32 || inst.type == Type::I64))
                    {
                        if (Inst const* cb = opt_const(func, inst.b))
                        {
                            std::int64_t const sd = opt_sext(
                                inst.type,
                                static_cast<std::uint64_t>(cb->imm)
                            );
                            std::uint64_t const ud =
                                static_cast<std::uint64_t>(sd);
                            std::uint32_t const bits =
                                type_size(inst.type) * 8u;
                            if (sd >= 2 && (ud & (ud - 1u)) == 0u)
                            {
                                auto const k = static_cast<std::uint32_t>(
                                    std::countr_zero(ud)
                                );
                                if (k < bits - 1u)
                                {
                                    ValueId bias = invalid_id;
                                    if (k == 1u)
                                    {
                                        bias = emit(
                                            Inst{
                                                .op   = Op::LShr,
                                                .type = inst.type,
                                                .a    = inst.a,
                                                .b    = emit_iconst(
                                                    inst.type,
                                                    static_cast<std::int64_t>(
                                                        bits - 1u
                                                    )
                                                ),
                                            }
                                        );
                                    }
                                    else
                                    {
                                        ValueId const sgn = emit(
                                            Inst{
                                                .op   = Op::AShr,
                                                .type = inst.type,
                                                .a    = inst.a,
                                                .b    = emit_iconst(
                                                    inst.type,
                                                    static_cast<std::int64_t>(
                                                        bits - 1u
                                                    )
                                                ),
                                            }
                                        );
                                        bias = emit(
                                            Inst{
                                                .op   = Op::LShr,
                                                .type = inst.type,
                                                .a    = sgn,
                                                .b    = emit_iconst(
                                                    inst.type,
                                                    static_cast<std::int64_t>(
                                                        bits - k
                                                    )
                                                ),
                                            }
                                        );
                                    }
                                    ValueId const adj = emit(
                                        Inst{
                                            .op   = Op::Add,
                                            .type = inst.type,
                                            .a    = inst.a,
                                            .b    = bias,
                                        }
                                    );
                                    ValueId const q = emit(
                                        Inst{
                                            .op   = Op::AShr,
                                            .type = inst.type,
                                            .a    = adj,
                                            .b    = emit_iconst(
                                                inst.type,
                                                static_cast<std::int64_t>(k)
                                            ),
                                        }
                                    );
                                    record_repl(inst.dst, q);
                                    continue;
                                }
                            }
                        }
                    }

                    // 4. Exact IEEE-754 FDiv(x, +/-2^k) -> FMul(x, +/-2^-k)
                    if (inst.op == Op::FDiv
                        && (inst.type == Type::F32 || inst.type == Type::F64))
                    {
                        if (Inst const* fb = opt_fconst(func, inst.b))
                        {
                            if (inst.type == Type::F32)
                            {
                                auto const bits =
                                    static_cast<std::uint32_t>(fb->imm);
                                std::uint32_t const exp = (bits >> 23) & 0xFFu;
                                if ((bits & 0x007FFFFFu) == 0u && exp >= 2u
                                    && exp <= 253u)
                                {
                                    std::uint32_t const rbits =
                                        (bits & 0x80000000u)
                                        | ((254u - exp) << 23);
                                    ValueId const rc = emit_fconst(
                                        Type::F32,
                                        static_cast<std::int64_t>(rbits)
                                    );
                                    ValueId const m = emit(
                                        Inst{
                                            .op   = Op::FMul,
                                            .type = Type::F32,
                                            .a    = inst.a,
                                            .b    = rc,
                                        }
                                    );
                                    record_repl(inst.dst, m);
                                    continue;
                                }
                            }
                            else
                            {
                                auto const bits =
                                    static_cast<std::uint64_t>(fb->imm);
                                std::uint64_t const exp =
                                    (bits >> 52) & 0x7FFull;
                                if ((bits & 0x000F'FFFF'FFFF'FFFFull) == 0ull
                                    && exp >= 2ull && exp <= 2045ull)
                                {
                                    std::uint64_t const rbits =
                                        (bits & 0x8000'0000'0000'0000ull)
                                        | ((2046ull - exp) << 52);
                                    ValueId const rc = emit_fconst(
                                        Type::F64,
                                        static_cast<std::int64_t>(rbits)
                                    );
                                    ValueId const m = emit(
                                        Inst{
                                            .op   = Op::FMul,
                                            .type = Type::F64,
                                            .a    = inst.a,
                                            .b    = rc,
                                        }
                                    );
                                    record_repl(inst.dst, m);
                                    continue;
                                }
                            }
                        }
                    }

                    // 5. Constant-operand reassociation & affine distribution
                    if ((inst.op == Op::Add || inst.op == Op::Sub
                         || inst.op == Op::Mul || inst.op == Op::And
                         || inst.op == Op::Or || inst.op == Op::Xor)
                        && (inst.type == Type::I32 || inst.type == Type::I64))
                    {
                        Inst const* cb = opt_const(func, inst.b);
                        if (cb != nullptr && inst.a < func.values.size())
                        {
                            InstId const adef = func.values[inst.a].def;
                            if (adef < func.insts.size())
                            {
                                Inst const  ains = func.insts[adef];
                                Inst const* ac   = opt_const(func, ains.b);
                                if (ac != nullptr && ains.type == inst.type)
                                {
                                    std::uint64_t const c1 =
                                        static_cast<std::uint64_t>(ac->imm);
                                    std::uint64_t const c2 =
                                        static_cast<std::uint64_t>(cb->imm);
                                    if (inst.op == Op::Add
                                        && (ains.op == Op::Add
                                            || ains.op == Op::Sub))
                                    {
                                        std::uint64_t const nc =
                                            (ains.op == Op::Add) ? (c1 + c2)
                                                                 : (c2 - c1);
                                        ValueId const res = emit(
                                            Inst{
                                                .op   = Op::Add,
                                                .type = inst.type,
                                                .a    = ains.a,
                                                .b    = emit_iconst(
                                                    inst.type,
                                                    static_cast<std::int64_t>(
                                                        nc
                                                    )
                                                ),
                                            }
                                        );
                                        record_repl(inst.dst, res);
                                        continue;
                                    }
                                    if (inst.op == Op::Sub
                                        && (ains.op == Op::Add
                                            || ains.op == Op::Sub))
                                    {
                                        std::uint64_t const nc =
                                            (ains.op == Op::Add)
                                                ? (c1 - c2)
                                                : (0u - c1 - c2);
                                        ValueId const res = emit(
                                            Inst{
                                                .op   = Op::Add,
                                                .type = inst.type,
                                                .a    = ains.a,
                                                .b    = emit_iconst(
                                                    inst.type,
                                                    static_cast<std::int64_t>(
                                                        nc
                                                    )
                                                ),
                                            }
                                        );
                                        record_repl(inst.dst, res);
                                        continue;
                                    }
                                    if (inst.op == Op::Mul
                                        && ains.op == Op::Mul)
                                    {
                                        ValueId const res = emit(
                                            Inst{
                                                .op   = Op::Mul,
                                                .type = inst.type,
                                                .a    = ains.a,
                                                .b    = emit_iconst(
                                                    inst.type,
                                                    static_cast<std::int64_t>(
                                                        c1 * c2
                                                    )
                                                ),
                                            }
                                        );
                                        record_repl(inst.dst, res);
                                        continue;
                                    }
                                    // Affine distribution: (x*a + c1) * c2
                                    // -> x*(a*c2) + c1*c2 (collapses unrolled
                                    // LCG steps into a single imul+add!).
                                    // Also triggers when `inst.a` has multiple
                                    // uses if `ains.a` is already `Mul(x, c0)`
                                    // so tree-height reduction breaks serial
                                    // LCG chains with zero extra multiplies:
                                    // ((x*c0)+c1)*c2 -> x*(c0*c2) + (c1*c2)!
                                    if (inst.op == Op::Mul
                                        && (ains.op == Op::Add
                                            || ains.op == Op::Sub))
                                    {
                                        bool const single_use =
                                            (inst.a < uses.size()
                                             && uses[inst.a] == 1u);
                                        ValueId       mul_base         = ains.a;
                                        std::uint64_t mul_c            = c2;
                                        bool          multi_use_affine = false;
                                        if (!single_use
                                            && ains.a < func.values.size())
                                        {
                                            InstId const mdef =
                                                func.values[ains.a].def;
                                            if (mdef < func.insts.size())
                                            {
                                                Inst const mins =
                                                    func.insts[mdef];
                                                if (mins.op == Op::Mul
                                                    && mins.type == inst.type)
                                                {
                                                    if (Inst const* mc =
                                                            opt_const(
                                                                func,
                                                                mins.b
                                                            ))
                                                    {
                                                        mul_base = mins.a;
                                                        mul_c =
                                                            static_cast<
                                                                std::uint64_t>(
                                                                mc->imm
                                                            )
                                                            * c2;
                                                        multi_use_affine = true;
                                                    }
                                                    else if (
                                                        Inst const* mc2 =
                                                            opt_const(
                                                                func,
                                                                mins.a
                                                            )
                                                    )
                                                    {
                                                        mul_base = mins.b;
                                                        mul_c =
                                                            static_cast<
                                                                std::uint64_t>(
                                                                mc2->imm
                                                            )
                                                            * c2;
                                                        multi_use_affine = true;
                                                    }
                                                }
                                            }
                                        }
                                        if (single_use || multi_use_affine)
                                        {
                                            ValueId const m = emit(
                                                Inst{
                                                    .op   = Op::Mul,
                                                    .type = inst.type,
                                                    .a    = mul_base,
                                                    .b    = emit_iconst(
                                                        inst.type,
                                                        static_cast<
                                                            std::int64_t>(mul_c)
                                                    ),
                                                }
                                            );
                                            std::uint64_t const k =
                                                (ains.op == Op::Add)
                                                    ? (c1 * c2)
                                                    : (0u - c1 * c2);
                                            ValueId const res = emit(
                                                Inst{
                                                    .op   = Op::Add,
                                                    .type = inst.type,
                                                    .a    = m,
                                                    .b    = emit_iconst(
                                                        inst.type,
                                                        static_cast<
                                                            std::int64_t>(k)
                                                    ),
                                                }
                                            );
                                            record_repl(inst.dst, res);
                                            continue;
                                        }
                                    }
                                    if (inst.op == ains.op
                                        && (inst.op == Op::And
                                            || inst.op == Op::Or
                                            || inst.op == Op::Xor))
                                    {
                                        std::uint64_t const nc =
                                            inst.op == Op::And  ? (c1 & c2)
                                            : inst.op == Op::Or ? (c1 | c2)
                                                                : (c1 ^ c2);
                                        ValueId const res = emit(
                                            Inst{
                                                .op   = inst.op,
                                                .type = inst.type,
                                                .a    = ains.a,
                                                .b    = emit_iconst(
                                                    inst.type,
                                                    static_cast<std::int64_t>(
                                                        nc
                                                    )
                                                ),
                                            }
                                        );
                                        record_repl(inst.dst, res);
                                        continue;
                                    }
                                }
                            }
                        }
                    }

                    // 6a. Nested Select fusion:
                    //     Select(c1, Select(c2, t, f), f) -> Select(And(c1,c2),
                    //     t, f) Select(c1, t, Select(c2, t, f)) ->
                    //     Select(Or(c1,c2), t, f)
                    if (inst.op == Op::Select)
                    {
                        if (inst.b < func.values.size())
                        {
                            InstId const bdef = func.values[inst.b].def;
                            if (bdef < func.insts.size())
                            {
                                Inst const bins = func.insts[bdef];
                                if (bins.op == Op::Select && bins.c == inst.c)
                                {
                                    ValueId const cc = emit(
                                        Inst{
                                            .op   = Op::And,
                                            .type = Type::I1,
                                            .a    = inst.a,
                                            .b    = bins.a,
                                        }
                                    );
                                    ValueId const sel = emit(
                                        Inst{
                                            .op   = Op::Select,
                                            .type = inst.type,
                                            .a    = cc,
                                            .b    = bins.b,
                                            .c    = inst.c,
                                        }
                                    );
                                    record_repl(inst.dst, sel);
                                    continue;
                                }
                            }
                        }
                        if (inst.c < func.values.size())
                        {
                            InstId const cdef = func.values[inst.c].def;
                            if (cdef < func.insts.size())
                            {
                                Inst const cins = func.insts[cdef];
                                if (cins.op == Op::Select && cins.b == inst.b)
                                {
                                    ValueId const cc = emit(
                                        Inst{
                                            .op   = Op::Or,
                                            .type = Type::I1,
                                            .a    = inst.a,
                                            .b    = cins.a,
                                        }
                                    );
                                    ValueId const sel = emit(
                                        Inst{
                                            .op   = Op::Select,
                                            .type = inst.type,
                                            .a    = cc,
                                            .b    = inst.b,
                                            .c    = cins.c,
                                        }
                                    );
                                    record_repl(inst.dst, sel);
                                    continue;
                                }
                            }
                        }
                        // 6b. Select(c, Add(x, 1), x) -> Add(x, ZExt(c))
                        if (is_int(inst.type) && inst.type != Type::I1)
                        {
                            auto match_inc = [&](ValueId cand,
                                                 ValueId base) -> bool
                            {
                                if (cand >= func.values.size())
                                {
                                    return false;
                                }
                                InstId const cd = func.values[cand].def;
                                if (cd >= func.insts.size())
                                {
                                    return false;
                                }
                                Inst const& ci = func.insts[cd];
                                if (ci.op != Op::Add)
                                {
                                    return false;
                                }
                                Inst const* k1 = opt_const(func, ci.b);
                                Inst const* k0 = opt_const(func, ci.a);
                                return (ci.a == base && k1 != nullptr
                                        && k1->imm == 1)
                                       || (ci.b == base && k0 != nullptr
                                           && k0->imm == 1);
                            };
                            if (match_inc(inst.b, inst.c))
                            {
                                ValueId const z = emit(
                                    Inst{
                                        .op   = Op::ZExt,
                                        .type = inst.type,
                                        .a    = inst.a,
                                    }
                                );
                                ValueId const ad = emit(
                                    Inst{
                                        .op   = Op::Add,
                                        .type = inst.type,
                                        .a    = inst.c,
                                        .b    = z,
                                    }
                                );
                                record_repl(inst.dst, ad);
                                continue;
                            }
                            if (match_inc(inst.c, inst.b))
                            {
                                ValueId const nc = emit(
                                    Inst{
                                        .op   = Op::Xor,
                                        .type = Type::I1,
                                        .a    = inst.a,
                                        .b    = emit_iconst(Type::I1, 1),
                                    }
                                );
                                ValueId const z = emit(
                                    Inst{
                                        .op   = Op::ZExt,
                                        .type = inst.type,
                                        .a    = nc,
                                    }
                                );
                                ValueId const ad = emit(
                                    Inst{
                                        .op   = Op::Add,
                                        .type = inst.type,
                                        .a    = inst.b,
                                        .b    = z,
                                    }
                                );
                                record_repl(inst.dst, ad);
                                continue;
                            }
                        }
                        // 6b2. Short-circuit Select -> ZExt(And/Or(I1, c1, c2))
                        //      and Select(c1, Add(x, ZExt(c2)), x) -> Add(x,
                        //      ZExt(And(c1, c2)))
                        if (is_int(inst.type) && inst.type != Type::I1)
                        {
                            auto peel_zext_i1 = [&](ValueId v) -> ValueId
                            {
                                if (v >= func.values.size())
                                {
                                    return invalid_id;
                                }
                                InstId const d = func.values[v].def;
                                if (d >= func.insts.size())
                                {
                                    return invalid_id;
                                }
                                Inst const& zi = func.insts[d];
                                if (zi.op == Op::ZExt
                                    && zi.a < func.values.size()
                                    && func.value_type(zi.a) == Type::I1)
                                {
                                    return zi.a;
                                }
                                return invalid_id;
                            };
                            auto match_add_zext_i1 =
                                [&](ValueId cand, ValueId base) -> ValueId
                            {
                                if (cand >= func.values.size())
                                {
                                    return invalid_id;
                                }
                                InstId const d = func.values[cand].def;
                                if (d >= func.insts.size())
                                {
                                    return invalid_id;
                                }
                                Inst const& ai = func.insts[d];
                                if (ai.op != Op::Add)
                                {
                                    return invalid_id;
                                }
                                if (ai.a == base)
                                {
                                    return peel_zext_i1(ai.b);
                                }
                                if (ai.b == base)
                                {
                                    return peel_zext_i1(ai.a);
                                }
                                return invalid_id;
                            };
                            if (ValueId const c2 =
                                    match_add_zext_i1(inst.b, inst.c);
                                c2 != invalid_id)
                            {
                                ValueId const an = emit(
                                    Inst{
                                        .op   = Op::And,
                                        .type = Type::I1,
                                        .a    = inst.a,
                                        .b    = c2,
                                    }
                                );
                                ValueId const z = emit(
                                    Inst{
                                        .op   = Op::ZExt,
                                        .type = inst.type,
                                        .a    = an,
                                    }
                                );
                                ValueId const ad = emit(
                                    Inst{
                                        .op   = Op::Add,
                                        .type = inst.type,
                                        .a    = inst.c,
                                        .b    = z,
                                    }
                                );
                                record_repl(inst.dst, ad);
                                continue;
                            }
                            if (ValueId const c2 =
                                    match_add_zext_i1(inst.c, inst.b);
                                c2 != invalid_id)
                            {
                                ValueId const nc = emit(
                                    Inst{
                                        .op   = Op::Xor,
                                        .type = Type::I1,
                                        .a    = inst.a,
                                        .b    = emit_iconst(Type::I1, 1),
                                    }
                                );
                                ValueId const an = emit(
                                    Inst{
                                        .op   = Op::And,
                                        .type = Type::I1,
                                        .a    = nc,
                                        .b    = c2,
                                    }
                                );
                                ValueId const z = emit(
                                    Inst{
                                        .op   = Op::ZExt,
                                        .type = inst.type,
                                        .a    = an,
                                    }
                                );
                                ValueId const ad = emit(
                                    Inst{
                                        .op   = Op::Add,
                                        .type = inst.type,
                                        .a    = inst.b,
                                        .b    = z,
                                    }
                                );
                                record_repl(inst.dst, ad);
                                continue;
                            }
                            Inst const*   cb   = opt_const(func, inst.b);
                            Inst const*   cc   = opt_const(func, inst.c);
                            ValueId const b_i1 = peel_zext_i1(inst.b);
                            ValueId const c_i1 = peel_zext_i1(inst.c);
                            if (b_i1 != invalid_id && cc != nullptr
                                && cc->imm == 0)
                            {
                                ValueId const an = emit(
                                    Inst{
                                        .op   = Op::And,
                                        .type = Type::I1,
                                        .a    = inst.a,
                                        .b    = b_i1,
                                    }
                                );
                                ValueId const z = emit(
                                    Inst{
                                        .op   = Op::ZExt,
                                        .type = inst.type,
                                        .a    = an,
                                    }
                                );
                                record_repl(inst.dst, z);
                                continue;
                            }
                            if (c_i1 != invalid_id && cb != nullptr
                                && cb->imm == 1)
                            {
                                ValueId const o = emit(
                                    Inst{
                                        .op   = Op::Or,
                                        .type = Type::I1,
                                        .a    = inst.a,
                                        .b    = c_i1,
                                    }
                                );
                                ValueId const z = emit(
                                    Inst{
                                        .op   = Op::ZExt,
                                        .type = inst.type,
                                        .a    = o,
                                    }
                                );
                                record_repl(inst.dst, z);
                                continue;
                            }
                        }
                    }

                    // 6b3. ICmp(Ne/Eq, ZExt(c_i1), 0) -> c_i1 / Xor(c_i1, 1)
                    if (inst.op == Op::ICmp && inst.a < func.values.size())
                    {
                        auto const  icc = static_cast<ICmp>(inst.cc);
                        Inst const* cb  = opt_const(func, inst.b);
                        if ((icc == ICmp::Ne || icc == ICmp::Eq)
                            && cb != nullptr && cb->imm == 0)
                        {
                            InstId const ad = func.values[inst.a].def;
                            if (ad < func.insts.size()
                                && func.insts[ad].op == Op::ZExt
                                && func.insts[ad].a < func.values.size()
                                && func.value_type(func.insts[ad].a)
                                       == Type::I1)
                            {
                                ValueId const c1 = func.insts[ad].a;
                                if (icc == ICmp::Ne)
                                {
                                    record_repl(inst.dst, c1);
                                }
                                else
                                {
                                    ValueId const inv = emit(
                                        Inst{
                                            .op   = Op::Xor,
                                            .type = Type::I1,
                                            .a    = c1,
                                            .b    = emit_iconst(Type::I1, 1),
                                        }
                                    );
                                    record_repl(inst.dst, inv);
                                }
                                continue;
                            }
                        }
                    }

                    // 6c. Range-check fusion:
                    //     And(ICmp(UGe/SGe, x, lo), ICmp(ULe/SLe, x, hi))
                    //     -> ICmp(ULe, Sub(x, lo), hi - lo)
                    if (inst.op == Op::And && inst.type == Type::I1
                        && inst.a < func.values.size()
                        && inst.b < func.values.size())
                    {
                        InstId const ad = func.values[inst.a].def;
                        InstId const bd = func.values[inst.b].def;
                        if (ad < func.insts.size() && bd < func.insts.size())
                        {
                            Inst const ai  = func.insts[ad];
                            Inst const bi  = func.insts[bd];
                            auto same_expr = [&](ValueId x, ValueId y) -> bool
                            {
                                if (x == y)
                                {
                                    return true;
                                }
                                if (x >= func.values.size()
                                    || y >= func.values.size())
                                {
                                    return false;
                                }
                                InstId const dx = func.values[x].def;
                                InstId const dy = func.values[y].def;
                                if (dx >= func.insts.size()
                                    || dy >= func.insts.size())
                                {
                                    return false;
                                }
                                Inst const& ix = func.insts[dx];
                                Inst const& iy = func.insts[dy];
                                if (ix.op != iy.op || ix.type != iy.type)
                                {
                                    return false;
                                }
                                if (ix.op == Op::Or || ix.op == Op::And
                                    || ix.op == Op::Xor)
                                {
                                    Inst const* cx = opt_const(func, ix.b);
                                    Inst const* cy = opt_const(func, iy.b);
                                    return ix.a == iy.a && cx != nullptr
                                           && cy != nullptr
                                           && cx->imm == cy->imm;
                                }
                                return false;
                            };
                            if (ai.op == Op::ICmp && bi.op == Op::ICmp
                                && same_expr(ai.a, bi.a))
                            {
                                Type const  xty = func.value_type(ai.a);
                                Inst const* ac  = opt_const(func, ai.b);
                                Inst const* bc  = opt_const(func, bi.b);
                                if (ac != nullptr && bc != nullptr
                                    && (xty == Type::I32 || xty == Type::I64))
                                {
                                    auto acc = static_cast<ICmp>(ai.cc);
                                    auto bcc = static_cast<ICmp>(bi.cc);
                                    bool is_u =
                                        (acc == ICmp::UGe && bcc == ICmp::ULe)
                                        || (acc == ICmp::ULe
                                            && bcc == ICmp::UGe);
                                    bool is_s =
                                        (acc == ICmp::SGe && bcc == ICmp::SLe)
                                        || (acc == ICmp::SLe
                                            && bcc == ICmp::SGe);
                                    if (is_u || is_s)
                                    {
                                        bool const a_is_lo =
                                            (acc == ICmp::UGe
                                             || acc == ICmp::SGe);
                                        std::int64_t const raw_lo =
                                            a_is_lo ? ac->imm : bc->imm;
                                        std::int64_t const raw_hi =
                                            a_is_lo ? bc->imm : ac->imm;
                                        bool          ok_range = false;
                                        std::uint64_t span     = 0;
                                        if (is_u)
                                        {
                                            std::uint64_t const ulo = opt_mask(
                                                xty,
                                                static_cast<std::uint64_t>(
                                                    raw_lo
                                                )
                                            );
                                            std::uint64_t const uhi = opt_mask(
                                                xty,
                                                static_cast<std::uint64_t>(
                                                    raw_hi
                                                )
                                            );
                                            if (ulo <= uhi)
                                            {
                                                span     = uhi - ulo;
                                                ok_range = true;
                                            }
                                        }
                                        else
                                        {
                                            std::int64_t const slo = opt_sext(
                                                xty,
                                                static_cast<std::uint64_t>(
                                                    raw_lo
                                                )
                                            );
                                            std::int64_t const shi = opt_sext(
                                                xty,
                                                static_cast<std::uint64_t>(
                                                    raw_hi
                                                )
                                            );
                                            if (slo <= shi)
                                            {
                                                span =
                                                    static_cast<std::uint64_t>(
                                                        shi
                                                    )
                                                    - static_cast<
                                                        std::uint64_t>(slo);
                                                ok_range = true;
                                            }
                                        }
                                        if (ok_range
                                            && span < opt_mask(xty, ~0ull))
                                        {
                                            ValueId const sub = emit(
                                                Inst{
                                                    .op   = Op::Sub,
                                                    .type = xty,
                                                    .a    = ai.a,
                                                    .b    = emit_iconst(
                                                        xty,
                                                        raw_lo
                                                    ),
                                                }
                                            );
                                            ValueId const cmp = emit(
                                                Inst{
                                                    .op   = Op::ICmp,
                                                    .type = Type::I1,
                                                    .cc   = static_cast<
                                                        std::uint8_t>(
                                                        ICmp::ULe
                                                    ),
                                                    .a = sub,
                                                    .b = emit_iconst(
                                                        xty,
                                                        static_cast<
                                                            std::int64_t>(span)
                                                    ),
                                                }
                                            );
                                            record_repl(inst.dst, cmp);
                                            continue;
                                        }
                                    }
                                }
                            }
                        }
                    }

                    out.push_back(id);
                }
                func.blocks[b].insts = std::move(out);
            }

            if (has_repl)
            {
                apply_replacements(func, repl);
            }
            return changed;
        }

        // ---- Loop-Invariant Commutative Reassociation -----------------------
        // Reassociates `(inv1 + var) + inv2` -> `(inv1 + inv2) + var` (and Xor)
        // using CFG RPO definition depths so LICM hoists `inv1 + inv2` out of
        // inner loops (e.g. `(r + x) + y` -> `(r + y) + x` in matrix loops!).
        inline bool reassociate_loop_invariants(Func& func)
        {
            CFG cfg;
            if (!cfg.build(func))
            {
                return false;
            }
            std::vector<std::uint32_t> def_rpo(func.values.size(), invalid_id);
            std::vector<std::uint32_t> uses(func.values.size(), 0u);
            for (BlockId b : cfg.rpo)
            {
                std::uint32_t const r = cfg.rpo_index[b];
                for (InstId id : func.blocks[b].insts)
                {
                    Inst const& ins = func.insts[id];
                    if (ins.dst < def_rpo.size())
                    {
                        def_rpo[ins.dst] = r;
                    }
                    Inst copy = ins;
                    visit_slots(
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
            auto rpo_of = [&](ValueId v) noexcept -> std::uint32_t
            {
                if (v < func.param_count)
                {
                    return 0u;
                }
                return (v < def_rpo.size()) ? def_rpo[v] : invalid_id;
            };

            std::vector<ValueId> repl(func.values.size(), invalid_id);
            bool                 changed  = false;
            bool                 has_repl = false;

            for (BlockId b : cfg.rpo)
            {
                std::vector<InstId> out;
                out.reserve(func.blocks[b].insts.size());
                auto emit = [&](Inst ins) -> ValueId
                {
                    auto const vid = static_cast<ValueId>(func.values.size());
                    auto const iid = static_cast<InstId>(func.insts.size());
                    ins.dst        = vid;
                    func.values.push_back(ValueInfo{ins.type, iid});
                    func.insts.push_back(ins);
                    out.push_back(iid);
                    return vid;
                };

                for (InstId id : func.blocks[b].insts)
                {
                    Inst const ins = func.insts[id];
                    if ((ins.op == Op::Add || ins.op == Op::Xor)
                        && (ins.type == Type::I32 || ins.type == Type::I64)
                        && ins.dst < repl.size() && ins.a < func.values.size()
                        && ins.b < func.values.size())
                    {
                        auto try_reassoc = [&](ValueId inner_v,
                                               ValueId outer_v) -> bool
                        {
                            if (inner_v >= uses.size() || uses[inner_v] != 1u)
                            {
                                return false;
                            }
                            InstId const id_in = func.values[inner_v].def;
                            if (id_in >= func.insts.size())
                            {
                                return false;
                            }
                            Inst const in_ins = func.insts[id_in];
                            if (in_ins.op != ins.op || in_ins.type != ins.type)
                            {
                                return false;
                            }
                            std::uint32_t const ra = rpo_of(in_ins.a);
                            std::uint32_t const rb = rpo_of(in_ins.b);
                            std::uint32_t const rc = rpo_of(outer_v);
                            if (ra == invalid_id || rb == invalid_id
                                || rc == invalid_id)
                            {
                                return false;
                            }
                            if (ra < rb && rc < rb)
                            {
                                ValueId const inv_sum = emit(
                                    Inst{
                                        .op   = ins.op,
                                        .type = ins.type,
                                        .a    = in_ins.a,
                                        .b    = outer_v,
                                    }
                                );
                                ValueId const res = emit(
                                    Inst{
                                        .op   = ins.op,
                                        .type = ins.type,
                                        .a    = inv_sum,
                                        .b    = in_ins.b,
                                    }
                                );
                                repl[ins.dst] = res;
                                has_repl      = true;
                                changed       = true;
                                return true;
                            }
                            if (rb < ra && rc < ra)
                            {
                                ValueId const inv_sum = emit(
                                    Inst{
                                        .op   = ins.op,
                                        .type = ins.type,
                                        .a    = in_ins.b,
                                        .b    = outer_v,
                                    }
                                );
                                ValueId const res = emit(
                                    Inst{
                                        .op   = ins.op,
                                        .type = ins.type,
                                        .a    = inv_sum,
                                        .b    = in_ins.a,
                                    }
                                );
                                repl[ins.dst] = res;
                                has_repl      = true;
                                changed       = true;
                                return true;
                            }
                            return false;
                        };
                        if (try_reassoc(ins.a, ins.b)
                            || try_reassoc(ins.b, ins.a))
                        {
                            continue;
                        }
                    }
                    out.push_back(id);
                }
                func.blocks[b].insts = std::move(out);
            }
            if (has_repl)
            {
                apply_replacements(func, repl);
            }
            return changed;
        }

        // ---- Sparse Conditional Constant Propagation (Wegman-Zadeck SCCP) ---
        // Propagates integer constants simultaneously across SSA def-use chains
        // and executable CFG edges, folding constant Phis, ICmps, Selects, and
        // pruning provably unreachable branches & blocks.
        inline bool sccp(Func& func)
        {
            auto const nb = static_cast<std::uint32_t>(func.blocks.size());
            auto const nv = static_cast<std::uint32_t>(func.values.size());
            if (nb == 0 || nv == 0)
            {
                return false;
            }

            enum class LatKind : std::uint8_t
            {
                Top,
                Const,
                Over
            };

            struct LatVal
            {
                LatKind      kind = LatKind::Top;
                std::int64_t val  = 0;
            };

            std::vector<LatVal>               lat(nv);
            std::vector<std::uint8_t>         blk_exec(nb, 0u);
            std::unordered_set<std::uint64_t> edge_exec;

            auto edge_key = [](BlockId u, BlockId v) noexcept -> std::uint64_t
            {
                return (static_cast<std::uint64_t>(u) << 32) | v;
            };

            // Build SSA use lists (ValueId -> list of (BlockId, InstId)).
            std::vector<std::vector<std::pair<BlockId, InstId>>> use_list(nv);
            for (BlockId b = 0; b < nb; ++b)
            {
                for (InstId id : func.blocks[b].insts)
                {
                    Inst copy = func.insts[id];
                    visit_slots(
                        func,
                        copy,
                        [&](std::uint32_t& s, std::uint32_t) noexcept
                        {
                            if (s < nv)
                            {
                                use_list[s].emplace_back(b, id);
                            }
                        }
                    );
                }
            }

            std::vector<std::pair<BlockId, BlockId>> cfg_wl;
            std::vector<ValueId>                     ssa_wl;

            auto mark_edge = [&](BlockId u, BlockId v)
            {
                if (v >= nb)
                {
                    return;
                }
                if (edge_exec.insert(edge_key(u, v)).second)
                {
                    cfg_wl.emplace_back(u, v);
                }
            };
            auto update_lat = [&](ValueId v, LatVal nv_lat)
            {
                if (v >= nv)
                {
                    return;
                }
                LatVal& cur = lat[v];
                if (cur.kind == LatKind::Over)
                {
                    return;
                }
                if (nv_lat.kind == LatKind::Top)
                {
                    return;
                }
                if (cur.kind == LatKind::Top)
                {
                    cur = nv_lat;
                    ssa_wl.push_back(v);
                }
                else if (nv_lat.kind == LatKind::Over || cur.val != nv_lat.val)
                {
                    cur.kind = LatKind::Over;
                    ssa_wl.push_back(v);
                }
            };

            auto eval_inst = [&](BlockId blk, InstId id)
            {
                Inst const& ins = func.insts[id];
                if (ins.op == Op::Br)
                {
                    mark_edge(blk, ins.a);
                    return;
                }
                if (ins.op == Op::CondBr)
                {
                    LatVal const c =
                        (ins.a < nv) ? lat[ins.a] : LatVal{LatKind::Over, 0};
                    if (c.kind == LatKind::Const)
                    {
                        mark_edge(blk, (c.val & 1) ? ins.b : ins.c);
                    }
                    else if (c.kind == LatKind::Over)
                    {
                        mark_edge(blk, ins.b);
                        mark_edge(blk, ins.c);
                    }
                    return;
                }
                if (ins.dst == invalid_id || ins.dst >= nv)
                {
                    return;
                }
                if (ins.op == Op::IConst)
                {
                    update_lat(ins.dst, LatVal{LatKind::Const, ins.imm});
                    return;
                }
                if (ins.op == Op::Phi)
                {
                    LatVal acc{LatKind::Top, 0};
                    for (std::uint32_t k = 0; k < ins.c; ++k)
                    {
                        ValueId const v = func.operands[ins.b + k * 2u];
                        BlockId const p = func.operands[ins.b + k * 2u + 1u];
                        if (!edge_exec.contains(edge_key(p, blk)))
                        {
                            continue;
                        }
                        LatVal const lv =
                            (v < nv) ? lat[v] : LatVal{LatKind::Over, 0};
                        if (lv.kind == LatKind::Top)
                        {
                            continue;
                        }
                        if (lv.kind == LatKind::Over)
                        {
                            acc.kind = LatKind::Over;
                            break;
                        }
                        if (acc.kind == LatKind::Top)
                        {
                            acc = lv;
                        }
                        else if (acc.val != lv.val)
                        {
                            acc.kind = LatKind::Over;
                            break;
                        }
                    }
                    update_lat(ins.dst, acc);
                    return;
                }
                if (!is_int(ins.type))
                {
                    update_lat(ins.dst, LatVal{LatKind::Over, 0});
                    return;
                }
                auto get_l = [&](ValueId v) noexcept -> LatVal
                {
                    return (v < nv) ? lat[v] : LatVal{LatKind::Over, 0};
                };
                switch (ins.op)
                {
                    case Op::Add:
                    case Op::Sub:
                    case Op::Mul:
                    case Op::And:
                    case Op::Or:
                    case Op::Xor:
                    case Op::Shl:
                    case Op::LShr:
                    case Op::AShr:
                    case Op::UDiv:
                    case Op::URem:
                    case Op::SDiv:
                    case Op::SRem:
                    {
                        LatVal const a = get_l(ins.a);
                        LatVal const b = get_l(ins.b);
                        if (a.kind == LatKind::Over || b.kind == LatKind::Over)
                        {
                            // Absorbing identities: x & 0 == 0, x * 0 == 0
                            if ((ins.op == Op::And || ins.op == Op::Mul)
                                && ((a.kind == LatKind::Const && a.val == 0)
                                    || (b.kind == LatKind::Const
                                        && b.val == 0)))
                            {
                                update_lat(ins.dst, LatVal{LatKind::Const, 0});
                            }
                            else
                            {
                                update_lat(ins.dst, LatVal{LatKind::Over, 0});
                            }
                            return;
                        }
                        if (a.kind != LatKind::Const
                            || b.kind != LatKind::Const)
                        {
                            return;
                        }
                        std::uint64_t const ua = opt_mask(
                            ins.type,
                            static_cast<std::uint64_t>(a.val)
                        );
                        std::uint64_t const ub = opt_mask(
                            ins.type,
                            static_cast<std::uint64_t>(b.val)
                        );
                        std::int64_t const  sa = opt_sext(ins.type, ua);
                        std::int64_t const  sb = opt_sext(ins.type, ub);
                        std::uint32_t const bw = type_size(ins.type) * 8u;
                        std::uint64_t       r  = 0;
                        switch (ins.op)
                        {
                            case Op::Add:
                                r = ua + ub;
                                break;
                            case Op::Sub:
                                r = ua - ub;
                                break;
                            case Op::Mul:
                                r = ua * ub;
                                break;
                            case Op::And:
                                r = ua & ub;
                                break;
                            case Op::Or:
                                r = ua | ub;
                                break;
                            case Op::Xor:
                                r = ua ^ ub;
                                break;
                            case Op::Shl:
                                r = ua << (ub & (bw - 1u));
                                break;
                            case Op::LShr:
                                r = ua >> (ub & (bw - 1u));
                                break;
                            case Op::AShr:
                                r = static_cast<std::uint64_t>(
                                    sa >> (ub & (bw - 1u))
                                );
                                break;
                            case Op::UDiv:
                                if (ub == 0)
                                {
                                    update_lat(ins.dst, {LatKind::Over, 0});
                                    return;
                                }
                                r = ua / ub;
                                break;
                            case Op::URem:
                                if (ub == 0)
                                {
                                    update_lat(ins.dst, {LatKind::Over, 0});
                                    return;
                                }
                                r = ua % ub;
                                break;
                            case Op::SDiv:
                                if (sb == 0
                                    || (sb == -1
                                        && sa
                                               == std::numeric_limits<
                                                   std::int64_t>::min()))
                                {
                                    update_lat(ins.dst, {LatKind::Over, 0});
                                    return;
                                }
                                r = static_cast<std::uint64_t>(sa / sb);
                                break;
                            case Op::SRem:
                                if (sb == 0
                                    || (sb == -1
                                        && sa
                                               == std::numeric_limits<
                                                   std::int64_t>::min()))
                                {
                                    update_lat(ins.dst, {LatKind::Over, 0});
                                    return;
                                }
                                r = static_cast<std::uint64_t>(sa % sb);
                                break;
                            default:
                                update_lat(ins.dst, {LatKind::Over, 0});
                                return;
                        }
                        update_lat(
                            ins.dst,
                            LatVal{
                                LatKind::Const,
                                static_cast<std::int64_t>(opt_mask(ins.type, r))
                            }
                        );
                        return;
                    }
                    case Op::ICmp:
                    {
                        LatVal const a = get_l(ins.a);
                        LatVal const b = get_l(ins.b);
                        if (a.kind == LatKind::Over || b.kind == LatKind::Over)
                        {
                            update_lat(ins.dst, {LatKind::Over, 0});
                            return;
                        }
                        if (a.kind != LatKind::Const
                            || b.kind != LatKind::Const)
                        {
                            return;
                        }
                        Type const          ot = func.value_type(ins.a);
                        std::uint64_t const ua =
                            opt_mask(ot, static_cast<std::uint64_t>(a.val));
                        std::uint64_t const ub =
                            opt_mask(ot, static_cast<std::uint64_t>(b.val));
                        std::int64_t const sa  = opt_sext(ot, ua);
                        std::int64_t const sb  = opt_sext(ot, ub);
                        bool               res = false;
                        switch (static_cast<ICmp>(ins.cc))
                        {
                            case ICmp::Eq:
                                res = (ua == ub);
                                break;
                            case ICmp::Ne:
                                res = (ua != ub);
                                break;
                            case ICmp::SLt:
                                res = (sa < sb);
                                break;
                            case ICmp::SLe:
                                res = (sa <= sb);
                                break;
                            case ICmp::SGt:
                                res = (sa > sb);
                                break;
                            case ICmp::SGe:
                                res = (sa >= sb);
                                break;
                            case ICmp::ULt:
                                res = (ua < ub);
                                break;
                            case ICmp::ULe:
                                res = (ua <= ub);
                                break;
                            case ICmp::UGt:
                                res = (ua > ub);
                                break;
                            case ICmp::UGe:
                                res = (ua >= ub);
                                break;
                            default:
                                break;
                        }
                        update_lat(
                            ins.dst,
                            LatVal{LatKind::Const, res ? 1 : 0}
                        );
                        return;
                    }
                    case Op::Select:
                    {
                        LatVal const c = get_l(ins.a);
                        if (c.kind == LatKind::Const)
                        {
                            update_lat(
                                ins.dst,
                                get_l((c.val & 1) ? ins.b : ins.c)
                            );
                        }
                        else if (c.kind == LatKind::Over)
                        {
                            LatVal const tv = get_l(ins.b);
                            LatVal const fv = get_l(ins.c);
                            if (tv.kind == LatKind::Const
                                && fv.kind == LatKind::Const
                                && tv.val == fv.val)
                            {
                                update_lat(ins.dst, tv);
                            }
                            else if (
                                tv.kind == LatKind::Over
                                || fv.kind == LatKind::Over
                                || (tv.kind == LatKind::Const
                                    && fv.kind == LatKind::Const)
                            )
                            {
                                update_lat(ins.dst, {LatKind::Over, 0});
                            }
                        }
                        return;
                    }
                    case Op::ZExt:
                    case Op::SExt:
                    case Op::Trunc:
                    {
                        LatVal const a = get_l(ins.a);
                        if (a.kind != LatKind::Const)
                        {
                            if (a.kind == LatKind::Over)
                            {
                                update_lat(ins.dst, {LatKind::Over, 0});
                            }
                            return;
                        }
                        Type const    st = func.value_type(ins.a);
                        std::uint64_t r  = 0;
                        if (ins.op == Op::ZExt)
                        {
                            r = opt_mask(st, static_cast<std::uint64_t>(a.val));
                        }
                        else if (ins.op == Op::SExt)
                        {
                            r = static_cast<std::uint64_t>(
                                opt_sext(st, static_cast<std::uint64_t>(a.val))
                            );
                        }
                        else
                        {
                            r = opt_mask(
                                ins.type,
                                static_cast<std::uint64_t>(a.val)
                            );
                        }
                        update_lat(
                            ins.dst,
                            LatVal{
                                LatKind::Const,
                                static_cast<std::int64_t>(opt_mask(ins.type, r))
                            }
                        );
                        return;
                    }
                    default:
                        update_lat(ins.dst, LatVal{LatKind::Over, 0});
                        return;
                }
            };

            // Seed parameters as Overdefined and entry block 0 as executable.
            for (std::uint32_t i = 0; i < func.param_count && i < nv; ++i)
            {
                lat[i].kind = LatKind::Over;
            }
            blk_exec[0] = 1u;
            for (InstId id : func.blocks[0].insts)
            {
                eval_inst(0u, id);
            }

            while (!cfg_wl.empty() || !ssa_wl.empty())
            {
                while (!cfg_wl.empty())
                {
                    auto [u, v] = cfg_wl.back();
                    cfg_wl.pop_back();
                    bool const first = (blk_exec[v] == 0u);
                    blk_exec[v]      = 1u;
                    for (InstId id : func.blocks[v].insts)
                    {
                        if (!first && func.insts[id].op != Op::Phi)
                        {
                            break;
                        }
                        eval_inst(v, id);
                    }
                }
                while (!ssa_wl.empty())
                {
                    ValueId const v = ssa_wl.back();
                    ssa_wl.pop_back();
                    for (auto [ub, uid] : use_list[v])
                    {
                        if (blk_exec[ub])
                        {
                            eval_inst(ub, uid);
                        }
                    }
                }
            }

            // Apply discovered constants and constant-branch folds!
            bool changed = false;
            for (BlockId b = 0; b < nb; ++b)
            {
                if (!blk_exec[b])
                {
                    continue;
                }
                auto& ids = func.blocks[b].insts;
                bool folded_phi = false;
                for (InstId id : ids)
                {
                    Inst& ins = func.insts[id];
                    if (ins.op == Op::CondBr && ins.a < nv
                        && lat[ins.a].kind == LatKind::Const)
                    {
                        BlockId const taken =
                            (lat[ins.a].val & 1) ? ins.b : ins.c;
                        BlockId const dropped =
                            (taken == ins.b) ? ins.c : ins.b;
                        if (dropped != taken)
                        {
                            opt_drop_phi_edge(func, dropped, b);
                        }
                        ins.op  = Op::Br;
                        ins.a   = taken;
                        ins.b   = 0;
                        ins.c   = 0;
                        changed = true;
                        continue;
                    }
                    if (ins.dst != invalid_id && ins.dst < nv
                        && lat[ins.dst].kind == LatKind::Const
                        && ins.op != Op::IConst && ins.op != Op::Param
                        && (op_flags(ins.op) & opf_side) == 0
                        && is_int(ins.type))
                    {
                        folded_phi |= ins.op == Op::Phi;
                        ins.op  = Op::IConst;
                        ins.a   = 0;
                        ins.b   = 0;
                        ins.c   = 0;
                        ins.imm = lat[ins.dst].val;
                        changed = true;
                    }
                }
                if (folded_phi)
                {
                    // Edge propagation and jump threading expect a phi prefix.
                    std::stable_partition(ids.begin(), ids.end(), [&](InstId id)
                    {
                        return func.insts[id].op == Op::Phi;
                    });
                }
            }
            return changed;
        }

        // ---- Jump Threading on Phi-conditioned branches ---------------------
        // Eliminates short-circuit join blocks such as `while (j > 0 && a[j-1]
        // > key)` where `J` contains `[c = Phi(I1, ...), CondBr(c, T, F)]`:
        //   - Constant incoming edges thread directly to T or F.
        //   - Unconditional `Br(J)` predecessors directly execute `CondBr(val,
        //   T, F)`.
        // This exposes Rhs->Body dominance so GVN eliminates duplicate loads!
        inline bool thread_phi_branches(Func& func)
        {
            auto const nb = static_cast<std::uint32_t>(func.blocks.size());
            if (nb < 3)
            {
                return false;
            }

            auto block_has_edge_to = [&](BlockId from, BlockId to) -> bool
            {
                if (from >= nb || func.blocks[from].insts.empty())
                {
                    return false;
                }
                Inst const& t = func.insts[func.blocks[from].insts.back()];
                if (t.op == Op::Br)
                {
                    return t.a == to;
                }
                if (t.op == Op::CondBr)
                {
                    return t.b == to || t.c == to;
                }
                return false;
            };
            auto block_has_phis = [&](BlockId b) -> bool
            {
                return b < nb && !func.blocks[b].insts.empty()
                       && func.insts[func.blocks[b].insts.front()].op
                              == Op::Phi;
            };
            auto append_phi_edge_from =
                [&](BlockId target, BlockId old_pred, BlockId new_pred)
            {
                for (InstId pid : func.blocks[target].insts)
                {
                    Inst& phi = func.insts[pid];
                    if (phi.op != Op::Phi)
                    {
                        break;
                    }
                    ValueId val = invalid_id;
                    for (std::uint32_t k = 0; k < phi.c; ++k)
                    {
                        if (func.operands[phi.b + k * 2u + 1u] == old_pred)
                        {
                            val = func.operands[phi.b + k * 2u];
                            break;
                        }
                    }
                    if (val == invalid_id)
                    {
                        continue;
                    }
                    auto const nbase =
                        static_cast<std::uint32_t>(func.operands.size());
                    for (std::uint32_t k = 0; k < phi.c; ++k)
                    {
                        func.operands.push_back(func.operands[phi.b + k * 2u]);
                        func.operands.push_back(
                            func.operands[phi.b + k * 2u + 1u]
                        );
                    }
                    func.operands.push_back(val);
                    func.operands.push_back(new_pred);
                    phi.b = nbase;
                    ++phi.c;
                }
            };

            bool any_changed = false;
            for (int iter = 0; iter < 8; ++iter)
            {
                bool changed = false;
                // Count value uses to verify the Phi condition is only used in
                // J.
                std::vector<std::uint32_t> uses(func.values.size(), 0u);
                for (BlockId b = 0; b < nb; ++b)
                {
                    for (InstId id : func.blocks[b].insts)
                    {
                        Inst copy = func.insts[id];
                        visit_slots(
                            func,
                            copy,
                            [&](std::uint32_t& slot, std::uint32_t) noexcept
                            {
                                if (slot < uses.size())
                                {
                                    ++uses[slot];
                                }
                            }
                        );
                    }
                }

                for (BlockId J = 1; J < nb; ++J)
                {
                    auto const& ji = func.blocks[J].insts;
                    if (ji.size() != 2u && ji.size() != 3u)
                    {
                        continue;
                    }
                    Inst const& phi  = func.insts[ji[0]];
                    Inst const& term = func.insts[ji.back()];
                    if (phi.op != Op::Phi || term.op != Op::CondBr)
                    {
                        continue;
                    }
                    if (phi.dst >= uses.size() || uses[phi.dst] != 1u)
                    {
                        continue;
                    }

                    bool is_int_cmp = false;
                    bool invert_cmp = false;
                    if (ji.size() == 2u)
                    {
                        if (term.a != phi.dst)
                        {
                            continue;
                        }
                    }
                    else
                    {
                        Inst const& cmp = func.insts[ji[1]];
                        if (cmp.op != Op::ICmp || term.a != cmp.dst
                            || cmp.dst >= uses.size() || uses[cmp.dst] != 1u)
                        {
                            continue;
                        }
                        auto const cc = static_cast<ICmp>(cmp.cc);
                        if (cc != ICmp::Ne && cc != ICmp::Eq)
                        {
                            continue;
                        }
                        Inst const* cz = nullptr;
                        if (cmp.a == phi.dst)
                        {
                            cz = opt_const(func, cmp.b);
                        }
                        else if (cmp.b == phi.dst)
                        {
                            cz = opt_const(func, cmp.a);
                        }
                        if (cz == nullptr || cz->imm != 0)
                        {
                            continue;
                        }
                        is_int_cmp = true;
                        invert_cmp = (cc == ICmp::Eq);
                    }

                    BlockId const T = invert_cmp ? term.c : term.b;
                    BlockId const F = invert_cmp ? term.b : term.c;
                    if (T == J || F == J || T == F || T >= nb || F >= nb)
                    {
                        continue;
                    }
                    if (phi.c < 2u)
                    {
                        continue;
                    }

                    // Verify every predecessor of J is in phi and threadable.
                    bool const t_phis = block_has_phis(T);
                    bool const f_phis = block_has_phis(F);

                    struct ThreadPlan
                    {
                        BlockId pred       = invalid_id;
                        ValueId cond_val   = invalid_id;
                        bool    is_const   = false;
                        bool    const_true = false;
                        bool    is_br      = false;
                        bool    need_ne0   = false;
                    };

                    std::vector<ThreadPlan> plans;
                    plans.reserve(phi.c);
                    bool all_ok = true;

                    for (std::uint32_t k = 0; k < phi.c; ++k)
                    {
                        ValueId const v = func.operands[phi.b + k * 2u];
                        BlockId const P = func.operands[phi.b + k * 2u + 1u];
                        if (P >= nb || P == J || func.blocks[P].insts.empty())
                        {
                            all_ok = false;
                            break;
                        }
                        Inst const& pt =
                            func.insts[func.blocks[P].insts.back()];
                        Inst const* cv = opt_const(func, v);
                        if (pt.op == Op::Br && pt.a == J)
                        {
                            if (cv != nullptr)
                            {
                                bool const    ct  = is_int_cmp
                                                        ? (cv->imm != 0)
                                                        : ((cv->imm & 1) != 0);
                                BlockId const dst = ct ? T : F;
                                if ((ct ? t_phis : f_phis)
                                    && block_has_edge_to(P, dst))
                                {
                                    all_ok = false;
                                    break;
                                }
                                plans.push_back({P, v, true, ct, true, false});
                            }
                            else
                            {
                                if ((t_phis && block_has_edge_to(P, T))
                                    || (f_phis && block_has_edge_to(P, F)))
                                {
                                    all_ok = false;
                                    break;
                                }
                                ValueId cond_v  = v;
                                bool    need_ne = false;
                                if (is_int_cmp)
                                {
                                    // Peel ZExt(I1 -> I32/I64) so Rhs directly
                                    // branches on the ICmp without setcc+test!
                                    InstId const vd = (v < func.values.size())
                                                          ? func.values[v].def
                                                          : invalid_id;
                                    if (vd < func.insts.size()
                                        && func.insts[vd].op == Op::ZExt
                                        && func.insts[vd].a < func.values.size()
                                        && func.value_type(func.insts[vd].a)
                                               == Type::I1)
                                    {
                                        cond_v = func.insts[vd].a;
                                    }
                                    else
                                    {
                                        need_ne = true;
                                    }
                                }
                                plans.push_back(
                                    {P, cond_v, false, false, true, need_ne}
                                );
                            }
                        }
                        else if (
                            pt.op == Op::CondBr && ((pt.b == J) != (pt.c == J))
                            && cv != nullptr
                        )
                        {
                            bool const ct = is_int_cmp ? (cv->imm != 0)
                                                       : ((cv->imm & 1) != 0);
                            BlockId const dst = ct ? T : F;
                            if ((ct ? t_phis : f_phis)
                                && block_has_edge_to(P, dst))
                            {
                                all_ok = false;
                                break;
                            }
                            plans.push_back({P, v, true, ct, false, false});
                        }
                        else
                        {
                            all_ok = false;
                            break;
                        }
                    }
                    if (!all_ok)
                    {
                        continue;
                    }

                    // Also ensure no other block jumps to J besides the phi
                    // preds.
                    for (BlockId b = 0; b < nb; ++b)
                    {
                        if (b == J || !block_has_edge_to(b, J))
                        {
                            continue;
                        }
                        bool found = false;
                        for (auto const& pl : plans)
                        {
                            if (pl.pred == b)
                            {
                                found = true;
                                break;
                            }
                        }
                        if (!found)
                        {
                            all_ok = false;
                            break;
                        }
                    }
                    if (!all_ok)
                    {
                        continue;
                    }

                    // Execute threading!
                    for (auto const& pl : plans)
                    {
                        if (pl.is_br && !pl.is_const && pl.need_ne0)
                        {
                            Type const vty = func.value_type(pl.cond_val);
                            auto const zv =
                                static_cast<ValueId>(func.values.size());
                            auto const zi =
                                static_cast<InstId>(func.insts.size());
                            func.values.push_back(ValueInfo{vty, zi});
                            func.insts.push_back(
                                Inst{
                                    .op   = Op::IConst,
                                    .type = vty,
                                    .dst  = zv,
                                    .imm  = 0
                                }
                            );
                            auto const cv =
                                static_cast<ValueId>(func.values.size());
                            auto const ci =
                                static_cast<InstId>(func.insts.size());
                            func.values.push_back(ValueInfo{Type::I1, ci});
                            func.insts.push_back(
                                Inst{
                                    .op   = Op::ICmp,
                                    .type = Type::I1,
                                    .cc   = static_cast<std::uint8_t>(ICmp::Ne),
                                    .dst  = cv,
                                    .a    = pl.cond_val,
                                    .b    = zv,
                                }
                            );
                            auto&        pinsts  = func.blocks[pl.pred].insts;
                            InstId const term_id = pinsts.back();
                            pinsts.pop_back();
                            pinsts.push_back(zi);
                            pinsts.push_back(ci);
                            pinsts.push_back(term_id);
                            Inst& pt = func.insts[term_id];
                            pt.op    = Op::CondBr;
                            pt.a     = cv;
                            pt.b     = T;
                            pt.c     = F;
                            if (t_phis)
                            {
                                append_phi_edge_from(T, J, pl.pred);
                            }
                            if (f_phis)
                            {
                                append_phi_edge_from(F, J, pl.pred);
                            }
                            continue;
                        }
                        Inst& pt =
                            func.insts[func.blocks[pl.pred].insts.back()];
                        if (pl.is_br)
                        {
                            if (pl.is_const)
                            {
                                BlockId const dst = pl.const_true ? T : F;
                                pt.a              = dst;
                                if (pl.const_true ? t_phis : f_phis)
                                {
                                    append_phi_edge_from(dst, J, pl.pred);
                                }
                            }
                            else
                            {
                                pt.op = Op::CondBr;
                                pt.a  = pl.cond_val;
                                pt.b  = T;
                                pt.c  = F;
                                if (t_phis)
                                {
                                    append_phi_edge_from(T, J, pl.pred);
                                }
                                if (f_phis)
                                {
                                    append_phi_edge_from(F, J, pl.pred);
                                }
                            }
                        }
                        else
                        {
                            BlockId const dst = pl.const_true ? T : F;
                            if (pt.b == J)
                            {
                                pt.b = dst;
                            }
                            if (pt.c == J)
                            {
                                pt.c = dst;
                            }
                            if (pl.const_true ? t_phis : f_phis)
                            {
                                append_phi_edge_from(dst, J, pl.pred);
                            }
                        }
                    }
                    opt_drop_phi_edge(func, T, J);
                    opt_drop_phi_edge(func, F, J);
                    func.blocks[J].insts.clear();
                    changed     = true;
                    any_changed = true;
                    break;
                }
                if (!changed)
                {
                    break;
                }
            }
            return any_changed;
        }

        // ---- If-Conversion (Diamond & Triangle CondBr -> Op::Select) --------
        inline bool if_convert(Func& func)
        {
            auto const nb = static_cast<std::uint32_t>(func.blocks.size());
            if (nb < 3)
            {
                return false;
            }
            std::vector<std::uint32_t> pred_count(nb, 0u);
            for (BlockId b = 0; b < nb; ++b)
            {
                if (func.blocks[b].insts.empty())
                {
                    continue;
                }
                Inst const& t = func.insts[func.blocks[b].insts.back()];
                if (t.op == Op::Br && t.a < nb)
                {
                    ++pred_count[t.a];
                }
                else if (t.op == Op::CondBr)
                {
                    if (t.b < nb)
                    {
                        ++pred_count[t.b];
                    }
                    if (t.c < nb && t.c != t.b)
                    {
                        ++pred_count[t.c];
                    }
                }
            }

            auto is_safe_speculative = [](Op op) noexcept -> bool
            {
                switch (op)
                {
                    case Op::IConst:
                    case Op::FConst:
                    case Op::Add:
                    case Op::Sub:
                    case Op::Mul:
                    case Op::And:
                    case Op::Or:
                    case Op::Xor:
                    case Op::Shl:
                    case Op::LShr:
                    case Op::AShr:
                    case Op::FAdd:
                    case Op::FSub:
                    case Op::FMul:
                    case Op::FNeg:
                    case Op::ICmp:
                    case Op::FCmp:
                    case Op::Select:
                    case Op::ZExt:
                    case Op::SExt:
                    case Op::Trunc:
                    case Op::Bitcast:
                        return true;
                    default:
                        return false;
                }
            };

            // Check that no instruction inside `arm` has uses outside `{arm}`
            // other than Phi nodes in `merge`.
            auto arm_escapes_only_to_merge_phi = [&](BlockId arm,
                                                     BlockId merge) -> bool
            {
                std::vector<std::uint8_t> def_in_arm(func.values.size(), 0u);
                bool                      any = false;
                for (InstId id : func.blocks[arm].insts)
                {
                    ValueId const d = func.insts[id].dst;
                    if (d < def_in_arm.size())
                    {
                        def_in_arm[d] = 1u;
                        any           = true;
                    }
                }
                if (!any)
                {
                    return true;
                }
                for (BlockId b = 0; b < nb; ++b)
                {
                    if (b == arm)
                    {
                        continue;
                    }
                    for (InstId id : func.blocks[b].insts)
                    {
                        Inst const& ins = func.insts[id];
                        if (b == merge && ins.op == Op::Phi)
                        {
                            continue;
                        }
                        bool bad  = false;
                        Inst copy = ins;
                        visit_slots(
                            func,
                            copy,
                            [&](std::uint32_t& slot, std::uint32_t) noexcept
                            {
                                if (slot < def_in_arm.size()
                                    && def_in_arm[slot])
                                {
                                    bad = true;
                                }
                            }
                        );
                        if (bad)
                        {
                            return false;
                        }
                    }
                }
                return true;
            };

            auto check_arm =
                [&](BlockId arm, BlockId merge, std::size_t max_insts) -> bool
            {
                if (arm >= nb || pred_count[arm] != 1u)
                {
                    return false;
                }
                auto const& ai = func.blocks[arm].insts;
                if (ai.empty() || ai.size() - 1u > max_insts)
                {
                    return false;
                }
                Inst const& term = func.insts[ai.back()];
                if (term.op != Op::Br || term.a != merge)
                {
                    return false;
                }
                for (std::size_t i = 0; i + 1 < ai.size(); ++i)
                {
                    if (!is_safe_speculative(func.insts[ai[i]].op))
                    {
                        return false;
                    }
                }
                return arm_escapes_only_to_merge_phi(arm, merge);
            };

            bool changed = false;
            for (BlockId b = 0; b < nb; ++b)
            {
                auto const& bi = func.blocks[b].insts;
                if (bi.empty())
                {
                    continue;
                }
                InstId const tid  = bi.back();
                Inst const   term = func.insts[tid];
                if (term.op != Op::CondBr || term.b == term.c)
                {
                    continue;
                }
                BlockId const t_blk = term.b;
                BlockId const f_blk = term.c;
                if (t_blk == b || f_blk == b)
                {
                    continue;
                }

                // Case 1: Diamond (t_blk -> M, f_blk -> M)
                if (t_blk < nb && f_blk < nb
                    && !func.blocks[t_blk].insts.empty()
                    && !func.blocks[f_blk].insts.empty())
                {
                    Inst const& tt =
                        func.insts[func.blocks[t_blk].insts.back()];
                    Inst const& ft =
                        func.insts[func.blocks[f_blk].insts.back()];
                    if (tt.op == Op::Br && ft.op == Op::Br && tt.a == ft.a
                        && tt.a != b && tt.a != t_blk && tt.a != f_blk)
                    {
                        BlockId const M = tt.a;
                        if (check_arm(t_blk, M, 8u) && check_arm(f_blk, M, 8u))
                        {
                            // Hoist both arms into `b` before its terminator.
                            func.blocks[b].insts.pop_back();
                            for (std::size_t i = 0;
                                 i + 1 < func.blocks[t_blk].insts.size();
                                 ++i)
                            {
                                func.blocks[b].insts.push_back(
                                    func.blocks[t_blk].insts[i]
                                );
                            }
                            for (std::size_t i = 0;
                                 i + 1 < func.blocks[f_blk].insts.size();
                                 ++i)
                            {
                                func.blocks[b].insts.push_back(
                                    func.blocks[f_blk].insts[i]
                                );
                            }
                            // Replace Phi edges (t_blk, f_blk) in M with Select
                            for (InstId pid : func.blocks[M].insts)
                            {
                                Inst& phi = func.insts[pid];
                                if (phi.op != Op::Phi)
                                {
                                    break;
                                }
                                ValueId tv = invalid_id, fv = invalid_id;
                                for (std::uint32_t k = 0; k < phi.c; ++k)
                                {
                                    BlockId const p =
                                        func.operands[phi.b + k * 2 + 1];
                                    if (p == t_blk)
                                    {
                                        tv = func.operands[phi.b + k * 2];
                                    }
                                    else if (p == f_blk)
                                    {
                                        fv = func.operands[phi.b + k * 2];
                                    }
                                }
                                if (tv == invalid_id || fv == invalid_id)
                                {
                                    continue;
                                }
                                auto const sel_v =
                                    static_cast<ValueId>(func.values.size());
                                auto const sel_i =
                                    static_cast<InstId>(func.insts.size());
                                Inst sel{};
                                sel.op   = Op::Select;
                                sel.type = phi.type;
                                sel.dst  = sel_v;
                                sel.a    = term.a;
                                sel.b    = tv;
                                sel.c    = fv;
                                func.values.push_back(
                                    ValueInfo{phi.type, sel_i}
                                );

                                // Rewrite Phi incoming list: drop f_blk, update
                                // t_blk -> (sel_v, b).
                                std::uint32_t kept = 0;
                                for (std::uint32_t k = 0; k < phi.c; ++k)
                                {
                                    ValueId const pv =
                                        func.operands[phi.b + k * 2];
                                    BlockId const pb =
                                        func.operands[phi.b + k * 2 + 1];
                                    if (pb == f_blk)
                                    {
                                        continue;
                                    }
                                    if (pb == t_blk)
                                    {
                                        func.operands[phi.b + kept * 2] = sel_v;
                                        func.operands[phi.b + kept * 2 + 1] = b;
                                    }
                                    else
                                    {
                                        func.operands[phi.b + kept * 2] = pv;
                                        func.operands[phi.b + kept * 2 + 1] =
                                            pb;
                                    }
                                    ++kept;
                                }
                                phi.c = kept;
                                // Appending Select can invalidate the reference to the Phi.
                                func.insts.push_back(sel);
                                func.blocks[b].insts.push_back(sel_i);
                            }
                            func.insts[tid].op = Op::Br;
                            func.insts[tid].a  = M;
                            func.insts[tid].b  = 0;
                            func.insts[tid].c  = 0;
                            func.blocks[b].insts.push_back(tid);
                            func.blocks[t_blk].insts.clear();
                            func.blocks[f_blk].insts.clear();
                            changed = true;
                            break;
                        }
                    }
                }

                // Case 2: Triangle (t_blk -> f_blk  OR  f_blk -> t_blk)
                bool const t_is_arm = check_arm(t_blk, f_blk, 6u);
                bool const f_is_arm = !t_is_arm && check_arm(f_blk, t_blk, 6u);
                if (t_is_arm || f_is_arm)
                {
                    BlockId const arm = t_is_arm ? t_blk : f_blk;
                    BlockId const M   = t_is_arm ? f_blk : t_blk;
                    func.blocks[b].insts.pop_back();
                    for (std::size_t i = 0;
                         i + 1 < func.blocks[arm].insts.size();
                         ++i)
                    {
                        func.blocks[b].insts.push_back(
                            func.blocks[arm].insts[i]
                        );
                    }
                    for (InstId pid : func.blocks[M].insts)
                    {
                        Inst& phi = func.insts[pid];
                        if (phi.op != Op::Phi)
                        {
                            break;
                        }
                        ValueId arm_v = invalid_id, direct_v = invalid_id;
                        for (std::uint32_t k = 0; k < phi.c; ++k)
                        {
                            BlockId const p = func.operands[phi.b + k * 2 + 1];
                            if (p == arm)
                            {
                                arm_v = func.operands[phi.b + k * 2];
                            }
                            else if (p == b)
                            {
                                direct_v = func.operands[phi.b + k * 2];
                            }
                        }
                        if (arm_v == invalid_id || direct_v == invalid_id)
                        {
                            continue;
                        }
                        auto const sel_v =
                            static_cast<ValueId>(func.values.size());
                        auto const sel_i =
                            static_cast<InstId>(func.insts.size());
                        Inst sel{};
                        sel.op   = Op::Select;
                        sel.type = phi.type;
                        sel.dst  = sel_v;
                        sel.a    = term.a;
                        sel.b    = t_is_arm ? arm_v : direct_v;
                        sel.c    = t_is_arm ? direct_v : arm_v;
                        func.values.push_back(ValueInfo{phi.type, sel_i});

                        std::uint32_t kept = 0;
                        for (std::uint32_t k = 0; k < phi.c; ++k)
                        {
                            ValueId const pv = func.operands[phi.b + k * 2];
                            BlockId const pb = func.operands[phi.b + k * 2 + 1];
                            if (pb == arm)
                            {
                                continue;
                            }
                            if (pb == b)
                            {
                                func.operands[phi.b + kept * 2]     = sel_v;
                                func.operands[phi.b + kept * 2 + 1] = b;
                            }
                            else
                            {
                                func.operands[phi.b + kept * 2]     = pv;
                                func.operands[phi.b + kept * 2 + 1] = pb;
                            }
                            ++kept;
                        }
                        phi.c = kept;
                        // Appending Select can invalidate the reference to the Phi.
                        func.insts.push_back(sel);
                        func.blocks[b].insts.push_back(sel_i);
                    }
                    func.insts[tid].op = Op::Br;
                    func.insts[tid].a  = M;
                    func.insts[tid].b  = 0;
                    func.insts[tid].c  = 0;
                    func.blocks[b].insts.push_back(tid);
                    func.blocks[arm].insts.clear();
                    changed = true;
                    break;
                }
            }
            return changed;
        }

        inline bool run_scalar_cleanup(Func& func)
        {
            bool                 any = false;
            std::vector<ValueId> repl;
            for (int iter = 0; iter < 16; ++iter)
            {
                bool changed = false;
                repl.assign(func.values.size(), invalid_id);
                bool has_repl = false;

                for (BlockId block = 0; block < func.blocks.size(); ++block)
                {
                    for (InstId id : func.blocks[block].insts)
                    {
                        Inst& inst = func.insts[id];
                        if (opt_fold_or_simplify(func, inst, repl))
                        {
                            changed = true;
                            if (inst.dst != invalid_id && inst.dst < repl.size()
                                && repl[inst.dst] != invalid_id)
                            {
                                has_repl = true;
                            }
                        }
                        else if (inst.op == Op::CondBr)
                        {
                            Inst const* cond = opt_const(func, inst.a);
                            if (cond != nullptr || inst.b == inst.c)
                            {
                                BlockId const taken =
                                    (cond == nullptr || (cond->imm & 1))
                                        ? inst.b
                                        : inst.c;
                                BlockId const dropped =
                                    (taken == inst.b) ? inst.c : inst.b;
                                if (dropped != taken)
                                {
                                    opt_drop_phi_edge(func, dropped, block);
                                }
                                inst.op = Op::Br;
                                inst.a  = taken;
                                inst.b  = 0;
                                inst.c  = 0;
                                changed = true;
                            }
                        }
                    }
                }
                if (has_repl)
                {
                    apply_replacements(func, repl);
                }
                changed |= strength_reduce_and_narrow(func);
                changed |= cleanup_phis(func);
                changed |= dce(func);
                if (!changed)
                {
                    break;
                }
                any = true;
            }
            return any;
        }
    }  // namespace detail

    inline bool optimize_function(
        Module&        module,
        Func&          func,
        OptLevel       level = OptLevel::O1,
        x64::CpuTarget cpu   = x64::CpuTarget::Generic
    )
    {
        if (level == OptLevel::O0)
        {
            return true;
        }
        if (!mem2reg(func))
        {
            return false;
        }
        // Promoting VM slots reveals cast pairs around the remaining locals.
        if (detail::simplify_bitcast_round_trips(func) && !mem2reg(func))
        {
            return false;
        }
        detail::run_scalar_cleanup(func);
        if (detail::split_local_aggregates(module, func))
        {
            detail::dce(func);
            if (!mem2reg(func))
            {
                return false;
            }
            detail::run_scalar_cleanup(func);
        }

        if (static_cast<std::uint8_t>(level)
            >= static_cast<std::uint8_t>(OptLevel::O2))
        {
            auto const pure_funcs = compute_pure_functions(module);
            devirtualize_function(module, func);
            tail_call_optimize(func);
            // Iterative algebraic/SCEV loop collapse + pure-call LICM/GVN +
            // linear CFG merging (collapses nested loops bottom-up to O(1)!).
            int const max_rounds = (level == OptLevel::O3) ? 4 : 2;
            for (int r = 0; r < max_rounds; ++r)
            {
                bool round_changed = false;
                round_changed |= detail::sccp(func);
                round_changed |= detail::thread_phi_branches(func);
                round_changed |= range_simplify_function(func);
                round_changed |= narrow_bounded_alloca_shifts(func);
                round_changed |= memory_optimize_function(func);
                round_changed |= detail::reuse_readonly_calls(module, func);
                round_changed |= detail::gvn(func, pure_funcs);
                round_changed |= evaluate_pure_calls(
                    module,
                    func,
                    pure_funcs,
                    level == OptLevel::O3
                );
                round_changed |= smt_optimize_function(func);
                round_changed |= detail::reassociate_loop_invariants(func);
                round_changed |= licm(func, pure_funcs);
                round_changed |= detail::if_convert(func);
                round_changed |= detail::run_scalar_cleanup(func);
                round_changed |= detail::merge_linear_blocks(func);
                if (scev_optimize_function(module, func))
                {
                    round_changed = true;
                    detail::run_scalar_cleanup(func);
                    detail::merge_linear_blocks(func);
                }
                if (periodic_loop_fold(func))
                {
                    round_changed = true;
                    detail::run_scalar_cleanup(func);
                    detail::merge_linear_blocks(func);
                }
                if (popcnt_idiom_fold(func))
                {
                    round_changed = true;
                    detail::run_scalar_cleanup(func);
                    detail::merge_linear_blocks(func);
                }
                if (!round_changed)
                {
                    break;
                }
            }
            // Post-collapse: 2D loop interchange (stride-1 inner locality) +
            // SIMD loop auto-vectorization (SSE2 on Generic, AVX2 on IceLake).
            if (interchange_perfect_loops(func))
            {
                detail::run_scalar_cleanup(func);
                detail::gvn(func, pure_funcs);
                licm(func, pure_funcs);
                detail::run_scalar_cleanup(func);
            }
            {
                bool const use_avx2 = (cpu != x64::CpuTarget::Generic)
                                      && x64::cpu_profile(cpu).has_avx2;
                if (loop_vectorize(func, use_avx2))
                {
                    detail::run_scalar_cleanup(func);
                    detail::gvn(func, pure_funcs);
                    licm(func, pure_funcs);
                    detail::run_scalar_cleanup(func);
                    detail::merge_linear_blocks(func);
                }
            }
            // Post-collapse: unroll small counted inner loops (collapses affine
            // LCG chains & exposes ILP), then re-run scalar cleanup & GVN/LICM!
            if (unroll_counted_loops(func, level == OptLevel::O3))
            {
                detail::run_scalar_cleanup(func);
                detail::gvn(func, pure_funcs);
                licm(func, pure_funcs);
                detail::run_scalar_cleanup(func);
                detail::merge_linear_blocks(func);
            }
            // Post-collapse: run IV Strength Reduction only on irreducible
            // loops!
            if (iv_strength_reduce(func))
            {
                detail::run_scalar_cleanup(func);
            }
        }

        if (level == OptLevel::O3)
        {
            if (detail::remove_redundant_masks(func))
            {
                detail::dce(func);
            }
            auto const& prof = x64::cpu_profile(cpu);
            if (prof.has_sse2)
            {
                if (slp_vectorize(func))
                {
                    detail::run_scalar_cleanup(func);
                }
            }
        }
        return true;
    }

    inline bool optimize_module(
        Module&        module,
        OptLevel       level = OptLevel::O1,
        x64::CpuTarget cpu   = x64::CpuTarget::Generic
    )
    {
        if (level == OptLevel::O0)
        {
            return true;
        }
        // Pass 1: per-function O1/O2 prep (mem2reg, devirt, TCO, scalar).
        for (auto& fn : module.funcs)
        {
            if (!optimize_function(module, *fn, level, cpu))
            {
                return false;
            }
        }
        // Pass 2 (O2+): whole-module inlining guided by archdb profile, then
        // re-optimize callers to fold/GVN/LICM/vectorize inlined code!
        if (static_cast<std::uint8_t>(level)
            >= static_cast<std::uint8_t>(OptLevel::O2))
        {
            auto const& prof    = x64::cpu_profile(cpu);
            bool const  inlined = inline_module(
                module,
                prof.inline_cost_threshold,
                level == OptLevel::O3
            );
            if (inlined)
            {
                for (auto& fn : module.funcs)
                {
                    if (!optimize_function(module, *fn, level, cpu))
                    {
                        return false;
                    }
                }
            }
        }
        return true;
    }

}  // namespace light::codegen
