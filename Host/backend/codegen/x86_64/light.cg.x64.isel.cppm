export module light.cg.x64.isel;

import std;
export import light.cg.x64;

export namespace light::codegen::x64
{
    namespace detail
    {
        struct Addr
        {
            MBase         base_kind = MBase::Reg;
            ValueId       base      = invalid_id;
            ValueId       index     = invalid_id;
            std::uint8_t  scale     = 1;
            std::int64_t  disp      = 0;
            std::uint32_t aux       = 0;
        };

        struct ConstEntry
        {
            std::uint64_t low    = 0;
            std::uint64_t high   = 0;
            std::uint32_t size   = 0;
            std::uint32_t symbol = 0;
        };

        struct CopyItem
        {
            std::uint32_t dst    = 0;
            std::uint32_t src    = noreg;
            ValueId       value  = invalid_id;
            bool          is_xmm = false;
        };

        [[nodiscard]] constexpr std::uint32_t type_width(Type type) noexcept
        {
            return type == Type::I1 ? 1u : type_size(type);
        }

        [[nodiscard]] constexpr bool type_is_xmm(Type type) noexcept
        {
            return is_float(type) || is_vector(type);
        }

        [[nodiscard]] constexpr MInst make_inst(
            MOp           op,
            std::uint32_t width,
            MOperand      a = op_none(),
            MOperand      b = op_none(),
            MOperand      c = op_none()
        ) noexcept
        {
            MInst inst{};
            inst.op     = op;
            inst.width  = static_cast<std::uint8_t>(width);
            inst.ops[0] = a;
            inst.ops[1] = b;
            inst.ops[2] = c;
            return inst;
        }

        [[nodiscard]] constexpr MOperand rip_mem(
            std::uint32_t symbol,
            std::int64_t  disp = 0
        ) noexcept
        {
            MOperand o{};
            o.kind      = OKind::Mem;
            o.base_kind = MBase::Rip;
            o.scale     = 1;
            o.imm       = disp;
            o.aux       = symbol;
            return o;
        }

        [[nodiscard]] constexpr MOperand frame_mem(
            std::uint32_t slot,
            std::int64_t  disp = 0
        ) noexcept
        {
            MOperand o{};
            o.kind      = OKind::Mem;
            o.base_kind = MBase::Frame;
            o.scale     = 1;
            o.imm       = disp;
            o.aux       = slot;
            return o;
        }

        [[nodiscard]] constexpr MOperand offset_mem(
            MOperand     mem,
            std::int64_t extra
        ) noexcept
        {
            mem.imm += extra;
            return mem;
        }

        [[nodiscard]] constexpr bool add_fits_i32(
            std::int64_t  a,
            std::int64_t  b,
            std::int64_t& out
        ) noexcept
        {
            std::int64_t sum = 0;
            if (__builtin_add_overflow(a, b, &sum)
                || sum < std::numeric_limits<std::int32_t>::min()
                || sum > std::numeric_limits<std::int32_t>::max())
            {
                return false;
            }
            out = sum;
            return true;
        }

        [[nodiscard]] constexpr CC icmp_cc(ICmp cc) noexcept
        {
            constexpr std::array<CC, 10> table{
                CC::E,
                CC::NE,
                CC::L,
                CC::LE,
                CC::G,
                CC::GE,
                CC::B,
                CC::BE,
                CC::A,
                CC::AE
            };
            return table[static_cast<std::size_t>(cc)];
        }

        [[nodiscard]] constexpr ICmp icmp_swap(ICmp cc) noexcept
        {
            switch (cc)
            {
                case ICmp::SLt:
                    return ICmp::SGt;
                case ICmp::SLe:
                    return ICmp::SGe;
                case ICmp::SGt:
                    return ICmp::SLt;
                case ICmp::SGe:
                    return ICmp::SLe;
                case ICmp::ULt:
                    return ICmp::UGt;
                case ICmp::ULe:
                    return ICmp::UGe;
                case ICmp::UGt:
                    return ICmp::ULt;
                case ICmp::UGe:
                    return ICmp::ULe;
                default:
                    return cc;
            }
        }

        [[nodiscard]] constexpr bool fcmp_single(
            FCmp  cc,
            CC&   out,
            bool& swap
        ) noexcept
        {
            swap = false;
            switch (cc)
            {
                case FCmp::ONe:
                    out = CC::NE;
                    return true;
                case FCmp::OGt:
                    out = CC::A;
                    return true;
                case FCmp::OGe:
                    out = CC::AE;
                    return true;
                case FCmp::OLt:
                    out  = CC::A;
                    swap = true;
                    return true;
                case FCmp::OLe:
                    out  = CC::AE;
                    swap = true;
                    return true;
                case FCmp::Ord:
                    out = CC::NP;
                    return true;
                case FCmp::Uno:
                    out = CC::P;
                    return true;
                default:
                    return false;
            }
        }

        [[nodiscard]] constexpr bool is_lazy_op(Op op) noexcept
        {
            return op == Op::IConst || op == Op::FConst || op == Op::SymAddr
                   || op == Op::Alloca;
        }

        [[nodiscard]] constexpr std::uint32_t caller_saved_mask(
            ABI const& abi
        ) noexcept
        {
            std::uint32_t all = 0xFFFF0000u;
            for (std::uint32_t reg = 0; reg < 16u; ++reg)
            {
                if (reg != RSP && reg != RBP)
                {
                    all |= reg_mask(reg);
                }
            }
            return all & ~abi.callee_saved;
        }

        struct Selector
        {
            X64Context&                context;
            Func const&                func;
            MFunc&                     out;
            CFG                        cfg;
            ABI const&                 abi;
            std::vector<std::uint32_t> vreg_of;
            std::vector<std::uint32_t> use_count;
            std::vector<std::uint32_t> fold_count;
            std::vector<std::uint32_t> def_block;
            std::vector<std::uint32_t> block_mb;
            std::vector<std::uint32_t> alloca_slot;
            std::vector<std::uint32_t> edge_blocks;
            std::vector<ConstEntry>    constants;
            std::uint32_t              current  = 0;
            BlockId                    ir_block = 0;
            bool                       failed   = false;

            void fail(
                std::string_view message,
                DiagCode code = DiagCode::BackendInstructionSelectionFailed
            )
            {
                if (!failed)
                {
                    diag_error_code(
                        context.diag,
                        code,
                        "{}: {}",
                        context.module->symbol_name(func.symbol),
                        message
                    );
                }
                failed = true;
            }

            [[nodiscard]] Inst const& def_of(ValueId value) const noexcept
            {
                return func.insts[func.values[value].def];
            }

            void emit(MInst const& inst)
            {
                out.blocks[current].insts.push_back(inst);
            }

            void emit2(MOp op, std::uint32_t width, MOperand a, MOperand b)
            {
                emit(make_inst(op, width, a, b));
            }

            void emit1(MOp op, std::uint32_t width, MOperand a)
            {
                emit(make_inst(op, width, a));
            }

            [[nodiscard]] std::uint32_t new_vreg(bool xmm, bool ymm = false)
            {
                return out.new_vreg(xmm, ymm);
            }

            void emit_copy(std::uint32_t dst, std::uint32_t src, bool xmm)
            {
                if (dst == src)
                {
                    return;
                }
                if (xmm)
                {
                    bool const ymm =
                        (is_virtual(dst) && out.vregs[dst - vreg_base].is_ymm)
                        || (is_virtual(src)
                            && out.vregs[src - vreg_base].is_ymm);
                    emit2(
                        MOp::MOVAPS,
                        ymm ? 32u : 16u,
                        op_reg(dst),
                        op_reg(src)
                    );
                }
                else
                {
                    emit2(MOp::MOV, 8, op_reg(dst), op_reg(src));
                }
            }

            void emit_load_imm(std::uint32_t dst, std::int64_t value)
            {
                emit2(MOp::MOV, 8, op_reg(dst), op_imm(value));
            }

            [[nodiscard]] std::uint32_t const_symbol(
                std::uint64_t low,
                std::uint64_t high,
                std::uint32_t size
            )
            {
                for (auto const& e : constants)
                {
                    if (e.size == size && e.low == low && e.high == high)
                    {
                        return e.symbol;
                    }
                }
                std::array<std::uint8_t, 16> bytes{};
                std::memcpy(bytes.data(), &low, 8);
                std::memcpy(bytes.data() + 8, &high, 8);
                std::uint32_t const sym = context.mc->add_constant(
                    bytes.data(),
                    size,
                    size == 16u ? 16u : size
                );
                constants.push_back(ConstEntry{low, high, size, sym});
                return sym;
            }

            [[nodiscard]] std::uint32_t const_symbol_bytes(
                std::span<std::uint8_t const> bytes,
                std::uint32_t                 align
            )
            {
                return context.mc->add_constant(
                    bytes.data(),
                    static_cast<std::uint32_t>(bytes.size()),
                    align
                );
            }

            [[nodiscard]] std::uint32_t reg_of(ValueId value)
            {
                if (value >= func.values.size())
                {
                    fail("invalid value");
                    return vreg_base;
                }
                Inst const& def = def_of(value);
                switch (def.op)
                {
                    case Op::IConst:
                    {
                        std::uint32_t const reg = new_vreg(false);
                        emit_load_imm(reg, def.imm);
                        return reg;
                    }
                    case Op::FConst:
                    {
                        std::uint32_t const reg = new_vreg(true);
                        if (def.imm == 0)
                        {
                            emit2(MOp::XORPS, 16, op_reg(reg), op_reg(reg));
                        }
                        else
                        {
                            std::uint32_t const w =
                                (def.type == Type::F32) ? 4u : 8u;
                            std::uint32_t const sym = const_symbol(
                                static_cast<std::uint64_t>(def.imm),
                                0,
                                w
                            );
                            emit2(MOp::MOVS, w, op_reg(reg), rip_mem(sym, 0));
                        }
                        return reg;
                    }
                    case Op::SymAddr:
                    {
                        std::uint32_t const reg = new_vreg(false);
                        emit2(
                            MOp::LEA,
                            8,
                            op_reg(reg),
                            rip_mem(static_cast<std::uint32_t>(def.imm), 0)
                        );
                        return reg;
                    }
                    case Op::Alloca:
                    {
                        std::uint32_t const reg = new_vreg(false);
                        emit2(
                            MOp::LEA,
                            8,
                            op_reg(reg),
                            frame_mem(alloca_slot[value], 0)
                        );
                        return reg;
                    }
                    default:
                        if (vreg_of[value] == noreg)
                        {
                            fail(
                                "value used before its definition was selected"
                            );
                            return vreg_base;
                        }
                        return vreg_of[value];
                }
            }

            [[nodiscard]] bool imm_of(
                ValueId       value,
                std::int64_t& imm
            ) const noexcept
            {
                if (value >= func.values.size())
                {
                    return false;
                }
                Inst const& def = def_of(value);
                if (def.op != Op::IConst)
                {
                    return false;
                }
                std::int64_t val = def.imm;
                if (def.type == Type::I32)
                {
                    val = static_cast<std::int32_t>(
                        static_cast<std::uint32_t>(def.imm)
                    );
                }
                else if (def.type == Type::I16)
                {
                    val = static_cast<std::int16_t>(
                        static_cast<std::uint16_t>(def.imm)
                    );
                }
                else if (def.type == Type::I8)
                {
                    val = static_cast<std::int8_t>(
                        static_cast<std::uint8_t>(def.imm)
                    );
                }
                if (val < std::numeric_limits<std::int32_t>::min()
                    || val > std::numeric_limits<std::int32_t>::max())
                {
                    return false;
                }
                imm = val;
                return true;
            }

