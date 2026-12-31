export module light.cg.x64.enc;

import std;
export import light.cg.x64;

export namespace light::codegen::x64
{
    namespace detail
    {
        struct Form
        {
            std::uint8_t  prefix      = 0;
            bool          opsize16    = false;
            bool          rex_w       = false;
            bool          escape      = false;
            std::uint8_t  opcode      = 0;
            std::uint32_t reg         = 0;
            bool          reg_is_byte = false;
            bool          rm_is_byte  = false;
            std::uint8_t  trailing    = 0;
        };

        struct EncWriter
        {
            EncodedInst* out    = nullptr;
            bool         failed = false;

            void put(std::uint8_t byte) noexcept
            {
                if (out->length >= out->bytes.size())
                {
                    failed = true;
                    return;
                }
                out->bytes[out->length++] = byte;
            }

            void put_le(std::uint64_t value, std::uint32_t count) noexcept
            {
                for (std::uint32_t i = 0; i < count; ++i)
                {
                    put(static_cast<std::uint8_t>(value >> (8u * i)));
                }
            }

            void put_imm(std::int64_t value, std::uint32_t count) noexcept
            {
                put_le(static_cast<std::uint64_t>(value), count);
            }
        };

        [[nodiscard]] constexpr std::uint32_t hw(std::uint32_t reg) noexcept
        {
            return reg & 15u;
        }

        [[nodiscard]] constexpr bool needs_byte_rex(std::uint32_t reg) noexcept
        {
            return reg >= 4u && reg <= 7u;
        }

        [[nodiscard]] constexpr bool fits_i8(std::int64_t v) noexcept
        {
            return v >= -128 && v <= 127;
        }

        [[nodiscard]] constexpr bool fits_i32(std::int64_t v) noexcept
        {
            return v >= std::numeric_limits<std::int32_t>::min()
                   && v <= std::numeric_limits<std::int32_t>::max();
        }

        [[nodiscard]] constexpr bool is_gpr_op(MOperand const& op) noexcept
        {
            return op.kind == OKind::Reg && op.reg < 16u;
        }

        [[nodiscard]] constexpr bool is_xmm_op(MOperand const& op) noexcept
        {
            return op.kind == OKind::Reg && is_xmm(op.reg);
        }

        [[nodiscard]] constexpr bool is_rm(MOperand const& op) noexcept
        {
            return op.kind == OKind::Reg || op.kind == OKind::Mem;
        }

        [[nodiscard]] constexpr Form form_basic(
            std::uint8_t  opcode,
            std::uint32_t reg,
            std::uint32_t width
        ) noexcept
        {
            Form f{};
            f.opcode     = opcode;
            f.reg        = reg;
            f.rex_w      = (width == 8u);
            f.opsize16   = (width == 2u);
            f.rm_is_byte = (width == 1u);
            return f;
        }

        inline void put_form(
            EncWriter&      w,
            Form const&     form,
            MOperand const& rm
        ) noexcept
        {
            std::uint32_t       rex       = 0;
            bool                force_rex = false;
            std::uint32_t const reg_bits  = hw(form.reg);

            if (form.prefix != 0)
            {
                w.put(form.prefix);
            }
            else if (form.opsize16)
            {
                w.put(0x66);
            }
            if (form.rex_w)
            {
                rex |= 8u;
            }
            if (reg_bits & 8u)
            {
                rex |= 4u;
            }
            if (form.reg_is_byte && needs_byte_rex(form.reg))
            {
                force_rex = true;
            }
            if (rm.kind == OKind::Reg)
            {
                if (hw(rm.reg) & 8u)
                {
                    rex |= 1u;
                }
                if (form.rm_is_byte && needs_byte_rex(rm.reg))
                {
                    force_rex = true;
                }
            }
            else if (rm.kind == OKind::Mem)
            {
                if (rm.base_kind == MBase::Reg && (hw(rm.reg) & 8u))
                {
                    rex |= 1u;
                }
                if (rm.index != noreg && (hw(rm.index) & 8u))
                {
                    rex |= 2u;
                }
            }
            else
            {
                w.failed = true;
                return;
            }

            if (rex != 0 || force_rex)
            {
                w.put(static_cast<std::uint8_t>(0x40u | rex));
            }
            if (form.escape)
            {
                w.put(0x0F);
            }
            w.put(form.opcode);

            if (rm.kind == OKind::Reg)
            {
                w.put(
                    static_cast<std::uint8_t>(
                        0xC0u | ((reg_bits & 7u) << 3) | (hw(rm.reg) & 7u)
                    )
                );
                return;
            }

            std::int64_t const  disp       = rm.imm;
            std::uint32_t const scale_bits = rm.scale == 8u   ? 3u
                                             : rm.scale == 4u ? 2u
                                             : rm.scale == 2u ? 1u
                                                              : 0u;
            if (rm.base_kind == MBase::Rip)
            {
                w.put(static_cast<std::uint8_t>(((reg_bits & 7u) << 3) | 5u));
                w.out->has_reloc = true;
                w.out->reloc     = RelocNote{
                    RelocKind::Pc32,
                    w.out->length,
                    rm.aux,
                    disp - 4 - form.trailing
                };
                w.put_le(0, 4);
                return;
            }
            if (!fits_i32(disp))
            {
                w.failed = true;
                return;
            }
            if (rm.base_kind == MBase::None)
            {
                w.put(static_cast<std::uint8_t>(((reg_bits & 7u) << 3) | 4u));
                w.put(
                    static_cast<std::uint8_t>(
                        (scale_bits << 6)
                        | ((rm.index == noreg ? 4u : (hw(rm.index) & 7u)) << 3)
                        | 5u
                    )
                );
                w.put_le(static_cast<std::uint64_t>(disp), 4);
                return;
            }
            if (rm.base_kind != MBase::Reg)
            {
                w.failed = true;
                return;
            }
            std::uint32_t const base     = hw(rm.reg) & 7u;
            bool const          need_sib = (rm.index != noreg || base == 4u);
            std::uint32_t const mod =
                (disp == 0 && base != 5u) ? 0u : (fits_i8(disp) ? 1u : 2u);
            w.put(
                static_cast<std::uint8_t>(
                    (mod << 6) | ((reg_bits & 7u) << 3) | (need_sib ? 4u : base)
                )
            );
            if (need_sib)
            {
                if (rm.index != noreg && hw(rm.index) == 4u && rm.index < 16u)
                {
                    w.failed = true;
                    return;
                }
                w.put(
                    static_cast<std::uint8_t>(
                        (scale_bits << 6)
                        | ((rm.index == noreg ? 4u : (hw(rm.index) & 7u)) << 3)
                        | base
                    )
                );
            }
            if (mod == 1u)
            {
                w.put_le(static_cast<std::uint64_t>(disp), 1);
            }
            else if (mod == 2u)
            {
                w.put_le(static_cast<std::uint64_t>(disp), 4);
            }
        }

