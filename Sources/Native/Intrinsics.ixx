/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Closures;

export namespace luna::native
{
    constexpr Id Leading = 1091;
    constexpr Id LeadingWide = 1092;
    constexpr Id Reverse = 1093;
    constexpr Id SwapBytes = 1094;
    constexpr Id SwapWide = 1095;
    constexpr Id AbsInt = 1096;
    constexpr Id Population = 1097;
    constexpr Id PopulationWide = 1098;
    constexpr Id CountZeros32 = 1099;
    constexpr Id CountZeros = 1100;
    constexpr Id Fence = 1101;
    constexpr Id AtomicLoad = 1102;
    constexpr Id AtomicStore = 1103;
    constexpr Id Exchange = 1104;
    constexpr Id CompareExchange = 1105;
    constexpr Id FetchAdd = 1106;
    constexpr Id AddFetch = 1107;
    constexpr Id FetchSub = 1108;
    constexpr Id SubFetch = 1109;
    constexpr Id FetchAnd = 1110;
    constexpr Id AndFetch = 1111;
    constexpr Id FetchOr = 1112;
    constexpr Id OrFetch = 1113;
    constexpr Id TestSet = 1114;
    constexpr Id ClearFlag = 1115;
    constexpr Id FetchXor = 1116;
    constexpr Id XorFetch = 1117;
    constexpr Id ComparePointer = 1118;
    constexpr Id LoadPointer = 1119;
    constexpr Id StorePointer = 1120;
    constexpr Id ExchangePointer = 1121;
    constexpr Id SignalFence = 1122;

    auto Builtin(Workspace& w) noexcept -> Id
    {
        if (Kind(w) != Identifier || w.Source[w.Stream[w.Position].Begin] != '_') return 0;
        if (Eat(w, "__builtin_popcount")) return Population;
        if (Eat(w, "__builtin_popcountll")) return PopulationWide;
        if (Eat(w, "__builtin_popcountl")) return w.Shapes[CULong].Size == 8 ? PopulationWide : Population;
        if (Eat(w, "__builtin_clz")) return Leading;
        if (Eat(w, "__builtin_clzll")) return LeadingWide;
        if (Eat(w, "__builtin_abs")) return AbsInt;
        if (Eat(w, "__builtin_bitreverse32")) return Reverse;
        if (Eat(w, "__builtin_bswap32")) return SwapBytes;
        if (Eat(w, "__builtin_bswap64")) return SwapWide;
        if (Eat(w, "__builtin_ctzll")) return CountZeros;
        if (Eat(w, "__builtin_ctzl")) return w.Shapes[CULong].Size == 8 ? CountZeros : CountZeros32;
        if (Eat(w, "__builtin_ctz")) return CountZeros32;
        if (Eat(w, "__atomic_thread_fence")) return Fence;
        if (Eat(w, "__atomic_signal_fence")) return SignalFence;
        if (Eat(w, "__atomic_compare_exchange")) return ComparePointer;
        if (Eat(w, "__atomic_exchange")) return ExchangePointer;
        if (Eat(w, "__atomic_store")) return StorePointer;
        if (Eat(w, "__atomic_load")) return LoadPointer;
        if (Eat(w, "__atomic_fetch_xor")) return FetchXor;
        if (Eat(w, "__atomic_xor_fetch")) return XorFetch;
        if (Eat(w, "__atomic_load_n")) return AtomicLoad;
        if (Eat(w, "__atomic_store_n")) return AtomicStore;
        if (Eat(w, "__atomic_exchange_n")) return Exchange;
        if (Eat(w, "__atomic_compare_exchange_n")) return CompareExchange;
        if (Eat(w, "__atomic_fetch_add")) return FetchAdd;
        if (Eat(w, "__atomic_add_fetch")) return AddFetch;
        if (Eat(w, "__atomic_fetch_sub")) return FetchSub;
        if (Eat(w, "__atomic_sub_fetch")) return SubFetch;
        if (Eat(w, "__atomic_fetch_and")) return FetchAnd;
        if (Eat(w, "__atomic_and_fetch")) return AndFetch;
        if (Eat(w, "__atomic_fetch_or")) return FetchOr;
        if (Eat(w, "__atomic_or_fetch")) return OrFetch;
        if (Eat(w, "__atomic_test_and_set")) return TestSet;
        if (Eat(w, "__atomic_clear")) return ClearFlag;
        return 0;
    }

    auto MakeFence(Workspace& w, Id op, Id order) noexcept -> Id
    {
        const auto& arg = w.Tree[order];
        Id type = Underlying(w, arg.TypeId);
        if (type < Boolean || type > ULong) return Fail(w, "expected an integer memory order");
        Word value = 0;
        if (ConstantNumber(w, order, value))
        {
            if (value > 5) return Fail(w, "invalid memory ordering");
            order = Value(w, Int, value);
        }
        return Make(w, op, VoidType, order);
    }

