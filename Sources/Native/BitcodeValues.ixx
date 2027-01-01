/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.BitcodeLink;

export namespace luna::native
{
    // Wire ordinals from Cg.IR.Op. Names are independent of the Native
    // expression opcodes. The decoder consumes only live instructions.
    constexpr Id IrIConst = 0;
    constexpr Id IrFConst = 1;
    constexpr Id IrParam = 2;
    constexpr Id IrSymAddr = 3;
    constexpr Id IrAlloca = 4;
    constexpr Id IrAdd = 5;
    constexpr Id IrSDiv = 8;
    constexpr Id IrSRem = 10;
    constexpr Id IrAShr = 17;
    constexpr Id IrFAdd = 18;
    constexpr Id IrFDiv = 21;
    constexpr Id IrFNeg = 22;
    constexpr Id IrICmp = 23;
    constexpr Id IrFCmp = 24;
    constexpr Id IrSelect = 25;
    constexpr Id IrZExt = 26;
    constexpr Id IrSExt = 27;
    constexpr Id IrSIToFP = 29;
    constexpr Id IrFPToSI = 31;
    constexpr Id IrBitcast = 35;
    constexpr Id IrLoad = 36;
    constexpr Id IrStore = 37;
    constexpr Id IrMemCpy = 38;
    constexpr Id IrMemSet = 39;
    constexpr Id IrFence = 43;
    constexpr Id IrCall = 48;
    constexpr Id IrPhi = 49;
    constexpr Id IrBr = 50;
    constexpr Id IrCondBr = 51;
    constexpr Id IrRet = 52;
    constexpr Id IrUnreachable = 53;

    struct MicroFrame
    {
        Id Parameters[ArgumentLimit];
        Id Base;
        Id Targets[TypeLimit];
        Id Blocks[TypeLimit];
    };

    MicroFrame micro;

    auto MicroLoad(Workspace& w, const MicroFunction& fn, Id value, bool sign = false) noexcept -> Id
    {
        Id tag = ValueTag(w, fn, value);
        if (!tag) return Fail(w, "missing LMIR value");
        Id type = MicroType(w, tag, sign);
        FrameAddress(w, micro.Base + 8 * value);
        Fetch(w, type);
        return type;
    }

    auto MicroSave(Workspace& w, const MicroFunction& fn, Id value) noexcept -> void
    {
        if (value >= fn.Values)
        {
            Fail(w, "missing LMIR destination");
            return;
        }
        Emit(w, 0x858948, 3); // mov [rbp-slot], rax
        Emit(w, 0u - micro.Base - 8 * value, 4);
    }

    auto MicroRealCompare(Workspace& w, Id condition, Id type) noexcept -> void
    {
        if (condition > 8)
        {
            Fail(w, "invalid LMIR floating-point predicate");
            return;
        }
        if (condition == 1 || condition >= 7)
        {
            Emit(w, 0xc06e0f4866ull, 5);
            Emit(w, 0xc96e0f4866ull, 5);
            if (type == Double) One(w, 0x66);
            Emit(w, 0xc12e0f, 3);
            Emit(w, condition == 1 ? 0xc0950f : condition == 7 ? 0xc09b0f : 0xc09a0f, 3);
            Emit(w, 0xc0b60f, 3);
            return;
        }
        constexpr Id ops[7] = { Equal, Different, Different, '<', AtMost, '>', AtLeast };
        RealOperation(w, ops[condition], type);
    }

    auto MicroBinary(Workspace& w, const MicroFunction& fn, Id op, Id condition, Id a, Id b) noexcept -> void
    {
        bool sign = op == IrSDiv || op == IrSRem || op == IrAShr ||
            (op == IrICmp && condition >= 2 && condition <= 5);
        Id type = MicroLoad(w, fn, a, sign);
        Push(w);
        MicroLoad(w, fn, b, sign);
        Emit(w, 0xc18948, 3);
        Pop(w, 0);
        if (op == IrICmp)
        {
            constexpr Id compares[10] = { Equal, Different, '<', AtMost, '>', AtLeast, '<', AtMost, '>', AtLeast };
            if (condition >= 10) Fail(w, "invalid LMIR integer predicate");
            else Compare(w, compares[condition], sign);
        }
        else if (op == IrFCmp) MicroRealCompare(w, condition, type);
        else if (op >= IrFAdd)
        {
            const char* operators = "+-*/";
            RealOperation(w, operators[op - IrFAdd], type);
        }
        else
        {
            constexpr Id ops[13] = { '+', '-', '*', '/', '/', '%', '%', '&', '|', '^',
                ShiftLeft, ShiftRight, ShiftRight };
            Calculate(w, ops[op - IrAdd], sign);
        }
    }

    auto MicroSelect(Workspace& w, const MicroFunction& fn, Id a, Id b, Id c) noexcept -> void
    {
        Id other = LabelId(w);
        Id end = LabelId(w);
        MicroLoad(w, fn, a);
        Branch(w, other, false);
        MicroLoad(w, fn, b);
        Jump(w, end);
        Here(w, other);
        MicroLoad(w, fn, c);
        Here(w, end);
    }

    auto MicroAddress(Workspace& w, const MicroFunction& fn, Id value, Word offset) noexcept -> void
    {
        MicroLoad(w, fn, value);
        if (offset)
        {
            Emit(w, 0xb948, 2);
            Emit(w, offset, 8);
            Calculate(w, '+', false);
        }
    }

    auto MicroMemory(Workspace& w, const MicroFunction& fn, Id op, Id type, Id a, Id b, Word imm) noexcept -> void
    {
        if (op == IrLoad || op == IrStore)
        {
            MicroAddress(w, fn, a, imm);
            if (op == IrLoad) Fetch(w, type);
            else
            {
                Push(w);
                MicroLoad(w, fn, b);
                Pop(w, 7);
                Store(w, type);
            }
        }
        else
        {
            MicroLoad(w, fn, a);
            Push(w);
            MicroLoad(w, fn, b);
            Pop(w, 7);
            Emit(w, 0xb948, 2);
            Emit(w, imm, 8);
            if (op == IrMemCpy) Emit(w, 0xa4f3c68948ull, 5); // mov rsi,rax / rep movsb
            else Emit(w, 0xaaf3, 2);
        }
    }
}
