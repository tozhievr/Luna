export module light.cg.x64.emit;

import std;
export import light.cg.x64;
export import light.cg.x64.enc;
export import light.cg.x64.isel;
export import light.cg.x64.ra;
export import light.cg.x64.ra_color;
export import light.cg.x64.peephole;
export import light.cg.x64.frame;
export import light.cg.x64.sched;

export namespace light::codegen::x64
{
    namespace detail
    {
        struct EmitItem
        {
            EncodedInst   encoded{};
            std::uint8_t  size         = 0;
            bool          is_jump      = false;
            bool          is_long      = false;
            std::uint32_t target_block = 0;
            std::uint32_t offset       = 0;
        };

        inline constexpr std::array<std::string_view, 16> cc_names{
            "o",
            "no",
            "b",
            "ae",
            "e",
            "ne",
            "be",
            "a",
            "s",
            "ns",
            "p",
            "np",
            "l",
            "ge",
            "le",
            "g"
        };

        template <typename... Args>
        inline void asm_fmt(
            ByteBuffer&                 out,
            std::format_string<Args...> fmt,
            Args&&... args
        )
        {
            out.push_text(std::format(fmt, std::forward<Args>(args)...));
        }

        inline void print_reg(
            ByteBuffer&   out,
            std::uint32_t reg,
            std::uint32_t width
        )
        {
            if (is_virtual(reg))
            {
                asm_fmt(out, "%v{}", reg - vreg_base);
            }
            else
            {
                out.push_text(reg_name(reg, width));
            }
        }

        [[nodiscard]] constexpr std::string_view size_keyword(
            std::uint32_t width
        ) noexcept
        {
            switch (width)
            {
                case 1:
                    return "byte ptr ";
                case 2:
                    return "word ptr ";
                case 4:
                    return "dword ptr ";
                case 16:
                    return "xmmword ptr ";
                default:
                    return "qword ptr ";
            }
        }

        inline void print_operand(
            ByteBuffer&     out,
            Module const&   module,
            MOperand const& operand,
            std::uint32_t   width,
            std::uint32_t   mem_width,
            bool            show_size
        )
        {
            switch (operand.kind)
            {
                case OKind::Reg:
                    print_reg(out, operand.reg, width);
                    break;
                case OKind::Imm:
                    asm_fmt(out, "{}", operand.imm);
                    break;
                case OKind::Mem:
                    if (show_size)
                    {
                        out.push_text(size_keyword(mem_width));
                    }
                    out.push_char('[');
                    switch (operand.base_kind)
                    {
                        case MBase::Reg:
                            print_reg(out, operand.reg, 8);
                            break;
                        case MBase::Frame:
                            asm_fmt(out, "slot{}", operand.aux);
                            break;
                        case MBase::InArg:
                            out.push_text("inarg");
                            break;
                        case MBase::OutArg:
                            out.push_text("outarg");
                            break;
                        case MBase::Rip:
                            asm_fmt(
                                out,
                                "rip + {}",
                                operand.aux < module.symbols.size()
                                    ? module.symbol_name(operand.aux)
                                    : std::string_view(".LC")
                            );
                            break;
                        default:
                            break;
                    }
                    if (operand.index != noreg)
                    {
                        out.push_text(" + ");
                        print_reg(out, operand.index, 8);
                        asm_fmt(out, "*{}", operand.scale);
                    }
                    if (operand.imm != 0)
                    {
                        asm_fmt(
                            out,
                            " {} {}",
                            operand.imm < 0 ? '-' : '+',
                            operand.imm < 0 ? -operand.imm : operand.imm
                        );
                    }
                    out.push_char(']');
                    break;
                case OKind::Block:
                    asm_fmt(out, ".LBB{}", operand.aux);
                    break;
                case OKind::Sym:
                    out.push_text(
                        operand.aux < module.symbols.size()
                            ? module.symbol_name(operand.aux)
                            : std::string_view("?")
                    );
                    break;
                default:
                    break;
            }
        }

