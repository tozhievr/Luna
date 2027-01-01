/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.RealLoops;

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
    auto FoldArray(Workspace& w, const LoopTrace& trace, Id id, bool store = false, Id type = UInt) noexcept -> Id
    {
        const auto& element = w.Tree[id];
        if (element.Op != IndirectNode || MachineType(w, Unqualified(w, element.TypeId)) != type) return 0;
        const auto& address = w.Tree[element.Left];
        if (address.Op != '+' || !IndexUse(w, trace, address.Right)) return 0;
        const auto& pointer = w.Tree[address.Left];
        if (w.Shapes[pointer.TypeId].Kind != PointerType ||
            MachineType(w, Unqualified(w, w.Shapes[pointer.TypeId].Base)) != type ||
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

    auto ArrayOperand(Workspace& w, const LoopTrace& trace, ArrayLoop& plan, Id id) noexcept -> Id
    {
        Id limit = trace.Count;
        while (id)
        {
            const auto& value = w.Tree[id];
            if (value.Op != VariableNode || value.Left < trace.Locals[0]) return id;
            Id i = 1;
            while (i < limit && trace.Locals[i] != value.Left) ++i;
            if (i >= limit || w.Names[value.Left].TypeId != plan.TypeId) return 0;
            plan.Used |= 1u << i;
            limit = i;
            id = trace.Values[i];
        }
        return 0;
    }

    auto ArrayInputAt(Workspace& w, const LoopTrace& trace, ArrayLoop& plan, Id index, Id id) noexcept -> bool
    {
        id = ArrayOperand(w, trace, plan, id);
        if (!id) return false;
        const auto& value = w.Tree[id];
        auto& input = plan.Inputs[index];
        if (value.Op == ConvertNode && value.TypeId == plan.TypeId && w.Tree[value.Left].Op == ImmediateNode)
            id = value.Left;
        const auto& source = w.Tree[id];
        if (source.Op == ImmediateNode)
        {
            if (!Floating(plan.TypeId))
            {
                if (!LoopNumber(w, source.TypeId)) return false;
                input.Bits = ConstantCast(w, source.Value, source.TypeId, plan.TypeId);
                return true;
            }
            if (!Floating(source.TypeId))
            {
                if (!LoopNumber(w, source.TypeId)) return false;
                Word magnitude = source.Value;
                if (IsSigned(w, source.TypeId) && magnitude >> 63) magnitude = 0ull - magnitude;
                if (magnitude > (1ull << (plan.TypeId == Float ? 24 : 53))) return false;
            }
            input.Bits = ConstantCast(w, source.Value, source.TypeId, plan.TypeId);
            if (Floating(source.TypeId) && ConstantCast(w, input.Bits, plan.TypeId, source.TypeId) != source.Value)
                return false;
            return true;
        }
        if (value.Op == NegateNode && value.TypeId == plan.TypeId
            && w.Tree[value.Left].Op == ImmediateNode && w.Tree[value.Left].TypeId == plan.TypeId)
        {
            Word bits = w.Tree[value.Left].Value;
            input.Bits = Floating(plan.TypeId) ? bits ^ (1ull << (plan.TypeId == Float ? 31 : 63)) : 0ull - bits;
            return true;
        }
        if (Unqualified(w, value.TypeId) != plan.TypeId) return false;
        if (value.Op == VariableNode && value.Left < trace.Locals[0] && !(ObjectQualifiers(w, id) & 2))
            input.Slot = ScalarSlot(w, id);
        else
        {
            input.Array = true;
            input.Slot = FoldArray(w, trace, id, false, MachineType(w, plan.TypeId));
        }
        return input.Slot != 0;
    }

    auto MatchArrayLoop(Workspace& w, const LoopTrace& trace, const ArrayFold& bounds, ArrayLoop& plan) noexcept -> bool
    {
        if (trace.Guard || trace.Count < 2 || trace.Locals[trace.Count - 1]) return false;
        const auto& update = w.Tree[trace.Values[trace.Count - 1]];
        plan.TypeId = Unqualified(w, update.TypeId);
        bool real = plan.TypeId == Float || plan.TypeId == Double;
        if (!real && !LoopNumber(w, plan.TypeId)) return false;
        plan.Output = FoldArray(w, trace, update.Left, true, MachineType(w, plan.TypeId));
        if (!real && !plan.Output) return false;
        Id sum = plan.Output ? 0 : ScalarSlot(w, update.Left);
        if (!plan.Output && (!sum || sum == bounds.Bound || w.Tree[update.Left].Left >= trace.Locals[0]
            || (ObjectQualifiers(w, update.Left) & 3))) return false;
        Id left = update.Left;
        Id right = update.Right;
        if (update.Op == '=')
        {
            const auto& expr = w.Tree[ArrayOperand(w, trace, plan, update.Right)];
            if (expr.TypeId != plan.TypeId || expr.Third != plan.TypeId) return false;
            plan.Op = expr.Op;
            left = expr.Left;
            right = expr.Right;
        }
        else
        {
            if (update.Op < Compound || Common(w, plan.TypeId, w.Tree[right].TypeId) != plan.TypeId) return false;
            plan.Op = update.Op - Compound;
        }
        if (plan.Op != '+' && plan.Op != '-' && plan.Op != '*')
        {
            if (real ? plan.Op != '/' : (plan.Op != '&' && plan.Op != '|' && plan.Op != '^')) return false;
        }
        Id a = ArrayOperand(w, trace, plan, left);
        Id b = ArrayOperand(w, trace, plan, right);
        Id c = 0;
        if (plan.Op == '+' || plan.Op == '-')
        {
            bool first = TypedProduct(w, a, plan.TypeId);
            if (first || TypedProduct(w, b, plan.TypeId))
            {
                Id id = first ? a : b;
                const auto& product = w.Tree[id];
                plan.ProductFirst = first;
                plan.Fused = CanContract(w, plan.TypeId) && (w.FastContract || id == (first ? left : right));
                c = first ? b : product.Right;
                b = first ? product.Right : product.Left;
                if (first) a = product.Left;
            }
        }
        plan.Count = c ? 3 : 2;
        if (!ArrayInputAt(w, trace, plan, 0, a) || !ArrayInputAt(w, trace, plan, 1, b) ||
            (c && !ArrayInputAt(w, trace, plan, 2, c))) return false;
        if (!real && !plan.Inputs[0].Array && !plan.Inputs[1].Array && !plan.Inputs[2].Array) return false;
        if (plan.Used != (1u << (trace.Count - 1)) - 2u) return false;
        if (sum)
        {
            if ((plan.Op != '+' && plan.Op != '-') || plan.ProductFirst || plan.Inputs[0].Array ||
                plan.Inputs[0].Slot != sum || plan.Inputs[1].Slot == sum || plan.Inputs[2].Slot == sum ||
                (!plan.Inputs[1].Array && !plan.Inputs[2].Array)) return false;
        }
        // Do not hoist coefficients or pointers that an output store
        // could modify through an earlier address-taking expression.
        for (Id i = 1; i < trace.Values[0]; ++i)
        {
            if (w.Tree[i].Op != AddressNode) continue;
            Id slot = ScalarSlot(w, w.Tree[i].Left);
            if (!slot) continue;
            if (slot == plan.Output || slot == bounds.Bound) return false;
            for (Id j = 0; j < plan.Count; ++j)
                if (plan.Inputs[j].Slot == slot) return false;
        }
        return true;
    }

    auto MatchCounted(Workspace& w, const LoopTrace& trace, ArrayFold& fold) noexcept -> bool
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
        return true;
    }

    auto MatchFold(Workspace& w, const LoopTrace& trace, ArrayFold& fold) noexcept -> bool
    {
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

    auto OptimizeIteration(Workspace& w, const LoopTrace& trace) noexcept -> void
    {
        ArrayFold fold{};
        if (w.Status || !trace.Step || !trace.Test || w.SiteCount || w.CodeSize > ImageLimit - 4096
            || !MatchCounted(w, trace, fold)) return;
        ArrayLoop plan{};
        bool array = MatchArrayLoop(w, trace, fold, plan);
        if (!array && !MatchFold(w, trace, fold)) return;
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
        if (array)
        {
            if (plan.Output) EmitArrayMap(w, plan, done);
            else EmitRealSum(w, plan);
            Here(w, done);
            return;
        }
        FoldSlot(w, 0, fold.Sum, false);
        FoldSlot(w, 8, fold.First);
        if (fold.Output) FoldSlot(w, 9, fold.Output);
        else if (fold.Second && fold.Second != fold.First) FoldSlot(w, 9, fold.Second);
        Emit(w, 0xc931, 2); // xor ecx,ecx
        if (fold.Output && !fold.Second && !fold.Mask && !w.NoVectorize) EmitPrefix(w, fold);
        else EmitFold(w, fold);
        FrameStore(w, UInt, fold.Sum);
        Here(w, done);
    }
}
