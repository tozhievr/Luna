export module light.cg.x64.ra;

import std;
export import light.cg.x64;

export namespace light::codegen::x64
{
    namespace detail
    {
        struct RARange
        {
            std::uint32_t begin = 0;
            std::uint32_t end   = 0;
        };

        struct RABlockSets
        {
            BitSet use;
            BitSet def;
            BitSet live_in;
            BitSet live_out;
        };

        struct RAState
        {
            MFunc&                                       func;
            ABI const&                                   abi;
            std::uint32_t                                vreg_count = 0;
            std::vector<std::uint32_t>                   block_first;
            std::vector<std::uint32_t>                   block_last;
            std::array<std::vector<RARange>, phys_count> busy;
            std::vector<std::uint32_t>                   order;
            std::vector<std::uint32_t>                   active;

            void add_busy(
                std::uint32_t reg,
                std::uint32_t begin,
                std::uint32_t end
            )
            {
                busy[reg].push_back(RARange{begin, end});
            }

            void normalize_ranges()
            {
                for (std::uint32_t reg = 0; reg < phys_count; ++reg)
                {
                    auto& list = busy[reg];
                    if (list.empty())
                    {
                        continue;
                    }
                    std::sort(
                        list.begin(),
                        list.end(),
                        [](RARange a, RARange b) noexcept
                        {
                            return (a.begin != b.begin) ? (a.begin < b.begin)
                                                        : (a.end < b.end);
                        }
                    );
                    std::size_t out = 0;
                    for (std::size_t i = 1; i < list.size(); ++i)
                    {
                        if (list[i].begin <= list[out].end)
                        {
                            if (list[i].end > list[out].end)
                            {
                                list[out].end = list[i].end;
                            }
                        }
                        else
                        {
                            list[++out] = list[i];
                        }
                    }
                    list.resize(out + 1u);
                }
            }

            [[nodiscard]] bool phys_is_busy(
                std::uint32_t reg,
                std::uint32_t begin,
                std::uint32_t end
            ) const noexcept
            {
                auto const& list = busy[reg];
                std::size_t low  = 0;
                std::size_t high = list.size();
                while (low < high)
                {
                    std::size_t const mid = (low + high) / 2u;
                    if (list[mid].end < begin)
                    {
                        low = mid + 1u;
                    }
                    else
                    {
                        high = mid;
                    }
                }
                return low < list.size() && list[low].begin <= end;
            }
        };

        template <typename Fn>
        inline void for_each_reg(MInst const& inst, Fn&& visit)
        {
            MOpInfo const& info = mop_info(inst.op);
            for (std::uint32_t i = 0; i < 3u; ++i)
            {
                MOperand const& op = inst.ops[i];
                if (op.kind == OKind::Mem)
                {
                    if (op.base_kind == MBase::Reg && op.reg != noreg)
                    {
                        visit(op.reg, false, true);
                    }
                    if (op.index != noreg)
                    {
                        visit(op.index, false, true);
                    }
                }
                else if (op.kind == OKind::Reg)
                {
                    Role const r = info.roles[i];
                    visit(
                        op.reg,
                        r == Role::D || r == Role::M,
                        r == Role::U || r == Role::M
                    );
                }
            }
        }

        template <typename Fn>
        inline void for_each_set_bit(BitSet const& bs, Fn&& fn)
        {
            auto const words = bs.words();
            for (std::size_t wi = 0; wi < words.size(); ++wi)
            {
                std::uint64_t w = words[wi];
                while (w != 0)
                {
                    unsigned const tz =
                        static_cast<unsigned>(std::countr_zero(w));
                    std::uint32_t const bit =
                        static_cast<std::uint32_t>(wi * 64u + tz);
                    if (bit < bs.bit_count())
                    {
                        fn(bit);
                    }
                    w &= (w - 1ull);
                }
            }
        }

