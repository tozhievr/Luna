/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Coroutines;

export namespace luna::native
{
    struct ArrayFold
    {
        Id Bound;
        Id CounterType;
        Id Sum;
        Id First;
        Id Second;
        Id Output;
        Id Mask;
        bool AcceptZero;
        Id Used;
    };

    auto FoldSlot(Workspace& w, Id reg, Id slot, bool wide = true) noexcept -> void
    {
        if (wide) One(w, reg >= 8 ? 0x4c : 0x48);
        else if (reg >= 8) One(w, 0x44);
        One(w, 0x8b);
        One(w, static_cast<Byte>((slot <= 128 ? 0x45 : 0x85) | ((reg & 7u) << 3)));
        Emit(w, 0u - slot, slot <= 128 ? 1 : 4);
    }

    // EAX holds the live sum. RCX is the first unread element and RDX the
    // exclusive bound. The scalar path also handles unaligned vector tails.
    auto ScalarFold(Workspace& w, const ArrayFold& fold) noexcept -> void
    {
        Id start = w.CodeSize;
        if (!fold.Second && !fold.Mask)
            Emit(w, 0x88040341, 4); // add eax,[r8+rcx*4]
        else
        {
            Emit(w, 0x88148b45, 4); // mov r10d,[r8+rcx*4]
            if (fold.Mask)
            {
                Emit(w, 0xd38945, 3); // mov r11d,r10d
                Emit(w, 0xe38141, 3); // and r11d,mask
                Emit(w, fold.Mask, 4);
                if (fold.Mask == 1)
                    Emit(w, fold.AcceptZero ? 0xcbff41 : 0xdbf741, 3);
                else
                {
                    Emit(w, 0x01fb8341, 4); // cmp r11d,1
                    Emit(w, 0xdb1945, 3); // sbb r11d,r11d
                    if (!fold.AcceptZero) Emit(w, 0xd3f741, 3);
                }
            }
            if (fold.Second == fold.First) Emit(w, 0xd2af0f45, 4); // imul r10d,r10d
            else if (fold.Second) Emit(w, 0x8914af0f45ull, 5); // imul r10d,[r9+rcx*4]
            if (fold.Mask) Emit(w, 0xda2145, 3); // and r10d,r11d
            Emit(w, 0xd00144, 3); // add eax,r10d
        }
        if (fold.Output) Emit(w, 0x89048941, 4); // mov [r9+rcx*4],eax
        Emit(w, 0xc1ff48, 3); // inc rcx
        Emit(w, 0xd13948, 3); // cmp rcx,rdx
        One(w, 0x72);
        One(w, static_cast<Byte>(start - w.CodeSize - 1));
    }

    auto NextPackedGroup(Workspace& w, Id lanes, Id loop) noexcept -> void
    {
        Emit(w, 0xc18348, 3); // add rcx,lanes
        One(w, static_cast<Byte>(lanes));
        Emit(w, 0xd1394c, 3); // cmp rcx,r10
        Emit(w, 0x820f, 2);
        Relative(w, loop);
    }

    // Save the lane count in a mask and restore the index of the
    // first remaining element. The count is strictly less than 32.
    auto TailMask(Workspace& w, Id lanes, Id reg) noexcept -> void
    {
        Emit(w, 0xd18948, 3); // mov rcx,rdx
        Emit(w, 0xe183, 2);
        One(w, static_cast<Byte>(lanes - 1));
        Emit(w, 0x00000001ba41ull, 6);
        Emit(w, 0xe2d341, 3); // shl r10d,cl
        Emit(w, 0xcaff41, 3); // dec r10d
        Emit(w, 0x9278c1c4, 4); // kmovw kN,r10d
        One(w, static_cast<Byte>(0xc2 | (reg << 3)));
        Emit(w, 0xd18948, 3);
        Emit(w, 0xe18348, 3);
        One(w, static_cast<Byte>(0u - lanes));
    }