        // 3-byte VEX prefix (AVX / AVX2):
        //   0xC4, [~R ~X ~B mmmmm], [W ~vvvv L pp], opcode, ModRM/SIB/disp
        // pp: 0=none, 1=66, 2=F3, 3=F2; mmmmm: 1=0F, 2=0F38, 3=0F3A.
        inline bool encode_vex_rm(
            EncWriter&      w,
            std::uint8_t    pp,
            std::uint8_t    mmmmm,
            bool            l256,
            bool            rex_w,
            std::uint32_t   vvvv,
            std::uint8_t    opcode,
            std::uint32_t   reg,
            MOperand const& rm,
            std::uint8_t    trailing = 0
        ) noexcept
        {
            std::uint32_t const reg_bits = hw(reg);
            std::uint32_t       r_bit    = (reg_bits & 8u) ? 0u : 1u;
            std::uint32_t       x_bit    = 1u;
            std::uint32_t       b_bit    = 1u;
            if (rm.kind == OKind::Reg)
            {
                if (hw(rm.reg) & 8u)
                {
                    b_bit = 0u;
                }
            }
            else if (rm.kind == OKind::Mem)
            {
                if (rm.base_kind == MBase::Reg && (hw(rm.reg) & 8u))
                {
                    b_bit = 0u;
                }
                if (rm.index != noreg && (hw(rm.index) & 8u))
                {
                    x_bit = 0u;
                }
            }
            else
            {
                w.failed = true;
                return false;
            }

            w.put(0xC4);
            w.put(
                static_cast<std::uint8_t>(
                    (r_bit << 7) | (x_bit << 6) | (b_bit << 5) | (mmmmm & 0x1Fu)
                )
            );
            w.put(
                static_cast<std::uint8_t>(
                    ((rex_w ? 1u : 0u) << 7) | (((~hw(vvvv)) & 0x0Fu) << 3)
                    | ((l256 ? 1u : 0u) << 2) | (pp & 3u)
                )
            );
            w.put(opcode);

            if (rm.kind == OKind::Reg)
            {
                w.put(
                    static_cast<std::uint8_t>(
                        0xC0u | ((reg_bits & 7u) << 3) | (hw(rm.reg) & 7u)
                    )
                );
                return !w.failed;
            }
            std::int64_t const  disp       = rm.imm;
            std::uint32_t const scale_bits = rm.scale == 8u   ? 3u
                                             : rm.scale == 4u ? 2u
                                             : rm.scale == 2u ? 1u
                                                              : 0u;
            if (rm.base_kind == MBase::Rip)
            {
                w.put(static_cast<std::uint8_t>(((reg_bits & 7u) << 3) | 5u));
                w.out->has_reloc = true;
                w.out->reloc     = RelocNote{
                    RelocKind::Pc32,
                    w.out->length,
                    rm.aux,
                    disp - 4 - trailing
                };
                w.put_le(0, 4);
                return !w.failed;
            }
            if (!fits_i32(disp) || rm.base_kind != MBase::Reg)
            {
                w.failed = true;
                return false;
            }
            std::uint32_t const base     = hw(rm.reg) & 7u;
            bool const          need_sib = (rm.index != noreg || base == 4u);
            std::uint32_t const mod =
                (disp == 0 && base != 5u) ? 0u : (fits_i8(disp) ? 1u : 2u);
            w.put(
                static_cast<std::uint8_t>(
                    (mod << 6) | ((reg_bits & 7u) << 3) | (need_sib ? 4u : base)
                )
            );
            if (need_sib)
            {
                if (rm.index != noreg && hw(rm.index) == 4u && rm.index < 16u)
                {
                    w.failed = true;
                    return false;
                }
                w.put(
                    static_cast<std::uint8_t>(
                        (scale_bits << 6)
                        | ((rm.index == noreg ? 4u : (hw(rm.index) & 7u)) << 3)
                        | base
                    )
                );
            }
            if (mod == 1u)
            {
                w.put_le(static_cast<std::uint64_t>(disp), 1);
            }
            else if (mod == 2u)
            {
                w.put_le(static_cast<std::uint64_t>(disp), 4);
            }
            return !w.failed;
        }

        [[nodiscard]] constexpr std::uint8_t alu_slot(MOp op) noexcept
        {
            switch (op)
            {
                case MOp::ADD:
                    return 0;
                case MOp::OR:
                    return 1;
                case MOp::AND:
                    return 4;
                case MOp::SUB:
                    return 5;
                case MOp::XOR:
                    return 6;
                default:
                    return 7;
            }
        }

