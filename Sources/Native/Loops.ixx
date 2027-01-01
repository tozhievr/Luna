/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Coroutines;

export namespace luna::native
{
    // Record only statements whose evaluation is represented by one typed
    // expression. The ordinary code stays available until all checks pass.
    auto IterationValue(Workspace& w, Id local, Id value) noexcept -> void
    {
        if (!w.Iteration) return;
        auto& trace = *w.Iteration;
        if (!value || trace.Count == LoopValueLimit)
        {
            w.Iteration = nullptr;
            return;
        }
        trace.Locals[trace.Count] = local;
        trace.Values[trace.Count++] = value;
    }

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

    auto LoopNumber(Workspace& w, Id type) noexcept -> Id
    {
        Id value = MachineType(w, Unqualified(w, type));
        return value >= Int && value <= ULong ? value : 0;
    }

    // Follow the definitions of single-assignment temporaries. A conversion
    // retaining at least 32 bits preserves a sum or product modulo 2^32.
    auto FoldOperand(Workspace& w, const LoopTrace& trace, ArrayFold& fold, Id id,
        bool predicate = false) noexcept -> Id
    {
        Id boundary = trace.Count;
        for (Id depth = 0; depth < 32 && id; ++depth)
        {
            const auto& node = w.Tree[id];
            if (node.Op == ConvertNode && LoopNumber(w, node.TypeId) &&
                LoopNumber(w, w.Tree[node.Left].TypeId) && !predicate)
            {
                id = node.Left;
                continue;
            }
            if (node.Op != VariableNode || node.Left < trace.Locals[0]) return id;
            Id i = 1;
            while (i < boundary && trace.Locals[i] != node.Left) ++i;
            if (i == boundary) return 0;
            Id type = w.Names[node.Left].TypeId;
            if (predicate)
            {
                if (type != w.Tree[trace.Values[i]].TypeId) return 0;
            }
            else if (!LoopNumber(w, type)) return 0;
            boundary = i;
            fold.Used |= 1u << i;
            id = trace.Values[i];
        }
        return 0;
    }

    auto IndexUse(Workspace& w, const LoopTrace& trace, Id value) noexcept -> bool
    {
        return w.Tree[value].Op == VariableNode && w.Tree[value].Left == trace.Locals[0];
    }

    // Accept an invariant pointer in a plain stack slot or a pointer field
    // of a by-value local. Do not hoist a pointer through another pointer.
    auto FoldArray(Workspace& w, const LoopTrace& trace, Id id, bool store = false) noexcept -> Id
    {
        const auto& element = w.Tree[id];
        if (element.Op != IndirectNode || LoopNumber(w, element.TypeId) != UInt) return 0;
        const auto& address = w.Tree[element.Left];
        if (address.Op != '+' || !IndexUse(w, trace, address.Right)) return 0;
        const auto& pointer = w.Tree[address.Left];
        if (w.Shapes[pointer.TypeId].Kind != PointerType ||
            LoopNumber(w, w.Shapes[pointer.TypeId].Base) != UInt ||
            (ObjectQualifiers(w, address.Left) & 2) ||
            (PointedQualifiers(w, address.Left) & (store ? 3u : 2u))) return 0;
        if (pointer.Op == VariableNode && pointer.Left < trace.Locals[0])
            return ScalarSlot(w, address.Left);
        if (pointer.Op != MemberNode || w.Tree[pointer.Left].Op != AddressNode) return 0;
        const auto& record = w.Tree[w.Tree[pointer.Left].Left];
        if (record.Op != VariableNode || record.Left >= trace.Locals[0]) return 0;
        const auto& item = w.Names[record.Left];
        const auto& field = w.Names[pointer.Right];
        if (item.Kind != Local || item.IndirectValue || item.Offset >> 24 || (item.ObjectCv & 2)
            || w.Shapes[item.TypeId].Kind != RecordType || field.TypeId != pointer.TypeId
            || field.Offset + 8 > w.Shapes[item.TypeId].Size || field.Offset >= item.Offset) return 0;
        return item.Offset - field.Offset;
    }

