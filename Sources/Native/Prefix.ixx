/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.IntegerLoops;

export namespace luna::native
{
    // Inclusive sum modulo 2^32. XMM4 carries the preceding prefix
    // into every lane. Only the last addition and the broadcast depend
    // on the previous block. Preserve XMM6..15 for the Windows ABI.
    auto PrefixCarry(Workspace& w, Id width) noexcept -> void
    {
        if (width == 512)
        {
            Emit(w, 0xe07c487df262ull, 6); // vpbroadcastd zmm4,eax
            Emit(w, 0xffed254855f362ull, 7); // vpternlogd zmm5,zmm5,zmm5,255
            Emit(w, 0xdbefe1c5, 4); // vpxor xmm3,xmm3,xmm3
        }
        else if (width == 256)
        {
            Emit(w, 0xe06ef9c5, 4);
            Emit(w, 0xe4587de2c4ull, 5); // vpbroadcastd ymm4,xmm4
            Emit(w, 0xed76d5c5, 4); // vpcmpeqd ymm5,ymm5,ymm5
        }
        else
        {
            Emit(w, 0xe06e0f66, 4);
            ShuffleWords(w, 128, 4, 4, 0);
        }
    }

    auto PrefixGroup(Workspace& w, Id width, bool masked = false) noexcept -> void
    {
        IntegerMemory(w, UInt, width, 0, 8, 0, false, masked);
        // After each addition a lane contains the sum of the last
        // 2*step values up to that lane, padded with zero on the left.
        for (Id step = 1; step < width / 32; step *= 2)
        {
            if (width == 512)
            {
                Emit(w, 0xcb03487df362ull, 6); // valignd zmm1,zmm0,zmm3,16-step
                One(w, static_cast<Byte>(16 - step));
            }
            else if (step == 4)
            {
                Emit(w, 0x08c8467de3c4ull, 6); // vperm2i128 ymm1,ymm0,ymm0,8
                ShuffleWords(w, 256, 1, 1, 0xff);
            }
            else
            {
                if (width == 256) Emit(w, 0xf873f5c5, 4); // vpslldq ymm1,ymm0,4*step
                else
                {
                    Emit(w, 0xc86f0f66, 4); // movdqa xmm1,xmm0
                    Emit(w, 0xf9730f66, 4); // pslldq xmm1,4*step
                }
                One(w, static_cast<Byte>(4 * step));
            }
            IntegerBinary(w, UInt, width, '+', 0, 1);
        }
        IntegerBinary(w, UInt, width, '+', 0, 4);
        IntegerMemory(w, UInt, width, 0, 9, 0, true, masked);
        if (width == 512) Emit(w, 0xe0364855f262ull, 6); // vpermd zmm4,zmm5,zmm0
        else if (width == 256) Emit(w, 0xe03655e2c4ull, 5);
        else ShuffleWords(w, width, 4, 0, 0xff);
    }

    auto EmitPrefix(Workspace& w, const ArrayFold& fold) noexcept -> void
    {
        Id width = w.VectorBits ? w.VectorBits : 128;
        Id ordered = LabelId(w);
        Id done = LabelId(w);
        Id remainder = width == 512 ? LabelId(w) : ordered;
        if (width == 512)
        {
            Emit(w, 0x08fa8348, 4); // cmp rdx,8
            Emit(w, 0x820f, 2);
            Relative(w, ordered);
        }
        if (fold.First != fold.Output) CheckOverlap(w, 8, UInt, ordered, 9);
        if (width == 512) PrefixCarry(w, width);
        BlockEnd(w, width / 32, remainder, true);
        if (width != 512) PrefixCarry(w, width);
        Id loop = LabelId(w);
        Here(w, loop);
        PrefixGroup(w, width);
        NextPackedGroup(w, width / 32, loop);
        if (width == 512)
        {
            // Inactive input lanes contribute zero. After the scan even
            // the last lane holds the correct total for the return value.
            Here(w, remainder);
            Id finish = LabelId(w);
            Emit(w, 0xd13948, 3);
            Emit(w, 0x840f, 2);
            Relative(w, finish);
            TailMask(w, 16, 1);
            PrefixGroup(w, width, true);
            Here(w, finish);
        }
        if (width > 128)
        {
            Emit(w, 0xe07ef9c5, 4); // vmovd eax,xmm4
            Emit(w, 0x77f8c5, 3);
        }
        else Emit(w, 0xe07e0f66, 4);
        if (width == 512) One(w, 0xe9);
        else
        {
            Emit(w, 0xd13948, 3);
            Emit(w, 0x840f, 2);
        }
        Relative(w, done);
        Here(w, ordered);
        ScalarFold(w, fold);
        Here(w, done);
    }
}
