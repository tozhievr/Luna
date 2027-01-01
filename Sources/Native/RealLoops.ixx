/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.IntegerLoops;

export namespace luna::native
{
    // RCX is the element index, RDX the exclusive bound and RAX the
    // destination. Input pointers occupy R8, R9 and R11. Use only XMM0..5
    // so the same loop is valid for the System V and Windows x64 ABIs.
    auto RealMemory(Workspace& w, Id type, Id width, Id reg, Id base, Id group, bool store,
                    bool masked) noexcept -> void
    {
        if (width == 512)
        {
            Emit(w, store ? 0xf162 : 0xd162, 2);
            // VMOVUPD uses eight mask bits, VMOVUPS uses sixteen.
            One(w, type == Double ? 0xfd : 0x7c);
            One(w, !masked ? 0x48 : store ? 0x49 : 0xc9);
        }
        else if (width == 256)
        {
            if (store) Emit(w, 0xfcc5, 2);
            else Emit(w, 0x7cc1c4, 3);
        }
        else
        {
            if (!width) One(w, type == Double ? 0xf2 : 0xf3);
            if (base >= 8) One(w, 0x41);
            One(w, 0x0f);
        }
        One(w, store ? 0x11 : 0x10);
        ArrayAddress(w, type, width, reg, base, group);
    }

    auto RealInvariant(Workspace& w, const ArrayInput& input, Id type, Id width, Id reg) noexcept -> void
    {
        if (input.Slot) FoldSlot(w, 10, input.Slot, type == Double);
        else
        {
            Emit(w, 0xba49, 2);
            Emit(w, input.Bits, 8);
        }
        Emit(w, 0x6e0f4966, 4); // movq xmmN,r10
        One(w, VectorRegister(reg, 2));
        if (!width) return;
        Byte pair = VectorRegister(reg, reg);
        if (width == 512 || (width == 256 && (w.Features & CpuAvx2)))
        {
            if (width == 512) Emit(w, type == Double ? 0x48fdf262 : 0x487df262, 4);
            else Emit(w, 0x7de2c4, 3);
            One(w, type == Double ? 0x19 : 0x18); // vbroadcastsd or vbroadcastss
            One(w, pair);
            return;
        }
        if (type == Double)
        {
            Emit(w, (w.Features & CpuSse3) ? 0x120ff2 : 0x140f66, 3); // movddup or unpcklpd
            One(w, pair);
        }
        else
        {
            Emit(w, 0xc60f, 2); // shufps
            One(w, pair);
            One(w, 0);
        }
        if (width == 256)
        {
            Emit(w, 0xe3c4, 2);
            One(w, static_cast<Byte>(0x7d - reg * 8));
            One(w, 0x18); // vinsertf128
            One(w, pair);
            One(w, 1);
        }
    }

    auto RealBinary(Workspace& w, Id type, Id width, Id op, Id dest, Id left, Id right,
                    Id group = 0, bool masked = false) noexcept -> void
    {
        bool single = type == Float;
        bool memory = right >= 8;
        if (width == 512)
        {
            Emit(w, memory ? 0xd162 : 0xf162, 2);
            One(w, static_cast<Byte>((single ? 0x7c : 0xfd) - left * 8));
            One(w, masked ? 0x49 : 0x48);
        }
        else if (width == 256)
        {
            if (memory) Emit(w, 0xc1c4, 2);
            else One(w, 0xc5);
            Id prefix = memory ? 0x7c : 0xfc;
            One(w, static_cast<Byte>(prefix + (single ? 0 : 1) - left * 8));
        }
        else
        {
            if (dest != left)
            {
                Emit(w, 0x280f, 2);
                One(w, VectorRegister(dest, left));
            }
            if (!width) One(w, single ? 0xf3 : 0xf2);
            else if (!single) One(w, 0x66);
            if (memory) One(w, 0x41);
            One(w, 0x0f);
        }
        One(w, op == '+' ? 0x58 : op == '-' ? 0x5c : op == '*' ? 0x59 : 0x5e);
        if (memory) ArrayAddress(w, type, width, dest, right, group);
        else One(w, VectorRegister(dest, right));
    }

