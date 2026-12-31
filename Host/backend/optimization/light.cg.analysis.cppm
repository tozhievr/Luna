export module light.cg.analysis;

import std;
export import light.cg.ir;
export import light.cg.mem2reg;

export namespace light::codegen
{
    // ---- Integer Range Analysis ([lo, hi] + known bit-width bounds) ---------

    struct IntRange
    {
        std::int64_t lo    = std::numeric_limits<std::int64_t>::min();
        std::int64_t hi    = std::numeric_limits<std::int64_t>::max();
        bool         known = false;

        [[nodiscard]] static constexpr IntRange full() noexcept
        {
            return {};
        }

        [[nodiscard]] static constexpr IntRange constant(
            std::int64_t v
        ) noexcept
        {
            return IntRange{v, v, true};
        }

        [[nodiscard]] static constexpr IntRange from_bounds(
            std::int64_t a,
            std::int64_t b
        ) noexcept
        {
            return a <= b ? IntRange{a, b, true} : IntRange{};
        }

        [[nodiscard]] constexpr bool is_const() const noexcept
        {
            return known && lo == hi;
        }

        [[nodiscard]] constexpr bool is_non_negative() const noexcept
        {
            return known && lo >= 0;
        }

        [[nodiscard]] static constexpr IntRange join(
            IntRange a,
            IntRange b
        ) noexcept
        {
            if (!a.known || !b.known)
            {
                return full();
            }
            return IntRange{std::min(a.lo, b.lo), std::max(a.hi, b.hi), true};
        }
    };

    struct RangeAnalysisResult
    {
        std::vector<IntRange> ranges;

        [[nodiscard]] IntRange get(ValueId v) const noexcept
        {
            return v < ranges.size() ? ranges[v] : IntRange::full();
        }
    };

    namespace detail
    {
        [[nodiscard]] constexpr IntRange type_range(Type t) noexcept
        {
            switch (t)
            {
                case Type::I1:
                    return IntRange::from_bounds(0, 1);
                case Type::I8:
                    return IntRange::from_bounds(-128, 127);
                case Type::I16:
                    return IntRange::from_bounds(-32'768, 32'767);
                case Type::I32:
                    return IntRange::from_bounds(
                        std::numeric_limits<std::int32_t>::min(),
                        std::numeric_limits<std::int32_t>::max()
                    );
                case Type::I64:
                    return IntRange::full();
                default:
                    return IntRange::full();
            }
        }

        [[nodiscard]] constexpr IntRange unsigned_type_range(Type t) noexcept
        {
            switch (t)
            {
                case Type::I1:
                    return IntRange::from_bounds(0, 1);
                case Type::I8:
                    return IntRange::from_bounds(0, 255);
                case Type::I16:
                    return IntRange::from_bounds(0, 65'535);
                case Type::I32:
                    return IntRange::from_bounds(0, 0xFFFFFFFFll);
                default:
                    return IntRange::full();
            }
        }

        [[nodiscard]] constexpr std::uint64_t mask_for_type(
            Type          t,
            std::uint64_t v
        ) noexcept
        {
            switch (t)
            {
                case Type::I1:
                    return v & 1ull;
                case Type::I8:
                    return v & 0xFFull;
                case Type::I16:
                    return v & 0xFFFFull;
                case Type::I32:
                    return v & 0xFFFFFFFFull;
                default:
                    return v;
            }
        }

        [[nodiscard]] constexpr std::int64_t sext_for_type(
            Type          t,
            std::uint64_t v
        ) noexcept
        {
            switch (t)
            {
                case Type::I1:
                    return (v & 1ull) ? -1 : 0;
                case Type::I8:
                    return static_cast<std::int8_t>(v);
                case Type::I16:
                    return static_cast<std::int16_t>(v);
                case Type::I32:
                    return static_cast<std::int32_t>(v);
                default:
                    return static_cast<std::int64_t>(v);
            }
        }

        [[nodiscard]] constexpr std::optional<bool> eval_icmp_on_ranges(
            ICmp     cc,
            IntRange a,
            IntRange b
        ) noexcept
        {
            if (!a.known || !b.known)
            {
                return std::nullopt;
            }
            switch (cc)
            {
                case ICmp::Eq:
                    if (a.is_const() && b.is_const())
                    {
                        return a.lo == b.lo;
                    }
                    if (a.hi < b.lo || b.hi < a.lo)
                    {
                        return false;
                    }
                    return std::nullopt;
                case ICmp::Ne:
                    if (a.is_const() && b.is_const())
                    {
                        return a.lo != b.lo;
                    }
                    if (a.hi < b.lo || b.hi < a.lo)
                    {
                        return true;
                    }
                    return std::nullopt;
                case ICmp::SLt:
                    if (a.hi < b.lo)
                    {
                        return true;
                    }
                    if (a.lo >= b.hi)
                    {
                        return false;
                    }
                    return std::nullopt;
                case ICmp::SLe:
                    if (a.hi <= b.lo)
                    {
                        return true;
                    }
                    if (a.lo > b.hi)
                    {
                        return false;
                    }
                    return std::nullopt;
                case ICmp::SGt:
                    if (a.lo > b.hi)
                    {
                        return true;
                    }
                    if (a.hi <= b.lo)
                    {
                        return false;
                    }
                    return std::nullopt;
                case ICmp::SGe:
                    if (a.lo >= b.hi)
                    {
                        return true;
                    }
                    if (a.hi < b.lo)
                    {
                        return false;
                    }
                    return std::nullopt;
                case ICmp::ULt:
                    if (a.is_non_negative() && b.is_non_negative())
                    {
                        if (a.hi < b.lo)
                        {
                            return true;
                        }
                        if (a.lo >= b.hi)
                        {
                            return false;
                        }
                    }
                    return std::nullopt;
                case ICmp::ULe:
                    if (a.is_non_negative() && b.is_non_negative())
                    {
                        if (a.hi <= b.lo)
                        {
                            return true;
                        }
                        if (a.lo > b.hi)
                        {
                            return false;
                        }
                    }
                    return std::nullopt;
                case ICmp::UGt:
                    if (a.is_non_negative() && b.is_non_negative())
                    {
                        if (a.lo > b.hi)
                        {
                            return true;
                        }
                        if (a.hi <= b.lo)
                        {
                            return false;
                        }
                    }
                    return std::nullopt;
                case ICmp::UGe:
                    if (a.is_non_negative() && b.is_non_negative())
                    {
                        if (a.lo >= b.hi)
                        {
                            return true;
                        }
                        if (a.hi < b.lo)
                        {
                            return false;
                        }
                    }
                    return std::nullopt;
                default:
                    return std::nullopt;
            }
        }
    }  // namespace detail