            [[nodiscard]] bool is_const_value(ValueId value) const noexcept
            {
                return def_of(value).op == Op::IConst;
            }

            [[nodiscard]] bool match_scaled(
                ValueId       value,
                ValueId&      index,
                std::uint8_t& scale
            ) const noexcept
            {
                Inst const&  def = def_of(value);
                std::int64_t imm = 0;
                if ((def.op != Op::Shl && def.op != Op::Mul)
                    || !imm_of(def.b, imm))
                {
                    return false;
                }
                if (def.op == Op::Shl && imm >= 1 && imm <= 3)
                {
                    scale = static_cast<std::uint8_t>(1u << imm);
                }
                else if (
                    def.op == Op::Mul && (imm == 2 || imm == 4 || imm == 8)
                )
                {
                    scale = static_cast<std::uint8_t>(imm);
                }
                else
                {
                    return false;
                }
                index = def.a;
                return true;
            }

            bool mark_folded(bool mark, ValueId value) noexcept
            {
                if (mark)
                {
                    ++fold_count[value];
                    return fold_count[value] == use_count[value];
                }
                return false;
            }

            [[nodiscard]] Addr match_addr(
                ValueId      pointer,
                std::int64_t offset,
                bool         mark
            )
            {
                Addr addr{};
                addr.disp   = offset;
                ValueId cur = pointer;
                if (context.options.opt_level == 0)
                {
                    addr.base = cur;
                    if (def_of(cur).op == Op::Alloca)
                    {
                        addr.base_kind = MBase::Frame;
                        addr.aux       = alloca_slot[cur];
                        addr.base      = invalid_id;
                    }
                    return addr;
                }
                bool cur_mark = mark;
                for (std::uint32_t depth = 0; depth < 8u; ++depth)
                {
                    Inst const&  def      = def_of(cur);
                    std::int64_t constant = 0;
                    std::int64_t sum      = 0;
                    if (def.op == Op::Bitcast
                        && (def.type == Type::Ptr || def.type == Type::I64)
                        && (func.value_type(def.a) == Type::Ptr
                            || func.value_type(def.a) == Type::I64))
                    {
                        cur_mark = mark_folded(cur_mark, cur);
                        cur      = def.a;
                        continue;
                    }
                    if (def.op == Op::Alloca)
                    {
                        addr.base_kind = MBase::Frame;
                        addr.aux       = alloca_slot[cur];
                        addr.base      = invalid_id;
                        return addr;
                    }
                    if (def.op == Op::SymAddr && addr.index == invalid_id)
                    {
                        addr.base_kind = MBase::Rip;
                        addr.aux       = static_cast<std::uint32_t>(def.imm);
                        addr.base      = invalid_id;
                        return addr;
                    }
                    if (def.op == Op::Add)
                    {
                        if (imm_of(def.b, constant)
                            && add_fits_i32(addr.disp, constant, sum))
                        {
                            addr.disp = sum;
                            cur_mark  = mark_folded(cur_mark, cur);
                            cur       = def.a;
                            continue;
                        }
                        if (imm_of(def.a, constant)
                            && add_fits_i32(addr.disp, constant, sum))
                        {
                            addr.disp = sum;
                            cur_mark  = mark_folded(cur_mark, cur);
                            cur       = def.b;
                            continue;
                        }
                        if (addr.index == invalid_id)
                        {
                            ValueId      idx      = invalid_id;
                            std::uint8_t scale    = 1;
                            bool const child_mark = mark_folded(cur_mark, cur);
                            auto       match_scaled_plus_disp =
                                [&](ValueId       cand,
                                    ValueId&      out_idx,
                                    std::uint8_t& out_scale,
                                    std::int64_t& out_disp) -> bool
                            {
                                if (match_scaled(cand, out_idx, out_scale))
                                {
                                    out_disp = 0;
                                    return true;
                                }
                                Inst const&  cdef = def_of(cand);
                                std::int64_t cimm = 0;
                                if (cdef.op == Op::Add)
                                {
                                    if (imm_of(cdef.b, cimm)
                                        && match_scaled(
                                            cdef.a,
                                            out_idx,
                                            out_scale
                                        ))
                                    {
                                        out_disp = cimm;
                                        return true;
                                    }
                                    if (imm_of(cdef.a, cimm)
                                        && match_scaled(
                                            cdef.b,
                                            out_idx,
                                            out_scale
                                        ))
                                    {
                                        out_disp = cimm;
                                        return true;
                                    }
                                }
                                return false;
                            };
                            std::int64_t extra_disp = 0;
                            if (match_scaled_plus_disp(
                                    def.b,
                                    idx,
                                    scale,
                                    extra_disp
                                )
                                && add_fits_i32(addr.disp, extra_disp, sum))
                            {
                                bool const inner_mark =
                                    mark_folded(child_mark, def.b);
                                if (extra_disp != 0)
                                {
                                    Inst const&   cdef = def_of(def.b);
                                    ValueId const sh_v =
                                        imm_of(cdef.b, extra_disp) ? cdef.a
                                                                   : cdef.b;
                                    (void)mark_folded(inner_mark, sh_v);
                                }
                                addr.disp  = sum;
                                addr.index = idx;
                                addr.scale = scale;
                                cur_mark   = child_mark;
                                cur        = def.a;
                            }
                            else if (
                                match_scaled_plus_disp(
                                    def.a,
                                    idx,
                                    scale,
                                    extra_disp
                                )
                                && add_fits_i32(addr.disp, extra_disp, sum)
                            )
                            {
                                bool const inner_mark =
                                    mark_folded(child_mark, def.a);
                                if (extra_disp != 0)
                                {
                                    Inst const&   cdef = def_of(def.a);
                                    ValueId const sh_v =
                                        imm_of(cdef.b, extra_disp) ? cdef.a
                                                                   : cdef.b;
                                    (void)mark_folded(inner_mark, sh_v);
                                }
                                addr.disp  = sum;
                                addr.index = idx;
                                addr.scale = scale;
                                cur_mark   = child_mark;
                                cur        = def.b;
                            }
                            else
                            {
                                addr.index = def.b;
                                cur_mark   = child_mark;
                                cur        = def.a;
                            }
                            continue;
                        }
                    }
                    break;
                }
                addr.base = cur;
                return addr;
            }

            [[nodiscard]] MOperand addr_operand(Addr const& addr)
            {
                MOperand mem{};
                mem.kind      = OKind::Mem;
                mem.base_kind = addr.base_kind;
                mem.scale     = addr.scale;
                mem.imm       = addr.disp;
                mem.aux       = addr.aux;
                if (addr.base_kind == MBase::Reg)
                {
                    mem.reg = reg_of(addr.base);
                }
                if (addr.index != invalid_id)
                {
                    mem.index = reg_of(addr.index);
                }
                return mem;
            }

            [[nodiscard]] bool can_fuse_compare(
                ValueId cond,
                BlockId block
            ) const noexcept
            {
                if (context.options.opt_level == 0 || cond >= func.values.size()
                    || use_count[cond] != 1u || def_block[cond] != block)
                {
                    return false;
                }
                Inst const& def = def_of(cond);
                if (def.op == Op::ICmp)
                {
                    return true;
                }
                CC   cc{};
                bool swap = false;
                return def.op == Op::FCmp
                       && fcmp_single(static_cast<FCmp>(def.cc), cc, swap);
            }

            [[nodiscard]] CC emit_compare(Inst const& cmp)
            {
                Type const operand_type = func.value_type(cmp.a);
                if (cmp.op == Op::FCmp)
                {
                    CC   cc{};
                    bool swap = false;
                    if (!fcmp_single(static_cast<FCmp>(cmp.cc), cc, swap))
                    {
                        fail("internal: compare is not fusable");
                        return CC::E;
                    }
                    std::uint32_t const w =
                        (operand_type == Type::F32) ? 4u : 8u;
                    ValueId const       left  = swap ? cmp.b : cmp.a;
                    ValueId const       right = swap ? cmp.a : cmp.b;
                    std::uint32_t const lreg  = reg_of(left);
                    std::uint32_t const rreg  = reg_of(right);
                    emit2(MOp::UCOMIS, w, op_reg(lreg), op_reg(rreg));
                    return cc;
                }
                ICmp                cc    = static_cast<ICmp>(cmp.cc);
                std::uint32_t const width = type_width(operand_type);
                ValueId             left  = cmp.a;
                ValueId             right = cmp.b;
                if (is_const_value(left) && !is_const_value(right))
                {
                    left  = cmp.b;
                    right = cmp.a;
                    cc    = icmp_swap(cc);
                }
                std::int64_t imm = 0;
                if (imm_of(right, imm))
                {
                    if (width < 8u)
                    {
                        imm = (width == 1u)   ? static_cast<std::int8_t>(imm)
                              : (width == 2u) ? static_cast<std::int16_t>(imm)
                                              : static_cast<std::int32_t>(imm);
                    }
                    if (imm == 0 && (cc == ICmp::Eq || cc == ICmp::Ne))
                    {
                        std::uint32_t const reg = reg_of(left);
                        emit2(MOp::TEST, width, op_reg(reg), op_reg(reg));
                    }
                    else
                    {
                        std::uint32_t const reg = reg_of(left);
                        emit2(MOp::CMP, width, op_reg(reg), op_imm(imm));
                    }
                }
                else
                {
                    std::uint32_t const lreg = reg_of(left);
                    std::uint32_t const rreg = reg_of(right);
                    emit2(MOp::CMP, width, op_reg(lreg), op_reg(rreg));
                }
                return icmp_cc(cc);
            }

            [[nodiscard]] CC emit_condition(ValueId cond)
            {
                if (can_fuse_compare(cond, ir_block))
                {
                    return emit_compare(def_of(cond));
                }
                std::uint32_t const reg = reg_of(cond);
                emit2(MOp::TEST, 1, op_reg(reg), op_reg(reg));
                return CC::NE;
            }

            [[nodiscard]] std::uint32_t dst_reg(Inst const& inst)
            {
                std::uint32_t const reg =
                    new_vreg(type_is_xmm(inst.type), inst.type == Type::V256);
                vreg_of[inst.dst] = reg;
                return reg;
            }