        inline std::uint32_t candidate_registers(
            ABI const&                     abi,
            bool                           xmm,
            std::array<std::uint32_t, 16>& out
        ) noexcept
        {
            std::uint32_t count = 0;
            for (int pass = 0; pass < 2; ++pass)
            {
                for (std::uint32_t i = 0; i < 16u; ++i)
                {
                    std::uint32_t const reg = xmm ? (XMM0 + i) : i;
                    bool const          allowed =
                        xmm ? (((abi.allocatable_xmm >> i) & 1u) != 0)
                            : (((abi.allocatable_gpr >> reg) & 1u) != 0);
                    bool const saved = ((abi.callee_saved >> reg) & 1u) != 0;
                    if (allowed && saved == (pass == 1))
                    {
                        out[count++] = reg;
                    }
                }
            }
            return count;
        }

        inline void allocate_intervals(RAState& state)
        {
            MFunc&                        func = state.func;
            std::array<std::uint32_t, 16> gpr_cands{};
            std::array<std::uint32_t, 16> xmm_cands{};
            std::uint32_t const           gpr_count =
                candidate_registers(state.abi, false, gpr_cands);
            std::uint32_t const xmm_count =
                candidate_registers(state.abi, true, xmm_cands);

            state.order.clear();
            state.order.reserve(state.vreg_count);
            for (std::uint32_t i = 0; i < state.vreg_count; ++i)
            {
                if (func.vregs[i].start != invalid_id)
                {
                    state.order.push_back(i);
                }
            }
            std::stable_sort(
                state.order.begin(),
                state.order.end(),
                [&](std::uint32_t a, std::uint32_t b) noexcept
                {
                    return func.vregs[a].start < func.vregs[b].start;
                }
            );

            state.active.clear();
            for (std::uint32_t id : state.order)
            {
                VReg&                current = func.vregs[id];
                std::uint32_t const* cands =
                    current.is_xmm ? xmm_cands.data() : gpr_cands.data();
                std::uint32_t const cand_count =
                    current.is_xmm ? xmm_count : gpr_count;
                std::uint32_t chosen    = noreg;
                std::uint32_t used_mask = 0;

                for (std::size_t i = 0; i < state.active.size();)
                {
                    if (func.vregs[state.active[i]].end < current.start)
                    {
                        state.active[i] = state.active.back();
                        state.active.pop_back();
                    }
                    else
                    {
                        used_mask |= reg_mask(
                            static_cast<std::uint32_t>(
                                func.vregs[state.active[i]].assigned
                            )
                        );
                        ++i;
                    }
                }

                if (current.hint != noreg)
                {
                    std::uint32_t hint = current.hint;
                    if (is_virtual(hint))
                    {
                        VReg const& other = func.vregs[hint - vreg_base];
                        hint = other.assigned >= 0
                                   ? static_cast<std::uint32_t>(other.assigned)
                                   : noreg;
                    }
                    if (hint != noreg && hint < phys_count
                        && is_xmm(hint) == current.is_xmm
                        && (used_mask & reg_mask(hint)) == 0
                        && !state
                                .phys_is_busy(hint, current.start, current.end))
                    {
                        for (std::uint32_t i = 0; i < cand_count; ++i)
                        {
                            if (cands[i] == hint)
                            {
                                chosen = hint;
                                break;
                            }
                        }
                    }
                }

                for (std::uint32_t i = 0; chosen == noreg && i < cand_count;
                     ++i)
                {
                    std::uint32_t const reg = cands[i];
                    if ((used_mask & reg_mask(reg)) == 0
                        && !state.phys_is_busy(reg, current.start, current.end))
                    {
                        chosen = reg;
                    }
                }

                if (chosen == noreg)
                {
                    std::uint32_t victim     = invalid_id;
                    std::uint32_t victim_end = current.end;
                    for (std::size_t i = 0; i < state.active.size(); ++i)
                    {
                        VReg const& other      = func.vregs[state.active[i]];
                        bool        compatible = false;
                        for (std::uint32_t c = 0; c < cand_count; ++c)
                        {
                            compatible |=
                                (cands[c]
                                 == static_cast<std::uint32_t>(other.assigned));
                        }
                        if (compatible && other.end > victim_end
                            && !state.phys_is_busy(
                                static_cast<std::uint32_t>(other.assigned),
                                current.start,
                                current.end
                            ))
                        {
                            victim     = static_cast<std::uint32_t>(i);
                            victim_end = other.end;
                        }
                    }
                    if (victim != invalid_id)
                    {
                        VReg& spilled = func.vregs[state.active[victim]];
                        chosen = static_cast<std::uint32_t>(spilled.assigned);
                        spilled.assigned   = -1;
                        spilled.spill_slot = static_cast<std::int32_t>(
                            spilled.is_ymm   ? func.new_slot(32, 32)
                            : spilled.is_xmm ? func.new_slot(16, 16)
                                             : func.new_slot(8, 8)
                        );
                        state.active[victim] = state.active.back();
                        state.active.pop_back();
                    }
                }

                if (chosen == noreg)
                {
                    current.assigned   = -1;
                    current.spill_slot = static_cast<std::int32_t>(
                        current.is_ymm   ? func.new_slot(32, 32)
                        : current.is_xmm ? func.new_slot(16, 16)
                                         : func.new_slot(8, 8)
                    );
                    continue;
                }
                current.assigned = static_cast<std::int32_t>(chosen);
                state.active.push_back(id);
            }
        }