    auto BlockEnd(Workspace& w, Id lanes, Id done, bool first) noexcept -> void
    {
        Emit(w, 0xd28949, 3); // mov r10,rdx
        Emit(w, 0xe28349, 3); // and r10,-lanes
        One(w, static_cast<Byte>(0u - lanes));
        if (!first) Emit(w, 0xd1394c, 3); // cmp rcx,r10
        Emit(w, first ? 0x840f : 0x830f, 2);
        Relative(w, done);
    }

    auto HorizontalFold(Workspace& w, bool pairs) noexcept -> void
    {
        Emit(w, 0xc1fe0f66, 4); // paddd xmm0,xmm1
        Emit(w, 0xeec8700f66ull, 5); // pshufd xmm1,xmm0,238
        Emit(w, 0xc1fe0f66, 4);
        if (!pairs)
        {
            Emit(w, 0x55c8700f66ull, 5);
            Emit(w, 0xc1fe0f66, 4);
        }
        Emit(w, 0xc37e0f4166ull, 5); // movd r11d,xmm0
        Emit(w, 0xd80144, 3); // add eax,r11d
    }

    // PMULUDQ forms two 64-bit products from the even lanes. Shuffle the
    // odd lanes into a second pair, then accumulate the low halves with
    // PADDD. The high halves are ignored, so they cannot carry into a sum.
    auto PackedTerm(Workspace& w, const ArrayFold& fold, Id i) noexcept -> void
    {
        bool pair = fold.Second && fold.Second != fold.First;
        bool unaligned = (w.Features & CpuSse3) != 0;
        bool multiply = (w.Features & CpuSse41) != 0;
        // LDDQU is available for unaligned loads starting with SSE3.
        Emit(w, unaligned ? 0x8854f00f41f2ull : 0x88546f0f41f3ull, 6);
        One(w, static_cast<Byte>(4 * i));
        if (fold.Mask)
        {
            Emit(w, 0xda6f0f66, 4); // movdqa xmm3,xmm2
            Emit(w, 0xdddb0f66, 4); // pand xmm3,xmm5
            Emit(w, 0xdc760f66, 4); // pcmpeqd xmm3,xmm4
            if (fold.AcceptZero) Emit(w, 0xd3db0f66, 4); // pand xmm2,xmm3
            else
            {
                Emit(w, 0xdadf0f66, 4); // pandn xmm3,xmm2
                Emit(w, 0xd36f0f66, 4); // movdqa xmm2,xmm3
            }
        }
        if (pair)
        {
            Emit(w, unaligned ? 0x895cf00f41f2ull : 0x895c6f0f41f3ull, 6);
            One(w, static_cast<Byte>(4 * i));
        }
        if (fold.Second && multiply)
        {
            // PMULLD keeps precisely the low 32 bits of all four lanes.
            Emit(w, pair ? 0xd340380f66ull : 0xd240380f66ull, 5);
            Emit(w, (i & 4) ? 0xcafe0f66 : 0xc2fe0f66, 4);
        }
        else if (pair)
        {
            Emit(w, 0xf5e2700f66ull, 5); // pshufd xmm4,xmm2,245
            Emit(w, 0xf5eb700f66ull, 5); // pshufd xmm5,xmm3,245
            Emit(w, 0xd3f40f66, 4); // pmuludq xmm2,xmm3
            Emit(w, 0xe5f40f66, 4); // pmuludq xmm4,xmm5
            Emit(w, 0xc2fe0f66, 4);
            Emit(w, 0xccfe0f66, 4);
        }
        else if (fold.Second)
        {
            Emit(w, 0xf5da700f66ull, 5); // pshufd xmm3,xmm2,245
            Emit(w, 0xd2f40f66, 4); // pmuludq xmm2,xmm2
            Emit(w, 0xdbf40f66, 4); // pmuludq xmm3,xmm3
            Emit(w, 0xc2fe0f66, 4);
            Emit(w, 0xcbfe0f66, 4);
        }
        else Emit(w, (i & 4) ? 0xcafe0f66 : 0xc2fe0f66, 4);
    }