            void lower_int_binary(Inst const& inst)
            {
                std::uint32_t const width = type_width(inst.type);
                ValueId             left  = inst.a;
                ValueId             right = inst.b;
                bool const          comm =
                    (inst.op == Op::Add || inst.op == Op::Mul
                     || inst.op == Op::And || inst.op == Op::Or
                     || inst.op == Op::Xor);
                if (comm && is_const_value(left) && !is_const_value(right))
                {
                    left  = inst.b;
                    right = inst.a;
                }
                std::uint32_t const dst = dst_reg(inst);
                std::int64_t        imm = 0;

                if (inst.op == Op::Mul)
                {
                    std::uint32_t const mw = width < 4u ? 4u : width;
                    if (imm_of(right, imm))
                    {
                        if (imm > 0 && (imm & (imm - 1)) == 0)
                        {
                            emit2(
                                MOp::MOV,
                                8,
                                op_reg(dst),
                                op_reg(reg_of(left))
                            );
                            if (imm > 1)
                            {
                                emit2(
                                    MOp::SHL,
                                    mw,
                                    op_reg(dst),
                                    op_imm(
                                        std::countr_zero(
                                            static_cast<std::uint64_t>(imm)
                                        )
                                    )
                                );
                            }
                            return;
                        }
                        if (context.options.opt_level >= 1
                            && (imm == 3 || imm == 5 || imm == 9))
                        {
                            std::uint32_t const lreg = reg_of(left);
                            MOperand            mem  = op_mem_reg(lreg, 0);
                            mem.index                = lreg;
                            mem.scale = static_cast<std::uint8_t>(imm - 1);
                            emit2(MOp::LEA, mw, op_reg(dst), mem);
                            return;
                        }
                        emit(make_inst(
                            MOp::IMUL3,
                            mw,
                            op_reg(dst),
                            op_reg(reg_of(left)),
                            op_imm(imm)
                        ));
                        return;
                    }
                    std::uint32_t const rreg = reg_of(right);
                    emit2(MOp::MOV, mw, op_reg(dst), op_reg(reg_of(left)));
                    emit2(MOp::IMUL2, mw, op_reg(dst), op_reg(rreg));
                    return;
                }

                if ((inst.op == Op::Add || inst.op == Op::Sub) && width >= 4u
                    && context.options.opt_level > 0)
                {
                    if (imm_of(right, imm)
                        && imm != std::numeric_limits<std::int32_t>::min()
                        && !is_const_value(left))
                    {
                        std::int64_t const disp =
                            (inst.op == Op::Add) ? imm : -imm;
                        MOperand const mem = op_mem_reg(reg_of(left), disp);
                        emit2(MOp::LEA, width, op_reg(dst), mem);
                        return;
                    }
                    if (inst.op == Op::Add && !imm_of(right, imm)
                        && !is_const_value(left))
                    {
                        MOperand mem = op_mem_reg(reg_of(left), 0);
                        mem.index    = reg_of(right);
                        emit2(MOp::LEA, width, op_reg(dst), mem);
                        return;
                    }
                }

                MOp const           op    = inst.op == Op::Add   ? MOp::ADD
                                            : inst.op == Op::Sub ? MOp::SUB
                                            : inst.op == Op::And ? MOp::AND
                                            : inst.op == Op::Or  ? MOp::OR
                                                                 : MOp::XOR;
                std::uint32_t const mov_w = width == 4u ? 4u : 8u;
                if (imm_of(right, imm))
                {
                    if (width < 8u)
                    {
                        imm = (width == 1u)   ? static_cast<std::int8_t>(imm)
                              : (width == 2u) ? static_cast<std::int16_t>(imm)
                                              : static_cast<std::int32_t>(imm);
                    }
                    emit2(MOp::MOV, mov_w, op_reg(dst), op_reg(reg_of(left)));
                    emit2(op, width, op_reg(dst), op_imm(imm));
                }
                else
                {
                    std::uint32_t const rreg = reg_of(right);
                    emit2(MOp::MOV, mov_w, op_reg(dst), op_reg(reg_of(left)));
                    emit2(op, width, op_reg(dst), op_reg(rreg));
                }
            }

            void lower_shift(Inst const& inst)
            {
                std::uint32_t const width = type_width(inst.type);
                MOp const           op    = inst.op == Op::Shl    ? MOp::SHL
                                            : inst.op == Op::LShr ? MOp::SHR
                                                                  : MOp::SAR;
                std::uint32_t const dst   = dst_reg(inst);
                std::int64_t        imm   = 0;
                std::uint32_t const mov_w = width == 4u ? 4u : 8u;
                if (imm_of(inst.b, imm))
                {
                    emit2(MOp::MOV, mov_w, op_reg(dst), op_reg(reg_of(inst.a)));
                    emit2(
                        op,
                        width,
                        op_reg(dst),
                        op_imm(imm & (width == 8u ? 63 : 31))
                    );
                    return;
                }
                std::uint32_t const val   = reg_of(inst.a);
                std::uint32_t const count = reg_of(inst.b);
                emit2(MOp::MOV, mov_w, op_reg(dst), op_reg(val));
                emit2(MOp::MOV, 4, op_reg(RCX), op_reg(count));
                emit2(op, width, op_reg(dst), op_reg(RCX));
            }

            // d is a positive, non-power-of-two signed-32-bit immediate.
            // Form ceil(2^(64+k)/d) without requiring host 128-bit integers.
            // When the rounding error times d is at most 2^k, the error
            // after scaling any u64 dividend is strictly less than 1/d.
            bool lower_unsigned_constant(
                ValueId dividend, std::uint64_t d, bool remainder, std::uint32_t dst
            )
            {
                auto const k = std::bit_width(d) - 1;
                auto const max = std::numeric_limits<std::uint64_t>::max();
                auto const tail = ((max % d) + 1) << k;
                if (d - tail % d > (std::uint64_t{1} << k))
                    return false;
                auto const multiplier = ((max / d) << k) + tail / d + 1;
                auto const input = reg_of(dividend);
                auto const factor = new_vreg(false);
                emit_load_imm(factor, std::bit_cast<std::int64_t>(multiplier));
                emit2(MOp::MOV, 8, op_reg(RAX), op_reg(input));
                auto mul = make_inst(MOp::MUL_U, 8, op_reg(factor));
                mul.imp_uses = reg_mask(RAX);
                mul.imp_defs = reg_mask(RAX) | reg_mask(RDX);
                emit(mul);
                auto const q = remainder ? new_vreg(false) : dst;
                emit2(MOp::MOV, 8, op_reg(q), op_reg(RDX));
                emit2(MOp::SHR, 8, op_reg(q), op_imm(k));
                if (remainder)
                {
                    auto const product = new_vreg(false);
                    emit(make_inst(MOp::IMUL3, 8, op_reg(product), op_reg(q), op_imm(d)));
                    emit2(MOp::MOV, 8, op_reg(dst), op_reg(input));
                    emit2(MOp::SUB, 8, op_reg(dst), op_reg(product));
                }
                return true;
            }

            void lower_divide(Inst const& inst)
            {
                std::uint32_t const width = type_width(inst.type);
                bool const          is_signed =
                    (inst.op == Op::SDiv || inst.op == Op::SRem);
                bool const want_rem =
                    (inst.op == Op::SRem || inst.op == Op::URem);
                std::uint32_t const dst = dst_reg(inst);
                std::int64_t        imm = 0;
                if (!is_signed && context.options.opt_level >= 1
                    && imm_of(inst.b, imm) && imm > 0 && (imm & (imm - 1)) == 0)
                {
                    emit2(MOp::MOV, 8, op_reg(dst), op_reg(reg_of(inst.a)));
                    if (want_rem)
                    {
                        emit2(MOp::AND, width, op_reg(dst), op_imm(imm - 1));
                    }
                    else if (imm > 1)
                    {
                        emit2(
                            MOp::SHR,
                            width,
                            op_reg(dst),
                            op_imm(
                                std::countr_zero(
                                    static_cast<std::uint64_t>(imm)
                                )
                            )
                        );
                    }
                    return;
                }
                if (!is_signed && width == 8 && context.options.opt_level >= 2
                    && imm_of(inst.b, imm) && imm > 1
                    && lower_unsigned_constant(inst.a, imm, want_rem, dst))
                {
                    return;
                }
                std::uint32_t       left      = reg_of(inst.a);
                std::uint32_t       right     = reg_of(inst.b);
                std::uint32_t const div_width = width < 4u ? 4u : width;

                if (width < 4u)
                {
                    std::uint32_t const ext_l = new_vreg(false);
                    std::uint32_t const ext_r = new_vreg(false);
                    MInst               ext   = make_inst(
                        is_signed ? MOp::MOVSX : MOp::MOVZX,
                        width,
                        op_reg(ext_l),
                        op_reg(left)
                    );
                    ext.width2 = 4;
                    emit(ext);
                    ext.ops[0] = op_reg(ext_r);
                    ext.ops[1] = op_reg(right);
                    emit(ext);
                    left  = ext_l;
                    right = ext_r;
                }
                emit2(MOp::MOV, 8, op_reg(RAX), op_reg(left));
                if (is_signed)
                {
                    MInst sign    = make_inst(MOp::CDQ, div_width);
                    sign.imp_uses = reg_mask(RAX);
                    sign.imp_defs = reg_mask(RDX);
                    emit(sign);
                }
                else
                {
                    emit2(MOp::MOV, 4, op_reg(RDX), op_imm(0));
                }
                MInst divide = make_inst(
                    is_signed ? MOp::IDIV : MOp::DIV,
                    div_width,
                    op_reg(right)
                );
                divide.imp_uses = reg_mask(RAX) | reg_mask(RDX);
                divide.imp_defs = reg_mask(RAX) | reg_mask(RDX);
                emit(divide);
                emit2(MOp::MOV, 8, op_reg(dst), op_reg(want_rem ? RDX : RAX));
            }

            void lower_float_binary(Inst const& inst)
            {
                std::uint32_t const w   = (inst.type == Type::F32) ? 4u : 8u;
                MOp const           op  = inst.op == Op::FAdd   ? MOp::ADDS
                                          : inst.op == Op::FSub ? MOp::SUBS
                                          : inst.op == Op::FMul ? MOp::MULS
                                                                : MOp::DIVS;
                std::uint32_t const dst = dst_reg(inst);
                bool const comm = (inst.op == Op::FAdd || inst.op == Op::FMul);
                ValueId    lhs  = inst.a;
                ValueId    rhs  = inst.b;
                if (comm && def_of(lhs).op == Op::FConst
                    && def_of(rhs).op != Op::FConst)
                {
                    std::swap(lhs, rhs);
                }
                if (def_of(rhs).op == Op::FConst)
                {
                    Inst const&         fc = def_of(rhs);
                    std::uint64_t const bits =
                        (w == 4u) ? (static_cast<std::uint64_t>(fc.imm)
                                     & 0xFFFFFFFFull)
                                  : static_cast<std::uint64_t>(fc.imm);
                    std::uint32_t const sym = const_symbol(bits, 0, w);
                    emit2(MOp::MOVAPS, 16, op_reg(dst), op_reg(reg_of(lhs)));
                    emit2(op, w, op_reg(dst), rip_mem(sym, 0));
                    return;
                }
                std::uint32_t const right = reg_of(rhs);
                emit2(MOp::MOVAPS, 16, op_reg(dst), op_reg(reg_of(lhs)));
                emit2(op, w, op_reg(dst), op_reg(right));
            }