    auto RealMultiplyAdd(Workspace& w, const ArrayLoop& plan, Id width, Id dest, Id second, Id third,
                         Id group, bool masked) noexcept -> void
    {
        bool memory = third >= 8;
        Id prefixMap = width == 512 ? 0xf262 : 0xe2c4;
        Emit(w, memory ? prefixMap - 0x2000 : prefixMap, 2);
        Id prefix = plan.TypeId == Float ? 0x79 : 0xf9;
        One(w, static_cast<Byte>(prefix + (width >= 256 ? 4 : 0) - second * 8));
        if (width == 512) One(w, masked ? 0x49 : 0x48);
        Id code = plan.ProductFirst ? (plan.Op == '-' ? 0xaa : 0xa8) : (plan.Op == '-' ? 0xbc : 0xb8);
        One(w, static_cast<Byte>(width ? code : code + 1));
        if (memory) ArrayAddress(w, plan.TypeId, width, dest, third, group);
        else One(w, VectorRegister(dest, third));
    }

    // Memory operands share the scale and displacement of an explicit
    // load. Legacy packed SSE arithmetic requires 16-byte alignment.
    auto LastOperand(const ArrayLoop& plan, Id width) noexcept -> Id
    {
        Id last = plan.Count - 1;
        if (!plan.Inputs[last].Array) return last + 3;
        return width == 128 && !plan.Fused ? last : InputRegister(last);
    }

    auto MapGroup(Workspace& w, const ArrayLoop& plan, Id width, Id group, bool masked = false) noexcept -> void
    {
        if (!Floating(plan.TypeId))
        {
            IntegerGroup(w, plan, width, group, masked);
            return;
        }
        Id last = LastOperand(plan, width);
        for (Id i = 0; i < plan.Count; ++i)
            if (plan.Inputs[i].Array && (i + 1 != plan.Count || last < 8))
                RealMemory(w, plan.TypeId, width, i, InputRegister(i), group, false, masked);
        Id a = plan.Inputs[0].Array ? 0 : 3;
        Id b = plan.Inputs[1].Array ? 1 : 4;
        if (plan.Count == 2) RealBinary(w, plan.TypeId, width, plan.Op, 0, a, last, group, masked);
        else if (plan.Fused)
        {
            if (a)
            {
                if (width == 512) Emit(w, 0xc328487cf162ull, 6);
                else if (width == 256) Emit(w, 0xc328fcc5, 4);
                else Emit(w, 0xc3280f, 3); // movaps xmm0,xmm3
            }
            RealMultiplyAdd(w, plan, width, 0, b, last, group, masked);
        }
        else if (plan.ProductFirst)
        {
            RealBinary(w, plan.TypeId, width, '*', 0, a, b, group, masked);
            RealBinary(w, plan.TypeId, width, plan.Op, 0, 0, last, group, masked);
        }
        else
        {
            RealBinary(w, plan.TypeId, width, '*', 1, b, last, group, masked);
            RealBinary(w, plan.TypeId, width, plan.Op, 0, a, 1, group, masked);
        }
        RealMemory(w, plan.TypeId, width, 0, 0, group, true, masked);
    }

    auto AccumulateGroup(Workspace& w, const ArrayLoop& plan, Id width, Id group, Id sum,
                         bool masked = false) noexcept -> void
    {
        Id last = LastOperand(plan, width);
        for (Id i = 1; i < plan.Count; ++i)
            if (plan.Inputs[i].Array && (i + 1 != plan.Count || last < 8))
                RealMemory(w, plan.TypeId, width, i, InputRegister(i), group, false, masked);
        Id a = plan.Inputs[1].Array ? 1 : 4;
        if (plan.Count == 2) RealBinary(w, plan.TypeId, width, plan.Op, sum, sum, last, group, masked);
        else if (plan.Fused) RealMultiplyAdd(w, plan, width, sum, a, last, group, masked);
        else
        {
            RealBinary(w, plan.TypeId, width, '*', 1, a, last, group, masked);
            RealBinary(w, plan.TypeId, width, plan.Op, sum, sum, 1, group, masked);
        }
    }