        inline bool encode_alu(EncWriter& w, MInst const& inst) noexcept
        {
            MOperand const&     dst     = inst.ops[0];
            MOperand const&     src     = inst.ops[1];
            std::uint32_t const width   = inst.width;
            bool const          is_test = (inst.op == MOp::TEST);
            std::uint8_t const  slot    = is_test ? 0u : alu_slot(inst.op);
            if (width != 1u && width != 2u && width != 4u && width != 8u)
            {
                return false;
            }
            if (src.kind == OKind::Imm)
            {
                std::int64_t const imm = src.imm;
                if (!is_rm(dst) || !fits_i32(imm))
                {
                    return false;
                }
                if (is_test)
                {
                    Form form = form_basic(width == 1u ? 0xF6 : 0xF7, 0, width);
                    form.trailing = static_cast<std::uint8_t>(
                        width == 1u   ? 1
                        : width == 2u ? 2
                                      : 4
                    );
                    put_form(w, form, dst);
                    w.put_imm(imm, form.trailing);
                    return !w.failed;
                }
                if (width == 1u)
                {
                    Form form     = form_basic(0x80, slot, 1);
                    form.trailing = 1;
                    put_form(w, form, dst);
                    w.put_imm(imm, 1);
                }
                else if (fits_i8(imm))
                {
                    Form form     = form_basic(0x83, slot, width);
                    form.trailing = 1;
                    put_form(w, form, dst);
                    w.put_imm(imm, 1);
                }
                else
                {
                    Form form = form_basic(0x81, slot, width);
                    form.trailing =
                        static_cast<std::uint8_t>(width == 2u ? 2 : 4);
                    put_form(w, form, dst);
                    w.put_imm(imm, form.trailing);
                }
                return !w.failed;
            }
            if (is_gpr_op(src) && is_rm(dst))
            {
                Form form = form_basic(
                    is_test
                        ? static_cast<std::uint8_t>(width == 1u ? 0x84 : 0x85)
                        : static_cast<std::uint8_t>(
                              (slot << 3) | (width == 1u ? 0u : 1u)
                          ),
                    src.reg,
                    width
                );
                form.reg_is_byte = (width == 1u);
                put_form(w, form, dst);
                return !w.failed;
            }
            if (is_gpr_op(dst) && src.kind == OKind::Mem && !is_test)
            {
                Form form = form_basic(
                    static_cast<std::uint8_t>(
                        (slot << 3) | (width == 1u ? 2u : 3u)
                    ),
                    dst.reg,
                    width
                );
                form.reg_is_byte = (width == 1u);
                put_form(w, form, src);
                return !w.failed;
            }
            return false;
        }

        inline bool encode_mov(EncWriter& w, MInst const& inst) noexcept
        {
            MOperand const& dst   = inst.ops[0];
            MOperand const& src   = inst.ops[1];
            std::uint32_t   width = inst.width;
            if (width != 1u && width != 2u && width != 4u && width != 8u)
            {
                return false;
            }
            if (src.kind == OKind::Imm)
            {
                std::int64_t const imm = src.imm;
                if (is_gpr_op(dst))
                {
                    std::uint32_t const reg = hw(dst.reg);
                    if (width == 8u && imm >= 0
                        && imm <= static_cast<std::int64_t>(
                               std::numeric_limits<std::uint32_t>::max()
                           ))
                    {
                        width = 4u;
                    }
                    if (width == 8u && !fits_i32(imm))
                    {
                        w.put(
                            static_cast<std::uint8_t>(0x48u | ((reg >> 3) & 1u))
                        );
                        w.put(static_cast<std::uint8_t>(0xB8u | (reg & 7u)));
                        w.put_imm(imm, 8);
                        return !w.failed;
                    }
                    if (width == 8u)
                    {
                        Form form     = form_basic(0xC7, 0, 8);
                        form.trailing = 4;
                        put_form(w, form, dst);
                        w.put_imm(imm, 4);
                        return !w.failed;
                    }
                    if (width == 2u)
                    {
                        w.put(0x66);
                    }
                    if (((reg >> 3) & 1u)
                        || (width == 1u && needs_byte_rex(dst.reg)))
                    {
                        w.put(
                            static_cast<std::uint8_t>(0x40u | ((reg >> 3) & 1u))
                        );
                    }
                    w.put(
                        static_cast<std::uint8_t>(
                            (width == 1u ? 0xB0u : 0xB8u) | (reg & 7u)
                        )
                    );
                    w.put_imm(imm, width);
                    return !w.failed;
                }
                if (dst.kind == OKind::Mem && fits_i32(imm))
                {
                    Form form = form_basic(width == 1u ? 0xC6 : 0xC7, 0, width);
                    form.trailing = static_cast<std::uint8_t>(
                        width == 1u   ? 1
                        : width == 2u ? 2
                                      : 4
                    );
                    put_form(w, form, dst);
                    w.put_imm(imm, form.trailing);
                    return !w.failed;
                }
                return false;
            }
            if (is_gpr_op(src) && is_rm(dst))
            {
                Form form =
                    form_basic(width == 1u ? 0x88 : 0x89, src.reg, width);
                form.reg_is_byte = (width == 1u);
                put_form(w, form, dst);
                return !w.failed;
            }
            if (is_gpr_op(dst) && src.kind == OKind::Mem)
            {
                Form form =
                    form_basic(width == 1u ? 0x8A : 0x8B, dst.reg, width);
                form.reg_is_byte = (width == 1u);
                put_form(w, form, src);
                return !w.failed;
            }
            return false;
        }

        [[nodiscard]] constexpr std::uint8_t sse_prefix(
            std::uint32_t width
        ) noexcept
        {
            return width == 4u ? 0xF3 : 0xF2;
        }

        inline bool encode_sse_rm(
            EncWriter&      w,
            std::uint8_t    prefix,
            bool            rex_w,
            std::uint8_t    opcode,
            std::uint32_t   reg,
            MOperand const& rm
        ) noexcept
        {
            Form form{};
            form.prefix = prefix;
            form.rex_w  = rex_w;
            form.escape = true;
            form.opcode = opcode;
            form.reg    = reg;
            put_form(w, form, rm);
            return !w.failed;
        }
    }  // namespace detail