    // EVEX disp8 scales with the vector width. VEX disp8 counts bytes.
    // K2 limits both input loads, leaving K1 for the per-element predicate.
    auto WideTerm(Workspace& w, const ArrayFold& fold, Id i, bool masked) noexcept -> void
    {
        bool wide = w.VectorBits == 512;
        Id width = wide ? 16 : 8;
        Byte displacement = static_cast<Byte>(wide ? i / width : i * 4);
        if (wide) Emit(w, masked ? 0x88546fca7ed162ull : 0x88546f487ed162ull, 7);
        else Emit(w, 0x88546f7ec1c4ull, 6);
        One(w, displacement);
        if (wide && fold.Mask)
        {
            // vptest[n]md k1,zmm2,zmm5. Apply k1 to the accumulation.
            Emit(w, fold.AcceptZero ? 0xcd27486ef262ull : 0xcd27486df262ull, 6);
        }
        else if (fold.Mask)
        {
            Emit(w, 0xdddbedc5, 4); // vpand ymm3,ymm2,ymm5
            Emit(w, 0xdc76e5c5, 4); // vpcmpeqd ymm3,ymm3,ymm4
            Emit(w, fold.AcceptZero ? 0xd3dbedc5 : 0xd2dfe5c5, 4);
        }
        if (fold.Second == fold.First)
        {
            if (wide) Emit(w, 0xd240486df262ull, 6); // vpmulld zmm2,zmm2,zmm2
            else Emit(w, 0xd2406de2c4ull, 5);
        }
        else if (fold.Second)
        {
            if (wide) Emit(w, masked ? 0x895440ca6dd262ull : 0x895440486dd262ull, 7); // vpmulld zmm2,zmm2,[r9+rcx*4+disp8]
            else Emit(w, 0x8954406dc2c4ull, 6);
            One(w, displacement);
        }
        if (wide)
        {
            Word add = i & width ? 0xcafe4875f162ull : 0xc2fe487df162ull;
            Emit(w, fold.Mask ? add | 0x01000000u : add, 6);
        }
        else Emit(w, i & width ? 0xcafef5c5 : 0xc2fefdc5, 4);
    }