            void lower_fneg(Inst const& inst)
            {
                std::uint32_t const dst = dst_reg(inst);
                std::uint32_t const sym =
                    (inst.type == Type::F32)
                        ? const_symbol(0x80000000ull, 0, 16)
                        : const_symbol(0x8000'0000'0000'0000ull, 0, 16);
                emit2(MOp::MOVAPS, 16, op_reg(dst), op_reg(reg_of(inst.a)));
                emit2(MOp::XORPS, 16, op_reg(dst), rip_mem(sym, 0));
            }

            void lower_compare_value(Inst const& inst)
            {
                std::uint32_t const dst = dst_reg(inst);
                if (inst.op == Op::FCmp)
                {
                    CC   cc{};
                    bool swap = false;
                    if (!fcmp_single(static_cast<FCmp>(inst.cc), cc, swap))
                    {
                        std::uint32_t const w =
                            (func.value_type(inst.a) == Type::F32) ? 4u : 8u;
                        std::uint32_t const parity = new_vreg(false);
                        bool const          equal =
                            (static_cast<FCmp>(inst.cc) == FCmp::OEq);
                        std::uint32_t const left  = reg_of(inst.a);
                        std::uint32_t const right = reg_of(inst.b);
                        emit2(MOp::UCOMIS, w, op_reg(left), op_reg(right));
                        MInst set = make_inst(MOp::SETCC, 1, op_reg(dst));
                        set.cc    = equal ? CC::E : CC::NE;
                        emit(set);
                        set.ops[0] = op_reg(parity);
                        set.cc     = equal ? CC::NP : CC::P;
                        emit(set);
                        emit2(
                            equal ? MOp::AND : MOp::OR,
                            1,
                            op_reg(dst),
                            op_reg(parity)
                        );
                        emit2(MOp::MOVZX, 1, op_reg(dst), op_reg(dst));
                        return;
                    }
                    cc        = emit_compare(inst);
                    MInst set = make_inst(MOp::SETCC, 1, op_reg(dst));
                    set.cc    = cc;
                    emit(set);
                }
                else
                {
                    MInst set = make_inst(MOp::SETCC, 1, op_reg(dst));
                    set.cc    = emit_compare(inst);
                    emit(set);
                }
                emit2(MOp::MOVZX, 1, op_reg(dst), op_reg(dst));
            }

            void lower_select(Inst const& inst)
            {
                std::uint32_t const dst = dst_reg(inst);
                if (type_is_xmm(inst.type))
                {
                    std::uint32_t const cond     = reg_of(inst.a);
                    std::uint32_t const if_true  = reg_of(inst.b);
                    std::uint32_t const if_false = reg_of(inst.c);
                    std::uint32_t const mask_gpr = new_vreg(false);
                    std::uint32_t const mask     = new_vreg(true);
                    std::uint32_t const other    = new_vreg(true);
                    emit2(MOp::MOV, 4, op_reg(mask_gpr), op_reg(cond));
                    emit1(MOp::NEG, 8, op_reg(mask_gpr));
                    emit2(MOp::MOVQ_XG, 8, op_reg(mask), op_reg(mask_gpr));
                    emit2(MOp::MOVAPS, 16, op_reg(other), op_reg(mask));
                    emit2(MOp::ANDPS, 16, op_reg(mask), op_reg(if_true));
                    emit2(MOp::ANDNPS, 16, op_reg(other), op_reg(if_false));
                    emit2(MOp::ORPS, 16, op_reg(mask), op_reg(other));
                    emit2(MOp::MOVAPS, 16, op_reg(dst), op_reg(mask));
                    return;
                }
                std::uint32_t const if_true  = reg_of(inst.b);
                std::uint32_t const if_false = reg_of(inst.c);
                std::uint32_t const w =
                    type_width(inst.type) < 4u ? 4u : type_width(inst.type);
                emit2(MOp::MOV, 8, op_reg(dst), op_reg(if_false));
                CC const cc = emit_condition(inst.a);
                MInst    mv =
                    make_inst(MOp::CMOVCC, w, op_reg(dst), op_reg(if_true));
                mv.cc = cc;
                emit(mv);
            }

            void lower_cast(Inst const& inst)
            {
                Type const          type = inst.type;
                Type const          from = func.value_type(inst.a);
                std::uint32_t const dst  = dst_reg(inst);

                switch (inst.op)
                {
                    case Op::ZExt:
                    {
                        std::uint32_t const src = reg_of(inst.a);
                        if (from == Type::I32
                            || type_width(from) == type_width(type))
                        {
                            emit2(MOp::MOV, 4, op_reg(dst), op_reg(src));
                        }
                        else
                        {
                            emit(make_inst(
                                MOp::MOVZX,
                                type_width(from),
                                op_reg(dst),
                                op_reg(src)
                            ));
                        }
                        break;
                    }
                    case Op::SExt:
                    {
                        std::uint32_t const src = reg_of(inst.a);
                        if (from == Type::I1)
                        {
                            emit2(MOp::MOVZX, 1, op_reg(dst), op_reg(src));
                            emit1(
                                MOp::NEG,
                                type_width(type) == 8u ? 8u : 4u,
                                op_reg(dst)
                            );
                        }
                        else
                        {
                            MInst ext = make_inst(
                                MOp::MOVSX,
                                type_width(from),
                                op_reg(dst),
                                op_reg(src)
                            );
                            ext.width2 = (type_width(type) == 8u) ? 8 : 4;
                            emit(ext);
                        }
                        break;
                    }
                    case Op::Trunc:
                    {
                        std::uint32_t const src = reg_of(inst.a);
                        emit2(
                            MOp::MOV,
                            (from == Type::I64 || from == Type::Ptr) ? 8u : 4u,
                            op_reg(dst),
                            op_reg(src)
                        );
                        if (type == Type::I1)
                        {
                            emit2(MOp::AND, 4, op_reg(dst), op_imm(1));
                        }
                        break;
                    }
                    case Op::SIToFP:
                    case Op::UIToFP:
                    {
                        std::uint32_t       source    = reg_of(inst.a);
                        std::uint32_t const int_width = type_width(from);
                        std::uint32_t       src_width = 4;
                        if (int_width < 4u)
                        {
                            std::uint32_t const extended = new_vreg(false);
                            MInst               ext      = make_inst(
                                inst.op == Op::SIToFP ? MOp::MOVSX : MOp::MOVZX,
                                int_width,
                                op_reg(extended),
                                op_reg(source)
                            );
                            ext.width2 = 4;
                            emit(ext);
                            source = extended;
                        }
                        else if (int_width == 8u)
                        {
                            src_width = 8;
                        }
                        else if (inst.op == Op::UIToFP)
                        {
                            std::uint32_t const extended = new_vreg(false);
                            emit2(
                                MOp::MOV,
                                4,
                                op_reg(extended),
                                op_reg(source)
                            );
                            source    = extended;
                            src_width = 8;
                        }
                        MInst conv = make_inst(
                            MOp::CVTSI2S,
                            type == Type::F32 ? 4u : 8u,
                            op_reg(dst),
                            op_reg(source)
                        );
                        conv.width2 = static_cast<std::uint8_t>(src_width);
                        emit(conv);
                        break;
                    }
                    case Op::FPToSI:
                    case Op::FPToUI:
                    {
                        MInst conv = make_inst(
                            MOp::CVTTS2SI,
                            from == Type::F32 ? 4u : 8u,
                            op_reg(dst),
                            op_reg(reg_of(inst.a))
                        );
                        conv.width2 =
                            (inst.op == Op::FPToUI || type_width(type) == 8u)
                                ? 8
                                : 4;
                        emit(conv);
                        break;
                    }
                    case Op::FPExt:
                    case Op::FPTrunc:
                        emit(make_inst(
                            MOp::CVTS2S,
                            from == Type::F32 ? 4u : 8u,
                            op_reg(dst),
                            op_reg(reg_of(inst.a))
                        ));
                        break;
                    case Op::Bitcast:
                    {
                        std::uint32_t const src = reg_of(inst.a);
                        if (type_is_xmm(type) && !type_is_xmm(from))
                        {
                            emit2(
                                MOp::MOVQ_XG,
                                type_width(type),
                                op_reg(dst),
                                op_reg(src)
                            );
                        }
                        else if (!type_is_xmm(type) && type_is_xmm(from))
                        {
                            emit2(
                                MOp::MOVQ_GX,
                                type_width(type),
                                op_reg(dst),
                                op_reg(src)
                            );
                        }
                        else
                        {
                            emit_copy(dst, src, type_is_xmm(type));
                        }
                        break;
                    }
                    default:
                        fail("unsupported cast");
                        break;
                }
            }

            void lower_atomic(Inst const& inst)
            {
                std::uint32_t const width = type_width(inst.type);
                MOperand const      mem   = op_mem_reg(reg_of(inst.a), 0);
                std::uint32_t const dst   = dst_reg(inst);
                if (inst.op == Op::Cas)
                {
                    emit2(MOp::MOV, 8, op_reg(RAX), op_reg(reg_of(inst.b)));
                    MInst exch = make_inst(
                        MOp::CMPXCHG,
                        width,
                        mem,
                        op_reg(reg_of(inst.c))
                    );
                    exch.imp_uses = reg_mask(RAX);
                    exch.imp_defs = reg_mask(RAX);
                    emit(exch);
                    if (width < 4u)
                    {
                        emit(make_inst(
                            MOp::MOVZX,
                            width,
                            op_reg(dst),
                            op_reg(RAX)
                        ));
                    }
                    else
                    {
                        emit2(MOp::MOV, width, op_reg(dst), op_reg(RAX));
                    }
                    return;
                }
                emit2(MOp::MOV, 8, op_reg(dst), op_reg(reg_of(inst.b)));
                emit2(
                    inst.op == Op::Xchg ? MOp::XCHG : MOp::XADD,
                    width,
                    mem,
                    op_reg(dst)
                );
                if (width < 4u)
                {
                    emit(
                        make_inst(MOp::MOVZX, width, op_reg(dst), op_reg(dst))
                    );
                }
            }

            void lower_load(Inst const& inst)
            {
                Addr const          addr  = match_addr(inst.a, inst.imm, false);
                MOperand const      mem   = addr_operand(addr);
                std::uint32_t const dst   = dst_reg(inst);
                std::uint32_t const width = type_width(inst.type);
                if (type_is_xmm(inst.type))
                {
                    emit2(MOp::MOVS, width, op_reg(dst), mem);
                }
                else if (width < 4u)
                {
                    emit(make_inst(MOp::MOVZX, width, op_reg(dst), mem));
                }
                else
                {
                    emit2(MOp::MOV, width, op_reg(dst), mem);
                }
            }

            void lower_store(Inst const& inst)
            {
                Addr const          addr  = match_addr(inst.a, inst.imm, false);
                std::uint32_t const width = type_width(inst.type);
                std::int64_t        imm   = 0;
                if (type_is_xmm(inst.type))
                {
                    std::uint32_t const val = reg_of(inst.b);
                    emit2(MOp::MOVS, width, addr_operand(addr), op_reg(val));
                    return;
                }
                if (imm_of(inst.b, imm) && addr.base_kind != MBase::Rip)
                {
                    emit2(MOp::MOV, width, addr_operand(addr), op_imm(imm));
                    return;
                }
                std::uint32_t const val = reg_of(inst.b);
                emit2(MOp::MOV, width, addr_operand(addr), op_reg(val));
            }

            void lower_memcpy(Inst const& inst)
            {
                auto const length = static_cast<std::uint32_t>(inst.imm);
                if (length == 0)
                {
                    return;
                }
                if (length <= 64u)
                {
                    Addr const     src_addr = match_addr(inst.b, 0, false);
                    Addr const     dst_addr = match_addr(inst.a, 0, false);
                    MOperand const src      = addr_operand(src_addr);
                    MOperand const dst      = addr_operand(dst_addr);
                    std::uint32_t  offset   = 0;
                    while (offset < length)
                    {
                        std::uint32_t const left  = length - offset;
                        std::uint32_t const chunk = left >= 16u  ? 16u
                                                    : left >= 8u ? 8u
                                                    : left >= 4u ? 4u
                                                    : left >= 2u ? 2u
                                                                 : 1u;
                        if (chunk == 16u)
                        {
                            std::uint32_t const tmp = new_vreg(true);
                            emit2(
                                MOp::MOVUPS,
                                16,
                                op_reg(tmp),
                                offset_mem(src, offset)
                            );
                            emit2(
                                MOp::MOVUPS,
                                16,
                                offset_mem(dst, offset),
                                op_reg(tmp)
                            );
                        }
                        else
                        {
                            std::uint32_t const tmp = new_vreg(false);
                            emit2(
                                MOp::MOV,
                                chunk,
                                op_reg(tmp),
                                offset_mem(src, offset)
                            );
                            emit2(
                                MOp::MOV,
                                chunk,
                                offset_mem(dst, offset),
                                op_reg(tmp)
                            );
                        }
                        offset += chunk;
                    }
                    return;
                }
                std::uint32_t const dst = reg_of(inst.a);
                std::uint32_t const src = reg_of(inst.b);
                emit2(MOp::MOV, 8, op_reg(RDI), op_reg(dst));
                emit2(MOp::MOV, 8, op_reg(RSI), op_reg(src));
                emit2(MOp::MOV, 8, op_reg(RCX), op_imm(length));
                MInst copy    = make_inst(MOp::REP_MOVSB, 1);
                copy.imp_uses = reg_mask(RDI) | reg_mask(RSI) | reg_mask(RCX);
                copy.imp_defs = copy.imp_uses;
                emit(copy);
            }

            void lower_memset(Inst const& inst)
            {
                auto const   length = static_cast<std::uint32_t>(inst.imm);
                std::int64_t byte   = 0;
                if (length == 0)
                {
                    return;
                }
                if (length <= 64u && imm_of(inst.b, byte))
                {
                    Addr const          dst_addr = match_addr(inst.a, 0, false);
                    MOperand const      dst      = addr_operand(dst_addr);
                    std::uint64_t const pattern =
                        static_cast<std::uint64_t>(byte & 0xFF)
                        * 0x0101'0101'0101'0101ull;
                    std::uint32_t const pat_reg = new_vreg(false);
                    emit2(
                        MOp::MOV,
                        8,
                        op_reg(pat_reg),
                        op_imm(static_cast<std::int64_t>(pattern))
                    );
                    std::uint32_t offset = 0;
                    while (offset < length)
                    {
                        std::uint32_t const left  = length - offset;
                        std::uint32_t const chunk = left >= 8u   ? 8u
                                                    : left >= 4u ? 4u
                                                    : left >= 2u ? 2u
                                                                 : 1u;
                        emit2(
                            MOp::MOV,
                            chunk,
                            offset_mem(dst, offset),
                            op_reg(pat_reg)
                        );
                        offset += chunk;
                    }
                    return;
                }
                std::uint32_t const dst = reg_of(inst.a);
                std::uint32_t const val = reg_of(inst.b);
                emit2(MOp::MOV, 8, op_reg(RDI), op_reg(dst));
                emit2(MOp::MOV, 4, op_reg(RAX), op_reg(val));
                emit2(MOp::MOV, 8, op_reg(RCX), op_imm(length));
                MInst fill    = make_inst(MOp::REP_STOSB, 1);
                fill.imp_uses = reg_mask(RDI) | reg_mask(RAX) | reg_mask(RCX);
                fill.imp_defs = reg_mask(RDI) | reg_mask(RCX);
                emit(fill);
            }

            void lower_call(Inst const& inst)
            {
                // A callback may use a different convention than its caller.
                auto const& call_abi = (inst.flags & call_msabi) ? abi_win64 : *context.options.abi;
                if (inst.c > 64u)
                {
                    fail("too many call arguments");
                    return;
                }
                std::array<Type, 64>   types{};
                std::array<ArgLoc, 64> locs{};
                for (std::uint32_t i = 0; i < inst.c; ++i)
                {
                    types[i] = func.value_type(func.operands[inst.b + i]);
                }
                std::uint32_t const stack_bytes = abi_assign(
                    call_abi,
                    std::span<Type const>(types.data(), inst.c),
                    (inst.flags & call_variadic) != 0,
                    std::span<ArgLoc>(locs.data(), inst.c)
                );
                std::uint32_t const outgoing =
                    align_up_u32(call_abi.shadow_space + stack_bytes, 16u);
                if (outgoing > out.max_outgoing)
                {
                    out.max_outgoing = outgoing;
                }
                out.has_calls = true;

                std::uint32_t target_reg = noreg;
                if (inst.imm < 0)
                {
                    target_reg = reg_of(inst.a);
                }

                for (std::uint32_t i = 0; i < inst.c; ++i)
                {
                    if (locs[i].reg >= 0)
                    {
                        continue;
                    }
                    ValueId const value = func.operands[inst.b + i];
                    MOperand      slot{};
                    slot.kind        = OKind::Mem;
                    slot.base_kind   = MBase::OutArg;
                    slot.scale       = 1;
                    slot.imm         = call_abi.shadow_space + locs[i].stack_offset;
                    std::int64_t imm = 0;
                    if (type_is_xmm(types[i]))
                    {
                        emit2(
                            MOp::MOVS,
                            type_width(types[i]),
                            slot,
                            op_reg(reg_of(value))
                        );
                    }
                    else if (imm_of(value, imm))
                    {
                        emit2(MOp::MOV, 8, slot, op_imm(imm));
                    }
                    else
                    {
                        emit2(MOp::MOV, 8, slot, op_reg(reg_of(value)));
                    }
                }

                std::uint32_t used_regs   = 0;
                std::uint32_t float_count = 0;
                for (std::uint32_t i = 0; i < inst.c; ++i)
                {
                    if (locs[i].reg < 0)
                    {
                        continue;
                    }
                    ValueId const value = func.operands[inst.b + i];
                    auto const    reg = static_cast<std::uint32_t>(locs[i].reg);
                    used_regs |= reg_mask(reg);
                    if (type_is_xmm(types[i]))
                    {
                        emit2(
                            MOp::MOVAPS,
                            16,
                            op_reg(reg),
                            op_reg(reg_of(value))
                        );
                        ++float_count;
                        if (locs[i].mirror_reg >= 0)
                        {
                            auto const mirror =
                                static_cast<std::uint32_t>(locs[i].mirror_reg);
                            emit2(MOp::MOVQ_GX, 8, op_reg(mirror), op_reg(reg));
                            used_regs |= reg_mask(mirror);
                        }
                    }
                    else
                    {
                        std::uint32_t const w   = type_width(types[i]);
                        std::int64_t        imm = 0;
                        if (imm_of(value, imm) || is_const_value(value))
                        {
                            emit2(
                                MOp::MOV,
                                8,
                                op_reg(reg),
                                op_imm(
                                    is_const_value(value) ? def_of(value).imm
                                                          : imm
                                )
                            );
                        }
                        else if (w < 4u)
                        {
                            emit(make_inst(
                                MOp::MOVZX,
                                w,
                                op_reg(reg),
                                op_reg(reg_of(value))
                            ));
                        }
                        else
                        {
                            emit2(
                                MOp::MOV,
                                8,
                                op_reg(reg),
                                op_reg(reg_of(value))
                            );
                        }
                    }
                }

                if ((inst.flags & call_variadic) != 0 && call_abi.variadic_sets_al)
                {
                    emit2(MOp::MOV, 4, op_reg(RAX), op_imm(float_count));
                    used_regs |= reg_mask(RAX);
                }

                MInst call = make_inst(
                    MOp::CALL,
                    8,
                    inst.imm >= 0 ? op_sym(static_cast<std::uint32_t>(inst.imm))
                                  : op_reg(target_reg)
                );
                call.imp_uses = used_regs;
                call.imp_defs = caller_saved_mask(call_abi);
                emit(call);

                if (inst.dst != invalid_id)
                {
                    std::uint32_t const dst = dst_reg(inst);
                    if (type_is_xmm(inst.type))
                    {
                        emit2(MOp::MOVAPS, 16, op_reg(dst), op_reg(XMM0));
                    }
                    else
                    {
                        emit2(MOp::MOV, 8, op_reg(dst), op_reg(RAX));
                    }
                }
            }

            [[nodiscard]] bool block_has_phi(BlockId block) const noexcept
            {
                for (InstId id : func.blocks[block].insts)
                {
                    Op const op = func.insts[id].op;
                    if (op == Op::Phi)
                    {
                        return true;
                    }
                    if (op != Op::Param)
                    {
                        return false;
                    }
                }
                return false;
            }

            void emit_phi_copies(BlockId from, BlockId to)
            {
                std::vector<CopyItem> copies;
                for (InstId id : func.blocks[to].insts)
                {
                    Inst const& inst = func.insts[id];
                    if (inst.op != Op::Phi)
                    {
                        if (inst.op == Op::Param)
                        {
                            continue;
                        }
                        break;
                    }
                    for (std::uint32_t pair = 0; pair < inst.c; ++pair)
                    {
                        if (func.operands[inst.b + pair * 2u + 1u] != from)
                        {
                            continue;
                        }
                        ValueId const val  = func.operands[inst.b + pair * 2u];
                        bool const    lazy = is_lazy_op(def_of(val).op);
                        CopyItem      c{
                            vreg_of[inst.dst],
                            lazy ? noreg : vreg_of[val],
                            val,
                            type_is_xmm(inst.type)
                        };
                        if (c.dst != c.src)
                        {
                            copies.push_back(c);
                        }
                        break;
                    }
                }

                for (bool progress = true; progress && !copies.empty();)
                {
                    progress = false;
                    for (std::size_t i = 0; i < copies.size(); ++i)
                    {
                        bool is_source = false;
                        for (std::size_t j = 0; j < copies.size(); ++j)
                        {
                            if (j != i && copies[j].src == copies[i].dst)
                            {
                                is_source = true;
                                break;
                            }
                        }
                        if (is_source || copies[i].src == noreg)
                        {
                            continue;
                        }
                        emit_copy(
                            copies[i].dst,
                            copies[i].src,
                            copies[i].is_xmm
                        );
                        copies[i] = copies.back();
                        copies.pop_back();
                        progress = true;
                        break;
                    }
                    if (!progress)
                    {
                        for (std::size_t i = 0; i < copies.size(); ++i)
                        {
                            if (copies[i].src == noreg)
                            {
                                continue;
                            }
                            std::uint32_t const tmp =
                                new_vreg(copies[i].is_xmm);
                            std::uint32_t const saved = copies[i].dst;
                            emit_copy(tmp, saved, copies[i].is_xmm);
                            for (auto& other : copies)
                            {
                                if (other.src == saved)
                                {
                                    other.src = tmp;
                                }
                            }
                            progress = true;
                            break;
                        }
                    }
                }
                for (auto const& c : copies)
                {
                    std::uint32_t const src = reg_of(c.value);
                    emit_copy(c.dst, src, c.is_xmm);
                }
            }

            void set_successors(
                std::uint32_t first,
                std::uint32_t second,
                std::uint32_t count
            ) noexcept
            {
                MBlock& b    = out.blocks[current];
                b.succs[0]   = first;
                b.succs[1]   = second;
                b.succ_count = count;
            }

            [[nodiscard]] std::uint32_t edge_target(BlockId from, BlockId to)
            {
                if (!block_has_phi(to))
                {
                    return block_mb[to];
                }
                std::uint32_t const edge = out.new_block();
                out.blocks[edge].loop_depth =
                    std::min(cfg.loop_depth[from], cfg.loop_depth[to]);
                edge_blocks.push_back(edge);
                std::uint32_t const saved = current;
                current                   = edge;
                emit_phi_copies(from, to);
                emit1(MOp::JMP, 8, op_block(block_mb[to]));
                set_successors(block_mb[to], 0, 1);
                current = saved;
                return edge;
            }

            void lower_dynalloca(Inst const& inst)
            {
                std::uint32_t const depth   = out.blocks[current].loop_depth;
                std::uint32_t const rem     = new_vreg(false);
                std::uint32_t const loop    = out.new_block();
                std::uint32_t const body    = out.new_block();
                std::uint32_t const done    = out.new_block();
                out.blocks[loop].loop_depth = depth + 1;
                out.blocks[body].loop_depth = depth + 1;
                out.blocks[done].loop_depth = depth;
                std::uint32_t const dst     = new_vreg(false);
                out.has_dynamic_alloca      = true;
                edge_blocks.push_back(loop);
                edge_blocks.push_back(body);
                edge_blocks.push_back(done);

                emit_copy(rem, reg_of(inst.a), false);
                emit2(MOp::ADD, 8, op_reg(rem), op_imm(15));
                emit2(MOp::AND, 8, op_reg(rem), op_imm(-16));
                emit1(MOp::JMP, 8, op_block(loop));
                set_successors(loop, 0, 1);

                current = loop;
                emit2(MOp::CMP, 8, op_reg(rem), op_imm(4096));
                MInst jump = make_inst(MOp::JCC, 8, op_block(done));
                jump.cc    = CC::BE;
                emit(jump);
                emit1(MOp::JMP, 8, op_block(body));
                set_successors(done, body, 2);

                current = body;
                emit2(MOp::SUB, 8, op_reg(RSP), op_imm(4096));
                emit2(MOp::OR, 8, op_mem_reg(RSP, 0), op_imm(0));
                emit2(MOp::SUB, 8, op_reg(rem), op_imm(4096));
                emit1(MOp::JMP, 8, op_block(loop));
                set_successors(loop, 0, 1);

                current = done;
                emit2(MOp::SUB, 8, op_reg(RSP), op_reg(rem));
                MOperand top{};
                top.kind      = OKind::Mem;
                top.base_kind = MBase::OutArg;
                top.scale     = 1;
                top.aux       = 1;
                emit2(MOp::LEA, 8, op_reg(dst), top);
                vreg_of[inst.dst] = dst;
            }

            void lower_terminator(Inst const& inst)
            {
                switch (inst.op)
                {
                    case Op::Br:
                        emit_phi_copies(ir_block, inst.a);
                        emit1(MOp::JMP, 8, op_block(block_mb[inst.a]));
                        set_successors(block_mb[inst.a], 0, 1);
                        break;
                    case Op::CondBr:
                    {
                        CC const            cc = emit_condition(inst.a);
                        std::uint32_t const tb = edge_target(ir_block, inst.b);
                        std::uint32_t const eb = edge_target(ir_block, inst.c);
                        MInst jump = make_inst(MOp::JCC, 8, op_block(tb));
                        jump.cc    = cc;
                        emit(jump);
                        emit1(MOp::JMP, 8, op_block(eb));
                        set_successors(tb, eb, 2);
                        break;
                    }
                    case Op::Ret:
                    {
                        MInst ret = make_inst(MOp::RET, 8);
                        if (inst.a != invalid_id)
                        {
                            std::uint32_t const val = reg_of(inst.a);
                            if (type_is_xmm(func.ret_type))
                            {
                                emit2(
                                    MOp::MOVAPS,
                                    16,
                                    op_reg(XMM0),
                                    op_reg(val)
                                );
                                ret.imp_uses = reg_mask(XMM0);
                            }
                            else
                            {
                                emit2(MOp::MOV, 8, op_reg(RAX), op_reg(val));
                                ret.imp_uses = reg_mask(RAX);
                            }
                        }
                        emit(ret);
                        break;
                    }
                    case Op::Unreachable:
                        emit(make_inst(MOp::UD2, 1));
                        break;
                    default:
                        break;
                }
            }

            void count_uses() noexcept
            {
                for (BlockId block : cfg.rpo)
                {
                    for (InstId id : func.blocks[block].insts)
                    {
                        Inst const& inst = func.insts[id];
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
                            case Op::MemCpy:
                            case Op::MemSet:
                            case Op::Xchg:
                            case Op::XAdd:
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
                                ++use_count[inst.a];
                                ++use_count[inst.b];
                                break;
                            case Op::Cas:
                            case Op::Select:
                                ++use_count[inst.a];
                                ++use_count[inst.b];
                                ++use_count[inst.c];
                                break;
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
                            case Op::StackRestore:
                            case Op::DynAlloca:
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
                                ++use_count[inst.a];
                                break;
                            case Op::Ret:
                                if (inst.a != invalid_id)
                                {
                                    ++use_count[inst.a];
                                }
                                break;
                            case Op::Call:
                                if (inst.imm < 0)
                                {
                                    ++use_count[inst.a];
                                }
                                for (std::uint32_t i = 0; i < inst.c; ++i)
                                {
                                    ++use_count[func.operands[inst.b + i]];
                                }
                                break;
                            case Op::Phi:
                                for (std::uint32_t pair = 0; pair < inst.c;
                                     ++pair)
                                {
                                    BlockId const from =
                                        func.operands[inst.b + pair * 2u + 1u];
                                    if (from < func.blocks.size()
                                        && cfg.rpo_index[from] != invalid_id)
                                    {
                                        ++use_count
                                            [func.operands[inst.b + pair * 2u]];
                                    }
                                }
                                break;
                            default:
                                break;
                        }
                        if (inst.dst != invalid_id)
                        {
                            def_block[inst.dst] = block;
                        }
                    }
                }
            }