        [[nodiscard]] constexpr MOperand slot_operand(
            std::int32_t slot
        ) noexcept
        {
            MOperand o{};
            o.kind      = OKind::Mem;
            o.base_kind = MBase::Frame;
            o.scale     = 1;
            o.aux       = static_cast<std::uint32_t>(slot);
            return o;
        }

        [[nodiscard]] inline bool is_spilled(
            MFunc const&  func,
            std::uint32_t reg
        ) noexcept
        {
            return is_virtual(reg) && func.vregs[reg - vreg_base].assigned < 0;
        }

        [[nodiscard]] inline std::int32_t slot_of(
            MFunc const&  func,
            std::uint32_t reg
        ) noexcept
        {
            return func.vregs[reg - vreg_base].spill_slot;
        }

        [[nodiscard]] inline bool vreg_is_xmm(
            MFunc const&  func,
            std::uint32_t reg
        ) noexcept
        {
            return func.vregs[reg - vreg_base].is_xmm;
        }

        [[nodiscard]] inline std::uint32_t resolve_reg(
            MFunc const&  func,
            std::uint32_t reg
        ) noexcept
        {
            if (is_virtual(reg))
            {
                VReg const& v = func.vregs[reg - vreg_base];
                if (v.assigned >= 0)
                {
                    return static_cast<std::uint32_t>(v.assigned);
                }
            }
            return reg;
        }

        [[nodiscard]] constexpr MInst simple_inst(
            MOp           op,
            std::uint32_t width,
            MOperand      a,
            MOperand      b
        ) noexcept
        {
            MInst inst{};
            inst.op     = op;
            inst.width  = static_cast<std::uint8_t>(width);
            inst.ops[0] = a;
            inst.ops[1] = b;
            return inst;
        }

        [[nodiscard]] inline bool vreg_is_ymm(
            MFunc const&  func,
            std::uint32_t reg
        ) noexcept
        {
            return func.vregs[reg - vreg_base].is_ymm;
        }

        [[nodiscard]] inline MInst load_spill(
            MFunc const&  func,
            std::uint32_t scratch,
            std::uint32_t vreg
        ) noexcept
        {
            return vreg_is_ymm(func, vreg)
                       ? simple_inst(
                             MOp::MOVDQU,
                             32,
                             op_reg(scratch),
                             slot_operand(slot_of(func, vreg))
                         )
                   : vreg_is_xmm(func, vreg)
                       ? simple_inst(
                             MOp::MOVUPS,
                             16,
                             op_reg(scratch),
                             slot_operand(slot_of(func, vreg))
                         )
                       : simple_inst(
                             MOp::MOV,
                             8,
                             op_reg(scratch),
                             slot_operand(slot_of(func, vreg))
                         );
        }

