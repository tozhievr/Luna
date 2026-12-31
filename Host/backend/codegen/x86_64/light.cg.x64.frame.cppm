export module light.cg.x64.frame;

import std;
export import light.cg.x64;

export namespace light::codegen::x64
{
    namespace detail
    {
        [[nodiscard]] constexpr MInst frame_inst(
            MOp           op,
            std::uint32_t width,
            MOperand      a,
            MOperand      b = op_none()
        ) noexcept
        {
            MInst inst{};
            inst.op     = op;
            inst.width  = static_cast<std::uint8_t>(width);
            inst.ops[0] = a;
            inst.ops[1] = b;
            return inst;
        }

        struct FramePlan
        {
            std::array<std::uint32_t, 16> push_regs{};
            std::uint32_t                 push_count = 0;
            std::array<std::uint32_t, 16> xmm_regs{};
            std::array<std::int32_t, 16>  xmm_offsets{};
            std::uint32_t                 xmm_count = 0;
        };

        inline void build_prologue_head(
            MFunc const&        func,
            FramePlan const&    plan,
            std::vector<MInst>& out
        )
        {
            MOperand const rsp = op_reg(RSP);
            MOperand const rbp = op_reg(RBP);
            out.push_back(frame_inst(MOp::PUSH, 8, rbp));
            out.push_back(frame_inst(MOp::MOV, 8, rbp, rsp));
            for (std::uint32_t i = 0; i < plan.push_count; ++i)
            {
                out.push_back(
                    frame_inst(MOp::PUSH, 8, op_reg(plan.push_regs[i]))
                );
            }
        }

        inline void build_prologue_tail(
            MFunc const&        func,
            FramePlan const&    plan,
            std::vector<MInst>& out
        )
        {
            MOperand const rsp = op_reg(RSP);
            MOperand const rbp = op_reg(RBP);
            if (func.frame_align > 16u)
            {
                out.push_back(frame_inst(
                    MOp::AND,
                    8,
                    rsp,
                    op_imm(-static_cast<std::int64_t>(func.frame_align))
                ));
                if (func.frame_size >= 4096u)
                {
                    out.push_back(
                        frame_inst(MOp::OR, 8, op_mem_reg(RSP, 0), op_imm(0))
                    );
                }
            }
            for (std::uint32_t i = 0; i < plan.xmm_count; ++i)
            {
                out.push_back(frame_inst(
                    MOp::MOVUPS,
                    16,
                    op_mem_reg(RBP, plan.xmm_offsets[i]),
                    op_reg(plan.xmm_regs[i])
                ));
            }
        }

        inline void build_prologue(
            MFunc const&        func,
            FramePlan const&    plan,
            std::vector<MInst>& out
        )
        {
            build_prologue_head(func, plan, out);
            MOperand const rsp = op_reg(RSP);
            if (func.frame_size != 0)
            {
                out.push_back(
                    frame_inst(MOp::SUB, 8, rsp, op_imm(func.frame_size))
                );
            }
            build_prologue_tail(func, plan, out);
        }

        inline void build_epilogue(
            FramePlan const&    plan,
            std::vector<MInst>& out
        )
        {
            for (std::uint32_t i = 0; i < plan.xmm_count; ++i)
            {
                out.push_back(frame_inst(
                    MOp::MOVUPS,
                    16,
                    op_reg(plan.xmm_regs[i]),
                    op_mem_reg(RBP, plan.xmm_offsets[i])
                ));
            }
            if (plan.push_count != 0)
            {
                out.push_back(frame_inst(
                    MOp::LEA,
                    8,
                    op_reg(RSP),
                    op_mem_reg(
                        RBP,
                        -8 * static_cast<std::int64_t>(plan.push_count)
                    )
                ));
                for (std::uint32_t i = plan.push_count; i-- > 0;)
                {
                    out.push_back(
                        frame_inst(MOp::POP, 8, op_reg(plan.push_regs[i]))
                    );
                }
            }
            else
            {
                out.push_back(
                    frame_inst(MOp::MOV, 8, op_reg(RSP), op_reg(RBP))
                );
            }
            out.push_back(frame_inst(MOp::POP, 8, op_reg(RBP)));
        }

        inline void resolve_operand(MFunc const& func, MOperand& op) noexcept
        {
            if (op.kind != OKind::Mem)
            {
                return;
            }
            switch (op.base_kind)
            {
                case MBase::Frame:
                    op.imm += func.slots[op.aux].offset;
                    op.reg       = func.frame_align > 16u ? RSP : RBP;
                    op.base_kind = MBase::Reg;
                    break;
                case MBase::InArg:
                    op.imm += 16;
                    op.reg       = RBP;
                    op.base_kind = MBase::Reg;
                    break;
                case MBase::OutArg:
                    if (op.aux == 1u)
                    {
                        op.imm += func.max_outgoing;
                    }
                    op.reg       = RSP;
                    op.base_kind = MBase::Reg;
                    break;
                default:
                    break;
            }
        }
    }  // namespace detail