    // Forward dataflow integer range analysis over RPO blocks (up to 4 passes
    // for loop convergence with conservative widening to full()).
    [[nodiscard]] inline RangeAnalysisResult analyze_ranges(Func const& func)
    {
        RangeAnalysisResult res;
        res.ranges.assign(func.values.size(), IntRange::full());

        CFG cfg;
        if (!cfg.build(func))
        {
            return res;
        }

        auto eval_inst = [&](Inst const& ins) -> IntRange
        {
            auto clamp_to_type = [&](IntRange r) -> IntRange
            {
                IntRange const tr = detail::type_range(ins.type);
                if (ins.type == Type::I64 || !tr.known)
                {
                    return r;
                }
                if (r.known && r.lo >= tr.lo && r.hi <= tr.hi)
                {
                    return r;
                }
                return tr;
            };
            switch (ins.op)
            {
                case Op::IConst:
                    if (ins.type == Type::I1)
                    {
                        return IntRange::constant(ins.imm & 1);
                    }
                    return IntRange::constant(
                        detail::sext_for_type(
                            ins.type,
                            static_cast<std::uint64_t>(ins.imm)
                        )
                    );
                case Op::Param:
                    return detail::type_range(ins.type);
                case Op::ZExt:
                {
                    IntRange const src = res.get(ins.a);
                    Type const     st  = func.value_type(ins.a);
                    if (st == Type::I1)
                    {
                        if (src.known && src.lo >= 0 && src.hi <= 1)
                        {
                            return src;
                        }
                        return IntRange::from_bounds(0, 1);
                    }
                    IntRange const str = detail::type_range(st);
                    if (src.is_const())
                    {
                        return IntRange::constant(
                            static_cast<std::int64_t>(detail::mask_for_type(
                                st,
                                static_cast<std::uint64_t>(src.lo)
                            ))
                        );
                    }
                    if (src.known && src.lo >= 0
                        && (!str.known || src.hi <= str.hi))
                    {
                        return src;
                    }
                    return detail::unsigned_type_range(st);
                }
                case Op::SExt:
                {
                    IntRange const src = res.get(ins.a);
                    Type const     st  = func.value_type(ins.a);
                    if (st == Type::I1)
                    {
                        if (src.is_const())
                        {
                            return IntRange::constant((src.lo & 1) ? -1 : 0);
                        }
                        return IntRange::from_bounds(-1, 0);
                    }
                    IntRange const tr = detail::type_range(st);
                    if (src.is_const())
                    {
                        return IntRange::constant(
                            detail::sext_for_type(
                                st,
                                static_cast<std::uint64_t>(src.lo)
                            )
                        );
                    }
                    if (src.known
                        && (!tr.known || (src.lo >= tr.lo && src.hi <= tr.hi)))
                    {
                        return src;
                    }
                    return tr;
                }
                case Op::Trunc:
                {
                    IntRange const src = res.get(ins.a);
                    if (ins.type == Type::I1)
                    {
                        if (src.known && src.lo >= 0 && src.hi <= 1)
                        {
                            return src;
                        }
                        return IntRange::from_bounds(0, 1);
                    }
                    IntRange const tr = detail::type_range(ins.type);
                    if (src.is_const())
                    {
                        return IntRange::constant(
                            detail::sext_for_type(
                                ins.type,
                                static_cast<std::uint64_t>(src.lo)
                            )
                        );
                    }
                    if (src.known && tr.known && src.lo >= tr.lo
                        && src.hi <= tr.hi)
                    {
                        return src;
                    }
                    return tr;
                }
                case Op::ICmp:
                {
                    if (auto folded = detail::eval_icmp_on_ranges(
                            static_cast<ICmp>(ins.cc),
                            res.get(ins.a),
                            res.get(ins.b)
                        ))
                    {
                        return IntRange::constant(*folded ? 1 : 0);
                    }
                    return IntRange::from_bounds(0, 1);
                }
                case Op::FCmp:
                    return IntRange::from_bounds(0, 1);
                case Op::And:
                {
                    IntRange const a = res.get(ins.a);
                    IntRange const b = res.get(ins.b);
                    if (b.is_const() && b.lo >= 0)
                    {
                        std::int64_t const hi = (a.known && a.lo >= 0)
                                                    ? std::min(a.hi, b.lo)
                                                    : b.lo;
                        return clamp_to_type(IntRange::from_bounds(0, hi));
                    }
                    if (a.is_const() && a.lo >= 0)
                    {
                        std::int64_t const hi = (b.known && b.lo >= 0)
                                                    ? std::min(b.hi, a.lo)
                                                    : a.lo;
                        return clamp_to_type(IntRange::from_bounds(0, hi));
                    }
                    if (a.is_non_negative() && b.is_non_negative())
                    {
                        return clamp_to_type(
                            IntRange::from_bounds(0, std::min(a.hi, b.hi))
                        );
                    }
                    return detail::type_range(ins.type);
                }
                case Op::LShr:
                {
                    IntRange const a = res.get(ins.a);
                    IntRange const b = res.get(ins.b);
                    if (a.is_non_negative() && b.is_const() && b.lo >= 0
                        && b.lo < 63)
                    {
                        return clamp_to_type(
                            IntRange::from_bounds(a.lo >> b.lo, a.hi >> b.lo)
                        );
                    }
                    return detail::type_range(ins.type);
                }
                case Op::Add:
                {
                    IntRange const a = res.get(ins.a);
                    IntRange const b = res.get(ins.b);
                    if (a.known && b.known)
                    {
                        __int128 const lo = static_cast<__int128>(a.lo) + b.lo;
                        __int128 const hi = static_cast<__int128>(a.hi) + b.hi;
                        if (lo >= std::numeric_limits<std::int64_t>::min()
                            && hi <= std::numeric_limits<std::int64_t>::max())
                        {
                            return clamp_to_type(
                                IntRange::from_bounds(
                                    static_cast<std::int64_t>(lo),
                                    static_cast<std::int64_t>(hi)
                                )
                            );
                        }
                    }
                    return detail::type_range(ins.type);
                }
                case Op::Sub:
                {
                    IntRange const a = res.get(ins.a);
                    IntRange const b = res.get(ins.b);
                    if (a.known && b.known)
                    {
                        __int128 const lo = static_cast<__int128>(a.lo) - b.hi;
                        __int128 const hi = static_cast<__int128>(a.hi) - b.lo;
                        if (lo >= std::numeric_limits<std::int64_t>::min()
                            && hi <= std::numeric_limits<std::int64_t>::max())
                        {
                            return clamp_to_type(
                                IntRange::from_bounds(
                                    static_cast<std::int64_t>(lo),
                                    static_cast<std::int64_t>(hi)
                                )
                            );
                        }
                    }
                    return detail::type_range(ins.type);
                }
                case Op::Mul:
                {
                    IntRange const a = res.get(ins.a);
                    IntRange const b = res.get(ins.b);
                    if (a.known && b.known && a.lo >= -1'000'000'000ll
                        && a.hi <= 1'000'000'000ll && b.lo >= -1'000'000'000ll
                        && b.hi <= 1'000'000'000ll)
                    {
                        std::array<std::int64_t, 4> corners{
                            a.lo * b.lo,
                            a.lo * b.hi,
                            a.hi * b.lo,
                            a.hi * b.hi
                        };
                        auto [mn, mx] =
                            std::minmax_element(corners.begin(), corners.end());
                        return clamp_to_type(IntRange::from_bounds(*mn, *mx));
                    }
                    return detail::type_range(ins.type);
                }
                case Op::URem:
                {
                    IntRange const b = res.get(ins.b);
                    if (b.is_const() && b.lo > 0)
                    {
                        return clamp_to_type(
                            IntRange::from_bounds(0, b.lo - 1)
                        );
                    }
                    return detail::type_range(ins.type);
                }
                case Op::Select:
                    return IntRange::join(res.get(ins.b), res.get(ins.c));
                case Op::Phi:
                {
                    if (ins.c == 0)
                    {
                        return IntRange::full();
                    }
                    IntRange acc = res.get(func.operands[ins.b]);
                    for (std::uint32_t k = 1; k < ins.c; ++k)
                    {
                        acc = IntRange::join(
                            acc,
                            res.get(func.operands[ins.b + k * 2])
                        );
                    }
                    return acc;
                }
                default:
                    return detail::type_range(ins.type);
            }
        };

        for (int pass = 0; pass < 3; ++pass)
        {
            bool changed = false;
            for (BlockId b : cfg.rpo)
            {
                for (InstId id : func.blocks[b].insts)
                {
                    Inst const& ins = func.insts[id];
                    if (ins.dst == invalid_id || ins.dst >= res.ranges.size()
                        || !is_int(ins.type))
                    {
                        continue;
                    }
                    IntRange const  nr  = eval_inst(ins);
                    IntRange const& old = res.ranges[ins.dst];
                    if (nr.known != old.known || nr.lo != old.lo
                        || nr.hi != old.hi)
                    {
                        res.ranges[ins.dst] = nr;
                        changed             = true;
                    }
                }
            }
            if (!changed)
            {
                break;
            }
        }
        return res;
    }

    // Simplify proven comparisons and redundant bitmasks using RangeAnalysis.
    inline bool range_simplify_function(Func& func)
    {
        auto const           ra = analyze_ranges(func);
        std::vector<ValueId> repl(func.values.size(), invalid_id);
        bool                 changed  = false;
        bool                 has_repl = false;

        for (BlockId b = 0; b < func.blocks.size(); ++b)
        {
            for (InstId id : func.blocks[b].insts)
            {
                Inst& ins = func.insts[id];
                if (ins.dst == invalid_id || ins.dst >= repl.size())
                {
                    continue;
                }

                if (ins.op == Op::ICmp)
                {
                    auto const proven = detail::eval_icmp_on_ranges(
                        static_cast<ICmp>(ins.cc),
                        ra.get(ins.a),
                        ra.get(ins.b)
                    );
                    if (proven.has_value())
                    {
                        ins.op  = Op::IConst;
                        ins.a   = 0;
                        ins.b   = 0;
                        ins.imm = *proven ? 1 : 0;
                        changed = true;
                    }
                }
                else if (ins.op == Op::And)
                {
                    // If `a` is proven in [0, mask] where `mask = 2^k - 1`,
                    // `a & mask` is a redundant no-op!
                    IntRange const ra_a = ra.get(ins.a);
                    IntRange const ra_b = ra.get(ins.b);
                    if (ra_b.is_const() && ra_b.lo > 0)
                    {
                        auto const m = static_cast<std::uint64_t>(ra_b.lo);
                        if ((m & (m + 1ull)) == 0ull && ra_a.is_non_negative()
                            && ra_a.hi <= ra_b.lo)
                        {
                            repl[ins.dst] = ins.a;
                            has_repl      = true;
                            changed       = true;
                        }
                    }
                }
            }
        }
        if (has_repl)
        {
            for (BlockId b = 0; b < func.blocks.size(); ++b)
            {
                for (InstId id : func.blocks[b].insts)
                {
                    detail::visit_slots(
                        func,
                        func.insts[id],
                        [&](std::uint32_t& slot, std::uint32_t) noexcept
                        {
                            int guard = 0;
                            while (slot < repl.size()
                                   && repl[slot] != invalid_id && ++guard < 64)
                            {
                                slot = repl[slot];
                            }
                        }
                    );
                }
            }
        }
        return changed;
    }

    // ---- Escape Analysis & Alias Analysis -----------------------------------

    enum class AliasResult : std::uint8_t
    {
        NoAlias,
        MayAlias,
        MustAlias,
    };

    enum class PtrBaseKind : std::uint8_t
    {
        Unknown,
        Alloca,
        Global,
        Param,
    };

    struct PointerBase
    {
        PtrBaseKind   kind   = PtrBaseKind::Unknown;
        std::uint32_t id     = invalid_id;  // InstId for Alloca, SymbolId for
                                            // Global, param index for Param
        std::int64_t  offset = 0;
    };

    struct EscapeAnalysisResult
    {
        // Indexed by InstId: 1 if Alloca escapes the function (passed to call,
        // stored to memory, returned, or converted to escaping int).
        std::vector<std::uint8_t> escapes;

        [[nodiscard]] bool alloca_escapes(InstId alloca_inst) const noexcept
        {
            return alloca_inst >= escapes.size() || escapes[alloca_inst] != 0;
        }
    };

    [[nodiscard]] inline EscapeAnalysisResult analyze_escapes(Func const& func)
    {
        EscapeAnalysisResult res;
        res.escapes.assign(func.insts.size(), 0u);

        // Track which ValueIds are derived from which Alloca InstId.
        std::vector<InstId> derived_alloca(func.values.size(), invalid_id);
        for (BlockId b = 0; b < func.blocks.size(); ++b)
        {
            for (InstId id : func.blocks[b].insts)
            {
                Inst const& ins = func.insts[id];
                if (ins.dst >= derived_alloca.size())
                {
                    continue;
                }
                if (ins.op == Op::Alloca)
                {
                    derived_alloca[ins.dst] = id;
                }
                else if (
                    (ins.op == Op::Bitcast || ins.op == Op::Add
                     || ins.op == Op::Sub)
                    && ins.a < derived_alloca.size()
                    && derived_alloca[ins.a] != invalid_id
                )
                {
                    derived_alloca[ins.dst] = derived_alloca[ins.a];
                }
            }
        }

        auto mark_escape = [&](ValueId v) noexcept
        {
            if (v < derived_alloca.size() && derived_alloca[v] != invalid_id)
            {
                res.escapes[derived_alloca[v]] = 1u;
            }
        };

        for (BlockId b = 0; b < func.blocks.size(); ++b)
        {
            for (InstId id : func.blocks[b].insts)
            {
                Inst const& ins = func.insts[id];
                switch (ins.op)
                {
                    case Op::Store:
                    case Op::VStore:
                        // Storing the address itself into memory escapes it!
                        mark_escape(ins.b);
                        break;
                    case Op::Ret:
                        mark_escape(ins.a);
                        break;
                    case Op::Call:
                        mark_escape(ins.a);
                        for (std::uint32_t k = 0; k < ins.c; ++k)
                        {
                            mark_escape(func.operands[ins.b + k]);
                        }
                        break;
                    case Op::Xchg:
                    case Op::XAdd:
                    case Op::Cas:
                    case Op::MemCpy:
                    case Op::MemSet:
                        mark_escape(ins.a);
                        mark_escape(ins.b);
                        break;
                    default:
                        break;
                }
            }
        }
        return res;
    }

    // Resolve a pointer ValueId + immediate offset to its underlying object and
    // constant byte offset.
    [[nodiscard]] inline PointerBase resolve_pointer_base(
        Func const&  func,
        ValueId      ptr,
        std::int64_t extra_offset = 0
    ) noexcept
    {
        std::int64_t off = extra_offset;
        ValueId      cur = ptr;
        for (int depth = 0; depth < 16 && cur < func.values.size(); ++depth)
        {
            InstId const def = func.values[cur].def;
            if (def >= func.insts.size())
            {
                break;
            }
            Inst const& ins = func.insts[def];
            if (ins.op == Op::Alloca)
            {
                return PointerBase{PtrBaseKind::Alloca, def, off};
            }
            if (ins.op == Op::SymAddr)
            {
                return PointerBase{
                    PtrBaseKind::Global,
                    static_cast<std::uint32_t>(ins.imm),
                    off
                };
            }
            if (ins.op == Op::Param)
            {
                return PointerBase{
                    PtrBaseKind::Param,
                    static_cast<std::uint32_t>(ins.imm),
                    off
                };
            }
            if (ins.op == Op::Bitcast)
            {
                cur = ins.a;
                continue;
            }
            if (ins.op == Op::Add || ins.op == Op::Sub)
            {
                std::int64_t const sign = (ins.op == Op::Add) ? 1 : -1;
                if (ins.b < func.values.size()
                    && func.insts[func.values[ins.b].def].op == Op::IConst)
                {
                    off += sign * func.insts[func.values[ins.b].def].imm;
                    cur = ins.a;
                    continue;
                }
                if (ins.op == Op::Add && ins.a < func.values.size()
                    && func.insts[func.values[ins.a].def].op == Op::IConst)
                {
                    off += func.insts[func.values[ins.a].def].imm;
                    cur = ins.b;
                    continue;
                }
            }
            break;
        }
        return PointerBase{};
    }

    [[nodiscard]] inline AliasResult query_alias(
        PointerBase const&          a,
        std::uint32_t               size_a,
        PointerBase const&          b,
        std::uint32_t               size_b,
        EscapeAnalysisResult const& esc
    ) noexcept
    {
        if (a.kind == PtrBaseKind::Unknown || b.kind == PtrBaseKind::Unknown)
        {
            // A non-escaping Alloca cannot alias an unknown pointer!
            if (a.kind == PtrBaseKind::Alloca && !esc.alloca_escapes(a.id))
            {
                return AliasResult::NoAlias;
            }
            if (b.kind == PtrBaseKind::Alloca && !esc.alloca_escapes(b.id))
            {
                return AliasResult::NoAlias;
            }
            return AliasResult::MayAlias;
        }
        if (a.kind != b.kind)
        {
            // Alloca never aliases Global, and non-escaping Alloca never
            // aliases Param.
            if (a.kind == PtrBaseKind::Alloca && b.kind == PtrBaseKind::Global)
            {
                return AliasResult::NoAlias;
            }
            if (b.kind == PtrBaseKind::Alloca && a.kind == PtrBaseKind::Global)
            {
                return AliasResult::NoAlias;
            }
            if (a.kind == PtrBaseKind::Alloca && !esc.alloca_escapes(a.id))
            {
                return AliasResult::NoAlias;
            }
            if (b.kind == PtrBaseKind::Alloca && !esc.alloca_escapes(b.id))
            {
                return AliasResult::NoAlias;
            }
            return AliasResult::MayAlias;
        }
        if (a.id != b.id)
        {
            // Two distinct Allocas or two distinct Globals never alias.
            if (a.kind == PtrBaseKind::Alloca || a.kind == PtrBaseKind::Global)
            {
                return AliasResult::NoAlias;
            }
            // Distinct Param pointers may alias unless proven otherwise.
            return AliasResult::MayAlias;
        }
        // Same base object! Compare byte intervals [offset, offset + size).
        if (a.offset == b.offset && size_a == size_b)
        {
            return AliasResult::MustAlias;
        }
        std::int64_t const a_end = a.offset + static_cast<std::int64_t>(size_a);
        std::int64_t const b_end = b.offset + static_cast<std::int64_t>(size_b);
        if (a_end <= b.offset || b_end <= a.offset)
        {
            return AliasResult::NoAlias;
        }
        return AliasResult::MayAlias;
    }

    // ---- Memory Optimization Pass (Store-to-Load Forwarding, RLE, DSE) ------
    // Powered by EscapeAnalysis + AliasAnalysis + CFG RPO single-pred
    // propagation:
    //  1. Store-to-Load Forwarding: forwards `store val, ptr` to subsequent
    //     `load ptr` across non-aliasing stores/calls!
    //  2. Intra- & Inter-Block Dominating Redundant Load Elimination: reuses
    //     previous `load ptr` (both constant-offset and exact dynamic SSA ptr)
    //     when no aliasing store/call intervened (e.g. `while (j>0 &&
    //     a[j-1]>k)`).
    //  3. Dead Store Elimination: removes overwritten stores to the same
    //     MustAlias location with no intervening aliasing load/call.
    inline bool memory_optimize_function(Func& func)
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }
        auto const           esc = analyze_escapes(func);
        std::vector<ValueId> repl(func.values.size(), invalid_id);
        bool                 changed  = false;
        bool                 has_repl = false;