        [[nodiscard]] inline MInst store_spill(
            MFunc const&  func,
            std::uint32_t scratch,
            std::uint32_t vreg
        ) noexcept
        {
            return vreg_is_ymm(func, vreg)
                       ? simple_inst(
                             MOp::MOVDQU,
                             32,
                             slot_operand(slot_of(func, vreg)),
                             op_reg(scratch)
                         )
                   : vreg_is_xmm(func, vreg)
                       ? simple_inst(
                             MOp::MOVUPS,
                             16,
                             slot_operand(slot_of(func, vreg)),
                             op_reg(scratch)
                         )
                       : simple_inst(
                             MOp::MOV,
                             8,
                             slot_operand(slot_of(func, vreg)),
                             op_reg(scratch)
                         );
        }

        [[nodiscard]] constexpr bool op_allows_memory_source(MOp op) noexcept
        {
            switch (op)
            {
                case MOp::ADD:
                case MOp::SUB:
                case MOp::AND:
                case MOp::OR:
                case MOp::XOR:
                case MOp::CMP:
                case MOp::IMUL2:
                case MOp::CMOVCC:
                case MOp::MOVZX:
                case MOp::MOVSX:
                case MOp::ADDS:
                case MOp::SUBS:
                case MOp::MULS:
                case MOp::DIVS:
                case MOp::UCOMIS:
                case MOp::CVTSI2S:
                case MOp::CVTTS2SI:
                case MOp::CVTS2S:
                    return true;
                default:
                    return false;
            }
        }

        [[nodiscard]] constexpr bool op_allows_memory_dest(MOp op) noexcept
        {
            switch (op)
            {
                case MOp::ADD:
                case MOp::SUB:
                case MOp::AND:
                case MOp::OR:
                case MOp::XOR:
                case MOp::CMP:
                case MOp::TEST:
                case MOp::NEG:
                case MOp::NOT:
                case MOp::SHL:
                case MOp::SHR:
                case MOp::SAR:
                case MOp::XCHG:
                case MOp::XADD:
                case MOp::CMPXCHG:
                    return true;
                default:
                    return false;
            }
        }

        inline void push_inst(std::vector<MInst>& out, MInst const& inst)
        {
            if (((inst.op == MOp::MOV && inst.width == 8)
                 || inst.op == MOp::MOVAPS)
                && inst.ops[0].kind == OKind::Reg
                && inst.ops[1].kind == OKind::Reg
                && inst.ops[0].reg == inst.ops[1].reg)
            {
                return;
            }
            out.push_back(inst);
        }

