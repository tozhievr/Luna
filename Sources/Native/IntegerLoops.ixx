/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.ArrayCode;

export namespace luna::native
{
    // Keep invariant scalars in the same GPRs in both paths. Broadcasting
    // into XMM3..5 leaves their original low bits available on overlap.
    auto IntegerInvariant(Workspace& w, const ArrayInput& input, Id type, Id width, Id index) noexcept -> void
    {
        Id source = InputRegister(index);
        Id reg = index + 3;
        bool wide = w.Shapes[type].Size == 8;
        if (input.Slot) FoldSlot(w, source, input.Slot, wide);
        else
        {
            One(w, wide ? 0x49 : 0x41);
            One(w, static_cast<Byte>(0xb8 | (source & 7)));
            Emit(w, input.Bits, wide ? 8 : 4);
        }
        if (!width) return;
        if (width == 512)
        {
            Emit(w, wide ? 0x7c48fdd262ull : 0x7c487dd262ull, 5);
            One(w, VectorRegister(reg, source & 7)); // vpbroadcastq or vpbroadcastd
            return;
        }
        Emit(w, wide ? 0x6e0f4966 : 0x6e0f4166, 4); // movq or movd
        One(w, VectorRegister(reg, source & 7));
        if (width == 256)
        {
            Emit(w, 0x7de2c4, 3);
            One(w, wide ? 0x59 : 0x58);
            One(w, VectorRegister(reg, reg));
            return;
        }
        Emit(w, 0x700f66, 3); // pshufd
        One(w, VectorRegister(reg, reg));
        One(w, wide ? 0x44 : 0);
    }

    auto IntegerStep(Workspace& w, const ArrayLoop& plan, Id index, Id op) noexcept -> void
    {
        bool wide = w.Shapes[plan.TypeId].Size == 8;
        Id source = InputRegister(index);
        One(w, wide ? 0x4d : 0x45); // r10, r8/r9/r11 or memory
        if (op == '*') Emit(w, 0xaf0f, 2);
        else One(w, op == '+' ? 0x03 : op == '-' ? 0x2b : op == '&' ? 0x23 :
                    op == '|' ? 0x0b : op == '^' ? 0x33 : 0x8b);
        if (plan.Inputs[index].Array) ArrayAddress(w, plan.TypeId, 0, 2, source, 0);
        else One(w, VectorRegister(2, source & 7));
    }

    auto IntegerScalar(Workspace& w, const ArrayLoop& plan) noexcept -> void
    {
        bool wide = w.Shapes[plan.TypeId].Size == 8;
        Id first = plan.Count == 3 && !plan.ProductFirst ? 1 : 0;
        IntegerStep(w, plan, first, 0);
        IntegerStep(w, plan, first + 1, plan.Count == 3 ? '*' : plan.Op);
        if (plan.Count == 3)
        {
            if (first && plan.Op == '-') Emit(w, wide ? 0xdaf749 : 0xdaf741, 3); // neg r10
            IntegerStep(w, plan, first ? 0 : 2, first ? '+' : plan.Op);
        }
        Emit(w, wide ? 0x894c : 0x8944, 2);
        ArrayAddress(w, plan.TypeId, 0, 2, 0, 0);
    }

    auto IntegerMemory(Workspace& w, Id type, Id width, Id reg, Id base, Id group,
                       bool store, bool masked) noexcept -> void
    {
        bool unaligned = width == 128 && !store && (w.Features & CpuSse3);
        if (width == 512)
        {
            Emit(w, base >= 8 ? 0xd162 : 0xf162, 2);
            One(w, w.Shapes[type].Size == 8 ? 0xfe : 0x7e);
            One(w, !masked ? 0x48 : store ? 0x49 : 0xc9);
        }
        else if (width == 256)
        {
            if (base < 8) Emit(w, 0xfec5, 2);
            else Emit(w, 0x7ec1c4, 3);
        }
        else
        {
            One(w, unaligned ? 0xf2 : 0xf3);
            if (base >= 8) One(w, 0x41);
            One(w, 0x0f);
        }
        One(w, store ? 0x7f : unaligned ? 0xf0 : 0x6f);
        ArrayAddress(w, type, width, reg, base, group);
    }

    auto IntegerLoad(Workspace& w, const ArrayLoop& plan, Id width, Id group, bool masked,
                     Id dest, Id index) noexcept -> void
    {
        if (plan.Inputs[index].Array)
        {
            IntegerMemory(w, plan.TypeId, width, dest, InputRegister(index), group, false, masked);
            return;
        }
        if (width == 512) Emit(w, 0x6f487df162ull, 5);
        else if (width == 256) Emit(w, 0x6ffdc5, 3);
        else Emit(w, 0x6f0f66, 3);
        One(w, VectorRegister(dest, index + 3));
    }

