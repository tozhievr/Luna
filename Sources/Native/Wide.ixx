/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Initializers;

export namespace luna::native
{
    // All operands are in the low eight registers. EVEX uses a compressed
    // displacement in units of the full vector, VEX uses byte offsets.
    auto WideSum(Workspace& w, bool odd) noexcept -> void
    {
        bool wide = w.VectorBits == 512;
        Emit(w, 0xf28948, 3); // mov rdx,rsi
        Emit(w, wide ? 0xe0e28348 : 0xf0e28348, 4);
        Emit(w, 0x840f, 2);
        Id skip = w.CodeSize;
        Emit(w, 0, 4);
        for (Id i = 0; i < 4; ++i)
        {
            // VEX writes clear the upper half of the corresponding ZMM.
            Emit(w, 0xc0effdc5 + (i * 9 << 24) - (i << 11), 4);
        }
        if (odd && wide)
        {
            Emit(w, 0xfff625484df362ull, 7); // vpternlogd zmm6,zmm6,zmm6,255
            Emit(w, 0x3fd67348cdf162ull, 7); // vpsrlq zmm6,zmm6,63
        }
        if (odd && !wide) Emit(w, 0xf6efcdc5, 4);
        Id loop = w.CodeSize;
        for (Id i = 0; i < 4; ++i)
        {
            Id source = 0xfd - 8 * i;
            if (odd)
            {
                if (wide) Emit(w, 0xcf646f48fef162ull, 7);
                else Emit(w, 0xcf646ffec5ull, 5);
                One(w, static_cast<Byte>(wide ? i : 32 * i));
                if (wide)
                {
                    Emit(w, 0xce2748ddf262ull, 6); // vptestmq k1,zmm4,zmm6
                }
                else
                {
                    Emit(w, 0x3ff473d5c5ull, 5);
                    Emit(w, 0xed374de2c4ull, 5); // vpcmpgtq ymm5,ymm6,ymm5
                    Emit(w, 0xe5dbddc5, 4);
                }
            }
            if (wide) Emit(w, (odd ? 0x49fdf162 : 0x48fdf162) - (i << 19), 4);
            else Emit(w, 0xc5 + (source << 8), 2);
            One(w, 0xd4); // vpaddq
            One(w, static_cast<Byte>((odd ? 0xc4 : 0x44) + 8 * i));
            if (!odd)
            {
                One(w, 0xcf);
                One(w, static_cast<Byte>(wide ? i : 32 * i));
            }
        }
        Emit(w, wide ? 0x20c18348 : 0x10c18348, 4);
        Emit(w, 0xd13948, 3);
        Emit(w, 0x850f, 2);
        Emit(w, loop - w.CodeSize - 4, 4);
        if (wide)
        {
            Emit(w, 0xc2d448fdf162ull, 6);
            Emit(w, 0xcbd448f5f162ull, 6);
            Emit(w, 0xc1d448fdf162ull, 6);
            Emit(w, 0x01c13b48fdf362ull, 7); // vextracti64x4 ymm1,zmm0,1
        }
        else
        {
            Emit(w, 0xc2d4fdc5, 4);
            Emit(w, 0xcbd4f5c5, 4);
        }
        Emit(w, 0xc1d4fdc5, 4);
        Emit(w, 0x01c1397de3c4ull, 6);
        Emit(w, 0xc1d4f9c5, 4);
        Emit(w, 0x4ec870f9c5ull, 5);
        Emit(w, 0xc1d4f9c5, 4);
        Emit(w, 0xc07ef9e1c4ull, 5);
        Emit(w, 0x77f8c5, 3);
        Little(w.Image + skip, w.CodeSize - skip - 4, 4);
    }
}
