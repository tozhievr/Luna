/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Operands;

export namespace luna::native
{
    // Produce one bit per byte. Search sets bits at matches and
    // comparison sets them at differences, both in address order.
    auto ByteMask(Workspace& w, bool compare, Id width, bool tail) noexcept -> void
    {
        if (width == 64)
        {
            if (tail)
            {
                // K2 enables exactly the low RCX bytes, including a
                // possible final page fragment. Mask both memory accesses.
                Emit(w, 0xffffffffc2c748ull, 7); // mov rdx,-1
                Emit(w, 0xe2d348, 3);
                Emit(w, 0xd2f748, 3);
                Emit(w, 0xd292fbe1c4ull, 5);
            }
            Emit(w, tail ? 0x0e6fca7ff162ull : 0x0e6f487ff162ull, 6);
            if (compare) Emit(w, tail ? 0x040f3f4a75f362ull : 0x040f3f4875f362ull, 7);
            else Emit(w, tail ? 0xc8744a75f162ull : 0xc8744875f162ull, 6);
            Emit(w, 0xd193fbe1c4ull, 5); // kmovq rdx,k1
        }
        else if (width == 32)
        {
            Emit(w, 0x0e6ffec5, 4);
            Emit(w, compare ? 0x0f74f5c5 : 0xc874f5c5, 4);
            Emit(w, 0xd1d7fdc5, 4);
            if (compare) Emit(w, 0xd2f7, 2);
        }
        else
        {
            Emit(w, 0x0e6f0ff3, 4);
            if (compare) Emit(w, 0x076f0ff3, 4);
            Emit(w, 0xc8740f66, 4);
            Emit(w, 0xd1d70f66, 4);
            if (compare) Emit(w, 0x0000fffff281ull, 6);
        }
        Emit(w, 0xd28548, 3); // test rdx,rdx
    }

    auto AdvanceBytes(Workspace& w, bool compare, Id width) noexcept -> void
    {
        Emit(w, 0xc68348, 3);
        One(w, static_cast<Byte>(width));
        if (compare)
        {
            Emit(w, 0xc78348, 3);
            One(w, static_cast<Byte>(width));
        }
        Emit(w, 0xe98348, 3);
        One(w, static_cast<Byte>(width));
    }

    // RSI points to the first input, RDI to the second for memcmp.
    // For memchr, AL is the needle. RCX counts bytes still readable.
    auto ByteSearch(Workspace& w, bool compare) noexcept -> void
    {
        Id width = VectorWidth(w, false) / 8;
        if (width == 64 && !(w.Features & CpuAvx512Bw)) width = 32;
        Id end = LabelId(w);
        Id miss = LabelId(w);
        Id match = LabelId(w);
        Id remainder = LabelId(w);
        Emit(w, 0xc98548, 3);
        Emit(w, 0x840f, 2);
        Relative(w, miss);
        if (width)
        {
            if (!compare) BroadcastByte(w, width, false);
            Id loop = LabelId(w);
            Id first = LabelId(w);
            Here(w, loop);
            Emit(w, 0xf98348, 3);
            One(w, static_cast<Byte>(width));
            Emit(w, 0x820f, 2); // jb remainder
            Relative(w, remainder);
            ByteMask(w, compare, width, false);
            Emit(w, 0x850f, 2);
            Relative(w, first);
            AdvanceBytes(w, compare, width);
            Jump(w, loop);
            Here(w, first);
            if (width > 16) Emit(w, 0x77f8c5, 3);
            if (w.Features & CpuBmi) One(w, 0xf3); // tzcnt, or bsf on a nonzero mask
            Emit(w, 0xd2bc0f48, 4);
            Emit(w, 0xd60148, 3);
            if (compare) Emit(w, 0xd70148, 3);
            Jump(w, match);
            Here(w, remainder);
            if (width == 64)
            {
                ByteMask(w, compare, width, true);
                Emit(w, 0x850f, 2);
                Relative(w, first);
            }
            if (width > 16) Emit(w, 0x77f8c5, 3);
        }
        if (width != 64)
        {
            Emit(w, 0xc98548, 3);
            Emit(w, 0x840f, 2);
            Relative(w, miss);
            Id loop = LabelId(w);
            Here(w, loop);
            if (compare) Emit(w, 0x073a068a, 4);
            else Emit(w, 0x0638, 2);
            Emit(w, compare ? 0x850f : 0x840f, 2);
            Relative(w, match);
            AdvanceBytes(w, compare, 1);
            Emit(w, 0x850f, 2);
            Relative(w, loop);
        }
        Here(w, miss);
        Emit(w, 0xc031, 2);
        Jump(w, end);
        Here(w, match);
        if (compare)
        {
            Emit(w, 0x073a068a, 4); // mov al,[rsi] / cmp al,[rdi]
            Emit(w, 0xc01948, 3); // sbb rax,rax
            Emit(w, 0x01c88348, 4); // or rax,1
        }
        else Emit(w, 0xf08948, 3);
        Here(w, end);
    }
}
