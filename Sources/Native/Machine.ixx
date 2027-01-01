/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Expressions;

export namespace luna::native
{
    constexpr Id TextSection = 1;
    constexpr Id ConstSection = 2;
    constexpr Id DataSection = 3;
    constexpr Id ZeroSection = 4;

    auto LabelId(Workspace& w) noexcept -> Id
    {
        if (w.LabelCount + 1 >= LabelLimit) return Limit(w, "label storage exhausted");
        return ++w.LabelCount;
    }

    auto Bind(Workspace& w, Id id, Id section, Id offset) noexcept -> void
    {
        auto& label = w.Labels[id];
        if (label.Section) Fail(w, "duplicate label definition");
        label.Section = section;
        label.Offset = offset;
    }

    auto Here(Workspace& w, Id label) noexcept -> void
    {
        Bind(w, label, TextSection, w.CodeSize);
    }

    auto Little(Byte* destination, Word value, Id length) noexcept -> void
    {
        for (Id i = 0; i < length; ++i)
        {
            destination[i] = static_cast<Byte>(value);
            value >>= 8;
        }
    }

    constexpr Id FrameStateLimit = 262144;

    auto FrameState(Workspace& w, Id state) noexcept -> void
    {
        if (!w.FrameStates) return;
        if (w.FrameCount == FrameStateLimit)
        {
            Limit(w, "unwind table exhausted");
            return;
        }
        w.FrameStates[w.FrameCount++] = (w.CodeSize << 2) | state;
    }

    auto Emit(Workspace& w, Word instruction, Id length) noexcept -> void
    {
        if (w.CodeSize > ImageLimit - length)
        {
            Limit(w, "code storage exhausted");
            return;
        }
        Little(w.Image + w.CodeSize, instruction, length);
        w.CodeSize += length;
    }

    auto One(Workspace& w, Byte opcode) noexcept -> void
    {
        if (w.CodeSize == ImageLimit)
        {
            Limit(w, "code storage exhausted");
            return;
        }
        w.Image[w.CodeSize++] = opcode;
    }

    auto FrameStart(Workspace& w) noexcept -> void
    {
        One(w, 0x55);
        FrameState(w, 1);
        Emit(w, 0xe58948, 3);
        FrameState(w, 2);
    }

    // All near calls, branches and static addresses are PC-relative. Keep
    // data displacements symbolic until the final page layout is known.
    auto Relative(Workspace& w, Id target, Id addend = 0) noexcept -> void
    {
        if (w.Fixups == FixupLimit)
        {
            Limit(w, "relocation storage exhausted");
            return;
        }
        auto& fixup = w.References[w.Fixups++];
        fixup.Site = w.CodeSize;
        fixup.Section = 0;
        fixup.Target = target;
        fixup.Addend = addend;
        Emit(w, 0, 4);
    }

    auto Jump(Workspace& w, Id label) noexcept -> void
    {
        One(w, 0xe9);
        Relative(w, label);
    }

    auto Branch(Workspace& w, Id label, bool nonzero) noexcept -> void
    {
        Emit(w, 0xc08548, 3); // test rax,rax
        Emit(w, nonzero ? 0x850f : 0x840f, 2);
        Relative(w, label);
    }

    auto LoadValue(Workspace& w, Word value) noexcept -> void
    {
        if (!value) Emit(w, 0xc031, 2);
        else if (value <= 0xffffffffull)
        {
            One(w, 0xb8);
            Emit(w, value, 4);
        }
        else
        {
            Emit(w, 0xb848, 2);
            Emit(w, value, 8);
        }
    }

    auto FrameAddress(Workspace& w, Id slot) noexcept -> void
    {
        Id bits = slot >> 24;
        slot &= 0xffffffu;
        if (slot <= 128)
        {
            Emit(w, 0x458d48, 3);
            One(w, static_cast<Byte>(0u - slot));
        }
        else
        {
            Emit(w, 0x858d48, 3);
            Emit(w, 0u - slot, 4);
        }
        if (bits)
        {
            Emit(w, 0x2548, 2); // and rax,-alignment
            Emit(w, 0u - (1u << bits), 4);
        }
    }

    auto StaticAddress(Workspace& w, Id label) noexcept -> void
    {
        Emit(w, 0x058d48, 3); // lea rax,[rip+disp32]
        Relative(w, label);
    }

