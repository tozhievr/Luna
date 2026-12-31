/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Exceptions;

export namespace luna::native
{
    constexpr Id VectorLocation = 256;

    struct CallLayout
    {
        Id Location[ArgumentLimit];
        Id Slot[ArgumentLimit];
        Id Registers;
    };

    // The SysV integer and SSE banks overflow independently. Windows uses
    // four positional slots, each of which may select a GPR or an XMM.
    // The same classification drives both the caller and the callee.
    auto Classify(Workspace& w, const Function& fn, Id hidden, CallLayout& layout) noexcept -> void
    {
        Id integers = 0;
        Id vectors = 0;
        Id stacked = 0;
        bool ms = fn.Flags & MsAbi;
        layout.Registers = 0;
        for (Id i = 0; i < fn.Count + hidden; ++i)
        {
            bool scalar = i >= hidden && Floating(w.Arguments[fn.First + i - hidden].TypeId);
            if (ms && i < 4) layout.Location[i] = scalar ? VectorLocation + i : i;
            else if (!ms && scalar && vectors < 8) layout.Location[i] = VectorLocation + vectors++;
            else if (!ms && !scalar && integers < 6) layout.Location[i] = integers++;
            else
            {
                layout.Location[i] = (ms ? 4 : 6) + stacked++;
                continue;
            }
            ++layout.Registers;
        }
        // Evaluate in source order. Register values are placed below stack
        // arguments and popped just before the call, preserving stack order.
        Id next = 0;
        Id rest = layout.Registers;
        for (Id i = 0; i < fn.Count + hidden; ++i)
        {
            Id loc = layout.Location[i];
            if (loc >= VectorLocation || loc < (ms ? 4 : 6)) layout.Slot[i] = next++;
            else layout.Slot[i] = rest++;
        }
    }

    auto LoadRegisters(Workspace& w, const CallLayout& layout, Id count, bool ms) noexcept -> void
    {
        for (Id i = 0; i < count; ++i)
        {
            Id loc = layout.Location[i];
            if (loc >= VectorLocation)
            {
                Emit(w, 0x7e0ff3, 3);
                One(w, static_cast<Byte>(4 + (loc - VectorLocation) * 8));
                One(w, 0x24);
                AdjustStack(w, 1, false);
            }
            else if (ms)
            {
                if (loc < 4) Pop(w, loc < 2 ? loc + 1 : loc + 6);
            }
            else if (loc < 6)
            {
                if (loc < 2) Pop(w, 7 - loc);
                else if (loc < 4) Pop(w, 4 - loc);
                else Pop(w, loc + 4);
            }
        }
        if (ms) AdjustStack(w, 4, true);
    }
}