    inline bool lower_frame(X64Context& context, MFunc& func)
    {
        detail::FramePlan plan{};
        if (func.has_dynamic_alloca)
        {
            func.max_outgoing = align_up_u32(func.max_outgoing, 16u);
        }
        for (std::uint32_t reg = 0; reg < 16u; ++reg)
        {
            if ((func.used_callee_saved & reg_mask(reg)) != 0)
            {
                plan.push_regs[plan.push_count++] = reg;
            }
        }
        std::uint32_t cursor = 8u * plan.push_count;
        for (std::uint32_t i = 0; i < 16u; ++i)
        {
            if ((func.used_callee_saved & reg_mask(XMM0 + i)) != 0)
            {
                cursor += 16u;
                plan.xmm_regs[plan.xmm_count] = XMM0 + i;
                plan.xmm_offsets[plan.xmm_count] =
                    -static_cast<std::int32_t>(cursor);
                ++plan.xmm_count;
            }
        }
        func.frame_align = 0;
        for (auto const& slot : func.slots)
        {
            if (slot.align > func.frame_align)
            {
                func.frame_align = slot.align;
            }
        }
        if (func.frame_align > 16u)
        {
            if (func.frame_align > 4096u || func.has_dynamic_alloca)
            {
                diag_error_code(
                    context.diag,
                    DiagCode::TargetUnsupportedAlignment,
                    "unsupported stack alignment {}",
                    func.frame_align
                );
                return false;
            }
            std::uint32_t offset = func.max_outgoing;
            for (auto& slot : func.slots)
            {
                std::uint32_t const al = slot.align == 0 ? 1u : slot.align;
                offset                 = align_up_u32(offset, al);
                slot.offset            = static_cast<std::int32_t>(offset);
                offset += slot.size;
            }
            std::uint32_t const locals =
                cursor - 8u * plan.push_count + offset + func.frame_align;
            func.pushed_bytes = 8u * plan.push_count;
            func.frame_size   = align_up_u32(locals + func.pushed_bytes, 16u)
                                - func.pushed_bytes;
        }
        else
        {
            for (auto& slot : func.slots)
            {
                std::uint32_t const al = slot.align == 0 ? 1u : slot.align;
                if (cursor > static_cast<std::uint32_t>(
                                 std::numeric_limits<std::int32_t>::max()
                             ) - slot.size
                                 - 16u)
                {
                    diag_error_code(
                        context.diag,
                        DiagCode::BackendRegisterAllocationFailed,
                        "{}: frame too large",
                        context.module->symbol_name(func.symbol)
                    );
                    return false;
                }
                cursor      = align_up_u32(cursor + slot.size, al);
                slot.offset = -static_cast<std::int32_t>(cursor);
            }
            std::uint32_t const locals =
                cursor - 8u * plan.push_count + func.max_outgoing;
            func.pushed_bytes = 8u * plan.push_count;
            func.frame_size   = align_up_u32(locals + func.pushed_bytes, 16u)
                                - func.pushed_bytes;
        }
        if (func.frame_size > 32u * 1024u * 1024u)
        {
            diag_error_code(
                context.diag,
                DiagCode::BackendRegisterAllocationFailed,
                "{}: frame too large",
                context.module->symbol_name(func.symbol)
            );
            return false;
        }

        bool omit_frame = context.options.opt_level >= 1 && func.frame_size == 0
                          && plan.push_count == 0 && plan.xmm_count == 0
                          && func.slots.empty() && func.max_outgoing == 0
                          && func.frame_align <= 16u;
        if (omit_frame)
        {
            for (std::uint32_t bid : func.layout)
            {
                for (MInst const& ins : func.blocks[bid].insts)
                {
                    if (ins.op == MOp::CALL)
                    {
                        omit_frame = false;
                        break;
                    }
                    for (MOperand const& op : ins.ops)
                    {
                        if ((op.kind == OKind::Mem
                             && (op.base_kind == MBase::Frame
                                 || op.base_kind == MBase::InArg
                                 || op.base_kind == MBase::OutArg
                                 || op.reg == RBP || op.index == RBP))
                            || (op.kind == OKind::Reg && op.reg == RBP))
                        {
                            omit_frame = false;
                            break;
                        }
                    }
                    if (!omit_frame)
                    {
                        break;
                    }
                }
                if (!omit_frame)
                {
                    break;
                }
            }
        }

        std::vector<MInst> prologue;
        std::vector<MInst> epilogue;
        bool const use_probe_loop = !omit_frame && func.frame_size >= 4096u;
        if (!omit_frame)
        {
            if (!use_probe_loop)
            {
                detail::build_prologue(func, plan, prologue);
            }
            detail::build_epilogue(plan, epilogue);
        }

        for (std::size_t pos = 0; pos < func.layout.size(); ++pos)
        {
            MBlock&            block = func.blocks[func.layout[pos]];
            std::vector<MInst> rewritten;
            rewritten.reserve(
                block.insts.size()
                + (pos == 0 && !use_probe_loop ? prologue.size() : 0)
                + epilogue.size()
            );
            if (pos == 0 && !use_probe_loop)
            {
                rewritten
                    .insert(rewritten.end(), prologue.begin(), prologue.end());
            }
            for (MInst inst : block.insts)
            {
                for (auto& op : inst.ops)
                {
                    detail::resolve_operand(func, op);
                }
                if (inst.op == MOp::RET)
                {
                    if (func.uses_ymm)
                    {
                        rewritten.push_back(MInst{.op = MOp::VZEROUPPER});
                    }
                    rewritten.insert(
                        rewritten.end(),
                        epilogue.begin(),
                        epilogue.end()
                    );
                }
                else if (inst.op == MOp::CALL && func.uses_ymm)
                {
                    rewritten.push_back(MInst{.op = MOp::VZEROUPPER});
                }
                rewritten.push_back(inst);
            }
            block.insts = std::move(rewritten);
        }

        if (use_probe_loop && !func.layout.empty())
        {
            std::uint32_t const head_id =
                static_cast<std::uint32_t>(func.blocks.size());
            std::uint32_t const loop_id = head_id + 1;
            std::uint32_t const step_id = head_id + 2;
            std::uint32_t const tail_id = head_id + 3;
            func.blocks.resize(head_id + 4);

            MOperand const rsp = op_reg(RSP);
            MOperand const r11 = op_reg(R11);

            detail::build_prologue_head(func, plan, func.blocks[head_id].insts);
            func.blocks[head_id].insts.push_back(
                detail::frame_inst(MOp::MOV, 8, r11, op_imm(func.frame_size))
            );
            func.blocks[head_id].succs[0]   = loop_id;
            func.blocks[head_id].succ_count = 1;

            MInst cmp_inst = detail::frame_inst(MOp::CMP, 8, r11, op_imm(4096));
            MInst jcc_inst = detail::frame_inst(MOp::JCC, 0, op_block(tail_id));
            jcc_inst.cc    = CC::B;
            func.blocks[loop_id].insts.push_back(cmp_inst);
            func.blocks[loop_id].insts.push_back(jcc_inst);
            func.blocks[loop_id].succs[0]   = tail_id;
            func.blocks[loop_id].succs[1]   = step_id;
            func.blocks[loop_id].succ_count = 2;

            func.blocks[step_id].insts.push_back(
                detail::frame_inst(MOp::SUB, 8, rsp, op_imm(4096))
            );
            func.blocks[step_id].insts.push_back(
                detail::frame_inst(MOp::OR, 8, op_mem_reg(RSP, 0), op_imm(0))
            );
            func.blocks[step_id].insts.push_back(
                detail::frame_inst(MOp::SUB, 8, r11, op_imm(4096))
            );
            func.blocks[step_id].insts.push_back(
                detail::frame_inst(MOp::JMP, 0, op_block(loop_id))
            );
            func.blocks[step_id].succs[0]   = loop_id;
            func.blocks[step_id].succ_count = 1;

            func.blocks[tail_id].insts.push_back(
                detail::frame_inst(MOp::SUB, 8, rsp, r11)
            );
            func.blocks[tail_id].insts.push_back(
                detail::frame_inst(MOp::OR, 8, op_mem_reg(RSP, 0), op_imm(0))
            );
            detail::build_prologue_tail(func, plan, func.blocks[tail_id].insts);
            func.blocks[tail_id].succs[0]   = func.layout[0];
            func.blocks[tail_id].succ_count = 1;

            std::array<std::uint32_t, 4> const prefix{
                head_id,
                loop_id,
                step_id,
                tail_id,
            };
            func.layout
                .insert(func.layout.begin(), prefix.begin(), prefix.end());
        }

        // Branch cleanup using final layout.
        for (std::size_t pos = 0; pos < func.layout.size(); ++pos)
        {
            MBlock&             block = func.blocks[func.layout[pos]];
            std::uint32_t const next  = (pos + 1 < func.layout.size())
                                            ? func.layout[pos + 1]
                                            : invalid_id;
            for (bool changed = true; changed && !block.insts.empty();)
            {
                MInst& last = block.insts.back();
                changed     = false;
                if (last.op == MOp::JMP && last.ops[0].aux == next)
                {
                    block.insts.pop_back();
                    changed = true;
                }
                else if (last.op == MOp::JMP && block.insts.size() >= 2)
                {
                    MInst& prev = block.insts[block.insts.size() - 2];
                    if (prev.op == MOp::JCC && prev.ops[0].aux == next)
                    {
                        prev.cc     = invert_cc(prev.cc);
                        prev.ops[0] = last.ops[0];
                        block.insts.pop_back();
                        changed = true;
                    }
                    else if (
                        prev.op == MOp::JCC
                        && prev.ops[0].aux == last.ops[0].aux
                    )
                    {
                        prev = last;
                        block.insts.pop_back();
                        changed = true;
                    }
                }
                else if (last.op == MOp::JCC && last.ops[0].aux == next)
                {
                    block.insts.pop_back();
                    changed = true;
                }
            }
        }
        return true;
    }

}  // namespace light::codegen::x64
