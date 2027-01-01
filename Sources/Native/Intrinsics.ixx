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

    auto Builtin(Workspace& w) noexcept -> Id
    {
        if (Kind(w) != Identifier || w.Source[w.Stream[w.Position].Begin] != '_') return 0;
        if (Eat(w, "__builtin_popcount")) return Population;
        if (Eat(w, "__builtin_popcountll")) return PopulationWide;
        if (Eat(w, "__builtin_clz")) return Leading;
        if (Eat(w, "__builtin_clzll")) return LeadingWide;
        if (Eat(w, "__builtin_abs")) return AbsInt;
        if (Eat(w, "__builtin_bitreverse32")) return Reverse;
        if (Eat(w, "__builtin_bswap32")) return SwapBytes;
        if (Eat(w, "__builtin_bswap64")) return SwapWide;
        if (Eat(w, "__builtin_ctzll") || Eat(w, "__builtin_ctz")) return CountZeros;
        if (Eat(w, "__atomic_thread_fence") || Eat(w, "__atomic_signal_fence")) return Fence;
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
            op == ExchangePointer ? 4 : op <= Fence ? 1 :
            op == AtomicLoad || op == TestSet || op == ClearFlag ? 2 : 3;
        if (count != required) return Fail(w, "incorrect number of builtin arguments");
        if (op == Reverse || op == SwapBytes) return Make(w, op, UInt, first);
        if (op == SwapWide) return Make(w, op, ULong, first);
        if (op <= CountZeros) return Make(w, op, Int, first);
        Id order = w.Tree[last].Op == ImmediateNode ? static_cast<Id>(w.Tree[last].Value) : 5;
        if (order > 5) return Fail(w, "invalid memory ordering");
        if (op == Fence) return Make(w, op, VoidType, order);
        Id pointer = Decay(w, w.Tree[first].TypeId);
        Id type = w.Shapes[pointer].Base;
        Id size = w.Shapes[type].Size;
        if (w.Shapes[pointer].Kind != PointerType || w.Shapes[type].Kind == RecordType
            || (size != 1 && size != 2 && size != 4 && size != 8))
            return Fail(w, "expected a pointer to an atomic scalar");
        // The generic forms pass the desired value by address. Lower
        // scalar operations to the same intrinsic as the _n overloads.
        Id output = 0;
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
        Id result = op == CompareExchange ? Boolean : op == AtomicStore ? VoidType : type;
        Id node = Make(w, op, result, first, op == CompareExchange ? third : second);
        if (op == CompareExchange) w.Tree[node].Third = second;
        w.Tree[node].Value = order;
        w.Tree[node].Slot = type;
        if (output)
        {
            if (Unqualified(w, w.Tree[output].TypeId) != Unqualified(w, type))
                return Fail(w, "result has the wrong atomic type");
            return Binary(w, '=', output, node);
        }
        return node;
    }
}