    auto FoldMask(Workspace& w, const LoopTrace& trace, ArrayFold& fold, Id guard,
        bool invert) noexcept -> Id
    {
        guard = FoldOperand(w, trace, fold, guard, true);
        if (w.Tree[guard].Op == NotNode)
        {
            invert = !invert;
            guard = FoldOperand(w, trace, fold, w.Tree[guard].Left, true);
        }
        if (w.Tree[guard].Op == Equal || w.Tree[guard].Op == Different)
        {
            const auto& zero = w.Tree[w.Tree[guard].Right];
            if (zero.Op != ImmediateNode || zero.Value || !LoopNumber(w, zero.TypeId)) return 0;
            if (w.Tree[guard].Op == Equal) invert = !invert;
            guard = FoldOperand(w, trace, fold, w.Tree[guard].Left, true);
        }
        const auto& condition = w.Tree[guard];
        if (condition.Op != '&' && condition.Op != '%') return 0;
        const auto& bits = w.Tree[condition.Right];
        if (bits.Op != ImmediateNode || !bits.Value || bits.Value > 0xffffffffu) return 0;
        fold.Mask = static_cast<Id>(bits.Value);
        if (condition.Op == '%')
        {
            if (fold.Mask < 2 || (fold.Mask & (fold.Mask - 1))) return 0;
            --fold.Mask;
        }
        fold.AcceptZero = invert;
        return FoldArray(w, trace, FoldOperand(w, trace, fold, condition.Left, true));
    }

    auto MatchFold(Workspace& w, const LoopTrace& trace, ArrayFold& fold) noexcept -> bool
    {
        const auto& test = w.Tree[trace.Test];
        const auto& step = w.Tree[trace.Step];
        const auto& start = w.Tree[trace.Values[0]];
        if (trace.Count < 2 || start.Op != ImmediateNode || start.Value || !LoopNumber(w, start.TypeId)
            || test.Op != '<' || !IndexUse(w, trace, test.Left)
            || (step.Op != PrefixNode && step.Op != PostfixNode) || step.Right != PlusPlus
            || !IndexUse(w, trace, step.Left)) return false;
        fold.CounterType = LoopNumber(w, w.Names[trace.Locals[0]].TypeId);
        fold.Bound = ScalarSlot(w, test.Right);
        if (!fold.CounterType || !fold.Bound || w.Tree[test.Right].Left >= trace.Locals[0]
            || (ObjectQualifiers(w, test.Right) & 2) ||
            fold.CounterType != LoopNumber(w, w.Tree[test.Right].TypeId) ||
            fold.CounterType != LoopNumber(w, test.Third)) return false;

        Id at = 1;
        while (at < trace.Count && trace.Locals[at]) ++at;
        if (at == trace.Count || at + 2 < trace.Count || trace.GuardAt > at) return false;
        const auto& update = w.Tree[trace.Values[at]];
        if (update.Op != '=' && update.Op != Compound + '+') return false;
        fold.Sum = ScalarSlot(w, update.Left);
        if (!fold.Sum || fold.Sum == fold.Bound || (ObjectQualifiers(w, update.Left) & 3) ||
            w.Tree[update.Left].Left >= trace.Locals[0] ||
            LoopNumber(w, w.Tree[update.Left].TypeId) != UInt) return false;

        Id term = FoldOperand(w, trace, fold, update.Right);
        if (update.Op == '=')
        {
            const auto& add = w.Tree[term];
            if (add.Op != '+' || !LoopNumber(w, add.TypeId)) return false;
            Id lhs = FoldOperand(w, trace, fold, add.Left);
            Id rhs = FoldOperand(w, trace, fold, add.Right);
            if (ScalarSlot(w, lhs) == fold.Sum) term = rhs;
            else if (ScalarSlot(w, rhs) == fold.Sum) term = lhs;
            else return false;
        }
        Id guard = trace.Guard;
        bool inverted = guard != 0;
        if (w.Tree[term].Op == '?')
        {
            if (guard || !LoopNumber(w, w.Tree[term].TypeId)) return false;
            const auto& select = w.Tree[term];
            guard = select.Left;
            inverted = w.Tree[select.Right].Op == ImmediateNode;
            const auto& zero = w.Tree[inverted ? select.Right : select.Third];
            if (zero.Op != ImmediateNode || zero.Value || !LoopNumber(w, zero.TypeId)) return false;
            term = FoldOperand(w, trace, fold, inverted ? select.Third : select.Right);
        }
        const auto& value = w.Tree[term];
        if (value.Op == '*' && LoopNumber(w, value.TypeId))
        {
            fold.First = FoldArray(w, trace, FoldOperand(w, trace, fold, value.Left));
            fold.Second = FoldArray(w, trace, FoldOperand(w, trace, fold, value.Right));
            if (!fold.Second) return false;
        }
        else fold.First = FoldArray(w, trace, term);
        if (!fold.First) return false;
        // A predicated second load could be invalid on the skipped lanes.
        if (guard && fold.Second && fold.Second != fold.First) return false;
        if (guard && FoldMask(w, trace, fold, guard, inverted) != fold.First) return false;
        if (fold.Used != (1u << at) - 2u) return false;
        if (at + 1 < trace.Count)
        {
            const auto& store = w.Tree[trace.Values[at + 1]];
            if (trace.Locals[at + 1] || trace.Guard || store.Op != '=' ||
                ScalarSlot(w, store.Right) != fold.Sum) return false;
            fold.Output = FoldArray(w, trace, store.Left, true);
            if (!fold.Output || (fold.Second && fold.First != fold.Second)) return false;
            // In-place and overlapping arrays are legal. Preserve load/store
            // order and reject pointers that could also modify loop state.
            for (Id i = 1; i < trace.Values[0]; ++i)
            {
                if (w.Tree[i].Op != AddressNode) continue;
                Id slot = ScalarSlot(w, w.Tree[i].Left);
                if (slot && (slot == fold.Sum || slot == fold.Bound ||
                    slot == fold.First || slot == fold.Output)) return false;
            }
        }
        return true;
    }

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