            void mark_folds()
            {
                for (BlockId block : cfg.rpo)
                {
                    for (InstId id : func.blocks[block].insts)
                    {
                        Inst const& inst = func.insts[id];
                        if (inst.op == Op::Load || inst.op == Op::Store
                            || inst.op == Op::VLoad || inst.op == Op::VStore
                            || inst.op == Op::VLoadZExt32
                            || inst.op == Op::VStoreTrunc32)
                        {
                            (void)match_addr(inst.a, inst.imm, true);
                        }
                        else if (inst.op == Op::MemCpy)
                        {
                            (void)match_addr(inst.a, 0, true);
                            (void)match_addr(inst.b, 0, true);
                        }
                        else if (inst.op == Op::MemSet)
                        {
                            if (inst.imm <= 64 && is_const_value(inst.b))
                            {
                                (void)match_addr(inst.a, 0, true);
                            }
                        }
                        else if (inst.op == Op::CondBr || inst.op == Op::Select)
                        {
                            if (!(inst.op == Op::Select
                                  && type_is_xmm(inst.type))
                                && can_fuse_compare(inst.a, block))
                            {
                                ++fold_count[inst.a];
                            }
                        }
                    }
                }
            }

            [[nodiscard]] bool is_dead(Inst const& inst) const noexcept
            {
                if (inst.dst == invalid_id)
                {
                    return false;
                }
                if (use_count[inst.dst] == fold_count[inst.dst]
                    && (op_flags(inst.op) & opf_pure) != 0)
                {
                    return true;
                }
                return use_count[inst.dst] == 0 && inst.op == Op::Load;
            }