    auto PackedFold(Workspace& w, const ArrayFold& fold, Id width, Id lanes) noexcept -> void
    {
        bool wide = width == 16;
        if (width == 4)
        {
            Emit(w, 0xc0ef0f66, 4); // pxor xmm0,xmm0
            Emit(w, 0xc9ef0f66, 4); // pxor xmm1,xmm1
            if (fold.Mask)
            {
                Emit(w, 0xe4ef0f66, 4); // pxor xmm4,xmm4
                Emit(w, 0xbb41, 2);
                Emit(w, fold.Mask, 4);
                Emit(w, 0xeb6e0f4166ull, 5); // movd xmm5,r11d
                Emit(w, 0x00ed700f66ull, 5); // pshufd xmm5,xmm5,0
            }
        }
        else
        {
            Emit(w, 0xc0eff9c5, 4); // vpxor xmm0,xmm0,xmm0
            Emit(w, 0xc9eff1c5, 4);
            if (fold.Mask)
            {
                Emit(w, 0xbb41, 2);
                Emit(w, fold.Mask, 4);
                if (wide) Emit(w, 0xeb7c487dd262ull, 6); // vpbroadcastd zmm5,r11d
                else
                {
                    Emit(w, 0xe4efd9c5, 4);
                    Emit(w, 0xeb6e79c1c4ull, 5);
                    Emit(w, 0xed587de2c4ull, 5);
                }
            }
        }

        // Share the same accumulators between the unrolled body, a
        // single-vector loop and the final partial register.
        Id remainder = LabelId(w);
        BlockEnd(w, lanes, remainder, true);
        Id loop = LabelId(w);
        Here(w, loop);
        for (Id i = 0; i < lanes; i += width)
        {
            if (width == 4) PackedTerm(w, fold, i);
            else WideTerm(w, fold, i, false);
        }
        NextPackedGroup(w, lanes, loop);
        Here(w, remainder);
        Id last = LabelId(w);
        BlockEnd(w, width, last, false);
        Id single = LabelId(w);
        Here(w, single);
        if (width == 4) PackedTerm(w, fold, 0);
        else WideTerm(w, fold, 0, false);
        NextPackedGroup(w, width, single);
        Here(w, last);
        if (width == 4)
        {
            HorizontalFold(w, fold.Second && !(w.Features & CpuSse41));
            return;
        }
        if (wide)
        {
            Id reduce = LabelId(w);
            Emit(w, 0xd13948, 3);
            Emit(w, 0x840f, 2);
            Relative(w, reduce);
            TailMask(w, width, 2);
            WideTerm(w, fold, 0, true);
            Here(w, reduce);
            Emit(w, 0xc1fe487df162ull, 6); // vpaddd zmm0,zmm0,zmm1
            Emit(w, 0x01c13b48fdf362ull, 7); // vextracti64x4 ymm1,zmm0,1
        }
        Emit(w, 0xc1fefdc5, 4); // vpaddd ymm0,ymm0,ymm1
        Emit(w, 0x01c1397de3c4ull, 6); // vextracti128 xmm1,ymm0,1
        Emit(w, 0x77f8c5, 3); // vzeroupper
        HorizontalFold(w, false);
    }

    // Keep each store before the next load. A caller can pass overlapping
    // ranges in either direction without proving independence.
    auto OrderedFold(Workspace& w, Id lanes) noexcept -> void
    {
        Id start = w.CodeSize;
        for (Id i = 0; i < lanes; ++i)
        {
            Emit(w, 0x88440341, 4); // add eax,[r8+rcx*4+disp8]
            One(w, static_cast<Byte>(i * 4));
            Emit(w, 0x89448941, 4); // mov [r9+rcx*4+disp8],eax
            One(w, static_cast<Byte>(i * 4));
        }
        Emit(w, 0xc18348, 3);
        One(w, static_cast<Byte>(lanes));
        Emit(w, 0xd1394c, 3);
        One(w, 0x72);
        One(w, static_cast<Byte>(start - w.CodeSize - 1));
    }

    auto EmitFold(Workspace& w, const ArrayFold& fold) noexcept -> void
    {
        if ((!fold.Output && w.NoVectorize) || (fold.Output && (fold.Mask || fold.Second)))
        {
            ScalarFold(w, fold);
            return;
        }
        Id scalar = LabelId(w);
        Id width = w.VectorBits ? w.VectorBits / 32 : 4;
        Id lanes = fold.Output ? 8 : width * (w.Optimization >= 3 ? 4 : 2);
        if (fold.Output)
        {
            BlockEnd(w, lanes, scalar, true);
            OrderedFold(w, lanes);
        }
        else
        {
            // A mask and horizontal reduction cost more than a few
            // scalar iterations. Start ZMM at half a register.
            Emit(w, 0xfa8348, 3); // cmp rdx,minimum
            One(w, width == 4 ? 4 : 8);
            Emit(w, 0x820f, 2);
            Relative(w, scalar);
            PackedFold(w, fold, width, lanes);
        }
        Id store = LabelId(w);
        if (!fold.Output && width == 16) One(w, 0xe9);
        else
        {
            Emit(w, 0xd13948, 3); // cmp rcx,rdx
            Emit(w, 0x840f, 2);
        }
        Relative(w, store);
        Here(w, scalar);
        ScalarFold(w, fold);
        Here(w, store);
    }
}
