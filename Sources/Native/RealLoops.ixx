/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.FoldCode;

export namespace luna::native
{
    struct RealInput
    {
        Id Slot;
        bool Array;
        Word Bits;
    };

    struct RealLoop
    {
        Id TypeId;
        Id Output;
        Id Op;
        Id Count;
        Id Used;
        bool ProductFirst;
        bool Fused;
        RealInput Inputs[3];
    };

    auto InputRegister(Id index) noexcept -> Id
    {
        return index == 0 ? 8 : index == 1 ? 9 : 11;
    }

    auto VectorRegister(Id reg, Id source) noexcept -> Byte
    {
        return static_cast<Byte>(0xc0 | (reg << 3) | source);
    }

    // RCX is the element index, RDX the exclusive bound and RAX the
    // destination. Input pointers occupy R8, R9 and R11. Use only XMM0..5
    // so the same loop is valid for the System V and Windows x64 ABIs.
    auto RealMemory(Workspace& w, Id type, Id width, Id reg, Id base, Id group, bool store) noexcept -> void
    {
        if (width == 512) Emit(w, store ? 0x487cf162 : 0x487cd162, 4);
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
        One(w, static_cast<Byte>(0x44 | (reg << 3)));
        One(w, static_cast<Byte>((type == Double ? 0xc8 : 0x88) | (base & 7)));
        One(w, static_cast<Byte>(width == 512 ? group : group * (width / 8)));
    }

    auto RealInvariant(Workspace& w, const RealInput& input, Id type, Id width, Id reg) noexcept -> void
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

    auto RealBinary(Workspace& w, Id type, Id width, Id op, Id dest, Id left, Id right) noexcept -> void
    {
        bool single = type == Float;
        if (width == 512)
        {
            Emit(w, 0xf162, 2);
            One(w, static_cast<Byte>((single ? 0x7c : 0xfd) - left * 8));
            One(w, 0x48);
        }
        else if (width == 256)
        {
            One(w, 0xc5);
            One(w, static_cast<Byte>((single ? 0xfc : 0xfd) - left * 8));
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
            One(w, 0x0f);
        }
        One(w, op == '+' ? 0x58 : op == '-' ? 0x5c : op == '*' ? 0x59 : 0x5e);
        One(w, VectorRegister(dest, right));
    }

    auto RealMultiplyAdd(Workspace& w, const RealLoop& plan, Id width, Id dest, Id second, Id third) noexcept -> void
    {
        Emit(w, width == 512 ? 0xf262 : 0xe2c4, 2);
        Id prefix = plan.TypeId == Float ? 0x79 : 0xf9;
        One(w, static_cast<Byte>(prefix + (width >= 256 ? 4 : 0) - second * 8));
        if (width == 512) One(w, 0x48);
        Id code = plan.ProductFirst ? (plan.Op == '-' ? 0xaa : 0xa8) : (plan.Op == '-' ? 0xbc : 0xb8);
        One(w, static_cast<Byte>(width ? code : code + 1));
        One(w, VectorRegister(dest, third));
    }

    auto MapGroup(Workspace& w, const RealLoop& plan, Id width, Id group) noexcept -> void
    {
        for (Id i = 0; i < plan.Count; ++i)
            if (plan.Inputs[i].Array)
                RealMemory(w, plan.TypeId, width, i, InputRegister(i), group, false);
        Id a = plan.Inputs[0].Array ? 0 : 3;
        Id b = plan.Inputs[1].Array ? 1 : 4;
        Id c = plan.Inputs[2].Array ? 2 : 5;
        if (plan.Count == 2) RealBinary(w, plan.TypeId, width, plan.Op, 0, a, b);
        else if (plan.Fused)
        {
            if (a)
            {
                if (width == 512) Emit(w, 0xc328487cf162ull, 6);
                else if (width == 256) Emit(w, 0xc328fcc5, 4);
                else Emit(w, 0xc3280f, 3); // movaps xmm0,xmm3
            }
            RealMultiplyAdd(w, plan, width, 0, b, c);
        }
        else if (plan.ProductFirst)
        {
            RealBinary(w, plan.TypeId, width, '*', 0, a, b);
            RealBinary(w, plan.TypeId, width, plan.Op, 0, 0, c);
        }
        else
        {
            RealBinary(w, plan.TypeId, width, '*', 1, b, c);
            RealBinary(w, plan.TypeId, width, plan.Op, 0, a, 1);
        }
        RealMemory(w, plan.TypeId, width, 0, 0, group, true);
    }

    // A forward traversal can reuse the input buffer or overwrite elements
    // already read. Only a destination starting inside the unread suffix
    // requires the original scalar load/store order.
    auto CheckOverlap(Workspace& w, Id reg, Id type, Id scalar) noexcept -> void
    {
        Emit(w, 0xc28949, 3); // mov r10,rax
        Emit(w, 0x294d, 2);
        One(w, VectorRegister(reg & 7, 2)); // sub r10,source
        Id safe = LabelId(w);
        Emit(w, 0x860f, 2); // jbe safe
        Relative(w, safe);
        Emit(w, 0xeac149, 3);
        One(w, type == Double ? 3 : 2);
        Emit(w, 0xd23949, 3); // cmp r10,rdx
        Emit(w, 0x820f, 2);
        Relative(w, scalar);
        Here(w, safe);
    }

    auto EmitRealMap(Workspace& w, const RealLoop& plan, Id done) noexcept -> void
    {
        Id width = w.NoVectorize ? 0 : w.RealBits;
        FoldSlot(w, 0, plan.Output);
        for (Id i = 0; i < plan.Count; ++i)
        {
            const auto& input = plan.Inputs[i];
            if (input.Array) FoldSlot(w, InputRegister(i), input.Slot);
            else RealInvariant(w, input, plan.TypeId, width, i + 3);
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
            Id lanes = groups * width / (plan.TypeId == Float ? 32 : 64);
            Emit(w, 0xd28949, 3);
            Emit(w, 0xe28349, 3);
            One(w, static_cast<Byte>(0u - lanes));
            Emit(w, 0x840f, 2);
            Relative(w, scalar);
            Id loop = LabelId(w);
            Here(w, loop);
            for (Id group = 0; group < groups; ++group) MapGroup(w, plan, width, group);
            NextPackedGroup(w, lanes, loop);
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