        struct MemEntry
        {
            PointerBase   base;
            std::uint32_t size      = 0;
            Type          type      = Type::Void;
            ValueId       val       = invalid_id;
            ValueId       raw_ptr   = invalid_id;
            std::int64_t  raw_imm   = 0;
            std::size_t   store_pos = std::numeric_limits<std::size_t>::max();
        };

        std::vector<std::vector<MemEntry>> block_out(func.blocks.size());
        std::vector<std::uint8_t>          processed(func.blocks.size(), 0u);

        for (BlockId b : cfg.rpo)
        {
            auto&                 insts = func.blocks[b].insts;
            std::vector<MemEntry> known;
            // Inherit end-of-block memory state from sole dominating
            // predecessor!
            auto const preds = cfg.preds(b);
            if (preds.size() == 1u && preds[0] != b && processed[preds[0]])
            {
                known = block_out[preds[0]];
                for (auto& e : known)
                {
                    e.store_pos = std::numeric_limits<std::size_t>::max();
                }
            }
            std::vector<std::uint8_t> dead_store(insts.size(), 0u);

            auto clobber_all = [&]()
            {
                // On unknown Call/Fence, drop everything EXCEPT non-escaping
                // Allocas!
                std::erase_if(
                    known,
                    [&](MemEntry const& e)
                    {
                        return !(
                            e.base.kind == PtrBaseKind::Alloca
                            && !esc.alloca_escapes(e.base.id)
                        );
                    }
                );
            };

            for (std::size_t i = 0; i < insts.size(); ++i)
            {
                Inst const& ins = func.insts[insts[i]];
                if (ins.op == Op::Load && ins.dst < repl.size()
                    && ins.flags == 0)
                {
                    PointerBase const pb =
                        resolve_pointer_base(func, ins.a, ins.imm);
                    std::uint32_t const sz        = type_size(ins.type);
                    bool                forwarded = false;
                    for (auto& e : known)
                    {
                        bool const exact_ssa =
                            (e.raw_ptr == ins.a && e.raw_imm == ins.imm
                             && e.type == ins.type);
                        AliasResult const ar =
                            exact_ssa
                                ? AliasResult::MustAlias
                                : query_alias(pb, sz, e.base, e.size, esc);
                        if (ar == AliasResult::MustAlias && e.type == ins.type)
                        {
                            repl[ins.dst] = e.val;
                            dead_store[i] = 1u;
                            has_repl      = true;
                            changed       = true;
                            forwarded     = true;
                            break;
                        }
                        if (ar != AliasResult::NoAlias)
                        {
                            // A load observes this store, so it cannot be
                            // DSE'd.
                            e.store_pos =
                                std::numeric_limits<std::size_t>::max();
                        }
                    }
                    if (!forwarded)
                    {
                        known.push_back(
                            MemEntry{
                                pb,
                                sz,
                                ins.type,
                                ins.dst,
                                ins.a,
                                ins.imm,
                                std::numeric_limits<std::size_t>::max()
                            }
                        );
                    }
                }
                else if (ins.op == Op::Load && ins.flags != 0)
                {
                    clobber_all();
                }
                else if (ins.op == Op::Store && ins.flags == 0)
                {
                    PointerBase const pb =
                        resolve_pointer_base(func, ins.a, ins.imm);
                    std::uint32_t const sz = type_size(ins.type);
                    // Check DSE & invalidate aliasing entries.
                    for (auto it = known.begin(); it != known.end();)
                    {
                        bool const exact_ssa =
                            (it->raw_ptr == ins.a && it->raw_imm == ins.imm
                             && it->size == sz);
                        AliasResult const ar =
                            exact_ssa
                                ? AliasResult::MustAlias
                                : query_alias(pb, sz, it->base, it->size, esc);
                        if (ar == AliasResult::MustAlias)
                        {
                            if (it->store_pos
                                != std::numeric_limits<std::size_t>::max())
                            {
                                dead_store[it->store_pos] = 1u;
                                changed                   = true;
                            }
                            it = known.erase(it);
                        }
                        else if (ar == AliasResult::MayAlias)
                        {
                            it = known.erase(it);
                        }
                        else
                        {
                            ++it;
                        }
                    }
                    known.push_back(
                        MemEntry{pb, sz, ins.type, ins.b, ins.a, ins.imm, i}
                    );
                }
                else if (ins.op == Op::Store && ins.flags != 0)
                {
                    clobber_all();
                }
                else if (
                    ins.op == Op::Call || ins.op == Op::VStore
                    || ins.op == Op::VStoreTrunc32 || ins.op == Op::MemCpy
                    || ins.op == Op::MemSet || ins.op == Op::Xchg
                    || ins.op == Op::XAdd || ins.op == Op::Cas
                    || ins.op == Op::Fence || ins.op == Op::ReadGs64
                    || ins.op == Op::Pause || ins.op == Op::Trap
                )
                {
                    clobber_all();
                }
                else if (ins.op == Op::VLoad || ins.op == Op::VLoadZExt32)
                {
                    for (auto& e : known)
                    {
                        e.store_pos = std::numeric_limits<std::size_t>::max();
                    }
                }
            }

            // Strip dead stores within this block.
            bool any_dead = false;
            for (std::uint8_t d : dead_store)
            {
                if (d)
                {
                    any_dead = true;
                    break;
                }
            }
            if (any_dead)
            {
                std::vector<InstId> kept;
                kept.reserve(insts.size());
                for (std::size_t i = 0; i < insts.size(); ++i)
                {
                    if (!dead_store[i])
                    {
                        kept.push_back(insts[i]);
                    }
                }
                insts = std::move(kept);
            }
            block_out[b] = std::move(known);
            processed[b] = 1u;
        }