        inline void print_inst(
            ByteBuffer&   out,
            Module const& module,
            MInst const&  inst
        )
        {
            std::string_view const name          = mop_info(inst.op).name;
            std::uint32_t const    width         = inst.width;
            std::uint32_t          operand_count = 0;
            for (std::uint32_t i = 0; i < 3u; ++i)
            {
                if (inst.ops[i].kind != OKind::None)
                {
                    operand_count = i + 1u;
                }
            }
            std::string_view suffix{};
            std::uint32_t    dst_width = width;
            std::uint32_t    src_width = width;
            std::uint32_t    mem_width = width;

            switch (inst.op)
            {
                case MOp::MOVS:
                case MOp::ADDS:
                case MOp::SUBS:
                case MOp::MULS:
                case MOp::DIVS:
                case MOp::UCOMIS:
                    suffix    = (width == 4u) ? "s" : "d";
                    dst_width = 16;
                    src_width = 16;
                    mem_width = width;
                    break;
                case MOp::MOVAPS:
                case MOp::MOVUPS:
                case MOp::MOVDQU:
                case MOp::PADDD:
                case MOp::PSUBD:
                case MOp::PMULLD:
                case MOp::PADDQ:
                case MOp::ADDPS:
                case MOp::SUBPS:
                case MOp::MULPS:
                case MOp::DIVPS:
                case MOp::ADDPD:
                case MOp::SUBPD:
                case MOp::MULPD:
                case MOp::DIVPD:
                case MOp::XORPS:
                case MOp::ANDPS:
                case MOp::ANDNPS:
                case MOp::ORPS:
                case MOp::PXOR:
                case MOp::PAND:
                case MOp::POR:
                case MOp::PADDB:
                case MOp::PSUBB:
                case MOp::PMINUB:
                case MOp::PCMPEQB:
                case MOp::PSADBW:
                case MOp::PSLLD_I:
                case MOp::PSRLD_I:
                case MOp::PSLLQ_I:
                case MOp::PSRLQ_I:
                case MOp::PSRLDQ:
                case MOp::PSHUFD:
                case MOp::PUNPCKLBW:
                case MOp::PUNPCKLWD:
                case MOp::PUNPCKLDQ:
                case MOp::PUNPCKLQDQ:
                case MOp::MOVQ_XM:
                case MOp::MOVQ_MX:
                case MOp::VPMOVZXDQ:
                case MOp::VPBROADCASTD:
                case MOp::VPBROADCASTB:
                case MOp::VEXTRACTI128:
                    dst_width = 16;
                    src_width = 16;
                    mem_width =
                        (inst.op == MOp::MOVQ_XM || inst.op == MOp::MOVQ_MX)
                            ? 8
                            : 16;
                    break;
                case MOp::CVTSI2S:
                    suffix    = (width == 4u) ? "s" : "d";
                    dst_width = 16;
                    src_width = inst.width2;
                    mem_width = inst.width2;
                    break;
                case MOp::CVTTS2SI:
                    suffix    = (width == 4u) ? "s" : "d";
                    dst_width = inst.width2;
                    src_width = 16;
                    mem_width = width;
                    break;
                case MOp::CVTS2S:
                    dst_width = 16;
                    src_width = 16;
                    mem_width = width;
                    break;
                case MOp::MOVZX:
                case MOp::MOVSX:
                    dst_width = (inst.op == MOp::MOVSX && inst.width2 != 0)
                                    ? inst.width2
                                    : 4u;
                    src_width = width;
                    mem_width = width;
                    break;
                case MOp::MOVQ_XG:
                    dst_width = 16;
                    src_width = width;
                    break;
                case MOp::MOVQ_GX:
                    dst_width = width;
                    src_width = 16;
                    break;
                case MOp::LEA:
                    mem_width = 8;
                    break;
                default:
                    break;
            }

            out.push_text("    ");
            switch (inst.op)
            {
                case MOp::MOVS:
                    asm_fmt(out, "mov{}", suffix);
                    break;
                case MOp::ADDS:
                case MOp::SUBS:
                case MOp::MULS:
                case MOp::DIVS:
                case MOp::UCOMIS:
                    asm_fmt(out, "{}{}", name, suffix);
                    break;
                case MOp::CVTSI2S:
                    asm_fmt(out, "cvtsi2s{}", suffix);
                    break;
                case MOp::CVTTS2SI:
                    asm_fmt(out, "cvtts{}2si", suffix);
                    break;
                case MOp::CVTS2S:
                    out.push_text(width == 4u ? "cvtss2sd" : "cvtsd2ss");
                    break;
                case MOp::SETCC:
                    asm_fmt(
                        out,
                        "set{}",
                        cc_names[static_cast<std::size_t>(inst.cc)]
                    );
                    break;
                case MOp::JCC:
                    asm_fmt(
                        out,
                        "j{}",
                        cc_names[static_cast<std::size_t>(inst.cc)]
                    );
                    break;
                case MOp::CMOVCC:
                    asm_fmt(
                        out,
                        "cmov{}",
                        cc_names[static_cast<std::size_t>(inst.cc)]
                    );
                    break;
                case MOp::CDQ:
                    out.push_text(width == 8u ? "cqo" : "cdq");
                    break;
                case MOp::MOVQ_XG:
                case MOp::MOVQ_GX:
                    out.push_text(width == 8u ? "movq" : "movd");
                    break;
                default:
                    out.push_text(name);
                    break;
            }
            for (std::uint32_t i = 0; i < operand_count; ++i)
            {
                std::uint32_t rw = (i == 0) ? dst_width : src_width;
                if ((inst.op == MOp::SHL || inst.op == MOp::SHR
                     || inst.op == MOp::SAR)
                    && i == 1)
                {
                    rw = 1;
                }
                if (inst.op == MOp::SETCC)
                {
                    rw = 1;
                }
                out.push_text(i == 0 ? " " : ", ");
                print_operand(out, module, inst.ops[i], rw, mem_width, true);
            }
            out.push_char('\n');
        }
    }  // namespace detail