    auto Offset(Workspace& w, Id offset) noexcept -> void
    {
        if (!offset) return;
        if (offset < 128)
        {
            Emit(w, 0xc08348, 3);
            One(w, static_cast<Byte>(offset));
        }
        else
        {
            Emit(w, 0x0548, 2);
            Emit(w, offset, 4);
        }
    }

    auto Push(Workspace& w) noexcept -> void
    {
        One(w, 0x50);
        ++w.Depth;
    }

    auto Pop(Workspace& w, Id reg) noexcept -> void
    {
        if (!w.Depth)
        {
            Fail(w, "unbalanced temporary stack");
            return;
        }
        if (reg > 7) One(w, 0x41);
        One(w, static_cast<Byte>(0x58 + (reg & 7)));
        --w.Depth;
    }

    auto AdjustStack(Workspace& w, Id slots, bool reserve) noexcept -> void
    {
        if (!slots) return;
        Emit(w, reserve ? 0xec8148 : 0xc48148, 3);
        Emit(w, slots * 8, 4);
        if (reserve) w.Depth += slots;
        else w.Depth -= slots;
    }

    auto Normalize(Workspace& w, Id type) noexcept -> void
    {
        if (type == Boolean)
        {
            Emit(w, 0xc0950fc08548ull, 6); // test rax,rax / setne al
            Emit(w, 0xc0b60f, 3);
            return;
        }
        Id size = w.Shapes[type].Size;
        bool sign = IsSigned(w, type);
        if (size == 1) Emit(w, sign ? 0xc0be0f48 : 0xc0b60f48, 4);
        if (size == 2) Emit(w, sign ? 0xc0bf0f48 : 0xc0b70f48, 4);
        if (size == 4)
        {
            if (sign) Emit(w, 0xc06348, 3);
            else Emit(w, 0xc089, 2);
        }
    }

    auto Fetch(Workspace& w, Id type) noexcept -> void
    {
        const auto& t = w.Shapes[type];
        if (t.Kind == RecordType || t.Kind == ArrayType) return;
        bool sign = IsSigned(w, type);
        if (t.Size == 1) Emit(w, sign ? 0x00be0f48 : 0x00b60f48, 4);
        else if (t.Size == 2) Emit(w, sign ? 0x00bf0f48 : 0x00b70f48, 4);
        else if (t.Size == 4)
        {
            if (sign) Emit(w, 0x006348, 3);
            else Emit(w, 0x008b, 2);
        }
        else if (t.Size == 8) Emit(w, 0x008b48, 3);
        else Fail(w, "invalid scalar load");
    }

    auto Width(Workspace& w, Id bytes) noexcept -> void
    {
        if (bytes == 8) One(w, 0x48);
        if (bytes == 2) One(w, 0x66);
    }

    // Emit a load from [rsi + offset] or a store to [rdi + offset].
    // ModRM chooses RCX for copies, RAX for the already zeroed fill.
    auto Chunk(Workspace& w, Id width, Id offset, bool load, bool clear) noexcept -> void
    {
        Width(w, width);
        if (load) One(w, width == 1 ? 0x8a : 0x8b);
        else One(w, width == 1 ? 0x88 : 0x89);
        Id operand = load ? 0x0e : (clear ? 0x07 : 0x0f);
        One(w, static_cast<Byte>(operand + (offset ? 0x40 : 0)));
        if (offset) One(w, static_cast<Byte>(offset));
    }

    // Each register holds one unaligned block. EVEX disp8 is scaled by
    // the register size and cannot describe an arbitrary final offset.
    auto VectorChunk(Workspace& w, Id width, Id offset, Id reg, bool load) noexcept -> void
    {
        if (width == 64) Emit(w, 0x48fef162, 4);
        else Emit(w, width == 32 ? 0xfec5 : 0x0ff3, 2);
        One(w, load ? 0x6f : 0x7f);
        Id operand = reg * 8 + (load ? 6 : 7);
        bool small = width == 64 ? !(offset & 63) : offset < 128;
        One(w, static_cast<Byte>(operand + (!offset ? 0 : small ? 0x40 : 0x80)));
        if (offset) Emit(w, width == 64 && small ? offset / 64 : offset, small ? 1 : 4);
    }