        if (has_repl)
        {
            for (BlockId b = 0; b < func.blocks.size(); ++b)
            {
                for (InstId id : func.blocks[b].insts)
                {
                    detail::visit_slots(
                        func,
                        func.insts[id],
                        [&](std::uint32_t& slot, std::uint32_t) noexcept
                        {
                            int guard = 0;
                            while (slot < repl.size()
                                   && repl[slot] != invalid_id && ++guard < 64)
                            {
                                slot = repl[slot];
                            }
                        }
                    );
                }
            }
        }
        return changed;
    }

    // ---- Non-Escaping Alloca Range Analysis & 64->32 LShr Narrowing ---------
    // Sound fixpoint range analysis over non-escaping stack arrays (Allocas):
    // proves tight value bounds for all elements stored into local buffers
    // (e.g. `a[i] = state & 255u; b[i] = (a[i-1] + 2*a[i] + a[i+1]) >> 2;`)
    // and narrows `LShr(I64, x, c)` to `ZExt(LShr(I32, Trunc(I32, x), c))`
    // whenever `x` is mathematically proven to lie in [0, 0xFFFFFFFF].
    inline bool narrow_bounded_alloca_shifts(Func& func)
    {
        CFG cfg;
        if (!cfg.build(func))
        {
            return false;
        }
        auto const esc = analyze_escapes(func);

        auto trace_alloca =
            [&](ValueId v, auto&& self, int depth) noexcept -> ValueId
        {
            if (depth > 16 || v >= func.values.size())
            {
                return invalid_id;
            }
            InstId const d = func.values[v].def;
            if (d >= func.insts.size())
            {
                return invalid_id;
            }
            Inst const& ins = func.insts[d];
            if (ins.op == Op::Alloca)
            {
                return v;
            }
            if (ins.op == Op::Bitcast)
            {
                return self(ins.a, self, depth + 1);
            }
            if (ins.op == Op::Add || ins.op == Op::Sub)
            {
                ValueId const ra = self(ins.a, self, depth + 1);
                if (ra != invalid_id)
                {
                    return ra;
                }
                if (ins.op == Op::Add)
                {
                    return self(ins.b, self, depth + 1);
                }
            }
            return invalid_id;
        };

        // Mark non-escaping Allocas that are only accessed via scalar
        // Load/Store.
        std::vector<std::uint8_t> trackable(func.values.size(), 0u);
        for (BlockId b : cfg.rpo)
        {
            for (InstId id : func.blocks[b].insts)
            {
                Inst const& ins = func.insts[id];
                if (ins.op == Op::Alloca && ins.dst < trackable.size()
                    && !esc.alloca_escapes(id))
                {
                    trackable[ins.dst] = 1u;
                }
            }
        }
        bool any_trackable = false;
        for (std::uint8_t t : trackable)
        {
            if (t)
            {
                any_trackable = true;
                break;
            }
        }
        if (!any_trackable)
        {
            return false;
        }

        // Disqualify any alloca written by MemCpy/MemSet/VStore/atomics.
        for (BlockId b : cfg.rpo)
        {
            for (InstId id : func.blocks[b].insts)
            {
                Inst const& ins = func.insts[id];
                if (ins.op == Op::MemCpy || ins.op == Op::MemSet
                    || ins.op == Op::VStore || ins.op == Op::VStoreTrunc32
                    || ins.op == Op::Xchg || ins.op == Op::XAdd
                    || ins.op == Op::Cas)
                {
                    ValueId const a = trace_alloca(ins.a, trace_alloca, 0);
                    if (a < trackable.size())
                    {
                        trackable[a] = 0u;
                    }
                }
            }
        }

        // Fixpoint range analysis tracking per-alloca element ranges using a
        // proper 3-state lattice: Bottom (unseen) < Range([lo, hi]) < Top
        // (unknown). Starting trackable allocas at Bottom prevents RPO visit
        // order from prematurely widening an unvisited alloca to [0,
        // 0xFFFFFFFF].
        enum class LatState : std::uint8_t
        {
            Bottom,
            Range,
            Top,
        };

        struct LatRange
        {
            LatState state = LatState::Top;
            IntRange rng   = IntRange::full();

            static constexpr LatRange bottom() noexcept
            {
                return {LatState::Bottom, IntRange::full()};
            }

            static constexpr LatRange top() noexcept
            {
                return {LatState::Top, IntRange::full()};
            }

            static constexpr LatRange from(IntRange r) noexcept
            {
                return r.known ? LatRange{LatState::Range, r} : top();
            }

            bool operator==(LatRange const& o) const noexcept
            {
                if (state != o.state)
                {
                    return false;
                }
                if (state != LatState::Range)
                {
                    return true;
                }
                return rng.lo == o.rng.lo && rng.hi == o.rng.hi;
            }

            static constexpr LatRange join(LatRange a, LatRange b) noexcept
            {
                if (a.state == LatState::Bottom)
                {
                    return b;
                }
                if (b.state == LatState::Bottom)
                {
                    return a;
                }
                if (a.state == LatState::Top || b.state == LatState::Top)
                {
                    return top();
                }
                return from(IntRange::join(a.rng, b.rng));
            }
        };

        std::vector<LatRange> val_rng(func.values.size(), LatRange::bottom());
        std::vector<LatRange> alloc_rng(func.values.size(), LatRange::bottom());

        auto get_r = [&](ValueId v) noexcept -> LatRange
        {
            return (v < val_rng.size()) ? val_rng[v] : LatRange::top();
        };

        auto eval_val = [&](Inst const& ins) -> LatRange
        {
            switch (ins.op)
            {
                case Op::IConst:
                    return LatRange::from(
                        IntRange::constant(
                            ins.type == Type::I64
                                ? ins.imm
                                : static_cast<std::int64_t>(
                                      detail::mask_for_type(
                                          ins.type,
                                          static_cast<std::uint64_t>(ins.imm)
                                      )
                                  )
                        )
                    );
                case Op::Load:
                {
                    ValueId const a = trace_alloca(ins.a, trace_alloca, 0);
                    if (a < trackable.size() && trackable[a])
                    {
                        return alloc_rng[a];
                    }
                    return LatRange::from(
                        detail::unsigned_type_range(ins.type)
                    );
                }
                case Op::Phi:
                {
                    LatRange acc = LatRange::bottom();
                    for (std::uint32_t k = 0; k < ins.c; ++k)
                    {
                        ValueId const iv = func.operands[ins.b + 2u * k];
                        acc              = LatRange::join(acc, get_r(iv));
                        if (acc.state == LatState::Top)
                        {
                            return acc;
                        }
                    }
                    return acc;
                }
                case Op::ZExt:
                {
                    LatRange const s = get_r(ins.a);
                    if (s.state == LatState::Bottom)
                    {
                        return s;
                    }
                    if (s.state == LatState::Range && s.rng.lo >= 0)
                    {
                        return s;
                    }
                    return LatRange::from(
                        detail::unsigned_type_range(func.value_type(ins.a))
                    );
                }
                case Op::SExt:
                {
                    LatRange const s = get_r(ins.a);
                    if (s.state == LatState::Bottom)
                    {
                        return s;
                    }
                    Type const     st = func.value_type(ins.a);
                    IntRange const tr = detail::type_range(st);
                    if (s.state == LatState::Range && st != Type::I1
                        && s.rng.lo >= 0 && (!tr.known || s.rng.hi <= tr.hi))
                    {
                        return s;
                    }
                    return LatRange::top();
                }
                case Op::Trunc:
                {
                    LatRange const s = get_r(ins.a);
                    if (s.state == LatState::Bottom)
                    {
                        return s;
                    }
                    IntRange const tr = detail::unsigned_type_range(ins.type);
                    if (s.state == LatState::Range && tr.known && s.rng.lo >= 0
                        && s.rng.hi <= tr.hi)
                    {
                        return s;
                    }
                    return LatRange::from(tr);
                }
                case Op::And:
                {
                    LatRange const a = get_r(ins.a);
                    LatRange const b = get_r(ins.b);
                    if (b.state == LatState::Range && b.rng.is_const()
                        && b.rng.lo >= 0)
                    {
                        if (a.state == LatState::Bottom)
                        {
                            return LatRange::bottom();
                        }
                        std::int64_t const hi =
                            (a.state == LatState::Range && a.rng.lo >= 0)
                                ? std::min(a.rng.hi, b.rng.lo)
                                : b.rng.lo;
                        return LatRange::from(IntRange::from_bounds(0, hi));
                    }
                    if (a.state == LatState::Range && a.rng.is_const()
                        && a.rng.lo >= 0)
                    {
                        if (b.state == LatState::Bottom)
                        {
                            return LatRange::bottom();
                        }
                        std::int64_t const hi =
                            (b.state == LatState::Range && b.rng.lo >= 0)
                                ? std::min(b.rng.hi, a.rng.lo)
                                : a.rng.lo;
                        return LatRange::from(IntRange::from_bounds(0, hi));
                    }
                    if (a.state == LatState::Bottom
                        || b.state == LatState::Bottom)
                    {
                        return LatRange::bottom();
                    }
                    return LatRange::top();
                }
                case Op::LShr:
                {
                    LatRange const a = get_r(ins.a);
                    LatRange const b = get_r(ins.b);
                    if (a.state == LatState::Bottom
                        || b.state == LatState::Bottom)
                    {
                        return LatRange::bottom();
                    }
                    if (a.state == LatState::Range && a.rng.is_non_negative()
                        && b.state == LatState::Range && b.rng.is_const()
                        && b.rng.lo >= 0 && b.rng.lo < 63)
                    {
                        return LatRange::from(
                            IntRange::from_bounds(
                                a.rng.lo >> b.rng.lo,
                                a.rng.hi >> b.rng.lo
                            )
                        );
                    }
                    return LatRange::top();
                }
                case Op::Shl:
                {
                    LatRange const a = get_r(ins.a);
                    LatRange const b = get_r(ins.b);
                    if (a.state == LatState::Bottom
                        || b.state == LatState::Bottom)
                    {
                        return LatRange::bottom();
                    }
                    if (a.state == LatState::Range && a.rng.is_non_negative()
                        && b.state == LatState::Range && b.rng.is_const()
                        && b.rng.lo >= 0 && b.rng.lo <= 16
                        && a.rng.hi <= (1LL << 45))
                    {
                        return LatRange::from(
                            IntRange::from_bounds(
                                a.rng.lo << b.rng.lo,
                                a.rng.hi << b.rng.lo
                            )
                        );
                    }
                    return LatRange::top();
                }
                case Op::Add:
                {
                    LatRange const a = get_r(ins.a);
                    LatRange const b = get_r(ins.b);
                    if (a.state == LatState::Bottom
                        || b.state == LatState::Bottom)
                    {
                        return LatRange::bottom();
                    }
                    if (a.state == LatState::Range && b.state == LatState::Range
                        && a.rng.lo >= -1'000'000'000'000LL
                        && a.rng.hi <= 1'000'000'000'000LL
                        && b.rng.lo >= -1'000'000'000'000LL
                        && b.rng.hi <= 1'000'000'000'000LL)
                    {
                        return LatRange::from(
                            IntRange::from_bounds(
                                a.rng.lo + b.rng.lo,
                                a.rng.hi + b.rng.hi
                            )
                        );
                    }
                    return LatRange::top();
                }
                case Op::Mul:
                {
                    LatRange const a = get_r(ins.a);
                    LatRange const b = get_r(ins.b);
                    if (a.state == LatState::Bottom
                        || b.state == LatState::Bottom)
                    {
                        return LatRange::bottom();
                    }
                    if (a.state == LatState::Range && b.state == LatState::Range
                        && a.rng.lo >= 0 && b.rng.lo >= 0
                        && a.rng.hi <= 1'000'000'000LL
                        && b.rng.hi <= 1'000'000'000LL)
                    {
                        return LatRange::from(
                            IntRange::from_bounds(
                                a.rng.lo * b.rng.lo,
                                a.rng.hi * b.rng.hi
                            )
                        );
                    }
                    return LatRange::top();
                }
                default:
                    return LatRange::top();
            }
        };

        // Run fixpoint until stable (up to 8 passes; monotone widening on
        // lattice).
        for (int pass = 0; pass < 8; ++pass)
        {
            bool changed = false;
            for (BlockId b : cfg.rpo)
            {
                for (InstId id : func.blocks[b].insts)
                {
                    Inst const& ins = func.insts[id];
                    if (ins.op == Op::Store)
                    {
                        ValueId const a = trace_alloca(ins.a, trace_alloca, 0);
                        if (a < trackable.size() && trackable[a])
                        {
                            LatRange vr = get_r(ins.b);
                            if (vr.state == LatState::Range && vr.rng.lo < 0)
                            {
                                vr = LatRange::top();
                            }
                            LatRange const j = LatRange::join(alloc_rng[a], vr);
                            if (!(j == alloc_rng[a]))
                            {
                                alloc_rng[a] = j;
                                changed      = true;
                            }
                        }
                        continue;
                    }
                    if (ins.dst == invalid_id || ins.dst >= val_rng.size()
                        || !is_int(ins.type))
                    {
                        continue;
                    }
                    LatRange const nr = eval_val(ins);
                    LatRange const j  = LatRange::join(val_rng[ins.dst], nr);
                    if (!(j == val_rng[ins.dst]))
                    {
                        val_rng[ins.dst] = j;
                        changed          = true;
                    }
                }
            }
            if (!changed)
            {
                break;
            }
        }

        // Narrow any LShr(I64, x, c) where x is proven in [0, 0xFFFFFFFF]!
        std::vector<ValueId> repl(func.values.size(), invalid_id);
        bool                 changed  = false;
        bool                 has_repl = false;

        for (BlockId b = 0; b < func.blocks.size(); ++b)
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
                if (ins.op == Op::LShr && ins.type == Type::I64
                    && ins.dst < repl.size())
                {
                    LatRange const ra = get_r(ins.a);
                    LatRange const rb = get_r(ins.b);
                    if (ra.state == LatState::Range && ra.rng.is_non_negative()
                        && ra.rng.hi <= 0xFFFFFFFFLL
                        && rb.state == LatState::Range && rb.rng.is_const()
                        && rb.rng.lo >= 0 && rb.rng.lo < 32)
                    {
                        ValueId const t32 = emit(
                            Inst{
                                .op   = Op::Trunc,
                                .type = Type::I32,
                                .a    = ins.a,
                            }
                        );
                        ValueId const shc = emit(
                            Inst{
                                .op   = Op::IConst,
                                .type = Type::I32,
                                .imm  = rb.rng.lo,
                            }
                        );
                        ValueId const sh32 = emit(
                            Inst{
                                .op   = Op::LShr,
                                .type = Type::I32,
                                .a    = t32,
                                .b    = shc,
                            }
                        );
                        ValueId const ext = emit(
                            Inst{
                                .op   = Op::ZExt,
                                .type = Type::I64,
                                .a    = sh32,
                            }
                        );
                        repl[ins.dst] = ext;
                        has_repl      = true;
                        changed       = true;
                        continue;
                    }
                }
                out.push_back(id);
            }
            func.blocks[b].insts = std::move(out);
        }

        if (has_repl)
        {
            for (BlockId b = 0; b < func.blocks.size(); ++b)
            {
                for (InstId id : func.blocks[b].insts)
                {
                    detail::visit_slots(
                        func,
                        func.insts[id],
                        [&](std::uint32_t& slot, std::uint32_t) noexcept
                        {
                            int guard = 0;
                            while (slot < repl.size()
                                   && repl[slot] != invalid_id && ++guard < 64)
                            {
                                slot = repl[slot];
                            }
                        }
                    );
                }
            }
        }
        return changed;
    }

}  // namespace light::codegen