    [[nodiscard]] inline bool encode(
        MInst const& inst,
        EncodedInst& out,
        bool         prefer_vex = false
    ) noexcept
    {
        out = EncodedInst{};
        detail::EncWriter   w{&out, false};
        MOperand const&     a     = inst.ops[0];
        MOperand const&     b     = inst.ops[1];
        std::uint32_t const width = inst.width;

        switch (inst.op)
        {
            case MOp::MOV:
                return detail::encode_mov(w, inst);
            case MOp::ADD:
            case MOp::SUB:
            case MOp::AND:
            case MOp::OR:
            case MOp::XOR:
            case MOp::CMP:
            case MOp::TEST:
                return detail::encode_alu(w, inst);
            case MOp::MOVZX:
            {
                if (!detail::is_gpr_op(a) || !detail::is_rm(b)
                    || (width != 1u && width != 2u))
                {
                    return false;
                }
                detail::Form form{};
                form.escape     = true;
                form.reg        = a.reg;
                form.opcode     = (width == 1u) ? 0xB6 : 0xB7;
                form.rm_is_byte = (width == 1u);
                detail::put_form(w, form, b);
                return !w.failed;
            }
            case MOp::MOVSX:
            {
                if (!detail::is_gpr_op(a) || !detail::is_rm(b)
                    || (width != 1u && width != 2u && width != 4u))
                {
                    return false;
                }
                detail::Form form{};
                form.escape     = (width != 4u);
                form.reg        = a.reg;
                form.rex_w      = (inst.width2 == 8u);
                form.rm_is_byte = (width == 1u);
                form.opcode     = (width == 1u)   ? 0xBE
                                  : (width == 2u) ? 0xBF
                                                  : 0x63;
                detail::put_form(w, form, b);
                return !w.failed;
            }
            case MOp::LEA:
            {
                if (!detail::is_gpr_op(a) || b.kind != OKind::Mem
                    || (width != 4u && width != 8u))
                {
                    return false;
                }
                detail::Form form = detail::form_basic(0x8D, a.reg, width);
                detail::put_form(w, form, b);
                return !w.failed;
            }
            case MOp::IMUL2:
            {
                if (!detail::is_gpr_op(a) || !detail::is_rm(b) || width == 1u)
                {
                    return false;
                }
                detail::Form form{};
                form.escape   = true;
                form.opcode   = 0xAF;
                form.reg      = a.reg;
                form.rex_w    = (width == 8u);
                form.opsize16 = (width == 2u);
                detail::put_form(w, form, b);
                return !w.failed;
            }
            case MOp::IMUL3:
            {
                MOperand const& imm = inst.ops[2];
                if (!detail::is_gpr_op(a) || !detail::is_rm(b)
                    || imm.kind != OKind::Imm || width == 1u
                    || !detail::fits_i32(imm.imm))
                {
                    return false;
                }
                detail::Form form{};
                form.opcode   = detail::fits_i8(imm.imm) ? 0x6B : 0x69;
                form.reg      = a.reg;
                form.rex_w    = (width == 8u);
                form.opsize16 = (width == 2u);
                form.trailing = static_cast<std::uint8_t>(
                    detail::fits_i8(imm.imm) ? 1 : (width == 2u ? 2 : 4)
                );
                detail::put_form(w, form, b);
                w.put_imm(imm.imm, form.trailing);
                return !w.failed;
            }
            case MOp::NEG:
            case MOp::NOT:
            {
                if (!detail::is_rm(a))
                {
                    return false;
                }
                detail::Form form = detail::form_basic(
                    width == 1u ? 0xF6 : 0xF7,
                    inst.op == MOp::NEG ? 3u : 2u,
                    width
                );
                detail::put_form(w, form, a);
                return !w.failed;
            }
            case MOp::SHL:
            case MOp::SHR:
            case MOp::SAR:
            {
                if (!detail::is_rm(a))
                {
                    return false;
                }
                std::uint32_t const slot = inst.op == MOp::SHL   ? 4u
                                           : inst.op == MOp::SHR ? 5u
                                                                 : 7u;
                if (b.kind == OKind::Imm)
                {
                    detail::Form form = detail::form_basic(
                        width == 1u ? 0xC0 : 0xC1,
                        slot,
                        width
                    );
                    form.trailing = 1;
                    detail::put_form(w, form, a);
                    w.put_imm(b.imm, 1);
                }
                else
                {
                    detail::Form form = detail::form_basic(
                        width == 1u ? 0xD2 : 0xD3,
                        slot,
                        width
                    );
                    detail::put_form(w, form, a);
                }
                return !w.failed;
            }
            case MOp::IDIV:
            case MOp::DIV:
            {
                if (!detail::is_rm(a) || (width != 4u && width != 8u))
                {
                    return false;
                }
                detail::Form form = detail::form_basic(
                    0xF7,
                    inst.op == MOp::IDIV ? 7u : 6u,
                    width
                );
                detail::put_form(w, form, a);
                return !w.failed;
            }
            case MOp::CDQ:
                if (width == 8u)
                {
                    w.put(0x48);
                }
                w.put(0x99);
                return !w.failed;
            case MOp::SETCC:
            {
                if (!detail::is_rm(a))
                {
                    return false;
                }
                detail::Form form{};
                form.escape = true;
                form.opcode = static_cast<std::uint8_t>(
                    0x90u + static_cast<std::uint8_t>(inst.cc)
                );
                form.reg        = 0;
                form.rm_is_byte = true;
                detail::put_form(w, form, a);
                return !w.failed;
            }
            case MOp::CMOVCC:
            {
                if (!detail::is_gpr_op(a) || !detail::is_rm(b) || width == 1u)
                {
                    return false;
                }
                detail::Form form{};
                form.escape = true;
                form.opcode = static_cast<std::uint8_t>(
                    0x40u + static_cast<std::uint8_t>(inst.cc)
                );
                form.reg      = a.reg;
                form.rex_w    = (width == 8u);
                form.opsize16 = (width == 2u);
                detail::put_form(w, form, b);
                return !w.failed;
            }
            case MOp::CALL:
                if (a.kind == OKind::Sym)
                {
                    w.put(0xE8);
                    out.has_reloc = true;
                    out.reloc =
                        RelocNote{RelocKind::Plt32, out.length, a.aux, -4};
                    w.put_le(0, 4);
                }
                else
                {
                    if (!detail::is_rm(a))
                    {
                        return false;
                    }
                    detail::Form form{};
                    form.opcode = 0xFF;
                    form.reg    = 2;
                    detail::put_form(w, form, a);
                }
                return !w.failed;
            case MOp::RET:
                w.put(0xC3);
                return true;
            case MOp::UD2:
                w.put(0x0F);
                w.put(0x0B);
                return true;
            case MOp::MFENCE:
                w.put(0x0F);
                w.put(0xAE);
                w.put(0xF0);
                return true;
            case MOp::PAUSE:
                w.put(0xF3);
                w.put(0x90);
                return true;
            case MOp::GS_LOAD64:
            {
                if (!detail::is_gpr_op(a) || b.kind != OKind::Imm)
                {
                    return false;
                }
                std::uint32_t const dst = detail::hw(a.reg);
                w.put(0x65u);
                w.put(
                    static_cast<std::uint8_t>(
                        0x48u | ((dst >= 8u) ? 0x04u : 0u)
                    )
                );
                w.put(0x8Bu);
                w.put(static_cast<std::uint8_t>(0x04u | ((dst & 7u) << 3)));
                w.put(0x25u);
                w.put_le(
                    static_cast<std::uint64_t>(static_cast<std::uint32_t>(
                        static_cast<std::int32_t>(b.imm)
                    )),
                    4u
                );
                return true;
            }
            case MOp::XCHG:
            case MOp::XADD:
            case MOp::CMPXCHG:
            {
                if (!detail::is_rm(a) || !detail::is_gpr_op(b)
                    || (width != 1u && width != 2u && width != 4u
                        && width != 8u))
                {
                    return false;
                }
                detail::Form form{};
                form.reg         = b.reg;
                form.rex_w       = (width == 8u);
                form.opsize16    = (width == 2u);
                form.rm_is_byte  = (width == 1u);
                form.reg_is_byte = (width == 1u);
                if (inst.op == MOp::XCHG)
                {
                    form.opcode = (width == 1u) ? 0x86 : 0x87;
                }
                else
                {
                    w.put(0xF0);
                    form.escape = true;
                    form.opcode = (inst.op == MOp::XADD)
                                      ? static_cast<std::uint8_t>(
                                            width == 1u ? 0xC0 : 0xC1
                                        )
                                      : static_cast<std::uint8_t>(
                                            width == 1u ? 0xB0 : 0xB1
                                        );
                }
                detail::put_form(w, form, a);
                return !w.failed;
            }
            case MOp::PUSH:
            case MOp::POP:
            {
                if (!detail::is_gpr_op(a))
                {
                    return false;
                }
                std::uint32_t const reg = detail::hw(a.reg);
                if (reg & 8u)
                {
                    w.put(0x41);
                }
                w.put(
                    static_cast<std::uint8_t>(
                        (inst.op == MOp::PUSH ? 0x50u : 0x58u) | (reg & 7u)
                    )
                );
                return true;
            }
            case MOp::REP_MOVSB:
                w.put(0xF3);
                w.put(0xA4);
                return true;
            case MOp::REP_STOSB:
                w.put(0xF3);
                w.put(0xAA);
                return true;
            case MOp::MOVS:
            {
                if (width != 4u && width != 8u)
                {
                    return false;
                }
                std::uint8_t const pp = (width == 4u) ? 2u : 3u;
                if (detail::is_xmm_op(a) && detail::is_rm(b))
                {
                    if (prefer_vex)
                    {
                        std::uint32_t const vvvv =
                            (b.kind == OKind::Reg) ? a.reg : 0u;
                        return detail::encode_vex_rm(
                            w,
                            pp,
                            1,
                            false,
                            false,
                            vvvv,
                            0x10,
                            a.reg,
                            b
                        );
                    }
                    return detail::encode_sse_rm(
                        w,
                        detail::sse_prefix(width),
                        false,
                        0x10,
                        a.reg,
                        b
                    );
                }
                if (a.kind == OKind::Mem && detail::is_xmm_op(b))
                {
                    if (prefer_vex)
                    {
                        return detail::encode_vex_rm(
                            w,
                            pp,
                            1,
                            false,
                            false,
                            0,
                            0x11,
                            b.reg,
                            a
                        );
                    }
                    return detail::encode_sse_rm(
                        w,
                        detail::sse_prefix(width),
                        false,
                        0x11,
                        b.reg,
                        a
                    );
                }
                return false;
            }
            case MOp::MOVAPS:
            case MOp::MOVUPS:
            {
                std::uint8_t const load =
                    (inst.op == MOp::MOVAPS) ? 0x28 : 0x10;
                if (inst.width == 32u || prefer_vex)
                {
                    bool const l256 = (inst.width == 32u);
                    if (detail::is_xmm_op(a) && detail::is_rm(b))
                    {
                        return detail::encode_vex_rm(
                            w,
                            0,
                            1,
                            l256,
                            false,
                            0,
                            load,
                            a.reg,
                            b
                        );
                    }
                    if (a.kind == OKind::Mem && detail::is_xmm_op(b))
                    {
                        return detail::encode_vex_rm(
                            w,
                            0,
                            1,
                            l256,
                            false,
                            0,
                            static_cast<std::uint8_t>(load + 1u),
                            b.reg,
                            a
                        );
                    }
                    return false;
                }
                if (detail::is_xmm_op(a) && detail::is_rm(b))
                {
                    return detail::encode_sse_rm(w, 0, false, load, a.reg, b);
                }
                if (a.kind == OKind::Mem && detail::is_xmm_op(b))
                {
                    return detail::encode_sse_rm(
                        w,
                        0,
                        false,
                        static_cast<std::uint8_t>(load + 1u),
                        b.reg,
                        a
                    );
                }
                return false;
            }
            case MOp::ADDS:
            case MOp::SUBS:
            case MOp::MULS:
            case MOp::DIVS:
            {
                std::uint8_t const opcode = inst.op == MOp::ADDS   ? 0x58
                                            : inst.op == MOp::MULS ? 0x59
                                            : inst.op == MOp::SUBS ? 0x5C
                                                                   : 0x5E;
                bool const         has3   = (inst.ops[2].kind != OKind::None);
                MOperand const&    src1   = has3 ? b : a;
                MOperand const&    src2   = has3 ? inst.ops[2] : b;
                if (!detail::is_xmm_op(a) || !detail::is_xmm_op(src1)
                    || !detail::is_rm(src2) || (width != 4u && width != 8u))
                {
                    return false;
                }
                if (has3 && !prefer_vex)
                {
                    return false;
                }
                if (prefer_vex)
                {
                    std::uint8_t const pp = (width == 4u) ? 2u : 3u;
                    return detail::encode_vex_rm(
                        w,
                        pp,
                        1,
                        false,
                        false,
                        src1.reg,
                        opcode,
                        a.reg,
                        src2
                    );
                }
                return detail::encode_sse_rm(
                    w,
                    detail::sse_prefix(width),
                    false,
                    opcode,
                    a.reg,
                    src2
                );
            }
            case MOp::UCOMIS:
                if (!detail::is_xmm_op(a) || !detail::is_rm(b)
                    || (width != 4u && width != 8u))
                {
                    return false;
                }
                if (prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        width == 8u ? 1 : 0,
                        1,
                        false,
                        false,
                        0,
                        0x2E,
                        a.reg,
                        b
                    );
                }
                return detail::encode_sse_rm(
                    w,
                    width == 8u ? 0x66 : 0,
                    false,
                    0x2E,
                    a.reg,
                    b
                );
            case MOp::CVTSI2S:
                if (!detail::is_xmm_op(a) || !detail::is_rm(b)
                    || (width != 4u && width != 8u)
                    || (inst.width2 != 4u && inst.width2 != 8u))
                {
                    return false;
                }
                if (prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        width == 4u ? 2 : 3,
                        1,
                        false,
                        inst.width2 == 8u,
                        a.reg,
                        0x2A,
                        a.reg,
                        b
                    );
                }
                return detail::encode_sse_rm(
                    w,
                    detail::sse_prefix(width),
                    inst.width2 == 8u,
                    0x2A,
                    a.reg,
                    b
                );
            case MOp::CVTTS2SI:
                if (!detail::is_gpr_op(a) || !detail::is_rm(b)
                    || (width != 4u && width != 8u)
                    || (inst.width2 != 4u && inst.width2 != 8u))
                {
                    return false;
                }
                if (prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        width == 4u ? 2 : 3,
                        1,
                        false,
                        inst.width2 == 8u,
                        0,
                        0x2C,
                        a.reg,
                        b
                    );
                }
                return detail::encode_sse_rm(
                    w,
                    detail::sse_prefix(width),
                    inst.width2 == 8u,
                    0x2C,
                    a.reg,
                    b
                );
            case MOp::CVTS2S:
                if (!detail::is_xmm_op(a) || !detail::is_rm(b)
                    || (width != 4u && width != 8u))
                {
                    return false;
                }
                if (prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        width == 4u ? 2 : 3,
                        1,
                        false,
                        false,
                        a.reg,
                        0x5A,
                        a.reg,
                        b
                    );
                }
                return detail::encode_sse_rm(
                    w,
                    detail::sse_prefix(width),
                    false,
                    0x5A,
                    a.reg,
                    b
                );
            case MOp::XORPS:
            case MOp::ANDPS:
            case MOp::ANDNPS:
            case MOp::ORPS:
            {
                std::uint8_t const opcode = inst.op == MOp::XORPS    ? 0x57
                                            : inst.op == MOp::ANDPS  ? 0x54
                                            : inst.op == MOp::ANDNPS ? 0x55
                                                                     : 0x56;
                if (!detail::is_xmm_op(a) || !detail::is_rm(b))
                {
                    return false;
                }
                if (prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        0,
                        1,
                        false,
                        false,
                        a.reg,
                        opcode,
                        a.reg,
                        b
                    );
                }
                return detail::encode_sse_rm(w, 0, false, opcode, a.reg, b);
            }
            case MOp::MOVQ_XG:
                if (!detail::is_xmm_op(a) || !detail::is_rm(b))
                {
                    return false;
                }
                if (prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        1,
                        1,
                        false,
                        width == 8u,
                        0,
                        0x6E,
                        a.reg,
                        b
                    );
                }
                return detail::encode_sse_rm(
                    w,
                    0x66,
                    width == 8u,
                    0x6E,
                    a.reg,
                    b
                );
            case MOp::MOVQ_GX:
                if (!detail::is_gpr_op(a) || !detail::is_xmm_op(b))
                {
                    return false;
                }
                if (prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        1,
                        1,
                        false,
                        width == 8u,
                        0,
                        0x7E,
                        b.reg,
                        a
                    );
                }
                return detail::encode_sse_rm(
                    w,
                    0x66,
                    width == 8u,
                    0x7E,
                    b.reg,
                    a
                );
            case MOp::MOVQ_XM:
                if (!detail::is_xmm_op(a) || !detail::is_rm(b))
                {
                    return false;
                }
                if (prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        2,
                        1,
                        false,
                        false,
                        0,
                        0x7E,
                        a.reg,
                        b
                    );
                }
                return detail::encode_sse_rm(w, 0xF3, false, 0x7E, a.reg, b);
            case MOp::MOVQ_MX:
                if (a.kind != OKind::Mem || !detail::is_xmm_op(b))
                {
                    return false;
                }
                if (prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        1,
                        1,
                        false,
                        false,
                        0,
                        0xD6,
                        b.reg,
                        a
                    );
                }
                return detail::encode_sse_rm(w, 0x66, false, 0xD6, b.reg, a);
            case MOp::VPMOVZXDQ:
                if (!detail::is_xmm_op(a) || !detail::is_rm(b))
                {
                    return false;
                }
                return detail::encode_vex_rm(
                    w,
                    1,
                    2,
                    width == 32u,
                    false,
                    0,
                    0x35,
                    a.reg,
                    b
                );
            case MOp::MOVDQU:
                if (width == 32u || prefer_vex)
                {
                    bool const l256 = (width == 32u);
                    if (detail::is_xmm_op(a) && detail::is_rm(b))
                    {
                        return detail::encode_vex_rm(
                            w,
                            2,
                            1,
                            l256,
                            false,
                            0,
                            0x6F,
                            a.reg,
                            b
                        );
                    }
                    if (a.kind == OKind::Mem && detail::is_xmm_op(b))
                    {
                        return detail::encode_vex_rm(
                            w,
                            2,
                            1,
                            l256,
                            false,
                            0,
                            0x7F,
                            b.reg,
                            a
                        );
                    }
                    return false;
                }
                if (detail::is_xmm_op(a) && detail::is_rm(b))
                {
                    return detail::encode_sse_rm(
                        w,
                        0xF3,
                        false,
                        0x6F,
                        a.reg,
                        b
                    );
                }
                if (a.kind == OKind::Mem && detail::is_xmm_op(b))
                {
                    return detail::encode_sse_rm(
                        w,
                        0xF3,
                        false,
                        0x7F,
                        b.reg,
                        a
                    );
                }
                return false;
            case MOp::PADDD:
            case MOp::PSUBD:
            case MOp::PADDQ:
            case MOp::PXOR:
            case MOp::PAND:
            case MOp::POR:
            case MOp::PADDB:
            case MOp::PSUBB:
            case MOp::PMINUB:
            case MOp::PCMPEQB:
            case MOp::PSADBW:
            case MOp::PUNPCKLBW:
            case MOp::PUNPCKLWD:
            case MOp::PUNPCKLDQ:
            case MOp::PUNPCKLQDQ:
            {
                std::uint8_t const opc  = (inst.op == MOp::PADDD)       ? 0xFE
                                          : (inst.op == MOp::PSUBD)     ? 0xFA
                                          : (inst.op == MOp::PADDQ)     ? 0xD4
                                          : (inst.op == MOp::PXOR)      ? 0xEF
                                          : (inst.op == MOp::PAND)      ? 0xDB
                                          : (inst.op == MOp::POR)       ? 0xEB
                                          : (inst.op == MOp::PADDB)     ? 0xFC
                                          : (inst.op == MOp::PSUBB)     ? 0xF8
                                          : (inst.op == MOp::PMINUB)    ? 0xDA
                                          : (inst.op == MOp::PCMPEQB)   ? 0x74
                                          : (inst.op == MOp::PSADBW)    ? 0xF6
                                          : (inst.op == MOp::PUNPCKLBW) ? 0x60
                                          : (inst.op == MOp::PUNPCKLWD) ? 0x61
                                          : (inst.op == MOp::PUNPCKLDQ) ? 0x62
                                                                        : 0x6C;
                bool const         has3 = (inst.ops[2].kind != OKind::None);
                MOperand const&    src1 = has3 ? b : a;
                MOperand const&    src2 = has3 ? inst.ops[2] : b;
                if (!detail::is_xmm_op(a) || !detail::is_xmm_op(src1)
                    || !detail::is_rm(src2))
                {
                    return false;
                }
                if (has3 && !(width == 32u || prefer_vex))
                {
                    return false;
                }
                if (width == 32u || prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        1,
                        1,
                        width == 32u,
                        false,
                        src1.reg,
                        opc,
                        a.reg,
                        src2
                    );
                }
                return detail::encode_sse_rm(w, 0x66, false, opc, a.reg, src2);
            }
            case MOp::PMULLD:
            {
                // 66 0F 38 40 /r (SSE4.1) / VEX.256.66.0F38.WIG 40 /r (AVX2)
                if (!detail::is_xmm_op(a) || !detail::is_rm(b))
                {
                    return false;
                }
                if (width == 32u)
                {
                    return detail::encode_vex_rm(
                        w,
                        1,
                        2,
                        true,
                        false,
                        a.reg,
                        0x40,
                        a.reg,
                        b
                    );
                }
                w.put(0x66);
                std::uint32_t rex = 0;
                if (detail::hw(a.reg) & 8u)
                {
                    rex |= 4u;
                }
                if (b.kind == OKind::Reg && (detail::hw(b.reg) & 8u))
                {
                    rex |= 1u;
                }
                else if (b.kind == OKind::Mem)
                {
                    if (b.base_kind == MBase::Reg && (detail::hw(b.reg) & 8u))
                    {
                        rex |= 1u;
                    }
                    if (b.index != noreg && (detail::hw(b.index) & 8u))
                    {
                        rex |= 2u;
                    }
                }
                if (rex != 0)
                {
                    w.put(static_cast<std::uint8_t>(0x40u | rex));
                }
                w.put(0x0F);
                w.put(0x38);
                detail::Form form{};
                form.opcode = 0x40;
                form.reg    = detail::hw(a.reg) & 7u;
                w.put(form.opcode);
                if (b.kind == OKind::Reg)
                {
                    w.put(
                        static_cast<std::uint8_t>(
                            0xC0u | ((detail::hw(a.reg) & 7u) << 3)
                            | (detail::hw(b.reg) & 7u)
                        )
                    );
                    return !w.failed;
                }
                return false;
            }
            case MOp::ADDPS:
            case MOp::SUBPS:
            case MOp::MULPS:
            case MOp::DIVPS:
            case MOp::ADDPD:
            case MOp::SUBPD:
            case MOp::MULPD:
            case MOp::DIVPD:
            {
                bool const is_pd =
                    (inst.op == MOp::ADDPD || inst.op == MOp::SUBPD
                     || inst.op == MOp::MULPD || inst.op == MOp::DIVPD);
                std::uint8_t const opc =
                    (inst.op == MOp::ADDPS || inst.op == MOp::ADDPD)   ? 0x58
                    : (inst.op == MOp::SUBPS || inst.op == MOp::SUBPD) ? 0x5C
                    : (inst.op == MOp::MULPS || inst.op == MOp::MULPD) ? 0x59
                                                                       : 0x5E;
                bool const      has3 = (inst.ops[2].kind != OKind::None);
                MOperand const& src1 = has3 ? b : a;
                MOperand const& src2 = has3 ? inst.ops[2] : b;
                if (!detail::is_xmm_op(a) || !detail::is_xmm_op(src1)
                    || !detail::is_rm(src2))
                {
                    return false;
                }
                if (has3 && !(width == 32u || prefer_vex))
                {
                    return false;
                }
                if (width == 32u || prefer_vex)
                {
                    return detail::encode_vex_rm(
                        w,
                        is_pd ? 1 : 0,
                        1,
                        width == 32u,
                        false,
                        src1.reg,
                        opc,
                        a.reg,
                        src2
                    );
                }
                return detail::encode_sse_rm(
                    w,
                    is_pd ? 0x66 : 0,
                    false,
                    opc,
                    a.reg,
                    src2
                );
            }
            case MOp::MUL_U:
            {
                if (!detail::is_rm(a) || (width != 4u && width != 8u))
                {
                    return false;
                }
                detail::Form form = detail::form_basic(0xF7, 4u, width);
                detail::put_form(w, form, a);
                return !w.failed;
            }
            case MOp::POPCNT:
            {
                if (!detail::is_gpr_op(a) || !detail::is_rm(b)
                    || (width != 4u && width != 8u))
                {
                    return false;
                }
                detail::Form form{};
                form.prefix = 0xF3;
                form.rex_w  = (width == 8u);
                form.escape = true;
                form.opcode = 0xB8;
                form.reg    = a.reg;
                detail::put_form(w, form, b);
                return !w.failed;
            }
            case MOp::PSLLD_I:
            case MOp::PSRLD_I:
            case MOp::PSLLQ_I:
            case MOp::PSRLQ_I:
            case MOp::PSRLDQ:
            {
                if (!detail::is_xmm_op(a) || b.kind != OKind::Imm)
                {
                    return false;
                }
                std::uint8_t const opc =
                    (inst.op == MOp::PSLLD_I || inst.op == MOp::PSRLD_I) ? 0x72
                                                                         : 0x73;
                std::uint32_t const slot =
                    (inst.op == MOp::PSLLD_I || inst.op == MOp::PSLLQ_I)   ? 6u
                    : (inst.op == MOp::PSRLD_I || inst.op == MOp::PSRLQ_I) ? 2u
                                                                           : 3u;
                if (width == 32u || prefer_vex)
                {
                    if (!detail::encode_vex_rm(
                            w,
                            1,
                            1,
                            width == 32u,
                            false,
                            a.reg,
                            opc,
                            slot,
                            a,
                            1
                        ))
                    {
                        return false;
                    }
                    w.put(static_cast<std::uint8_t>(b.imm & 0xFF));
                    return !w.failed;
                }
                if (!detail::encode_sse_rm(w, 0x66, false, opc, slot, a))
                {
                    return false;
                }
                w.put(static_cast<std::uint8_t>(b.imm & 0xFF));
                return !w.failed;
            }
            case MOp::PSHUFD:
            {
                MOperand const& c = inst.ops[2];
                if (!detail::is_xmm_op(a) || !detail::is_rm(b)
                    || c.kind != OKind::Imm)
                {
                    return false;
                }
                if (width == 32u || prefer_vex)
                {
                    if (!detail::encode_vex_rm(
                            w,
                            1,
                            1,
                            width == 32u,
                            false,
                            0,
                            0x70,
                            a.reg,
                            b,
                            1
                        ))
                    {
                        return false;
                    }
                    w.put(static_cast<std::uint8_t>(c.imm & 0xFF));
                    return !w.failed;
                }
                if (!detail::encode_sse_rm(w, 0x66, false, 0x70, a.reg, b))
                {
                    return false;
                }
                w.put(static_cast<std::uint8_t>(c.imm & 0xFF));
                return !w.failed;
            }
            case MOp::VPBROADCASTD:
            case MOp::VPBROADCASTB:
            {
                if (!detail::is_xmm_op(a) || !detail::is_rm(b))
                {
                    return false;
                }
                std::uint8_t const opc =
                    (inst.op == MOp::VPBROADCASTD) ? 0x58 : 0x78;
                return detail::encode_vex_rm(
                    w,
                    1,
                    2,
                    width == 32u,
                    false,
                    0,
                    opc,
                    a.reg,
                    b
                );
            }
            case MOp::VEXTRACTI128:
            {
                MOperand const& c = inst.ops[2];
                if (!detail::is_rm(a) || !detail::is_xmm_op(b)
                    || c.kind != OKind::Imm)
                {
                    return false;
                }
                if (!detail::encode_vex_rm(
                        w,
                        1,
                        3,
                        true,
                        false,
                        0,
                        0x39,
                        b.reg,
                        a,
                        1
                    ))
                {
                    return false;
                }
                w.put(static_cast<std::uint8_t>(c.imm & 0xFF));
                return !w.failed;
            }
            case MOp::VZEROUPPER:
                w.put(0xC5);
                w.put(0xF8);
                w.put(0x77);
                return !w.failed;
            default:
                return false;
        }
    }

    [[nodiscard]] constexpr std::string_view reg_name(
        std::uint32_t reg,
        std::uint32_t width
    ) noexcept
    {
        constexpr std::array<std::string_view, 16> gpr64{
            "rax",
            "rcx",
            "rdx",
            "rbx",
            "rsp",
            "rbp",
            "rsi",
            "rdi",
            "r8",
            "r9",
            "r10",
            "r11",
            "r12",
            "r13",
            "r14",
            "r15"
        };
        constexpr std::array<std::string_view, 16> gpr32{
            "eax",
            "ecx",
            "edx",
            "ebx",
            "esp",
            "ebp",
            "esi",
            "edi",
            "r8d",
            "r9d",
            "r10d",
            "r11d",
            "r12d",
            "r13d",
            "r14d",
            "r15d"
        };
        constexpr std::array<std::string_view, 16> gpr16{
            "ax",
            "cx",
            "dx",
            "bx",
            "sp",
            "bp",
            "si",
            "di",
            "r8w",
            "r9w",
            "r10w",
            "r11w",
            "r12w",
            "r13w",
            "r14w",
            "r15w"
        };
        constexpr std::array<std::string_view, 16> gpr8{
            "al",
            "cl",
            "dl",
            "bl",
            "spl",
            "bpl",
            "sil",
            "dil",
            "r8b",
            "r9b",
            "r10b",
            "r11b",
            "r12b",
            "r13b",
            "r14b",
            "r15b"
        };
        constexpr std::array<std::string_view, 16> xmm_names{
            "xmm0",
            "xmm1",
            "xmm2",
            "xmm3",
            "xmm4",
            "xmm5",
            "xmm6",
            "xmm7",
            "xmm8",
            "xmm9",
            "xmm10",
            "xmm11",
            "xmm12",
            "xmm13",
            "xmm14",
            "xmm15"
        };
        if (reg >= 16u && reg < 32u)
        {
            return xmm_names[reg - 16u];
        }
        if (reg >= 16u)
        {
            return "?";
        }
        switch (width)
        {
            case 1:
                return gpr8[reg];
            case 2:
                return gpr16[reg];
            case 4:
                return gpr32[reg];
            default:
                return gpr64[reg];
        }
    }

}  // namespace light::codegen::x64