        inline void rewrite_inst(
            MFunc const&        func,
            std::vector<MInst>& out,
            MInst const&        original
        )
        {
            MInst          inst     = original;
            MOpInfo const& info     = mop_info(inst.op);
            std::uint32_t  gpr_next = 0;
            std::uint32_t  xmm_next = 0;

            struct MapEntry
            {
                std::uint32_t vreg    = 0;
                std::uint32_t scratch = 0;
                bool          load    = false;
                bool          store   = false;
            };

            std::array<MapEntry, 4> map{};
            std::uint32_t           map_count = 0;

            // Fast paths for plain copies.
            if ((inst.op == MOp::MOV && inst.width == 8)
                || inst.op == MOp::MOVAPS)
            {
                MOperand const& dst = inst.ops[0];
                MOperand const& src = inst.ops[1];
                bool const      dst_spilled =
                    dst.kind == OKind::Reg && is_spilled(func, dst.reg);
                bool const src_spilled =
                    src.kind == OKind::Reg && is_spilled(func, src.reg);
                bool const xmm = (inst.op == MOp::MOVAPS);
                if (dst.kind == OKind::Reg && src.kind == OKind::Reg
                    && (dst_spilled || src_spilled))
                {
                    bool const          ymm = xmm && inst.width == 32u;
                    std::uint32_t const sc  = xmm ? xscratch0 : scratch0;
                    MOp const           mv  = ymm   ? MOp::MOVDQU
                                              : xmm ? MOp::MOVUPS
                                                    : MOp::MOV;
                    std::uint32_t const mw  = ymm ? 32u : (xmm ? 16u : 8u);
                    if (dst_spilled && src_spilled)
                    {
                        push_inst(
                            out,
                            simple_inst(
                                mv,
                                mw,
                                op_reg(sc),
                                slot_operand(slot_of(func, src.reg))
                            )
                        );
                        push_inst(
                            out,
                            simple_inst(
                                mv,
                                mw,
                                slot_operand(slot_of(func, dst.reg)),
                                op_reg(sc)
                            )
                        );
                    }
                    else if (dst_spilled)
                    {
                        push_inst(
                            out,
                            simple_inst(
                                mv,
                                mw,
                                slot_operand(slot_of(func, dst.reg)),
                                op_reg(resolve_reg(func, src.reg))
                            )
                        );
                    }
                    else
                    {
                        push_inst(
                            out,
                            simple_inst(
                                mv,
                                mw,
                                op_reg(resolve_reg(func, dst.reg)),
                                slot_operand(slot_of(func, src.reg))
                            )
                        );
                    }
                    return;
                }
                if (dst.kind == OKind::Reg && dst_spilled
                    && src.kind == OKind::Imm
                    && src.imm >= std::numeric_limits<std::int32_t>::min()
                    && src.imm <= std::numeric_limits<std::int32_t>::max()
                    && !xmm)
                {
                    push_inst(
                        out,
                        simple_inst(
                            MOp::MOV,
                            8,
                            slot_operand(slot_of(func, dst.reg)),
                            src
                        )
                    );
                    return;
                }
            }

            // Operand folding of spilled values into memory operands.
            {
                MOperand&  dst = inst.ops[0];
                MOperand&  src = inst.ops[1];
                bool const dst_spilled =
                    dst.kind == OKind::Reg && is_spilled(func, dst.reg);
                bool const src_spilled =
                    src.kind == OKind::Reg && is_spilled(func, src.reg);
                if (src_spilled && !dst_spilled && dst.kind == OKind::Reg
                    && op_allows_memory_source(inst.op))
                {
                    src = slot_operand(slot_of(func, src.reg));
                }
                else if (
                    dst_spilled && op_allows_memory_dest(inst.op)
                    && (src.kind == OKind::Imm || src.kind == OKind::None
                        || (src.kind == OKind::Reg
                            && !is_spilled(func, src.reg)))
                )
                {
                    dst = slot_operand(slot_of(func, dst.reg));
                }
            }

            // Memory operands: base and index.
            for (std::uint32_t i = 0; i < 3u; ++i)
            {
                MOperand& op = inst.ops[i];
                if (op.kind != OKind::Mem)
                {
                    continue;
                }
                bool base_spilled =
                    (op.base_kind == MBase::Reg && is_spilled(func, op.reg));
                bool index_spilled =
                    (op.index != noreg && is_spilled(func, op.index));
                std::uint32_t other_spills = 0;
                for (std::uint32_t other = 0; other < 3u; ++other)
                {
                    if (other != i && inst.ops[other].kind == OKind::Reg
                        && is_spilled(func, inst.ops[other].reg))
                    {
                        ++other_spills;
                    }
                }
                if (base_spilled && index_spilled && other_spills != 0)
                {
                    MOperand folded{};
                    folded.kind      = OKind::Mem;
                    folded.base_kind = MBase::Reg;
                    folded.reg       = scratch0;
                    folded.index     = scratch1;
                    folded.scale     = op.scale;
                    folded.imm       = op.imm;
                    push_inst(out, load_spill(func, scratch0, op.reg));
                    push_inst(out, load_spill(func, scratch1, op.index));
                    push_inst(
                        out,
                        simple_inst(MOp::LEA, 8, op_reg(scratch0), folded)
                    );
                    op.reg        = scratch0;
                    op.index      = noreg;
                    op.scale      = 1;
                    op.imm        = 0;
                    gpr_next      = 1;
                    base_spilled  = false;
                    index_spilled = false;
                }
                if (base_spilled)
                {
                    std::uint32_t const sc =
                        (gpr_next++ == 0) ? scratch0 : scratch1;
                    push_inst(out, load_spill(func, sc, op.reg));
                    op.reg = sc;
                }
                if (index_spilled)
                {
                    std::uint32_t const sc =
                        (gpr_next++ == 0) ? scratch0 : scratch1;
                    push_inst(out, load_spill(func, sc, op.index));
                    op.index = sc;
                }
            }

            // Remaining register operands.
            for (std::uint32_t i = 0; i < 3u; ++i)
            {
                MOperand& op = inst.ops[i];
                if (op.kind != OKind::Reg)
                {
                    continue;
                }
                Role const          role = info.roles[i];
                std::uint32_t const reg  = op.reg;
                if (!is_spilled(func, reg))
                {
                    op.reg = resolve_reg(func, reg);
                    continue;
                }
                std::uint32_t sc = noreg;
                for (std::uint32_t m = 0; m < map_count; ++m)
                {
                    if (map[m].vreg == reg)
                    {
                        sc = map[m].scratch;
                        map[m].load |= (role == Role::U || role == Role::M);
                        map[m].store |= (role == Role::D || role == Role::M);
                    }
                }
                if (sc == noreg)
                {
                    sc = vreg_is_xmm(func, reg)
                             ? ((xmm_next++ == 0) ? xscratch0 : xscratch1)
                             : ((gpr_next++ == 0) ? scratch0 : scratch1);
                    map[map_count++] = MapEntry{
                        reg,
                        sc,
                        role == Role::U || role == Role::M,
                        role == Role::D || role == Role::M
                    };
                }
                op.reg = sc;
            }

            for (std::uint32_t m = 0; m < map_count; ++m)
            {
                if (map[m].load)
                {
                    push_inst(
                        out,
                        load_spill(func, map[m].scratch, map[m].vreg)
                    );
                }
            }
            for (auto& op : inst.ops)
            {
                if (op.kind == OKind::Mem)
                {
                    if (op.base_kind == MBase::Reg)
                    {
                        op.reg = resolve_reg(func, op.reg);
                    }
                    if (op.index != noreg)
                    {
                        op.index = resolve_reg(func, op.index);
                    }
                }
            }
            push_inst(out, inst);
            for (std::uint32_t m = 0; m < map_count; ++m)
            {
                if (map[m].store)
                {
                    push_inst(
                        out,
                        store_spill(func, map[m].scratch, map[m].vreg)
                    );
                }
            }
        }
    }  // namespace detail