    auto BroadcastByte(Workspace& w, Id width, bool zero) noexcept -> void
    {
        if (zero)
        {
            if (width == 16) Emit(w, 0xc0ef0f66, 4); // pxor xmm0,xmm0
            else Emit(w, 0xc057f8c5, 4); // vxorps also zeros the upper lanes
            return;
        }
        if (width == 64 && (w.Features & CpuAvx512Bw))
        {
            Emit(w, 0xc07a487df262ull, 6); // vpbroadcastb zmm0,eax
            return;
        }
        if (width == 32 && (w.Features & CpuAvx2))
        {
            Emit(w, 0xc06e0f66, 4);
            Emit(w, 0xc0787de2c4ull, 5);
            return;
        }
        Emit(w, 0xc0b60f, 3);
        Emit(w, 0x01010101c069ull, 6); // imul eax,eax,0x01010101
        if (width == 64) Emit(w, 0xc07c487df262ull, 6); // AVX-512F without BW
        else
        {
            Emit(w, 0xc06e0f66, 4);
            Emit(w, 0x00c0700f66ull, 5);
            if (width == 32) Emit(w, 0x01c0187de3c4ull, 6); // AVX without AVX2
        }
    }

    auto TransferWidth(Workspace& w, Word bytes) noexcept -> Id
    {
        Id width = VectorWidth(w, true) / 8;
        if (bytes < 16 || !width || bytes > width * (w.Optimization >= 3 ? 4u : 2u)) return 0;
        while (width > bytes) width /= 2;
        return width;
    }

    // Load every source block before the first store so this also works
    // for memmove in both directions. The last block ends at the object
    // boundary, even when it overlaps a previous block.
    auto VectorBytes(Workspace& w, Id bytes, Id width, bool fill, bool zero) noexcept -> void
    {
        Id blocks = (bytes + width - 1) / width;
        if (fill) BroadcastByte(w, width, zero);
        else
        {
            for (Id i = 0; i < blocks; ++i)
                VectorChunk(w, width, i + 1 == blocks ? bytes - width : i * width, i, true);
        }
        for (Id i = 0; i < blocks; ++i)
            VectorChunk(w, width, i + 1 == blocks ? bytes - width : i * width, fill ? 0 : i, false);
        if (width > 16) Emit(w, 0x77f8c5, 3);
    }

    // Copy a fixed object from RSI to RDI, or zero it when RAX is zero
    // and clear is set. RSI, RDI and RCX are scratch. Do not round up
    // the last access, even for objects smaller than a machine word.
    auto FixedBytes(Workspace& w, Id bytes, bool clear) noexcept -> void
    {
        if (!bytes) return;
        Id block = TransferWidth(w, bytes);
        if (block) return VectorBytes(w, bytes, block, clear, clear);
        if (!w.Optimization || bytes > 32)
        {
            One(w, 0xb9);
            Emit(w, bytes, 4);
            Emit(w, clear ? 0xaaf3 : 0xa4f3, 2); // rep stosb / movsb
            return;
        }
        Id offset = 0;
        for (Id width = 8; width; width /= 2)
        {
            while (bytes - offset >= width)
            {
                if (!clear) Chunk(w, width, offset, true, false);
                Chunk(w, width, offset, false, clear);
                offset += width;
            }
        }
    }

    // RDI is the destination and RAX the normalized scalar or source
    // address. A record assignment evaluates to the destination object.
    // The byte reserved for a stand-alone empty class is not a data
    // member. A no_unique_address subobject can share it with a vptr.
    auto EmptyObject(const Type& shape) noexcept -> bool
    {
        return shape.Kind == RecordType && !shape.First && !shape.Base && !shape.DispatchCount;
    }

    auto Store(Workspace& w, Id type) noexcept -> void
    {
        const auto& t = w.Shapes[type];
        if (t.Kind == RecordType || t.Kind == ArrayType)
        {
            Emit(w, 0xf88948c68948ull, 6); // mov rsi,rax / mov rax,rdi
            if (EmptyObject(t)) return;
            FixedBytes(w, t.Size, false);
        }
        else if (t.Size == 1) Emit(w, 0x0788, 2);
        else if (t.Size == 2) Emit(w, 0x078966, 3);
        else if (t.Size == 4) Emit(w, 0x0789, 2);
        else if (t.Size == 8) Emit(w, 0x078948, 3);
        else Fail(w, "invalid scalar store");
    }

    auto BitMember(Workspace& w, Id node) noexcept -> Id
    {
        const auto& value = w.Tree[node];
        return value.Op == MemberNode && w.Names[value.Right].BitWidth ? value.Right : 0;
    }