    // Preserve the known order through a transparent inline wrapper.
    // A contract, an extra statement or a different argument prevents folding.
    auto InlineFence(Workspace& w, const Function& fn, Id arg) noexcept -> Id
    {
        if (!(fn.Flags & Inline) || fn.Owner || fn.Count != 1 || !arg || w.Tree[arg].Next ||
            !fn.Body || fn.Contracts || w.Names[fn.SymbolId].TypeId != VoidType) return 0;
        Id body = fn.Body;
        Id op = Is(w, body + 1, "__atomic_signal_fence") ? SignalFence :
            Is(w, body + 1, "__atomic_thread_fence") ? Fence : 0;
        if (!op || w.Stream[body + 2].Kind != '(') return 0;
        Id end = w.Stream[body].Link;
        Id pos = body + 3;
        if (end == body + 12 && Is(w, pos, "static_cast") && w.Stream[pos + 1].Kind == '<' &&
            Is(w, pos + 2, "int") && w.Stream[pos + 3].Kind == '>' && w.Stream[pos + 4].Kind == '(' &&
            w.Stream[pos + 6].Kind == ')') pos += 5;
        else if (end != body + 6) return 0;
        if (w.Stream[pos].Kind != Identifier || w.Stream[pos].Link != w.Arguments[fn.First].Name ||
            w.Stream[end - 2].Kind != ')' || w.Stream[end - 1].Kind != ';') return 0;
        Word order = 0;
        if (!ConstantNumber(w, arg, order)) return 0;
        if (Underlying(w, w.Tree[arg].TypeId) != Underlying(w, w.Arguments[fn.First].TypeId)) return 0;
        return MakeFence(w, op, arg);
    }

    auto Intrinsic(Workspace& w, Id op, Id first) noexcept -> Id
    {
        Id second = w.Tree[first].Next;
        Id third = w.Tree[second].Next;
        Id count = 0;
        Id last = 0;
        for (Id i = first; i; i = w.Tree[i].Next)
        {
            last = i;
            ++count;
        }
        Id required = op == CompareExchange || op == ComparePointer ? 6 :
            op == ExchangePointer ? 4 : op <= Fence || op == SignalFence ? 1 :
            op == AtomicLoad || op == TestSet || op == ClearFlag ? 2 : 3;
        if (count != required) return Fail(w, "incorrect number of builtin arguments");
        if (op == Reverse || op == SwapBytes) return Make(w, op, UInt, first);
        if (op == SwapWide) return Make(w, op, ULong, first);
        if (op <= CountZeros) return Make(w, op, Int, first);
        if (op == Fence || op == SignalFence) return MakeFence(w, op, first);
        Word order = 0;
        bool fixed = ConstantNumber(w, last, order);
        if (fixed && order > 5) return Fail(w, "invalid memory ordering");
        Id pointer = Decay(w, w.Tree[first].TypeId);
        Id type = w.Shapes[pointer].Base;
        Id size = w.Shapes[type].Size;
        if (w.Shapes[pointer].Kind != PointerType || w.Shapes[type].Kind == RecordType
            || (size != 1 && size != 2 && size != 4 && size != 8))
            return Fail(w, "expected a pointer to an atomic scalar");
        // The generic forms pass the desired value by address. Lower
        // scalar operations to the same intrinsic as the _n overloads.
        Id output = 0;
        Id fourth = w.Tree[third].Next;
        if (op == ComparePointer)
        {
            third = Dereference(w, third);
            if (Unqualified(w, w.Tree[third].TypeId) != Unqualified(w, type))
                return Fail(w, "desired value has the wrong atomic type");
            op = CompareExchange;
        }
        else if (op == LoadPointer)
        {
            output = Dereference(w, second);
            op = AtomicLoad;
        }
        else if (op == ExchangePointer || op == StorePointer)
        {
            if (op == ExchangePointer) output = Dereference(w, third);
            second = Dereference(w, second);
            if (Unqualified(w, w.Tree[second].TypeId) != Unqualified(w, type))
                return Fail(w, "desired value has the wrong atomic type");
            op = output ? Exchange : AtomicStore;
        }
        if (op == CompareExchange)
        {
            Id expected = Decay(w, w.Tree[second].TypeId);
            if (w.Shapes[expected].Kind != PointerType ||
                Unqualified(w, w.Shapes[expected].Base) != Unqualified(w, type))
                return Fail(w, "expected value has the wrong atomic type");
        }
        if (op == TestSet || op == ClearFlag)
        {
            if (size != 1) return Fail(w, "atomic flag must occupy one byte");
            second = Value(w, UChar, op == TestSet);
            op = op == TestSet ? Exchange : AtomicStore;
        }
        if (fixed && (op == AtomicLoad || op == CompareExchange) && (order == 3 || order == 4))
            return Fail(w, "release ordering cannot be used for an atomic load");
        if (fixed && op == AtomicStore && order != 0 && order != 3 && order != 5)
            return Fail(w, "acquire ordering cannot be used for an atomic store");
        Id result = op == CompareExchange ? Boolean : op == AtomicStore ? VoidType : type;
        Id node = Make(w, op, result, first, op == CompareExchange ? third : second);
        if (op == CompareExchange) w.Tree[node].Third = second;
        w.Tree[node].Value = order;
        w.Tree[node].Slot = type;
        // A locked operation may be stronger than requested, but the
        // weak flag and both ordering expressions can have side effects.
        if (!fixed && op == AtomicStore) w.Tree[node].Third = last;
        else if (!fixed) node = Make(w, SequenceNode, result, last, node);
        if (op == CompareExchange)
        {
            Id weak = fourth;
            Id success = w.Tree[weak].Next;
            Word mode = 0;
            if (!ConstantNumber(w, success, mode)) node = Make(w, SequenceNode, result, success, node);
            else if (mode > 5) return Fail(w, "invalid compare-exchange success ordering");
            if (w.Tree[weak].Op != ImmediateNode) node = Make(w, SequenceNode, result, weak, node);
        }
        if (output)
        {
            if (Unqualified(w, w.Tree[output].TypeId) != Unqualified(w, type))
                return Fail(w, "result has the wrong atomic type");
            return Binary(w, '=', output, node);
        }
        return node;
    }
}