    inline bool allocate(X64Context& context, MFunc& func)
    {
        (void)context;
        auto const block_count = static_cast<std::uint32_t>(func.blocks.size());
        auto const vreg_count  = static_cast<std::uint32_t>(func.vregs.size());

        detail::RAState state{func, *func.abi, vreg_count};
        state.block_first.assign(block_count + 1u, 0u);
        state.block_last.assign(block_count + 1u, 0u);

        for (auto& v : func.vregs)
        {
            v.start      = invalid_id;
            v.end        = 0;
            v.assigned   = -1;
            v.spill_slot = -1;
        }

        // Numbering.
        std::uint32_t total = 0;
        for (std::uint32_t block : func.layout)
        {
            state.block_first[block] = total;
            total +=
                static_cast<std::uint32_t>(func.blocks[block].insts.size());
            state.block_last[block] = total - 1u;
        }

        // Liveness.
        std::vector<detail::RABlockSets> sets(block_count);
        for (auto& s : sets)
        {
            s.use.reset_size(vreg_count);
            s.def.reset_size(vreg_count);
            s.live_in.reset_size(vreg_count);
            s.live_out.reset_size(vreg_count);
        }
        for (std::uint32_t block : func.layout)
        {
            auto& bs = sets[block];
            for (MInst const& inst : func.blocks[block].insts)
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

        // Intervals.
        for (std::uint32_t block : func.layout)
        {
            std::uint32_t const first = state.block_first[block];
            std::uint32_t const last  = state.block_last[block];
            detail::for_each_set_bit(
                sets[block].live_in,
                [&](std::uint32_t id) noexcept
                {
                    VReg&               v = func.vregs[id];
                    std::uint32_t const p = first * 2u;
                    v.start               = std::min(v.start, p);
                    v.end                 = std::max(v.end, p);
                }
            );
            detail::for_each_set_bit(
                sets[block].live_out,
                [&](std::uint32_t id) noexcept
                {
                    VReg&               v = func.vregs[id];
                    std::uint32_t const p = last * 2u + 1u;
                    v.start               = std::min(v.start, p);
                    v.end                 = std::max(v.end, p);
                }
            );
            auto const& insts = func.blocks[block].insts;
            for (std::uint32_t i = 0; i < insts.size(); ++i)
            {
                std::uint32_t const pos = first + i;
                detail::for_each_reg(
                    insts[i],
                    [&](std::uint32_t reg, bool is_def, bool is_use) noexcept
                    {
                        if (!is_virtual(reg))
                        {
                            return;
                        }
                        VReg& v = func.vregs[reg - vreg_base];
                        if (is_use)
                        {
                            std::uint32_t const p = pos * 2u;
                            v.start               = std::min(v.start, p);
                            v.end                 = std::max(v.end, p);
                        }
                        if (is_def)
                        {
                            std::uint32_t const p = pos * 2u + 1u;
                            v.start               = std::min(v.start, p);
                            v.end                 = std::max(v.end, p);
                        }
                    }
                );
            }
        }

        // Physical register busy ranges.
        for (std::uint32_t block : func.layout)
        {
            std::uint32_t const first     = state.block_first[block];
            std::uint32_t       live_mask = 0;
            std::array<std::uint32_t, phys_count> live_end{};

            auto phys_def = [&](std::uint32_t reg, std::uint32_t pos)
            {
                std::uint32_t const p = pos * 2u + 1u;
                if ((live_mask & reg_mask(reg)) != 0)
                {
                    state.add_busy(reg, p, live_end[reg]);
                    live_mask &= ~reg_mask(reg);
                }
                else
                {
                    state.add_busy(reg, p, p);
                }
            };
            auto phys_use = [&](std::uint32_t reg, std::uint32_t pos) noexcept
            {
                if ((live_mask & reg_mask(reg)) == 0)
                {
                    live_mask |= reg_mask(reg);
                    live_end[reg] = pos * 2u;
                }
            };

            auto const& insts = func.blocks[block].insts;
            for (std::size_t i = insts.size(); i-- > 0;)
            {
                MInst const&        inst = insts[i];
                std::uint32_t const pos = first + static_cast<std::uint32_t>(i);
                detail::for_each_reg(
                    inst,
                    [&](std::uint32_t reg, bool is_def, bool)
                    {
                        if (reg < phys_count && is_def)
                        {
                            phys_def(reg, pos);
                        }
                    }
                );
                for (std::uint32_t reg = 0; reg < phys_count; ++reg)
                {
                    if ((inst.imp_defs & reg_mask(reg)) != 0)
                    {
                        phys_def(reg, pos);
                    }
                }
                detail::for_each_reg(
                    inst,
                    [&](std::uint32_t reg, bool, bool is_use) noexcept
                    {
                        if (reg < phys_count && is_use)
                        {
                            phys_use(reg, pos);
                        }
                    }
                );
                for (std::uint32_t reg = 0; reg < phys_count; ++reg)
                {
                    if ((inst.imp_uses & reg_mask(reg)) != 0)
                    {
                        phys_use(reg, pos);
                    }
                }
            }
            for (std::uint32_t reg = 0; reg < phys_count; ++reg)
            {
                if ((live_mask & reg_mask(reg)) != 0)
                {
                    state.add_busy(reg, first * 2u, live_end[reg]);
                }
            }
        }
        state.normalize_ranges();

        // Hints from copies.
        for (std::uint32_t block : func.layout)
        {
            for (MInst const& inst : func.blocks[block].insts)
            {
                if (!((inst.op == MOp::MOV && inst.width == 8)
                      || inst.op == MOp::MOVAPS)
                    || inst.ops[0].kind != OKind::Reg
                    || inst.ops[1].kind != OKind::Reg)
                {
                    continue;
                }
                for (std::uint32_t side = 0; side < 2u; ++side)
                {
                    std::uint32_t const mine  = inst.ops[side].reg;
                    std::uint32_t const other = inst.ops[1u - side].reg;
                    if (is_virtual(mine)
                        && func.vregs[mine - vreg_base].hint == noreg)
                    {
                        func.vregs[mine - vreg_base].hint = other;
                    }
                }
            }
        }

        detail::allocate_intervals(state);

        // Rewrite.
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