    auto ExtractBits(Workspace& w, const Symbol& field) noexcept -> void
    {
        Id shift = 64 - field.BitWidth;
        if (shift != field.BitShift)
        {
            Emit(w, 0xe0c148, 3); // shl rax,imm8
            One(w, static_cast<Byte>(shift - field.BitShift));
        }
        if (shift)
        {
            Emit(w, IsSigned(w, field.TypeId) ? 0xf8c148 : 0xe8c148, 3);
            One(w, static_cast<Byte>(shift)); // sar or shr rax,imm8
        }
    }

    auto FetchObject(Workspace& w, Id node, Id type) noexcept -> void
    {
        Fetch(w, type);
        Id member = BitMember(w, node);
        if (member) ExtractBits(w, w.Names[member]);
    }

    // Merge the converted low bits with the adjacent fields. RDI holds
    // the storage address and RAX returns the narrowed assignment result.
    auto StoreBits(Workspace& w, const Symbol& field) noexcept -> void
    {
        if (field.BitShift)
        {
            Emit(w, 0xe0c148, 3);
            One(w, static_cast<Byte>(field.BitShift));
        }
        Emit(w, 0xb948, 2);
        Emit(w, BitMask(field.BitWidth) << field.BitShift, 8);
        Emit(w, 0xc82148, 3); // and rax,rcx
        Emit(w, 0xd1f748, 3); // not rcx
        Emit(w, 0xc28948, 3); // mov rdx,rax
        Emit(w, 0xf88948, 3); // mov rax,rdi
        Fetch(w, field.TypeId);
        Emit(w, 0xc82148, 3); // and rax,rcx
        Emit(w, 0xd00948, 3); // or rax,rdx
        Store(w, field.TypeId);
        ExtractBits(w, field);
    }

    auto StoreObject(Workspace& w, Id node, Id type) noexcept -> void
    {
        Id member = BitMember(w, node);
        if (member) StoreBits(w, w.Names[member]);
        else Store(w, type);
    }

    auto Clear(Workspace& w, Id bytes) noexcept -> void
    {
        Emit(w, 0xc031c78948ull, 5); // mov rdi,rax / xor eax,eax
        FixedBytes(w, bytes, true);
    }

    auto Scale(Workspace& w, Id size) noexcept -> void
    {
        if (size == 1) return;
        if (!size) Fail(w, "arithmetic on incomplete pointer");
        Emit(w, 0xc06948, 3); // imul rax,rax,size
        Emit(w, size, 4);
    }

    auto SetCondition(Workspace& w, Id op, bool sign) noexcept -> void
    {
        Id test = 0;
        if (op == Equal) test = 0x94;
        if (op == Different) test = 0x95;
        if (op == '<') test = sign ? 0x9c : 0x92;
        if (op == '>') test = sign ? 0x9f : 0x97;
        if (op == AtMost) test = sign ? 0x9e : 0x96;
        if (op == AtLeast) test = sign ? 0x9d : 0x93;
        if (!test) Fail(w, "unknown comparison");
        One(w, 0x0f);
        One(w, static_cast<Byte>(test));
        One(w, 0xc0);
        Emit(w, 0xc0b60f, 3);
    }

    auto Compare(Workspace& w, Id op, bool sign) noexcept -> void
    {
        Emit(w, 0xc83948, 3); // cmp rax,rcx
        SetCondition(w, op, sign);
    }

    // Both operands have undergone the usual conversions. The left one
    // is in RAX, the right one in RCX (CL for variable shifts).
    auto Calculate(Workspace& w, Id op, bool sign) noexcept -> void
    {
        if (op == '+') Emit(w, 0xc80148, 3);
        else if (op == '-') Emit(w, 0xc82948, 3);
        else if (op == '*') Emit(w, 0xc1af0f48, 4);
        else if (op == '&') Emit(w, 0xc82148, 3);
        else if (op == '|') Emit(w, 0xc80948, 3);
        else if (op == '^') Emit(w, 0xc83148, 3);
        else if (op == ShiftLeft) Emit(w, 0xe0d348, 3);
        else if (op == ShiftRight) Emit(w, sign ? 0xf8d348 : 0xe8d348, 3);
        else if (op == '/' || op == '%')
        {
            if (sign) Emit(w, 0xf9f7489948ull, 5); // cqo / idiv rcx
            else Emit(w, 0xf1f748d231ull, 5); // xor edx,edx / div rcx
            if (op == '%') Emit(w, 0xd08948, 3);
        }
        else Compare(w, op, sign);
    }
}