    // The unrolled loop can leave up to three whole vectors. Even if
    // the input is shorter than one unrolled block, process those first.
    auto ArrayRemainder(Workspace& w, const ArrayLoop& plan, Id width) noexcept -> void
    {
        Id lanes = width / (w.Shapes[plan.TypeId].Size * 8);
        Id done = LabelId(w);
        BlockEnd(w, lanes, done, false);
        Id loop = LabelId(w);
        Here(w, loop);
        if (plan.Output) MapGroup(w, plan, width, 0);
        else AccumulateGroup(w, plan, width, 0, 0);
        NextPackedGroup(w, lanes, loop);
        Here(w, done);
    }

    // RCX has reached n rounded down to a full ZMM register. K1
    // suppresses both faults and arithmetic in all inactive lanes.
    auto MaskedRemainder(Workspace& w, const ArrayLoop& plan) noexcept -> void
    {
        Id lanes = 64 / w.Shapes[plan.TypeId].Size;
        Id done = LabelId(w);
        Emit(w, 0xd13948, 3); // cmp rcx,rdx
        Emit(w, 0x840f, 2);
        Relative(w, done);
        TailMask(w, lanes, 1);
        if (plan.Output) MapGroup(w, plan, 512, 0, true);
        else AccumulateGroup(w, plan, 512, 0, 0, true);
        Here(w, done);
    }

    auto HorizontalReal(Workspace& w, Id type, Id width) noexcept -> void
    {
        if (width == 512)
        {
            Emit(w, 0x01c11b48fdf362ull, 7); // vextractf64x4 ymm1,zmm0,1
            RealBinary(w, type, 256, '+', 0, 0, 1);
        }
        if (width >= 256)
        {
            Emit(w, 0x01c1197de3c4ull, 6); // vextractf128 xmm1,ymm0,1
            Emit(w, 0x77f8c5, 3);
            RealBinary(w, type, 128, '+', 0, 0, 1);
        }
        if (w.Features & CpuSse3)
        {
            Emit(w, type == Float ? 0xc07c0ff2 : 0xc07c0f66, 4); // haddps or haddpd
            if (type == Float) Emit(w, 0xc07c0ff2, 4);
        }
        else
        {
            Emit(w, 0x4ec8700f66ull, 5);
            RealBinary(w, type, 128, '+', 0, 0, 1);
            if (type == Float)
            {
                Emit(w, 0x55c8700f66ull, 5);
                Emit(w, 0xc1580ff3, 4);
            }
        }
    }

