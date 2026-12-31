export module light.cg.x64.peephole;

import std;
export import light.cg.x64;
export import light.cg.x64.archdb;

export namespace light::codegen::x64
{
    // Machine-level peephole optimization guided by archdb cost tables:
    //  - Zero-idiom: `mov reg, 0` -> `xor reg32, reg32` (0-cycle rename on
    //    Skylake/IceLake/AlderLake/Zen3/Zen4/Zen5, 2-3 bytes vs 5-7 bytes)
    //  - Redundant self-move / back-to-back reverse move elimination
    //  - `add/sub reg, 0` elimination
    //  - `cmp reg, 0` -> `test reg, reg` (shorter + macro-fusible)
    inline void peephole_optimize(
        MFunc&        func,
        std::uint32_t opt_level,
        CpuTarget     cpu = CpuTarget::Generic
    )
    {
        if (opt_level == 0)
        {
            return;
        }
        bool const xor_is_zero_idiom =
            inst_cost(static_cast<std::size_t>(MOp::XOR), cpu).zero_idiom;

        auto run_block_peephole = [&]()
        {
            for (std::uint32_t block : func.layout)
            {
                auto&              insts = func.blocks[block].insts;
                std::vector<MInst> out;
                out.reserve(insts.size());

                for (std::size_t i = 0; i < insts.size(); ++i)
                {
                    MInst inst = insts[i];

                    // Helper: did `prev` write GPR `r` with a 32-bit operation
                    // (which implicitly zeroes upper 32 bits of the 64-bit
                    // GPR)?
                    auto is_zext32_writer = [](MInst const&  m,
                                               std::uint32_t r) noexcept -> bool
                    {
                        if (m.ops[0].kind != OKind::Reg || m.ops[0].reg != r)
                        {
                            return false;
                        }
                        if (m.op == MOp::MOVZX)
                        {
                            return true;
                        }
                        if (m.width != 4)
                        {
                            return false;
                        }
                        switch (m.op)
                        {
                            case MOp::MOV:
                            case MOp::LEA:
                            case MOp::ADD:
                            case MOp::SUB:
                            case MOp::AND:
                            case MOp::OR:
                            case MOp::XOR:
                            case MOp::IMUL2:
                            case MOp::IMUL3:
                            case MOp::NEG:
                            case MOp::NOT:
                            case MOp::SHL:
                            case MOp::SHR:
                            case MOp::SAR:
                            case MOp::CMOVCC:
                                return true;
                            default:
                                return false;
                        }
                    };

                    // Drop redundant `mov r32, r32` (ZExt 32->64) when `r` is
                    // already known zero-extended from 32 bits in this block.
                    if (inst.op == MOp::MOV && inst.width == 4
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[1].kind == OKind::Reg
                        && inst.ops[0].reg == inst.ops[1].reg
                        && inst.ops[0].reg < 16u)
                    {
                        std::uint32_t const r            = inst.ops[0].reg;
                        bool                already_zext = false;
                        for (std::size_t k = out.size(); k-- > 0;)
                        {
                            MInst const& prev = out[k];
                            if (is_zext32_writer(prev, r))
                            {
                                already_zext = true;
                                break;
                            }
                            if (prev.op == MOp::CALL)
                            {
                                break;
                            }
                            if (prev.ops[0].kind == OKind::Reg
                                && prev.ops[0].reg == r && prev.op != MOp::CMP
                                && prev.op != MOp::TEST)
                            {
                                break;
                            }
                            if ((prev.op == MOp::DIV || prev.op == MOp::IDIV)
                                && (r == RAX || r == RDX))
                            {
                                already_zext = (prev.width == 4);
                                break;
                            }
                        }
                        if (already_zext)
                        {
                            continue;
                        }
                    }

                    // Drop self-moves (8-byte or XMM).
                    if (((inst.op == MOp::MOV && inst.width == 8)
                         || inst.op == MOp::MOVAPS)
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[1].kind == OKind::Reg
                        && inst.ops[0].reg == inst.ops[1].reg)
                    {
                        continue;
                    }

                    // Drop `add/sub reg, 0` when next instruction doesn't read
                    // flags (safe when next is not JCC/CMOVCC/SETCC).
                    if ((inst.op == MOp::ADD || inst.op == MOp::SUB)
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[1].kind == OKind::Imm
                        && inst.ops[1].imm == 0 && inst.width == 8)
                    {
                        bool const next_uses_flags =
                            (i + 1 < insts.size())
                            && (insts[i + 1].op == MOp::JCC
                                || insts[i + 1].op == MOp::CMOVCC
                                || insts[i + 1].op == MOp::SETCC);
                        if (!next_uses_flags)
                        {
                            continue;
                        }
                    }

                    // Zero-idiom: `mov gpr, 0` -> `xor gpr32, gpr32` when flags
                    // are not live into the next instruction.
                    if (xor_is_zero_idiom && inst.op == MOp::MOV
                        && (inst.width == 4 || inst.width == 8)
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[0].reg < 16u
                        && inst.ops[1].kind == OKind::Imm
                        && inst.ops[1].imm == 0)
                    {
                        bool const next_uses_flags =
                            (i + 1 < insts.size())
                            && (insts[i + 1].op == MOp::JCC
                                || insts[i + 1].op == MOp::CMOVCC
                                || insts[i + 1].op == MOp::SETCC);
                        if (!next_uses_flags)
                        {
                            inst.op     = MOp::XOR;
                            inst.width  = 4;
                            inst.ops[1] = inst.ops[0];
                        }
                    }

                    // `cmp gpr, 0` -> `test gpr, gpr` (shorter &
                    // macro-fusible).
                    if (inst.op == MOp::CMP && inst.ops[0].kind == OKind::Reg
                        && inst.ops[0].reg < 16u
                        && inst.ops[1].kind == OKind::Imm
                        && inst.ops[1].imm == 0)
                    {
                        bool const next_eq_ne =
                            (i + 1 < insts.size())
                            && (insts[i + 1].op == MOp::JCC
                                || insts[i + 1].op == MOp::SETCC
                                || insts[i + 1].op == MOp::CMOVCC)
                            && (insts[i + 1].cc == CC::E
                                || insts[i + 1].cc == CC::NE);
                        if (next_eq_ne)
                        {
                            inst.op     = MOp::TEST;
                            inst.ops[1] = inst.ops[0];
                        }
                    }

                    // Drop redundant reverse copy: `mov a, b; mov b, a` -> drop
                    // 2nd.
                    if (!out.empty()
                        && ((inst.op == MOp::MOV && inst.width == 8)
                            || inst.op == MOp::MOVAPS)
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[1].kind == OKind::Reg)
                    {
                        MInst const& prev = out.back();
                        if (prev.op == inst.op && prev.width == inst.width
                            && prev.ops[0].kind == OKind::Reg
                            && prev.ops[1].kind == OKind::Reg
                            && prev.ops[0].reg == inst.ops[1].reg
                            && prev.ops[1].reg == inst.ops[0].reg)
                        {
                            continue;
                        }
                    }

                    // Helper: conservative check that GPR `reg` is dead after
                    // index `i` within this basic block (with 1-hop lookahead
                    // across JMP).
                    auto reg_dead_in = [&](std::uint32_t             reg,
                                           std::vector<MInst> const& vec,
                                           std::size_t               start_j,
                                           int                       hops,
                                           auto& self) -> bool
                    {
                        if (reg >= 16u)
                        {
                            return false;
                        }
                        for (std::size_t j = start_j; j < vec.size(); ++j)
                        {
                            MInst const& nxt = vec[j];
                            if (nxt.op == MOp::JMP && hops > 0
                                && nxt.ops[0].aux < func.blocks.size())
                            {
                                return self(
                                    reg,
                                    func.blocks[nxt.ops[0].aux].insts,
                                    0,
                                    hops - 1,
                                    self
                                );
                            }
                            if (nxt.op == MOp::JCC && hops > 0
                                && nxt.ops[0].aux < func.blocks.size())
                            {
                                // Dead across JCC iff dead along BOTH taken
                                // target and fallthrough.
                                return self(
                                           reg,
                                           func.blocks[nxt.ops[0].aux].insts,
                                           0,
                                           hops - 1,
                                           self
                                       )
                                       && self(reg, vec, j + 1, hops - 1, self);
                            }
                            if (nxt.op == MOp::RET)
                            {
                                // On x86-64 ABI, only RAX (reg 0) is live at
                                // scalar RET; volatile scratch GPRs (rcx, rdx,
                                // r8..r11) are dead.
                                return reg == 1u || reg == 2u || reg == 8u
                                       || reg == 9u || reg == 10u || reg == 11u;
                            }
                            if (nxt.op == MOp::JMP || nxt.op == MOp::JCC
                                || nxt.op == MOp::CALL)
                            {
                                return false;
                            }
                            if (nxt.ops[0].kind == OKind::Mem
                                && (nxt.ops[0].reg == reg
                                    || nxt.ops[0].index == reg))
                            {
                                return false;
                            }
                            for (std::size_t k = 1; k < 3; ++k)
                            {
                                auto const& o = nxt.ops[k];
                                if ((o.kind == OKind::Reg && o.reg == reg)
                                    || (o.kind == OKind::Mem
                                        && (o.reg == reg || o.index == reg)))
                                {
                                    return false;
                                }
                            }
                            if (nxt.ops[0].kind == OKind::Reg
                                && nxt.ops[0].reg == reg)
                            {
                                if (nxt.op == MOp::MOV || nxt.op == MOp::LEA
                                    || nxt.op == MOp::MOVSX
                                    || nxt.op == MOp::MOVZX
                                    || nxt.op == MOp::IMUL3
                                    || nxt.op == MOp::MOVAPS
                                    || nxt.op == MOp::MOVUPS
                                    || nxt.op == MOp::MOVDQU
                                    || nxt.op == MOp::MOVS
                                    || nxt.op == MOp::MOVQ_XG
                                    || nxt.op == MOp::MOVQ_XM
                                    || nxt.op == MOp::VPMOVZXDQ
                                    || nxt.op == MOp::VPBROADCASTD
                                    || nxt.op == MOp::VPBROADCASTB
                                    || nxt.op == MOp::PSHUFD
                                    || nxt.op == MOp::VEXTRACTI128
                                    || (nxt.ops[2].kind != OKind::None
                                        && nxt.op != MOp::CMP
                                        && nxt.op != MOp::TEST)
                                    || ((nxt.op == MOp::XOR
                                         || nxt.op == MOp::PXOR)
                                        && nxt.ops[1].kind == OKind::Reg
                                        && nxt.ops[1].reg == reg))
                                {
                                    return true;
                                }
                                return false;
                            }
                        }
                        return false;
                    };
                    auto reg_dead_after = [&](std::uint32_t reg,
                                              std::size_t   after_i) -> bool
                    {
                        return reg_dead_in(
                            reg,
                            insts,
                            after_i + 1,
                            3,
                            reg_dead_in
                        );
                    };

                    // 3-component LEA fusion:
                    //   `lea tmp, [base + index*scale]` + `lea dst, [tmp +
                    //   disp]`
                    //   -> `lea dst, [base + index*scale + disp]` (saves 1
                    //   cycle on critical path!)
                    if (!out.empty() && inst.op == MOp::LEA && inst.width == 8
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[1].kind == OKind::Mem
                        && inst.ops[1].index == noreg)
                    {
                        MInst& prev = out.back();
                        if (prev.op == MOp::LEA && prev.width == 8
                            && prev.ops[0].kind == OKind::Reg
                            && prev.ops[1].kind == OKind::Mem
                            && prev.ops[1].imm == 0
                            && prev.ops[0].reg == inst.ops[1].reg
                            && (prev.ops[0].reg == inst.ops[0].reg
                                || reg_dead_after(prev.ops[0].reg, i)))
                        {
                            prev.ops[0]     = inst.ops[0];
                            prev.ops[1].imm = inst.ops[1].imm;
                            continue;
                        }
                    }

                    // Drop duplicate back-to-back MOVSX / MOVZX on the same reg
                    // & width.
                    if (!out.empty()
                        && (inst.op == MOp::MOVSX || inst.op == MOp::MOVZX)
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[1].kind == OKind::Reg
                        && inst.ops[0].reg == inst.ops[1].reg)
                    {
                        MInst const& prev = out.back();
                        if (prev.op == inst.op && prev.width == inst.width
                            && prev.ops[0].kind == OKind::Reg
                            && prev.ops[0].reg == inst.ops[0].reg)
                        {
                            continue;
                        }
                    }

                    // `lea tmp, [reg + disp]` + `mov reg, tmp` -> `add reg,
                    // disp` and `lea tmp, [reg + idx*1]` + `mov reg, tmp` ->
                    // `add reg, idx` (when flags are not live into next inst
                    // and `tmp` is dead after `i`).
                    if (!out.empty() && inst.op == MOp::MOV
                        && (inst.width == 4 || inst.width == 8)
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[0].reg < 16u
                        && inst.ops[1].kind == OKind::Reg
                        && inst.ops[1].reg < 16u)
                    {
                        MInst&     prev = out.back();
                        bool const next_uses_flags =
                            (i + 1 < insts.size())
                            && (insts[i + 1].op == MOp::JCC
                                || insts[i + 1].op == MOp::CMOVCC
                                || insts[i + 1].op == MOp::SETCC);
                        if (!next_uses_flags && prev.op == MOp::LEA
                            && (prev.width == 4 || prev.width == 8)
                            && (prev.width == inst.width || inst.width == 8)
                            && prev.ops[0].kind == OKind::Reg
                            && prev.ops[0].reg == inst.ops[1].reg
                            && prev.ops[1].kind == OKind::Mem
                            && prev.ops[1].reg == inst.ops[0].reg
                            && prev.ops[1].index == noreg
                            && prev.ops[1].imm != 0
                            && prev.ops[1].imm
                                   >= std::numeric_limits<std::int32_t>::min()
                            && prev.ops[1].imm
                                   <= std::numeric_limits<std::int32_t>::max()
                            && reg_dead_after(prev.ops[0].reg, i))
                        {
                            prev.op     = MOp::ADD;
                            prev.width  = prev.width;
                            prev.ops[0] = inst.ops[0];
                            prev.ops[1] = op_imm(prev.ops[1].imm);
                            continue;
                        }
                        if (!next_uses_flags && prev.op == MOp::LEA
                            && (prev.width == 4 || prev.width == 8)
                            && (prev.width == inst.width || inst.width == 8)
                            && prev.ops[0].kind == OKind::Reg
                            && prev.ops[0].reg == inst.ops[1].reg
                            && prev.ops[1].kind == OKind::Mem
                            && prev.ops[1].imm == 0 && prev.ops[1].scale == 1
                            && prev.ops[1].index != noreg
                            && (prev.ops[1].reg == inst.ops[0].reg
                                || prev.ops[1].index == inst.ops[0].reg)
                            && reg_dead_after(prev.ops[0].reg, i))
                        {
                            std::uint32_t const other =
                                (prev.ops[1].reg == inst.ops[0].reg)
                                    ? prev.ops[1].index
                                    : prev.ops[1].reg;
                            prev.op     = MOp::ADD;
                            prev.ops[0] = inst.ops[0];
                            prev.ops[1] = op_reg(other);
                            continue;
                        }
                        // `mov tmp, imm` + `mov dst, tmp` -> `mov dst, imm`
                        if (prev.op == MOp::MOV && prev.width == 8
                            && prev.ops[0].kind == OKind::Reg
                            && prev.ops[0].reg == inst.ops[1].reg
                            && prev.ops[1].kind == OKind::Imm
                            && reg_dead_after(prev.ops[0].reg, i))
                        {
                            prev.ops[0] = inst.ops[0];
                            continue;
                        }
                        // `xor tmp32, tmp32` + `mov dst, tmp` -> `xor dst32,
                        // dst32`
                        if (!next_uses_flags && prev.op == MOp::XOR
                            && prev.width == 4 && prev.ops[0].kind == OKind::Reg
                            && prev.ops[1].kind == OKind::Reg
                            && prev.ops[0].reg == prev.ops[1].reg
                            && prev.ops[0].reg == inst.ops[1].reg
                            && reg_dead_after(prev.ops[0].reg, i))
                        {
                            prev.ops[0] = inst.ops[0];
                            prev.ops[1] = inst.ops[0];
                            continue;
                        }
                        // 1-instruction lookback:
                        // `lea tmp, [dst + idx*1]; <indep inst>; mov dst, tmp`
                        // -> `add dst, idx; <indep inst>`
                        if (!next_uses_flags && out.size() >= 2)
                        {
                            MInst&              prev2 = out[out.size() - 2];
                            MInst const&        mid   = out.back();
                            std::uint32_t const dst   = inst.ops[0].reg;
                            std::uint32_t const tmp   = inst.ops[1].reg;
                            auto mid_touches = [&](std::uint32_t r) -> bool
                            {
                                for (std::size_t k = 0; k < 3; ++k)
                                {
                                    auto const& o = mid.ops[k];
                                    if ((o.kind == OKind::Reg && o.reg == r)
                                        || (o.kind == OKind::Mem
                                            && (o.reg == r || o.index == r)))
                                    {
                                        return true;
                                    }
                                }
                                return false;
                            };
                            if (prev2.op == MOp::LEA && prev2.width == 8
                                && prev2.ops[0].kind == OKind::Reg
                                && prev2.ops[0].reg == tmp
                                && prev2.ops[1].kind == OKind::Mem
                                && prev2.ops[1].imm == 0
                                && prev2.ops[1].scale == 1
                                && prev2.ops[1].index != noreg
                                && (prev2.ops[1].reg == dst
                                    || prev2.ops[1].index == dst)
                                && !mid_touches(dst) && !mid_touches(tmp)
                                && mid.op != MOp::CMP && mid.op != MOp::TEST
                                && reg_dead_after(tmp, i))
                            {
                                std::uint32_t const other =
                                    (prev2.ops[1].reg == dst)
                                        ? prev2.ops[1].index
                                        : prev2.ops[1].reg;
                                prev2.op     = MOp::ADD;
                                prev2.width  = 8;
                                prev2.ops[0] = inst.ops[0];
                                prev2.ops[1] = op_reg(other);
                                continue;
                            }
                        }
                    }

                    // Fold `mov tmp, src` + `imul3 dst, tmp, imm` -> `imul3
                    // dst, src, imm` when `tmp` is dead after `i` (eliminates
                    // `mov rax, rdx` after `mul`!).
                    if (!out.empty() && inst.op == MOp::IMUL3
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[0].reg < 16u
                        && inst.ops[1].kind == OKind::Reg
                        && inst.ops[1].reg < 16u
                        && inst.ops[2].kind == OKind::Imm)
                    {
                        MInst const& prev = out.back();
                        if (prev.op == MOp::MOV && prev.width >= inst.width
                            && prev.ops[0].kind == OKind::Reg
                            && prev.ops[0].reg == inst.ops[1].reg
                            && prev.ops[1].kind == OKind::Reg
                            && prev.ops[1].reg < 16u
                            && (prev.ops[0].reg == inst.ops[0].reg
                                || reg_dead_after(prev.ops[0].reg, i)))
                        {
                            MInst fused  = inst;
                            fused.ops[1] = prev.ops[1];
                            out.back()   = fused;
                            continue;
                        }
                    }

                    // 3-Operand Non-Destructive VEX Fusion (when
                    // func.uses_ymm):
                    //   `movaps dst, src1; ...; vop dst, src2` -> `...; vop
                    //   dst, src1, src2`
                    // Scans backward up to 8 instructions as long as neither
                    // `dst` nor `src1` is touched in between, eliminating
                    // interleaved `movaps` register copies inside AVX2 loops!
                    if (func.uses_ymm && !out.empty()
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[0].reg >= 16u
                        && inst.ops[2].kind == OKind::None
                        && (inst.op == MOp::PADDD || inst.op == MOp::PSUBD
                            || inst.op == MOp::PADDQ || inst.op == MOp::PXOR
                            || inst.op == MOp::PAND || inst.op == MOp::POR
                            || inst.op == MOp::PADDB || inst.op == MOp::PSUBB
                            || inst.op == MOp::PMINUB || inst.op == MOp::PCMPEQB
                            || inst.op == MOp::PSADBW || inst.op == MOp::ADDPS
                            || inst.op == MOp::SUBPS || inst.op == MOp::MULPS
                            || inst.op == MOp::DIVPS || inst.op == MOp::ADDPD
                            || inst.op == MOp::SUBPD || inst.op == MOp::MULPD
                            || inst.op == MOp::DIVPD || inst.op == MOp::ADDS
                            || inst.op == MOp::SUBS || inst.op == MOp::MULS
                            || inst.op == MOp::DIVS))
                    {
                        std::uint32_t const dst = inst.ops[0].reg;
                        bool const          src2_clobbered =
                            (inst.ops[1].kind == OKind::Reg
                             && inst.ops[1].reg == dst);
                        if (!src2_clobbered)
                        {
                            auto inst_touches_xmm =
                                [](MInst const&  m,
                                   std::uint32_t r) noexcept -> bool
                            {
                                for (std::size_t k = 0; k < 3; ++k)
                                {
                                    if (m.ops[k].kind == OKind::Reg
                                        && m.ops[k].reg == r)
                                    {
                                        return true;
                                    }
                                }
                                return false;
                            };
                            auto inst_writes_xmm =
                                [](MInst const&  m,
                                   std::uint32_t r) noexcept -> bool
                            {
                                return m.ops[0].kind == OKind::Reg
                                       && m.ops[0].reg == r
                                       && m.op != MOp::UCOMIS;
                            };
                            std::size_t const max_back =
                                std::min<std::size_t>(out.size(), 8u);
                            for (std::size_t d = 1; d <= max_back; ++d)
                            {
                                std::size_t const idx  = out.size() - d;
                                MInst const&      cand = out[idx];
                                if (cand.op == MOp::CALL || cand.op == MOp::JMP
                                    || cand.op == MOp::JCC
                                    || cand.op == MOp::RET)
                                {
                                    break;
                                }
                                if (cand.op == MOp::MOVAPS
                                    && cand.ops[0].kind == OKind::Reg
                                    && cand.ops[0].reg == dst
                                    && cand.ops[1].kind == OKind::Reg
                                    && cand.ops[1].reg >= 16u)
                                {
                                    std::uint32_t const src1 = cand.ops[1].reg;
                                    bool                src1_modified = false;
                                    for (std::size_t j = idx + 1;
                                         j < out.size();
                                         ++j)
                                    {
                                        if (inst_writes_xmm(out[j], src1))
                                        {
                                            src1_modified = true;
                                            break;
                                        }
                                    }
                                    if (!src1_modified)
                                    {
                                        inst.ops[2] = inst.ops[1];
                                        inst.ops[1] = op_reg(src1);
                                        out.erase(
                                            out.begin()
                                            + static_cast<std::ptrdiff_t>(idx)
                                        );
                                    }
                                    break;
                                }
                                if (inst_touches_xmm(cand, dst))
                                {
                                    break;
                                }
                            }
                        }
                    }

                    // AVX2 VLoad Memory-Operand Folding (when func.uses_ymm):
                    //   `movdqu tmp, [mem]; ...; vop dst, [src1,] tmp` -> `...;
                    //   vop dst, [src1,] [mem]`
                    // and commutative form:
                    //   `movdqu tmp, [mem]; ...; vop tmp, src1` -> `...; vop
                    //   tmp, src1, [mem]`
                    // (VEX memory operands require NO 32-byte alignment!)
                    if (func.uses_ymm && !out.empty() && inst.width == 32u
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[0].reg >= 16u
                        && (inst.op == MOp::PADDD || inst.op == MOp::PSUBD
                            || inst.op == MOp::PADDQ || inst.op == MOp::PXOR
                            || inst.op == MOp::PAND || inst.op == MOp::POR
                            || inst.op == MOp::ADDPS || inst.op == MOp::SUBPS
                            || inst.op == MOp::MULPS || inst.op == MOp::DIVPS
                            || inst.op == MOp::ADDPD || inst.op == MOp::SUBPD
                            || inst.op == MOp::MULPD || inst.op == MOp::DIVPD))
                    {
                        bool const is_comm_avx =
                            (inst.op == MOp::PADDD || inst.op == MOp::PADDQ
                             || inst.op == MOp::PXOR || inst.op == MOp::PAND
                             || inst.op == MOp::POR || inst.op == MOp::ADDPS
                             || inst.op == MOp::MULPS || inst.op == MOp::ADDPD
                             || inst.op == MOp::MULPD);
                        bool const has3 = (inst.ops[2].kind != OKind::None);
                        std::size_t const rm_idx = has3 ? 2u : 1u;
                        std::size_t const max_back =
                            std::min<std::size_t>(out.size(), 4u);
                        bool folded_mem = false;
                        for (std::size_t d = 1; d <= max_back; ++d)
                        {
                            std::size_t const idx  = out.size() - d;
                            MInst const&      cand = out[idx];
                            if (cand.op == MOp::CALL || cand.op == MOp::JMP
                                || cand.op == MOp::JCC || cand.op == MOp::RET
                                || cand.ops[0].kind == OKind::Mem)
                            {
                                break;
                            }
                            if (cand.op == MOp::MOVDQU && cand.width == 32u
                                && cand.ops[0].kind == OKind::Reg
                                && cand.ops[0].reg >= 16u
                                && cand.ops[1].kind == OKind::Mem)
                            {
                                std::uint32_t const tmp = cand.ops[0].reg;
                                // Verify no intervening inst touches `tmp` or
                                // writes the memory address base/index
                                // registers.
                                std::uint32_t const mb   = cand.ops[1].reg;
                                std::uint32_t const mi   = cand.ops[1].index;
                                bool                safe = true;
                                for (std::size_t j = idx + 1; j < out.size();
                                     ++j)
                                {
                                    MInst const& mid = out[j];
                                    if (mid.ops[0].kind == OKind::Mem
                                        || mid.op == MOp::CALL)
                                    {
                                        safe = false;
                                        break;
                                    }
                                    for (std::size_t k = 0; k < 3; ++k)
                                    {
                                        if (mid.ops[k].kind == OKind::Reg
                                            && mid.ops[k].reg == tmp)
                                        {
                                            safe = false;
                                            break;
                                        }
                                    }
                                    if (mid.ops[0].kind == OKind::Reg
                                        && mid.op != MOp::CMP
                                        && mid.op != MOp::TEST
                                        && ((mb != noreg
                                             && mid.ops[0].reg == mb)
                                            || (mi != noreg
                                                && mid.ops[0].reg == mi)))
                                    {
                                        safe = false;
                                        break;
                                    }
                                    if (!safe)
                                    {
                                        break;
                                    }
                                }
                                if (!safe)
                                {
                                    continue;
                                }

                                bool const rm_is_tmp =
                                    (inst.ops[rm_idx].kind == OKind::Reg
                                     && inst.ops[rm_idx].reg == tmp);
                                bool const other_uses_tmp =
                                    has3 ? (inst.ops[1].kind == OKind::Reg
                                            && inst.ops[1].reg == tmp)
                                         : (inst.ops[0].reg == tmp);
                                if (rm_is_tmp && !other_uses_tmp
                                    && (inst.ops[0].reg == tmp
                                        || reg_dead_after(tmp, i)))
                                {
                                    inst.ops[rm_idx] = cand.ops[1];
                                    out.erase(
                                        out.begin()
                                        + static_cast<std::ptrdiff_t>(idx)
                                    );
                                    out.push_back(inst);
                                    folded_mem = true;
                                    break;
                                }
                                // Commutative 2-op form:
                                // `movdqu tmp, [mem]; ...; vop tmp, src1`
                                // -> `...; vop tmp, src1, [mem]`
                                if (!has3 && is_comm_avx
                                    && inst.ops[0].reg == tmp
                                    && inst.ops[1].kind == OKind::Reg
                                    && inst.ops[1].reg >= 16u
                                    && inst.ops[1].reg != tmp)
                                {
                                    inst.ops[2] = cand.ops[1];
                                    out.erase(
                                        out.begin()
                                        + static_cast<std::ptrdiff_t>(idx)
                                    );
                                    out.push_back(inst);
                                    folded_mem = true;
                                    break;
                                }
                            }
                        }
                        if (folded_mem)
                        {
                            continue;
                        }
                    }

                    // Break x86-64 scalar SSE upper-lane false dependencies
                    // before `cvtsi2sd/cvtsi2ss` and `cvtss2sd/cvtsd2ss` (dst
                    // != src): emitting a 0-cycle `xorps dst, dst` (or `vxorps`
                    // under VEX) prevents out-of-order loop iterations from
                    // serializing on the previous iteration's `dst` value!
                    if ((inst.op == MOp::CVTSI2S
                         || (inst.op == MOp::CVTS2S
                             && !(
                                 inst.ops[1].kind == OKind::Reg
                                 && inst.ops[1].reg == inst.ops[0].reg
                             )))
                        && inst.ops[0].kind == OKind::Reg
                        && inst.ops[0].reg >= 16u)
                    {
                        std::uint32_t const dst = inst.ops[0].reg;
                        bool const          already_cleared =
                            !out.empty() && out.back().op == MOp::XORPS
                            && out.back().ops[0].kind == OKind::Reg
                            && out.back().ops[0].reg == dst
                            && out.back().ops[1].kind == OKind::Reg
                            && out.back().ops[1].reg == dst;
                        if (!already_cleared)
                        {
                            MInst clr{};
                            clr.op     = MOp::XORPS;
                            clr.width  = 16;
                            clr.ops[0] = op_reg(dst);
                            clr.ops[1] = op_reg(dst);
                            out.push_back(clr);
                        }
                    }

                    out.push_back(inst);
                }
                insts = std::move(out);
            }
        };
        run_block_peephole();

        auto invert_cc = [](CC c) noexcept -> CC
        {
            switch (c)
            {
                case CC::E:
                    return CC::NE;
                case CC::NE:
                    return CC::E;
                case CC::L:
                    return CC::GE;
                case CC::LE:
                    return CC::G;
                case CC::G:
                    return CC::LE;
                case CC::GE:
                    return CC::L;
                case CC::B:
                    return CC::AE;
                case CC::BE:
                    return CC::A;
                case CC::A:
                    return CC::BE;
                case CC::AE:
                    return CC::B;
            }
            return c;
        };

        // Bottom-Tested Loop Rotation (O2+):
        // When a loop latch block `B` ends with `jmp H`, and header `H` is a
        // 2-instruction test block `cmp/test ...; jcc B` whose layout
        // fallthrough is the exit block `E`:
        // Tail-duplicate `cmp/test; jcc B; jmp E` at the end of `B` so the hot
        // backedge executes a SINGLE macro-fused `cmp + jcc` instead of
        // `jmp H` + `cmp + jcc B`!
        if (opt_level >= 2 && func.layout.size() >= 3)
        {
            for (std::size_t pos = 0; pos < func.layout.size(); ++pos)
            {
                std::uint32_t const bid = func.layout[pos];
                auto&               bi  = func.blocks[bid].insts;
                if (bi.empty() || bi.back().op != MOp::JMP)
                {
                    continue;
                }
                std::uint32_t const hid = bi.back().ops[0].aux;
                if (hid == bid || hid >= func.blocks.size())
                {
                    continue;
                }
                auto const& hi = func.blocks[hid].insts;
                if (hi.size() < 2 || hi.size() > 5)
                {
                    continue;
                }
                std::size_t const hn = hi.size();
                if ((hi[hn - 2].op != MOp::CMP && hi[hn - 2].op != MOp::TEST)
                    || hi[hn - 1].op != MOp::JCC)
                {
                    continue;
                }
                bool header_pure = true;
                for (std::size_t k = 0; k + 2 < hn; ++k)
                {
                    if (hi[k].op == MOp::CALL || hi[k].op == MOp::JMP
                        || hi[k].op == MOp::JCC || hi[k].op == MOp::RET
                        || hi[k].ops[0].kind == OKind::Mem)
                    {
                        header_pure = false;
                        break;
                    }
                }
                if (!header_pure)
                {
                    continue;
                }

                // Find H's layout fallthrough block.
                std::uint32_t fall_id = invalid_id;
                for (std::size_t hp = 0; hp + 1 < func.layout.size(); ++hp)
                {
                    if (func.layout[hp] == hid)
                    {
                        fall_id = func.layout[hp + 1];
                        break;
                    }
                }
                if (fall_id == invalid_id)
                {
                    continue;
                }

                std::uint32_t const jcc_target = hi[hn - 1].ops[0].aux;
                if (hi.size() == 2 && jcc_target == bid)
                {
                    // Case A: H is `cmp/test; jcc B` -> fallthrough is exit E
                    bi.pop_back();
                    bi.push_back(hi[0]);
                    bi.push_back(hi[1]);
                    if (!(pos + 1 < func.layout.size()
                          && func.layout[pos + 1] == fall_id))
                    {
                        MInst jmp_e{};
                        jmp_e.op          = MOp::JMP;
                        jmp_e.ops[0]      = op_none();
                        jmp_e.ops[0].kind = OKind::Block;
                        jmp_e.ops[0].aux  = fall_id;
                        bi.push_back(jmp_e);
                    }
                }
                else if (
                    jcc_target != bid && jcc_target != hid && fall_id != bid
                )
                {
                    // Case B: H is `...; cmp/test; jcc Exit` -> fallthrough is
                    // Body (`fall_id`) Tail-duplicate H into latch B with
                    // inverted JCC to Body, eliminating unconditional `jmp H`
                    // (2.135-cycle TP per branch_cost_profiles.csv).
                    bi.pop_back();
                    for (std::size_t k = 0; k + 1 < hn; ++k)
                    {
                        bi.push_back(hi[k]);
                    }
                    MInst inv_jcc      = hi[hn - 1];
                    inv_jcc.cc         = invert_cc(inv_jcc.cc);
                    inv_jcc.ops[0].aux = fall_id;
                    bi.push_back(inv_jcc);
                    if (!(pos + 1 < func.layout.size()
                          && func.layout[pos + 1] == jcc_target))
                    {
                        MInst jmp_e{};
                        jmp_e.op          = MOp::JMP;
                        jmp_e.ops[0]      = op_none();
                        jmp_e.ops[0].kind = OKind::Block;
                        jmp_e.ops[0].aux  = jcc_target;
                        bi.push_back(jmp_e);
                    }
                }
            }
        }

        // Backedge Copy-Trampoline Inlining (O2+):
        // When a self-loop `B` ends with `JCC T [; JMP Exit]` where trampoline
        // `T` consists solely of phi-copy instructions (`MOV`/`MOVAPS`/`XCHG`)
        // followed by `JMP B`, invert the exit branch and inline `T`:
        //   `JCC(!cc) Exit; <copies>; JMP B`
        // This cuts hot-loop taken branches from 2 per iteration to 1, and
        // turns `B` into a direct self-loop so Machine LICM can hoist imm64s!
        if (opt_level >= 2 && func.layout.size() >= 2)
        {
            for (std::size_t pos = 0; pos < func.layout.size(); ++pos)
            {
                std::uint32_t const bid = func.layout[pos];
                auto&               bi  = func.blocks[bid].insts;
                if (bi.size() < 2)
                {
                    continue;
                }

                std::size_t   jcc_idx = static_cast<std::size_t>(-1);
                std::uint32_t exit_id = invalid_id;
                bool          has_jmp = false;

                if (bi.back().op == MOp::JCC && pos + 1 < func.layout.size())
                {
                    jcc_idx = bi.size() - 1;
                    exit_id = func.layout[pos + 1];
                }
                else if (
                    bi.size() >= 3 && bi.back().op == MOp::JMP
                    && bi[bi.size() - 2].op == MOp::JCC
                )
                {
                    jcc_idx = bi.size() - 2;
                    exit_id = bi.back().ops[0].aux;
                    has_jmp = true;
                }
                if (jcc_idx == static_cast<std::size_t>(-1)
                    || exit_id == invalid_id)
                {
                    continue;
                }
                std::uint32_t const tid = bi[jcc_idx].ops[0].aux;
                if (tid == bid || tid == exit_id || tid >= func.blocks.size())
                {
                    continue;
                }
                auto const& ti = func.blocks[tid].insts;
                if (ti.empty() || ti.size() > 13 || ti.back().op != MOp::JMP
                    || ti.back().ops[0].aux != bid)
                {
                    continue;
                }
                bool all_copies = true;
                for (std::size_t k = 0; k + 1 < ti.size(); ++k)
                {
                    MOp const op = ti[k].op;
                    if (op != MOp::MOV && op != MOp::MOVAPS && op != MOp::MOVUPS
                        && op != MOp::MOVDQU && op != MOp::MOVS
                        && op != MOp::XCHG)
                    {
                        all_copies = false;
                        break;
                    }
                }
                if (!all_copies)
                {
                    continue;
                }

                if (ti.size() == 1)
                {
                    // Empty trampoline: retarget JCC directly to B.
                    bi[jcc_idx].ops[0].aux = bid;
                }
                else
                {
                    MInst inv_jcc      = bi[jcc_idx];
                    inv_jcc.cc         = invert_cc(inv_jcc.cc);
                    inv_jcc.ops[0].aux = exit_id;
                    if (has_jmp)
                    {
                        bi.pop_back();
                    }
                    bi[jcc_idx] = inv_jcc;
                    for (std::size_t k = 0; k < ti.size(); ++k)
                    {
                        bi.push_back(ti[k]);
                    }
                }
            }
        }

        // Empty `jmp`-block threading (O2+):
        // Retarget `JMP T` / `JCC T` directly to `target` when `T` is just `JMP
        // target`.
        if (opt_level >= 2)
        {
            for (std::uint32_t bid : func.layout)
            {
                for (MInst& ins : func.blocks[bid].insts)
                {
                    if ((ins.op == MOp::JMP || ins.op == MOp::JCC)
                        && ins.ops[0].kind == OKind::Block)
                    {
                        std::uint32_t cur = ins.ops[0].aux;
                        for (int hop = 0; hop < 4 && cur < func.blocks.size();
                             ++hop)
                        {
                            auto const& ti = func.blocks[cur].insts;
                            if (ti.size() == 1u && ti[0].op == MOp::JMP
                                && ti[0].ops[0].kind == OKind::Block
                                && ti[0].ops[0].aux != cur)
                            {
                                cur = ti[0].ops[0].aux;
                            }
                            else
                            {
                                break;
                            }
                        }
                        ins.ops[0].aux = cur;
                    }
                }
            }
        }

        // In-place Self-Loop IV Backedge Folding (O2+):
        // Turns `[..., lea tmp, [iv + disp]; cmp tmp, lim; jcc Exit; mov iv,
        // tmp; jmp B]` into `[..., add iv, disp; cmp iv, lim; jcc(!cc) B; (jmp
        // Exit)]` (prepending `mov tmp, iv` to `Exit` when `Exit` is a
        // single-pred exit block). Cuts hot-loop backedge from 5 insts to 3
        // macro-fused insts!
        if (opt_level >= 2 && func.layout.size() >= 2)
        {
            // Count predecessors of every block (jumps + fallthroughs).
            std::vector<std::uint32_t> mpred_cnt(func.blocks.size(), 0u);
            for (std::size_t p = 0; p < func.layout.size(); ++p)
            {
                std::uint32_t const pbid        = func.layout[p];
                auto const&         pi          = func.blocks[pbid].insts;
                bool                ends_uncond = false;
                for (MInst const& ins : pi)
                {
                    if ((ins.op == MOp::JMP || ins.op == MOp::JCC)
                        && ins.ops[0].kind == OKind::Block
                        && ins.ops[0].aux < mpred_cnt.size())
                    {
                        ++mpred_cnt[ins.ops[0].aux];
                    }
                    if (ins.op == MOp::JMP || ins.op == MOp::RET)
                    {
                        ends_uncond = true;
                    }
                }
                if (!ends_uncond && p + 1 < func.layout.size())
                {
                    ++mpred_cnt[func.layout[p + 1]];
                }
            }

            for (std::size_t pos = 0; pos < func.layout.size(); ++pos)
            {
                std::uint32_t const bid = func.layout[pos];
                auto&               bi  = func.blocks[bid].insts;
                if (bi.size() < 5)
                {
                    continue;
                }
                std::size_t const n     = bi.size();
                MInst const&      m_jmp = bi[n - 1];
                MInst const&      m_mov = bi[n - 2];
                MInst const&      m_jcc = bi[n - 3];
                MInst const&      m_cmp = bi[n - 4];
                MInst const&      m_lea = bi[n - 5];
                if (m_jmp.op != MOp::JMP || m_jmp.ops[0].kind != OKind::Block
                    || m_jmp.ops[0].aux != bid)
                {
                    continue;
                }
                if (m_mov.op != MOp::MOV || m_mov.ops[0].kind != OKind::Reg
                    || m_mov.ops[1].kind != OKind::Reg
                    || m_mov.ops[0].reg >= 16u || m_mov.ops[1].reg >= 16u)
                {
                    continue;
                }
                std::uint32_t const iv_reg  = m_mov.ops[0].reg;
                std::uint32_t const tmp_reg = m_mov.ops[1].reg;
                if (iv_reg == tmp_reg)
                {
                    continue;
                }
                if (m_jcc.op != MOp::JCC || m_jcc.ops[0].kind != OKind::Block)
                {
                    continue;
                }
                std::uint32_t const exit_id = m_jcc.ops[0].aux;
                if (exit_id == bid || exit_id >= func.blocks.size())
                {
                    continue;
                }
                if (mpred_cnt[exit_id] != 1u)
                {
                    continue;
                }
                if (m_cmp.op != MOp::CMP || m_cmp.ops[0].kind != OKind::Reg
                    || m_cmp.ops[0].reg != tmp_reg)
                {
                    continue;
                }
                if (m_cmp.ops[1].kind == OKind::Reg
                    && (m_cmp.ops[1].reg == iv_reg
                        || m_cmp.ops[1].reg == tmp_reg))
                {
                    continue;
                }
                if (m_cmp.ops[1].kind == OKind::Mem
                    && (m_cmp.ops[1].reg == iv_reg
                        || m_cmp.ops[1].index == iv_reg
                        || m_cmp.ops[1].reg == tmp_reg
                        || m_cmp.ops[1].index == tmp_reg))
                {
                    continue;
                }
                if (m_lea.op != MOp::LEA || m_lea.ops[0].kind != OKind::Reg
                    || m_lea.ops[0].reg != tmp_reg
                    || m_lea.ops[1].kind != OKind::Mem
                    || m_lea.ops[1].base_kind != MBase::Reg
                    || m_lea.ops[1].reg != iv_reg || m_lea.ops[1].index != noreg
                    || m_lea.ops[1].imm
                           < std::numeric_limits<std::int32_t>::min()
                    || m_lea.ops[1].imm
                           > std::numeric_limits<std::int32_t>::max())
                {
                    continue;
                }

                // Rewrite hot loop tail to in-place `add iv, disp; cmp iv, lim;
                // jcc(!cc) B`!
                std::uint32_t const mov_w = m_mov.width;
                MInst               add_iv{};
                add_iv.op     = MOp::ADD;
                add_iv.width  = m_lea.width;
                add_iv.ops[0] = op_reg(iv_reg);
                add_iv.ops[1] = op_imm(m_lea.ops[1].imm);

                MInst cmp_iv  = m_cmp;
                cmp_iv.ops[0] = op_reg(iv_reg);

                MInst jcc_back      = m_jcc;
                jcc_back.cc         = invert_cc(m_jcc.cc);
                jcc_back.ops[0].aux = bid;

                bi.resize(n - 5);
                bi.push_back(add_iv);
                bi.push_back(cmp_iv);
                bi.push_back(jcc_back);
                if (!(pos + 1 < func.layout.size()
                      && func.layout[pos + 1] == exit_id))
                {
                    MInst jmp_e{};
                    jmp_e.op          = MOp::JMP;
                    jmp_e.ops[0]      = op_none();
                    jmp_e.ops[0].kind = OKind::Block;
                    jmp_e.ops[0].aux  = exit_id;
                    bi.push_back(jmp_e);
                }

                // Preserve `tmp_reg` on the cold single-pred exit path!
                MInst restore_tmp{};
                restore_tmp.op     = MOp::MOV;
                restore_tmp.width  = mov_w;
                restore_tmp.ops[0] = op_reg(tmp_reg);
                restore_tmp.ops[1] = op_reg(iv_reg);
                func.blocks[exit_id].insts.insert(
                    func.blocks[exit_id].insts.begin(),
                    restore_tmp
                );
            }
        }

        // Machine LICM for 64-bit immediate loads (`mov tmp, imm64`) inside
        // tight self-loops (O2+):
        // Hoists 10-byte `movabs` immediates out of call-free self-loops into
        // unused volatile GPRs (r10, r11) in every non-self predecessor block.
        if (opt_level >= 2 && func.layout.size() >= 2)
        {
            // Collect all GPRs touched anywhere in the function to guarantee
            // hoisted scratch regs (r10=10, r11=11) never clobber live state.
            std::uint32_t func_used_mask = 0u;
            for (std::uint32_t bid : func.layout)
            {
                for (MInst const& ins : func.blocks[bid].insts)
                {
                    for (std::size_t k = 0; k < 3; ++k)
                    {
                        auto const& o = ins.ops[k];
                        if (o.kind == OKind::Reg && o.reg < 16u)
                        {
                            func_used_mask |= (1u << o.reg);
                        }
                        if (o.kind == OKind::Mem)
                        {
                            if (o.reg < 16u)
                            {
                                func_used_mask |= (1u << o.reg);
                            }
                            if (o.index < 16u)
                            {
                                func_used_mask |= (1u << o.index);
                            }
                        }
                    }
                }
            }
            std::vector<std::uint32_t> free_volatile;
            for (std::uint32_t r : {10u, 11u})
            {
                if ((func_used_mask & (1u << r)) == 0u)
                {
                    free_volatile.push_back(r);
                }
            }

            if (!free_volatile.empty())
            {
                for (std::size_t pos = 0; pos < func.layout.size(); ++pos)
                {
                    std::uint32_t const bid = func.layout[pos];
                    auto&               bi  = func.blocks[bid].insts;
                    if (bi.size() < 4)
                    {
                        continue;
                    }

                    bool is_self_loop = false;
                    bool has_call     = false;
                    for (std::size_t k = 0; k < bi.size(); ++k)
                    {
                        if (bi[k].op == MOp::CALL)
                        {
                            has_call = true;
                            break;
                        }
                        if ((bi[k].op == MOp::JCC || bi[k].op == MOp::JMP)
                            && bi[k].ops[0].kind == OKind::Block
                            && bi[k].ops[0].aux == bid)
                        {
                            is_self_loop = true;
                        }
                    }
                    if (!is_self_loop || has_call)
                    {
                        continue;
                    }

                    // Collect non-self predecessors (jump/jcc or layout
                    // fallthrough).
                    std::vector<std::uint32_t> preds;
                    for (std::size_t p = 0; p < func.layout.size(); ++p)
                    {
                        std::uint32_t const pbid = func.layout[p];
                        if (pbid == bid)
                        {
                            continue;
                        }
                        auto const& pi          = func.blocks[pbid].insts;
                        bool        reaches     = false;
                        bool        ends_uncond = false;
                        for (MInst const& ins : pi)
                        {
                            if ((ins.op == MOp::JMP || ins.op == MOp::JCC)
                                && ins.ops[0].kind == OKind::Block
                                && ins.ops[0].aux == bid)
                            {
                                reaches = true;
                            }
                            if (ins.op == MOp::JMP || ins.op == MOp::RET)
                            {
                                ends_uncond = true;
                            }
                        }
                        if (!ends_uncond && p + 1 < func.layout.size()
                            && func.layout[p + 1] == bid)
                        {
                            reaches = true;
                        }
                        if (reaches)
                        {
                            preds.push_back(pbid);
                        }
                    }
                    if (preds.empty())
                    {
                        continue;
                    }

                    // Hoist `mov tmp, imm64` whose tmp is consumed by a single
                    // binary op (IMUL/ADD/SUB/XOR/AND/OR) or MUL_U before being
                    // overwritten. Reuse the same hoisted register for repeated
                    // identical imm64s!
                    std::unordered_map<std::int64_t, std::uint32_t>
                                       hoisted_imms;
                    std::vector<MInst> new_bi;
                    new_bi.reserve(bi.size());
                    for (std::size_t k = 0; k < bi.size(); ++k)
                    {
                        MInst const& ins     = bi[k];
                        bool         hoisted = false;
                        if (ins.op == MOp::MOV && ins.width == 8
                            && ins.ops[0].kind == OKind::Reg
                            && ins.ops[0].reg < 16u
                            && ins.ops[1].kind == OKind::Imm
                            && (ins.ops[1].imm > 0x7FFFFFFFLL
                                || ins.ops[1].imm < -0x80000000LL)
                            && (!free_volatile.empty()
                                || hoisted_imms.contains(ins.ops[1].imm)))
                        {
                            std::uint32_t const tmp = ins.ops[0].reg;
                            // Find the next instruction that reads `tmp`
                            // (within the block) and verify `tmp` is NOT read
                            // again before being overwritten.
                            std::size_t use_idx = static_cast<std::size_t>(-1);
                            bool        use_is_op0 = false;
                            bool        safe       = true;
                            for (std::size_t m = k + 1; m < bi.size(); ++m)
                            {
                                MInst const& u = bi[m];
                                bool const   is_mul_u =
                                    (u.op == MOp::MUL_U && u.width == 8
                                     && u.ops[0].kind == OKind::Reg
                                     && u.ops[0].reg == tmp);
                                bool reads_op1 =
                                    (u.ops[1].kind == OKind::Reg
                                     && u.ops[1].reg == tmp);
                                bool reads_op0 =
                                    (!is_mul_u && u.ops[0].kind == OKind::Reg
                                     && u.ops[0].reg == tmp && u.op != MOp::MOV
                                     && u.op != MOp::LEA && u.op != MOp::MOVSX
                                     && u.op != MOp::MOVZX
                                     && u.op != MOp::IMUL3);
                                bool mem_uses =
                                    (u.ops[0].kind == OKind::Mem
                                     && (u.ops[0].reg == tmp
                                         || u.ops[0].index == tmp))
                                    || (u.ops[1].kind == OKind::Mem
                                        && (u.ops[1].reg == tmp
                                            || u.ops[1].index == tmp));
                                if (mem_uses || reads_op0)
                                {
                                    safe = false;
                                    break;
                                }
                                if (is_mul_u)
                                {
                                    if (use_idx == static_cast<std::size_t>(-1))
                                    {
                                        use_idx    = m;
                                        use_is_op0 = true;
                                    }
                                    else
                                    {
                                        safe = false;
                                        break;
                                    }
                                }
                                else if (reads_op1)
                                {
                                    if (use_idx == static_cast<std::size_t>(-1)
                                        && (u.op == MOp::IMUL2
                                            || u.op == MOp::ADD
                                            || u.op == MOp::SUB
                                            || u.op == MOp::XOR
                                            || u.op == MOp::AND
                                            || u.op == MOp::OR)
                                        && u.width == 8
                                        && u.ops[0].kind == OKind::Reg
                                        && u.ops[0].reg != tmp)
                                    {
                                        use_idx = m;
                                    }
                                    else
                                    {
                                        safe = false;
                                        break;
                                    }
                                }
                                if (!is_mul_u && u.ops[0].kind == OKind::Reg
                                    && u.ops[0].reg == tmp
                                    && (u.op == MOp::MOV || u.op == MOp::LEA
                                        || u.op == MOp::IMUL3
                                        || u.op == MOp::MOVSX
                                        || u.op == MOp::MOVZX))
                                {
                                    break;
                                }
                                if (u.op == MOp::JCC || u.op == MOp::JMP
                                    || u.op == MOp::RET)
                                {
                                    // End of loop: safe if we already found the
                                    // single use
                                    break;
                                }
                            }
                            if (safe && use_idx != static_cast<std::size_t>(-1))
                            {
                                std::uint32_t hreg = 0;
                                auto hit = hoisted_imms.find(ins.ops[1].imm);
                                if (hit != hoisted_imms.end())
                                {
                                    hreg = hit->second;
                                }
                                else
                                {
                                    hreg = free_volatile.back();
                                    free_volatile.pop_back();
                                    hoisted_imms[ins.ops[1].imm] = hreg;
                                    MInst hmov{};
                                    hmov.op     = MOp::MOV;
                                    hmov.width  = 8;
                                    hmov.ops[0] = op_reg(hreg);
                                    hmov.ops[1] = ins.ops[1];
                                    for (std::uint32_t pbid : preds)
                                    {
                                        auto& pi = func.blocks[pbid].insts;
                                        std::size_t insert_at = pi.size();
                                        while (
                                            insert_at > 0
                                            && (pi[insert_at - 1].op == MOp::JMP
                                                || pi[insert_at - 1].op
                                                       == MOp::JCC
                                                || pi[insert_at - 1].op
                                                       == MOp::CMP
                                                || pi[insert_at - 1].op
                                                       == MOp::TEST))
                                        {
                                            --insert_at;
                                        }
                                        pi.insert(
                                            pi.begin()
                                                + static_cast<std::ptrdiff_t>(
                                                    insert_at
                                                ),
                                            hmov
                                        );
                                    }
                                }
                                if (use_is_op0)
                                {
                                    bi[use_idx].ops[0] = op_reg(hreg);
                                }
                                else
                                {
                                    bi[use_idx].ops[1] = op_reg(hreg);
                                }
                                hoisted = true;
                            }
                        }
                        if (!hoisted)
                        {
                            new_bi.push_back(ins);
                        }
                    }
                    bi = std::move(new_bi);
                }
            }
        }

        // Second peephole pass after Loop Rotation & Machine LICM so
        // `lea+mov -> add` (0.2485 TP vs 0.5256 TP) and dead-reg checks see
        // the final rotated loop back-edges!
        run_block_peephole();
    }

}  // namespace light::codegen::x64