            void emit_params()
            {
                if (func.param_count > 64u)
                {
                    fail("too many parameters");
                    return;
                }
                std::array<Type, 64>   types{};
                std::array<ArgLoc, 64> locs{};
                for (std::uint32_t i = 0; i < func.param_count; ++i)
                {
                    types[i] = func.value_type(i);
                }
                (void)abi_assign(
                    abi,
                    std::span<Type const>(types.data(), func.param_count),
                    false,
                    std::span<ArgLoc>(locs.data(), func.param_count)
                );
                if (func.variadic && abi.shadow_space != 0)
                {
                    constexpr std::array<std::uint32_t, 4> home{
                        RCX,
                        RDX,
                        R8,
                        R9
                    };
                    for (std::uint32_t slot = func.param_count; slot < 4u;
                         ++slot)
                    {
                        MOperand mem{};
                        mem.kind      = OKind::Mem;
                        mem.base_kind = MBase::InArg;
                        mem.scale     = 1;
                        mem.imm       = 8 * static_cast<std::int64_t>(slot);
                        emit2(MOp::MOV, 8, mem, op_reg(home[slot]));
                    }
                }
                for (std::uint32_t i = 0; i < func.param_count; ++i)
                {
                    if (use_count[i] == 0)
                    {
                        continue;
                    }
                    std::uint32_t const reg = new_vreg(type_is_xmm(types[i]));
                    vreg_of[i]              = reg;
                    if (locs[i].reg >= 0)
                    {
                        emit_copy(
                            reg,
                            static_cast<std::uint32_t>(locs[i].reg),
                            type_is_xmm(types[i])
                        );
                    }
                    else
                    {
                        MOperand slot{};
                        slot.kind      = OKind::Mem;
                        slot.base_kind = MBase::InArg;
                        slot.scale     = 1;
                        slot.imm = abi.shadow_space + locs[i].stack_offset;
                        if (type_is_xmm(types[i]))
                        {
                            emit2(
                                MOp::MOVS,
                                type_width(types[i]),
                                op_reg(reg),
                                slot
                            );
                        }
                        else
                        {
                            emit2(MOp::MOV, 8, op_reg(reg), slot);
                        }
                    }
                }
            }