    auto OptimizeIteration(Workspace& w, const LoopTrace& trace) noexcept -> void
    {
        ArrayFold fold{};
        if (w.Status || !trace.Step || !trace.Test || w.SiteCount || w.CodeSize > ImageLimit - 4096
            || !MatchFold(w, trace, fold)) return;
        for (Id i = trace.Fixups; i < w.Fixups; ++i)
            if (w.References[i].Target <= trace.Labels || w.References[i].Section) return;
        for (Id i = trace.Labels + 1; i <= w.LabelCount; ++i)
            if (w.Labels[i].Name || w.Labels[i].Section != TextSection) return;

        // All external branches, lifetimes and calls have been excluded.
        // Discard the scalar loop and just its private labels and fixups.
        for (Id i = trace.Begin; i < w.CodeSize; ++i) w.Image[i] = 0;
        for (Id i = trace.Labels + 1; i <= w.LabelCount; ++i) w.Labels[i] = Label{};
        for (Id i = trace.Fixups; i < w.Fixups; ++i) w.References[i] = Fixup{};
        w.CodeSize = trace.Begin;
        w.LabelCount = trace.Labels;
        w.Fixups = trace.Fixups;
        w.Leaf.Phase = LeafRejected;

        bool wide = w.Shapes[fold.CounterType].Size == 8;
        FoldSlot(w, 2, fold.Bound, wide);
        if (wide) One(w, 0x48);
        Emit(w, 0xd285, 2); // test rdx,rdx
        Id done = LabelId(w);
        Emit(w, IsSigned(w, fold.CounterType) ? 0x8e0f : 0x840f, 2);
        Relative(w, done);
        FoldSlot(w, 0, fold.Sum, false);
        FoldSlot(w, 8, fold.First);
        if (fold.Output) FoldSlot(w, 9, fold.Output);
        else if (fold.Second && fold.Second != fold.First) FoldSlot(w, 9, fold.Second);
        Emit(w, 0xc931, 2); // xor ecx,ecx
        ScalarFold(w, fold);
        FrameStore(w, UInt, fold.Sum);
        Here(w, done);
    }
}