    inline bool emit(X64Context& context, MFunc& func)
    {
        MCModule&   mc    = *context.mc;
        std::size_t total = 0;
        for (std::uint32_t b : func.layout)
        {
            total += func.blocks[b].insts.size();
        }
        std::vector<detail::EmitItem> items(total);
        std::vector<std::uint32_t>    block_offset(func.blocks.size() + 1u, 0u);

        std::size_t cursor = 0;
        for (std::uint32_t b : func.layout)
        {
            for (MInst const& inst : func.blocks[b].insts)
            {
                if (context.options.no_red_zone)
                {
                    for (MOperand const& op : inst.ops)
                    {
                        if (op.kind == OKind::Mem
                            && op.base_kind == MBase::Reg && op.reg == RSP
                            && op.imm < 0)
                        {
                            diag_error(
                                context.diag,
                                "{}: red-zone access [rsp {}] forbidden in "
                                "no-red-zone mode",
                                context.module->symbol_name(func.symbol),
                                op.imm
                            );
                            return false;
                        }
                    }
                }
                detail::EmitItem& item = items[cursor++];
                if (inst.op == MOp::JMP || inst.op == MOp::JCC)
                {
                    item.is_jump      = true;
                    item.target_block = inst.ops[0].aux;
                    item.size         = 2;
                }
                else if (!encode(inst, item.encoded, func.uses_ymm))
                {
                    diag_error(
                        context.diag,
                        "{}: cannot encode {}",
                        context.module->symbol_name(func.symbol),
                        mop_info(inst.op).name
                    );
                    return false;
                }
                else
                {
                    item.size = item.encoded.length;
                }
            }
        }

        // Branch relaxation.
        for (bool changed = true; changed;)
        {
            std::uint32_t offset = 0;
            changed              = false;
            cursor               = 0;
            for (std::uint32_t b : func.layout)
            {
                block_offset[b] = offset;
                for (std::size_t i = 0; i < func.blocks[b].insts.size(); ++i)
                {
                    items[cursor].offset = offset;
                    offset += items[cursor].size;
                    ++cursor;
                }
            }
            cursor = 0;
            for (std::uint32_t b : func.layout)
            {
                for (MInst const& inst : func.blocks[b].insts)
                {
                    detail::EmitItem& item = items[cursor++];
                    if (item.is_jump && !item.is_long)
                    {
                        std::int64_t const distance =
                            static_cast<std::int64_t>(
                                block_offset[item.target_block]
                            )
                            - static_cast<std::int64_t>(
                                item.offset + item.size
                            );
                        if (distance < -128 || distance > 127)
                        {
                            item.is_long = true;
                            item.size    = (inst.op == MOp::JMP) ? 5 : 6;
                            changed      = true;
                        }
                    }
                }
            }
        }

        std::uint32_t const fn_start = mc.align_section(SectionId::Text, 16u);
        ByteBuffer&         text =
            mc.sections[static_cast<std::size_t>(SectionId::Text)];
        cursor = 0;
        for (std::uint32_t b : func.layout)
        {
            for (MInst const& inst : func.blocks[b].insts)
            {
                detail::EmitItem const& item = items[cursor++];
                if (item.is_jump)
                {
                    std::int64_t const distance =
                        static_cast<std::int64_t>(
                            block_offset[item.target_block]
                        )
                        - static_cast<std::int64_t>(item.offset + item.size);
                    if (item.is_long)
                    {
                        if (inst.op == MOp::JMP)
                        {
                            text.push_u8(0xE9);
                        }
                        else
                        {
                            text.push_u8(0x0F);
                            text.push_u8(
                                static_cast<std::uint8_t>(
                                    0x80u + static_cast<std::uint8_t>(inst.cc)
                                )
                            );
                        }
                        text.push_u32(
                            static_cast<std::uint32_t>(
                                static_cast<std::int32_t>(distance)
                            )
                        );
                    }
                    else
                    {
                        text.push_u8(
                            inst.op == MOp::JMP
                                ? 0xEB
                                : static_cast<std::uint8_t>(
                                      0x70u + static_cast<std::uint8_t>(inst.cc)
                                  )
                        );
                        text.push_u8(
                            static_cast<std::uint8_t>(
                                static_cast<std::int8_t>(distance)
                            )
                        );
                    }
                }
                else
                {
                    auto const start = static_cast<std::uint32_t>(text.size());
                    text.push_bytes(
                        item.encoded.bytes.data(),
                        item.encoded.length
                    );
                    if (item.encoded.has_reloc)
                    {
                        mc.add_reloc(
                            SectionId::Text,
                            start + item.encoded.reloc.offset,
                            item.encoded.reloc.symbol,
                            item.encoded.reloc.kind,
                            item.encoded.reloc.addend
                        );
                    }
                }
            }
        }
        mc.define_symbol(
            func.symbol,
            SectionId::Text,
            fn_start,
            static_cast<std::uint32_t>(text.size()) - fn_start,
            true
        );
        return true;
    }

    inline bool print(MFunc const& func, Module const& module, ByteBuffer& out)
    {
        detail::asm_fmt(out, "{}:\n", module.symbol_name(func.symbol));
        for (std::uint32_t b : func.layout)
        {
            detail::asm_fmt(out, ".LBB{}:\n", b);
            for (MInst const& inst : func.blocks[b].insts)
            {
                detail::print_inst(out, module, inst);
            }
        }
        return true;
    }

    inline bool compile_module(X64Context& context)
    {
        for (auto const& fn : context.module->funcs)
        {
            MFunc machine;
            if (!select(context, *fn, machine))
            {
                return false;
            }
            bool const ra_ok = (context.options.opt_level >= 2u)
                                   ? allocate_graph_coloring(context, machine)
                                   : allocate(context, machine);
            if (!ra_ok || !lower_frame(context, machine))
            {
                return false;
            }
            schedule_function(
                machine,
                context.options.opt_level,
                context.options.cpu
            );
            peephole_optimize(
                machine,
                context.options.opt_level,
                context.options.cpu
            );
            if (!emit(context, machine))
            {
                return false;
            }
        }
        return true;
    }

}  // namespace light::codegen::x64
