/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Initializers;

export namespace luna::native
{
    // Bias unsigned 64-bit values by the sign bit so PCMPGTQ orders them
    // correctly. AVX-512F has a native unsigned maximum for each lane.
    auto MaximumPair(Workspace& w) noexcept -> void
    {
        Emit(w, 0xc26f0f66, 4); // movdqa xmm0,xmm2
        Emit(w, 0xc137380f66ull, 5); // pcmpgtq xmm0,xmm1
        Emit(w, 0xca10380f66ull, 5); // pblendvb xmm1,xmm2,xmm0
    }

    auto PackedMaximum(Workspace& w) noexcept -> void
    {
        bool wide = w.VectorBits == 512;
        Id size = wide ? 8 : w.VectorBits ? 4 : 2;
        Id groups = w.Optimization >= 3 ? 4 : 2;
        Emit(w, 0xf28948, 3); // mov rdx,rsi
        Emit(w, 0xe28348, 3);
        One(w, static_cast<Byte>(0u - size * groups));
        Emit(w, 0x840f, 2);
        Id skip = w.CodeSize;
        Emit(w, 0, 4);
        if (w.VectorBits)
        {
            Emit(w, 0xed76d5c5, 4);
            Emit(w, 0x3ff573d5c5ull, 5); // vpsllq ymm5,ymm5,63
            if (wide)
            {
                Emit(w, 0xc9ef4875f162ull, 6);
                Emit(w, 0xd2ef486df162ull, 6);
            }
            else
            {
                Emit(w, 0xcd6ffdc5, 4);
                Emit(w, 0xd56ffdc5, 4);
            }
        }
        else
        {
            Emit(w, 0xed760f66, 4);
            Emit(w, 0x3ff5730f66ull, 5);
            Emit(w, 0xcd6f0f66, 4);
            Emit(w, 0xd56f0f66, 4);
        }

        Id loop = w.CodeSize;
        for (Id i = 0; i < groups; ++i)
        {
            if (wide)
            {
                Emit(w, (i & 1) ? 0xcf543f48edf262ull : 0xcf4c3f48f5f262ull, 7); // vpmaxuq
                One(w, static_cast<Byte>(i));
            }
            else if (w.VectorBits)
            {
                Emit(w, 0xcf5cefd5c5ull, 5); // vpxor ymm3,ymm5,[rdi+rcx*8+disp8]
                One(w, static_cast<Byte>(i * 32));
                Emit(w, (i & 1) ? 0xc23765e2c4ull : 0xc13765e2c4ull, 5);
                Emit(w, (i & 1) ? 0xd34c6de3c4ull : 0xcb4c75e3c4ull, 6);
            }
            else
            {
                Emit(w, 0xcf5cf00ff2ull, 5); // lddqu xmm3,[rdi+rcx*8+disp8]
                One(w, static_cast<Byte>(i * 16));
                Emit(w, 0xddef0f66, 4);
                Emit(w, 0xc36f0f66, 4);
                Emit(w, (i & 1) ? 0xc237380f66ull : 0xc137380f66ull, 5);
                Emit(w, (i & 1) ? 0xd310380f66ull : 0xcb10380f66ull, 5);
            }
        }
        Emit(w, 0xc18348, 3);
        One(w, static_cast<Byte>(size * groups));
        Emit(w, 0xd13948, 3);
        Emit(w, 0x850f, 2);
        Emit(w, loop - w.CodeSize - 4, 4);
        if (wide)
        {
            Emit(w, 0xca3f48f5f262ull, 6); // vpmaxuq zmm1,zmm1,zmm2
            Emit(w, 0x01ca3b48fdf362ull, 7);
            Emit(w, 0xcdeff5c5, 4);
            Emit(w, 0xd5efedc5, 4);
        }
        if (w.VectorBits)
        {
            Emit(w, 0xc1376de2c4ull, 5); // vpcmpgtq ymm0,ymm2,ymm1
            Emit(w, 0xca4c75e3c4ull, 6); // vpblendvb ymm1,ymm1,ymm2,ymm0
            Emit(w, 0x01ca397de3c4ull, 6);
            Emit(w, 0x77f8c5, 3);
        }
        MaximumPair(w);
        Emit(w, 0x4ed1700f66ull, 5);
        MaximumPair(w);
        Emit(w, 0xcdef0f66, 4);
        Emit(w, 0xc87e0f4866ull, 5);
        Little(w.Image + skip, w.CodeSize - skip - 4, 4);
    }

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