    auto EmitRealSum(Workspace& w, const ArrayLoop& plan) noexcept -> void
    {
        // A fused multiply-add preserves the loop-carried dependency. Only
        // explicit reassociation permits independent partial sums.
        Id width = w.Reassociate && !w.NoVectorize ? w.RealBits : 0;
        if (width > 128) Emit(w, 0xc057f8c5, 4);
        RealInvariant(w, plan.Inputs[0], plan.TypeId, 0, 0);
        for (Id i = 1; i < plan.Count; ++i)
        {
            const auto& input = plan.Inputs[i];
            if (input.Array) FoldSlot(w, InputRegister(i), input.Slot);
            else RealInvariant(w, input, plan.TypeId, width, i + 3);
        }
        Emit(w, 0xc931, 2);
        Id tail = LabelId(w);
        Id remainder = width ? LabelId(w) : tail;
        Id store = LabelId(w);
        Id groups = w.Optimization >= 3 ? 4 : 2;
        // Registers 4 and 5 are free only when both operands come from
        // memory. A loop-invariant broadcast must survive the reduction.
        bool four = width && groups == 4 && plan.Inputs[1].Array &&
                    (plan.Count == 2 || plan.Inputs[2].Array);
        Id lanes = width ? groups * width / (w.Shapes[plan.TypeId].Size * 8) : groups;
        BlockEnd(w, lanes, remainder, true);
        if (width >= 256) Emit(w, 0xdb57e0c5, 4);
        else if (width) Emit(w, 0xdb570f, 3);
        if (four)
        {
            if (width >= 256)
            {
                Emit(w, 0xe457d8c5, 4); // vxorps xmm4,xmm4,xmm4
                Emit(w, 0xed57d0c5, 4); // vxorps xmm5,xmm5,xmm5
            }
            else
            {
                Emit(w, 0xe4570f, 3);
                Emit(w, 0xed570f, 3);
            }
        }
        Id loop = LabelId(w);
        Here(w, loop);
        for (Id group = 0; group < groups; ++group)
        {
            Id sum = four && group >= 2 ? group + 2 : width && (group & 1) ? 3 : 0;
            AccumulateGroup(w, plan, width, group, sum);
        }
        NextPackedGroup(w, lanes, loop);
        if (four)
        {
            RealBinary(w, plan.TypeId, width, '+', 0, 0, 4);
            RealBinary(w, plan.TypeId, width, '+', 3, 3, 5);
        }
        if (width)
        {
            RealBinary(w, plan.TypeId, width, '+', 0, 0, 3);
            Here(w, remainder);
            ArrayRemainder(w, plan, width);
            if (width == 512)
            {
                MaskedRemainder(w, plan);
                HorizontalReal(w, plan.TypeId, width);
                RealResult(w, plan.TypeId);
                FrameStore(w, plan.TypeId, plan.Inputs[0].Slot);
                return;
            }
            Emit(w, 0xc98548, 3); // test rcx,rcx
            Emit(w, 0x840f, 2);
            Relative(w, tail);
            HorizontalReal(w, plan.TypeId, width);
        }
        Emit(w, 0xd13948, 3);
        Emit(w, 0x840f, 2);
        Relative(w, store);
        Here(w, tail);
        if (width > 128) Emit(w, 0x77f8c5, 3);
        Id rest = LabelId(w);
        Here(w, rest);
        AccumulateGroup(w, plan, 0, 0, 0);
        Emit(w, 0xc1ff48, 3);
        Emit(w, 0xd13948, 3);
        Emit(w, 0x820f, 2);
        Relative(w, rest);
        Here(w, store);
        RealResult(w, plan.TypeId);
        FrameStore(w, plan.TypeId, plan.Inputs[0].Slot);
    }

    auto EmitArrayMap(Workspace& w, const ArrayLoop& plan, Id done) noexcept -> void
    {
        bool real = Floating(plan.TypeId);
        Id width = real ? w.RealBits : w.VectorBits ? w.VectorBits : 128;
        if (w.NoVectorize) width = 0;
        FoldSlot(w, 0, plan.Output);
        for (Id i = 0; i < plan.Count; ++i)
        {
            const auto& input = plan.Inputs[i];
            if (input.Array) FoldSlot(w, InputRegister(i), input.Slot);
            else if (real) RealInvariant(w, input, plan.TypeId, width, i + 3);
            else IntegerInvariant(w, input, plan.TypeId, width, i);
        }
        Emit(w, 0xc931, 2); // xor ecx,ecx
        if (width)
        {
            Id scalar = LabelId(w);
            for (Id i = 0; i < plan.Count; ++i)
            {
                const auto& input = plan.Inputs[i];
                if (input.Array && input.Slot != plan.Output) CheckOverlap(w, InputRegister(i), plan.TypeId, scalar);
            }
            Id groups = w.Optimization >= 3 ? 4 : 2;
            Id lanes = groups * width / (w.Shapes[plan.TypeId].Size * 8);
            Id remainder = LabelId(w);
            BlockEnd(w, lanes, remainder, true);
            Id loop = LabelId(w);
            Here(w, loop);
            for (Id group = 0; group < groups; ++group) MapGroup(w, plan, width, group);
            NextPackedGroup(w, lanes, loop);
            Here(w, remainder);
            ArrayRemainder(w, plan, width);
            if (width == 512)
            {
                MaskedRemainder(w, plan);
                Emit(w, 0x77f8c5, 3);
                One(w, 0xe9);
                Relative(w, done);
            }
            Here(w, scalar);
            if (width > 128) Emit(w, 0x77f8c5, 3); // vzeroupper, including overlap fallback
            Emit(w, 0xd13948, 3);
            Emit(w, 0x840f, 2);
            Relative(w, done);
        }
        Id tail = LabelId(w);
        Here(w, tail);
        MapGroup(w, plan, 0, 0);
        Emit(w, 0xc1ff48, 3);
        Emit(w, 0xd13948, 3);
        Emit(w, 0x820f, 2);
        Relative(w, tail);
    }
}