    // A zero opcode requests PMULUDQ, the widening low-dword product.
    auto IntegerBinary(Workspace& w, Id type, Id width, Id op, Id dest, Id right,
                       Id group = 0, bool masked = false) noexcept -> void
    {
        bool wide = w.Shapes[type].Size == 8;
        bool memory = right >= 8;
        if (width == 512)
        {
            Id map = op == '*' ? 0xf262 : 0xf162;
            Emit(w, memory ? map - 0x2000 : map, 2);
            One(w, static_cast<Byte>((wide ? 0xfd : 0x7d) - dest * 8));
            One(w, masked ? 0x49 : 0x48);
        }
        else if (width == 256)
        {
            if (memory || op == '*')
            {
                Id map = op == '*' ? 0xe2c4 : 0xe1c4;
                Emit(w, memory ? map - 0x2000 : map, 2);
                One(w, static_cast<Byte>(0x7d - dest * 8));
            }
            else
            {
                One(w, 0xc5);
                One(w, static_cast<Byte>(0xfd - dest * 8));
            }
        }
        else
        {
            Emit(w, 0x0f66, 2);
            if (op == '*') One(w, 0x38);
        }
        if (op == '+') One(w, wide ? 0xd4 : 0xfe);
        else if (op == '-') One(w, wide ? 0xfb : 0xfa);
        else One(w, op == '*' ? 0x40 : op == '&' ? 0xdb : op == '|' ? 0xeb : op == '^' ? 0xef : 0xf4);
        if (memory) ArrayAddress(w, type, width, dest, right, group);
        else One(w, VectorRegister(dest, right));
    }

    auto ShuffleWords(Workspace& w, Id width, Id dest, Id source, Byte lanes) noexcept -> void
    {
        if (width == 512) Emit(w, 0x70487df162ull, 5);
        else if (width == 256) Emit(w, 0x70fdc5, 3);
        else Emit(w, 0x700f66, 3);
        One(w, VectorRegister(dest, source));
        One(w, lanes);
    }

    // SSE2 provides only the even dword products. Multiply the odd
    // elements separately, select the low halves and interleave them.
    auto DwordProduct(Workspace& w) noexcept -> void
    {
        ShuffleWords(w, 128, 2, 0, 0xf5);
        IntegerBinary(w, UInt, 128, 0, 0, 1);
        ShuffleWords(w, 128, 1, 1, 0xf5);
        IntegerBinary(w, UInt, 128, 0, 2, 1);
        ShuffleWords(w, 128, 0, 0, 0x88);
        ShuffleWords(w, 128, 2, 2, 0x88);
        Emit(w, 0xc2620f66, 4); // punpckldq xmm0,xmm2
    }

    // Without VPMULLQ compute the low 64 bits as lo*lo plus the two
    // cross products shifted by 32. An array operand has no broadcast,
    // so its register can hold the fourth temporary even on Win64.
    auto QwordProduct(Workspace& w, const ArrayLoop& plan, Id width) noexcept -> void
    {
        Id scratch = plan.Inputs[0].Array ? 3 : plan.Inputs[1].Array ? 4 : 5;
        ShuffleWords(w, width, 2, 0, 0xf5);
        ShuffleWords(w, width, scratch, 1, 0xf5);
        IntegerBinary(w, ULong, width, 0, 2, 1);
        IntegerBinary(w, ULong, width, 0, scratch, 0);
        IntegerBinary(w, ULong, width, 0, 0, 1);
        IntegerBinary(w, ULong, width, '+', 2, scratch);
        if (width == 512) Emit(w, 0x20f27348edf162ull, 7);
        else if (width == 256) Emit(w, 0x20f273edc5ull, 5);
        else Emit(w, 0x20f2730f66ull, 5);
        IntegerBinary(w, ULong, width, '+', 0, 2);
    }

    auto IntegerCombine(Workspace& w, const ArrayLoop& plan, Id width, Id group, bool masked,
                        Id index, Id op) noexcept -> void
    {
        bool wide = w.Shapes[plan.TypeId].Size == 8;
        bool split = wide ? (width < 512 || !(w.Features & CpuAvx512Dq)) : !(w.Features & CpuSse41);
        if (op == '*' && split)
        {
            IntegerLoad(w, plan, width, group, masked, 1, index);
            if (wide) QwordProduct(w, plan, width);
            else DwordProduct(w);
            return;
        }
        Id right = index + 3;
        if (plan.Inputs[index].Array)
        {
            right = InputRegister(index);
            if (width == 128)
            {
                // Legacy packed arithmetic can fault on an unaligned operand.
                IntegerLoad(w, plan, width, group, masked, 1, index);
                right = 1;
            }
        }
        IntegerBinary(w, plan.TypeId, width, op, 0, right, group, masked);
    }

    auto IntegerGroup(Workspace& w, const ArrayLoop& plan, Id width, Id group, bool masked) noexcept -> void
    {
        if (!width)
        {
            IntegerScalar(w, plan);
            return;
        }
        Id first = plan.Count == 3 && !plan.ProductFirst ? 1 : 0;
        IntegerLoad(w, plan, width, group, masked, 0, first);
        IntegerCombine(w, plan, width, group, masked, first + 1, plan.Count == 3 ? '*' : plan.Op);
        Id dest = 0;
        if (plan.Count == 3)
        {
            if (first && plan.Op == '-')
            {
                IntegerLoad(w, plan, width, group, masked, 1, 0);
                IntegerBinary(w, plan.TypeId, width, '-', 1, 0);
                dest = 1;
            }
            else IntegerCombine(w, plan, width, group, masked, first ? 0 : 2, plan.Op);
        }
        IntegerMemory(w, plan.TypeId, width, dest, 0, group, true, masked);
    }
}