            void select_block(BlockId block)
            {
                current  = block_mb[block];
                ir_block = block;
                if (block == 0)
                {
                    emit_params();
                }
                for (InstId id : func.blocks[block].insts)
                {
                    if (failed)
                    {
                        break;
                    }
                    Inst const& inst = func.insts[id];
                    Op const    op   = inst.op;
                    if (op == Op::Phi || op == Op::Param || is_lazy_op(op))
                    {
                        continue;
                    }
                    if ((op_flags(op) & opf_term) != 0)
                    {
                        lower_terminator(inst);
                        continue;
                    }
                    if (is_dead(inst))
                    {
                        continue;
                    }
                    switch (op)
                    {
                        case Op::Add:
                        case Op::Sub:
                        case Op::Mul:
                        case Op::And:
                        case Op::Or:
                        case Op::Xor:
                            lower_int_binary(inst);
                            break;
                        case Op::SDiv:
                        case Op::UDiv:
                        case Op::SRem:
                        case Op::URem:
                            lower_divide(inst);
                            break;
                        case Op::Shl:
                        case Op::LShr:
                        case Op::AShr:
                            lower_shift(inst);
                            break;
                        case Op::FAdd:
                        case Op::FSub:
                        case Op::FMul:
                        case Op::FDiv:
                            lower_float_binary(inst);
                            break;
                        case Op::FNeg:
                            lower_fneg(inst);
                            break;
                        case Op::ICmp:
                        case Op::FCmp:
                            lower_compare_value(inst);
                            break;
                        case Op::Select:
                            lower_select(inst);
                            break;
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
                            lower_cast(inst);
                            break;
                        case Op::Load:
                            lower_load(inst);
                            break;
                        case Op::Store:
                            lower_store(inst);
                            break;
                        case Op::VLoad:
                        {
                            Addr const addr =
                                match_addr(inst.a, inst.imm, false);
                            MOperand const      mem = addr_operand(addr);
                            std::uint32_t const dst = dst_reg(inst);
                            std::uint32_t const vw =
                                (inst.type == Type::V256) ? 32u : 16u;
                            emit2(MOp::MOVDQU, vw, op_reg(dst), mem);
                            break;
                        }
                        case Op::VStore:
                        {
                            Addr const addr =
                                match_addr(inst.a, inst.imm, false);
                            std::uint32_t const val = reg_of(inst.b);
                            std::uint32_t const vw =
                                (func.value_type(inst.b) == Type::V256) ? 32u
                                                                        : 16u;
                            emit2(
                                MOp::MOVDQU,
                                vw,
                                addr_operand(addr),
                                op_reg(val)
                            );
                            break;
                        }
                        case Op::VLoadZExt32:
                        {
                            Addr const addr =
                                match_addr(inst.a, inst.imm, false);
                            MOperand const      mem = addr_operand(addr);
                            std::uint32_t const dst = dst_reg(inst);
                            bool const is256        = (inst.type == Type::V256);
                            if (is256)
                            {
                                emit2(MOp::VPMOVZXDQ, 32, op_reg(dst), mem);
                            }
                            else
                            {
                                std::uint32_t const z = new_vreg(true);
                                emit2(MOp::MOVQ_XM, 16, op_reg(dst), mem);
                                emit2(MOp::PXOR, 16, op_reg(z), op_reg(z));
                                emit2(
                                    MOp::PUNPCKLDQ,
                                    16,
                                    op_reg(dst),
                                    op_reg(z)
                                );
                            }
                            break;
                        }
                        case Op::VStoreTrunc32:
                        {
                            Addr const addr =
                                match_addr(inst.a, inst.imm, false);
                            MOperand const      mem = addr_operand(addr);
                            std::uint32_t const val = reg_of(inst.b);
                            bool const          is256 =
                                (func.value_type(inst.b) == Type::V256);
                            if (is256)
                            {
                                std::uint32_t const t  = new_vreg(true, true);
                                std::uint32_t const hi = new_vreg(true, false);
                                emit(make_inst(
                                    MOp::PSHUFD,
                                    32,
                                    op_reg(t),
                                    op_reg(val),
                                    op_imm(0xD8)
                                ));
                                emit(make_inst(
                                    MOp::VEXTRACTI128,
                                    32,
                                    op_reg(hi),
                                    op_reg(t),
                                    op_imm(1)
                                ));
                                emit2(
                                    MOp::PUNPCKLQDQ,
                                    16,
                                    op_reg(t),
                                    op_reg(hi)
                                );
                                emit2(MOp::MOVDQU, 16, mem, op_reg(t));
                            }
                            else
                            {
                                std::uint32_t const t = new_vreg(true, false);
                                emit(make_inst(
                                    MOp::PSHUFD,
                                    16,
                                    op_reg(t),
                                    op_reg(val),
                                    op_imm(0xD8)
                                ));
                                emit2(MOp::MOVQ_MX, 16, mem, op_reg(t));
                            }
                            break;
                        }
                        case Op::UMulHi:
                        {
                            std::uint32_t const lhs = reg_of(inst.a);
                            std::uint32_t const rhs = reg_of(inst.b);
                            std::uint32_t const dst = dst_reg(inst);
                            emit2(MOp::MOV, 8, op_reg(RAX), op_reg(lhs));
                            MInst mul = make_inst(MOp::MUL_U, 8, op_reg(rhs));
                            mul.imp_uses = reg_mask(RAX);
                            mul.imp_defs = reg_mask(RAX) | reg_mask(RDX);
                            emit(mul);
                            emit2(MOp::MOV, 8, op_reg(dst), op_reg(RDX));
                            break;
                        }
                        case Op::PopCnt:
                        {
                            std::uint32_t const src = reg_of(inst.a);
                            std::uint32_t const dst = dst_reg(inst);
                            std::uint32_t const w =
                                (inst.type == Type::I64) ? 8u : 4u;
                            if (context.options.cpu != CpuTarget::Generic)
                            {
                                emit2(MOp::POPCNT, w, op_reg(dst), op_reg(src));
                            }
                            else
                            {
                                // Branchless 32-bit SWAR popcount for baseline
                                // x86-64:
                                //   x = x - ((x >> 1) & 0x55555555)
                                //   x = (x & 0x33333333) + ((x >> 2) &
                                //   0x33333333) x = ((x + (x >> 4)) &
                                //   0x0F0F0F0F) * 0x01010101 >> 24
                                std::uint32_t const t1 = new_vreg(false);
                                std::uint32_t const t2 = new_vreg(false);
                                emit2(MOp::MOV, 4, op_reg(dst), op_reg(src));
                                emit2(MOp::MOV, 4, op_reg(t1), op_reg(dst));
                                emit2(MOp::SHR, 4, op_reg(t1), op_imm(1));
                                emit2(
                                    MOp::AND,
                                    4,
                                    op_reg(t1),
                                    op_imm(0x55555555)
                                );
                                emit2(MOp::SUB, 4, op_reg(dst), op_reg(t1));
                                emit2(MOp::MOV, 4, op_reg(t1), op_reg(dst));
                                emit2(
                                    MOp::AND,
                                    4,
                                    op_reg(dst),
                                    op_imm(0x33333333)
                                );
                                emit2(MOp::SHR, 4, op_reg(t1), op_imm(2));
                                emit2(
                                    MOp::AND,
                                    4,
                                    op_reg(t1),
                                    op_imm(0x33333333)
                                );
                                emit2(MOp::ADD, 4, op_reg(dst), op_reg(t1));
                                emit2(MOp::MOV, 4, op_reg(t2), op_reg(dst));
                                emit2(MOp::SHR, 4, op_reg(t2), op_imm(4));
                                emit2(MOp::ADD, 4, op_reg(dst), op_reg(t2));
                                emit2(
                                    MOp::AND,
                                    4,
                                    op_reg(dst),
                                    op_imm(0x0F0F0F0F)
                                );
                                emit(make_inst(
                                    MOp::IMUL3,
                                    4,
                                    op_reg(dst),
                                    op_reg(dst),
                                    op_imm(0x01010101)
                                ));
                                emit2(MOp::SHR, 4, op_reg(dst), op_imm(24));
                            }
                            break;
                        }
                        case Op::VAdd:
                        case Op::VSub:
                        case Op::VMul:
                        case Op::VXor:
                        case Op::VAnd:
                        case Op::VOr:
                        case Op::VFAdd:
                        case Op::VFSub:
                        case Op::VFMul:
                        case Op::VFDiv:
                        case Op::VPsadbw:
                        {
                            auto const lane = static_cast<Type>(inst.cc);
                            std::uint32_t const vw =
                                (inst.type == Type::V256) ? 32u : 16u;
                            MOp mop = MOp::PADDD;
                            if (inst.op == Op::VAdd)
                            {
                                mop = (lane == Type::I64)  ? MOp::PADDQ
                                      : (lane == Type::I8) ? MOp::PADDB
                                                           : MOp::PADDD;
                            }
                            else if (inst.op == Op::VSub)
                            {
                                mop = (lane == Type::I8) ? MOp::PSUBB
                                                         : MOp::PSUBD;
                            }
                            else if (inst.op == Op::VMul)
                            {
                                mop = MOp::PMULLD;
                            }
                            else if (inst.op == Op::VXor)
                            {
                                mop = MOp::PXOR;
                            }
                            else if (inst.op == Op::VAnd)
                            {
                                mop = MOp::PAND;
                            }
                            else if (inst.op == Op::VOr)
                            {
                                mop = MOp::POR;
                            }
                            else if (inst.op == Op::VPsadbw)
                            {
                                mop = MOp::PSADBW;
                            }
                            else if (inst.op == Op::VFAdd)
                            {
                                mop = (lane == Type::F64) ? MOp::ADDPD
                                                          : MOp::ADDPS;
                            }
                            else if (inst.op == Op::VFSub)
                            {
                                mop = (lane == Type::F64) ? MOp::SUBPD
                                                          : MOp::SUBPS;
                            }
                            else if (inst.op == Op::VFMul)
                            {
                                mop = (lane == Type::F64) ? MOp::MULPD
                                                          : MOp::MULPS;
                            }
                            else
                            {
                                mop = (lane == Type::F64) ? MOp::DIVPD
                                                          : MOp::DIVPS;
                            }
                            std::uint32_t const dst   = dst_reg(inst);
                            std::uint32_t const right = reg_of(inst.b);
                            emit2(
                                MOp::MOVAPS,
                                vw,
                                op_reg(dst),
                                op_reg(reg_of(inst.a))
                            );
                            emit2(mop, vw, op_reg(dst), op_reg(right));
                            break;
                        }
                        case Op::VCmpULe:
                        {
                            // Per-byte unsigned <=: min(a, b) == a -> 0xFF else
                            // 0x00
                            std::uint32_t const vw =
                                (inst.type == Type::V256) ? 32u : 16u;
                            std::uint32_t const dst = dst_reg(inst);
                            std::uint32_t const lhs = reg_of(inst.a);
                            std::uint32_t const rhs = reg_of(inst.b);
                            emit2(MOp::MOVAPS, vw, op_reg(dst), op_reg(lhs));
                            emit2(MOp::PMINUB, vw, op_reg(dst), op_reg(rhs));
                            emit2(MOp::PCMPEQB, vw, op_reg(dst), op_reg(lhs));
                            break;
                        }
                        case Op::VShl:
                        case Op::VLShr:
                        {
                            auto const lane = static_cast<Type>(inst.cc);
                            std::uint32_t const vw =
                                (inst.type == Type::V256) ? 32u : 16u;
                            std::uint32_t const dst = dst_reg(inst);
                            emit2(
                                MOp::MOVAPS,
                                vw,
                                op_reg(dst),
                                op_reg(reg_of(inst.a))
                            );
                            MOp const sop =
                                (lane == Type::I64)
                                    ? (inst.op == Op::VShl ? MOp::PSLLQ_I
                                                           : MOp::PSRLQ_I)
                                    : (inst.op == Op::VShl ? MOp::PSLLD_I
                                                           : MOp::PSRLD_I);
                            emit2(sop, vw, op_reg(dst), op_imm(inst.imm & 63));
                            break;
                        }
                        case Op::VSplat:
                        {
                            auto const lane        = static_cast<Type>(inst.cc);
                            bool const is256       = (inst.type == Type::V256);
                            std::uint32_t const vw = is256 ? 32u : 16u;
                            std::uint32_t const dst = dst_reg(inst);
                            std::uint32_t const src = reg_of(inst.a);
                            std::uint32_t const s_xmm =
                                type_is_xmm(func.value_type(inst.a))
                                    ? src
                                    : new_vreg(true);
                            if (!type_is_xmm(func.value_type(inst.a)))
                            {
                                emit2(
                                    MOp::MOVQ_XG,
                                    4,
                                    op_reg(s_xmm),
                                    op_reg(src)
                                );
                            }
                            if (is256)
                            {
                                emit2(
                                    (lane == Type::I8) ? MOp::VPBROADCASTB
                                                       : MOp::VPBROADCASTD,
                                    32,
                                    op_reg(dst),
                                    op_reg(s_xmm)
                                );
                            }
                            else if (lane == Type::I8)
                            {
                                emit2(
                                    MOp::MOVAPS,
                                    16,
                                    op_reg(dst),
                                    op_reg(s_xmm)
                                );
                                emit2(
                                    MOp::PUNPCKLBW,
                                    16,
                                    op_reg(dst),
                                    op_reg(dst)
                                );
                                emit2(
                                    MOp::PUNPCKLWD,
                                    16,
                                    op_reg(dst),
                                    op_reg(dst)
                                );
                                emit(make_inst(
                                    MOp::PSHUFD,
                                    16,
                                    op_reg(dst),
                                    op_reg(dst),
                                    op_imm(0)
                                ));
                            }
                            else
                            {
                                emit(make_inst(
                                    MOp::PSHUFD,
                                    vw,
                                    op_reg(dst),
                                    op_reg(s_xmm),
                                    op_imm(0)
                                ));
                            }
                            break;
                        }
                        case Op::VStepI32:
                        {
                            // [a, a+1, a+2, a+3] (V128) or [a..a+7] (V256)
                            bool const is256        = (inst.type == Type::V256);
                            std::uint32_t const vw  = is256 ? 32u : 16u;
                            std::uint32_t const dst = dst_reg(inst);
                            std::uint32_t const src = reg_of(inst.a);
                            std::uint32_t const s_xmm = new_vreg(true);
                            emit2(MOp::MOVQ_XG, 4, op_reg(s_xmm), op_reg(src));
                            if (is256)
                            {
                                emit2(
                                    MOp::VPBROADCASTD,
                                    32,
                                    op_reg(dst),
                                    op_reg(s_xmm)
                                );
                                std::array<std::uint32_t, 8> const
                                    ramp{0, 1, 2, 3, 4, 5, 6, 7};
                                std::array<std::uint8_t, 32> bytes{};
                                std::memcpy(bytes.data(), ramp.data(), 32);
                                std::uint32_t const sym =
                                    const_symbol_bytes(bytes, 32);
                                MOperand mem{};
                                mem.kind      = OKind::Mem;
                                mem.base_kind = MBase::Rip;
                                mem.aux       = sym;
                                emit2(MOp::PADDD, 32, op_reg(dst), mem);
                            }
                            else
                            {
                                emit(make_inst(
                                    MOp::PSHUFD,
                                    16,
                                    op_reg(dst),
                                    op_reg(s_xmm),
                                    op_imm(0)
                                ));
                                std::array<std::uint32_t, 4> const ramp{
                                    0,
                                    1,
                                    2,
                                    3
                                };
                                std::array<std::uint8_t, 16> bytes{};
                                std::memcpy(bytes.data(), ramp.data(), 16);
                                std::uint32_t const sym =
                                    const_symbol_bytes(bytes, 16);
                                MOperand mem{};
                                mem.kind      = OKind::Mem;
                                mem.base_kind = MBase::Rip;
                                mem.aux       = sym;
                                emit2(MOp::PADDD, 16, op_reg(dst), mem);
                            }
                            break;
                        }
                        case Op::VReduceAdd:
                        {
                            auto const lane        = static_cast<Type>(inst.cc);
                            Type const vty         = func.value_type(inst.a);
                            bool const is256       = (vty == Type::V256);
                            std::uint32_t const vw = is256 ? 32u : 16u;
                            std::uint32_t const src = reg_of(inst.a);
                            std::uint32_t const dst = dst_reg(inst);
                            std::uint32_t const acc = new_vreg(true, is256);
                            std::uint32_t const tmp = new_vreg(true, is256);
                            if (is256)
                            {
                                emit(make_inst(
                                    MOp::VEXTRACTI128,
                                    32,
                                    op_reg(acc),
                                    op_reg(src),
                                    op_imm(1)
                                ));
                                emit2(
                                    lane == Type::I64 ? MOp::PADDQ : MOp::PADDD,
                                    32,
                                    op_reg(acc),
                                    op_reg(src)
                                );
                            }
                            else
                            {
                                emit2(
                                    MOp::MOVAPS,
                                    16,
                                    op_reg(acc),
                                    op_reg(src)
                                );
                            }
                            emit2(MOp::MOVAPS, vw, op_reg(tmp), op_reg(acc));
                            emit2(MOp::PSRLDQ, vw, op_reg(tmp), op_imm(8));
                            emit2(
                                lane == Type::I64 ? MOp::PADDQ : MOp::PADDD,
                                vw,
                                op_reg(acc),
                                op_reg(tmp)
                            );
                            if (lane == Type::I32)
                            {
                                emit2(
                                    MOp::MOVAPS,
                                    vw,
                                    op_reg(tmp),
                                    op_reg(acc)
                                );
                                emit2(MOp::PSRLDQ, vw, op_reg(tmp), op_imm(4));
                                emit2(MOp::PADDD, vw, op_reg(acc), op_reg(tmp));
                            }
                            emit2(
                                MOp::MOVQ_GX,
                                (inst.type == Type::I64) ? 8u : 4u,
                                op_reg(dst),
                                op_reg(acc)
                            );
                            break;
                        }
                        case Op::MemCpy:
                            lower_memcpy(inst);
                            break;
                        case Op::MemSet:
                            lower_memset(inst);
                            break;
                        case Op::Call:
                            lower_call(inst);
                            break;
                        case Op::Xchg:
                        case Op::XAdd:
                        case Op::Cas:
                            lower_atomic(inst);
                            break;
                        case Op::Fence:
                            emit(make_inst(MOp::MFENCE, 1));
                            break;
                        case Op::Pause:
                            emit(make_inst(MOp::PAUSE, 1));
                            break;
                        case Op::Trap:
                            emit(make_inst(MOp::UD2, 1));
                            break;
                        case Op::ReadGs64:
                        {
                            vreg_of[inst.dst] = new_vreg(false);
                            emit2(
                                MOp::GS_LOAD64,
                                8,
                                op_reg(vreg_of[inst.dst]),
                                op_imm(inst.imm)
                            );
                            break;
                        }
                        case Op::StackSave:
                            out.has_dynamic_alloca = true;
                            vreg_of[inst.dst]      = new_vreg(false);
                            emit2(
                                MOp::MOV,
                                8,
                                op_reg(vreg_of[inst.dst]),
                                op_reg(RSP)
                            );
                            break;
                        case Op::StackRestore:
                            out.has_dynamic_alloca = true;
                            emit2(
                                MOp::MOV,
                                8,
                                op_reg(RSP),
                                op_reg(reg_of(inst.a))
                            );
                            break;
                        case Op::DynAlloca:
                            lower_dynalloca(inst);
                            break;
                        case Op::VAArea:
                            if (abi.shadow_space == 0)
                            {
                                fail(
                                    "variadic functions are only supported for "
                                    "the Windows ABI"
                                );
                                break;
                            }
                            vreg_of[inst.dst] = new_vreg(false);
                            {
                                MOperand mem{};
                                mem.kind      = OKind::Mem;
                                mem.base_kind = MBase::InArg;
                                mem.scale     = 1;
                                mem.imm       = 8
                                                * static_cast<std::int64_t>(
                                                    func.param_count
                                                );
                                emit2(
                                    MOp::LEA,
                                    8,
                                    op_reg(vreg_of[inst.dst]),
                                    mem
                                );
                            }
                            break;
                        default:
                            fail("unsupported instruction");
                            break;
                    }
                }
            }
        };
    }  // namespace detail

    inline bool select(X64Context& context, Func const& func, MFunc& out)
    {
        out = MFunc(func.symbol, func.msabi ? &abi_win64 : context.options.abi);
        detail::Selector sel{context, func, out, {}, *out.abi};
        if (!sel.cfg.build(func))
        {
            diag_error_code(
                context.diag,
                DiagCode::BackendInvalidControlFlowGraph,
                "failed to build CFG"
            );
            return false;
        }
        auto const value_count = static_cast<std::uint32_t>(func.values.size());
        sel.vreg_of.assign(value_count + 1u, invalid_id);
        sel.use_count.assign(value_count + 1u, 0u);
        sel.fold_count.assign(value_count + 1u, 0u);
        sel.def_block.assign(value_count + 1u, invalid_id);
        sel.alloca_slot.assign(value_count + 1u, invalid_id);
        sel.block_mb.assign(func.blocks.size() + 1u, invalid_id);

        sel.count_uses();

        out.layout.reserve(sel.cfg.rpo.size());
        for (BlockId block : sel.cfg.rpo)
        {
            std::uint32_t const mb    = out.new_block();
            sel.block_mb[block]       = mb;
            out.blocks[mb].loop_depth = sel.cfg.loop_depth[block];
            out.layout.push_back(mb);
        }

        for (InstId id : func.blocks[0].insts)
        {
            Inst const& inst = func.insts[id];
            if (inst.op == Op::Alloca)
            {
                sel.alloca_slot[inst.dst] = out.new_slot(
                    inst.imm == 0 ? 1u : static_cast<std::uint32_t>(inst.imm),
                    1u << inst.a
                );
            }
        }
        for (BlockId block : sel.cfg.rpo)
        {
            for (InstId id : func.blocks[block].insts)
            {
                Inst const& inst = func.insts[id];
                if (inst.op == Op::Phi)
                {
                    sel.vreg_of[inst.dst] = sel.new_vreg(
                        detail::type_is_xmm(inst.type),
                        inst.type == Type::V256
                    );
                }
            }
        }

        if (context.options.opt_level > 0)
        {
            sel.mark_folds();
        }
        for (BlockId block : sel.cfg.rpo)
        {
            if (sel.failed)
            {
                break;
            }
            sel.select_block(block);
        }
        out.layout.insert(
            out.layout.end(),
            sel.edge_blocks.begin(),
            sel.edge_blocks.end()
        );
        return !sel.failed;
    }

}  // namespace light::codegen::x64
