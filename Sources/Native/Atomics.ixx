/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Floating;

export namespace luna::native
{
    auto Width(Workspace& w, Id bytes) noexcept -> void
    {
        if (bytes == 8) One(w, 0x48);
        if (bytes == 2) One(w, 0x66);
    }

    auto LockedCompare(Workspace& w, Id bytes) noexcept -> void
    {
        One(w, 0xf0);
        Width(w, bytes);
        Emit(w, bytes == 1 ? 0x0fb00f : 0x0fb10f, 3); // lock cmpxchg [rdi],rcx
    }

    // The caller evaluates the operands exactly once. RDI addresses the
    // atomic object, RAX holds the input and RSI addresses the expected value.
    auto AtomicOperation(Workspace& w, const Node& node) noexcept -> void
    {
        Id op = node.Op;
        Id type = node.Slot;
        Id bytes = w.Shapes[type].Size;
        if (op == AtomicStore && node.Third)
        {
            // RSI contains the evaluated order. A plain aligned store
            // suffices for relaxed and release on this target.
            Id sequential = LabelId(w);
            Id done = LabelId(w);
            Emit(w, 0x05fe83, 3); // cmp esi,5
            Emit(w, 0x840f, 2);
            Relative(w, sequential);
            Store(w, type);
            Jump(w, done);
            Here(w, sequential);
            Width(w, bytes);
            Emit(w, bytes == 1 ? 0x0786 : 0x0787, 2);
            Here(w, done);
            return;
        }
        if (op == AtomicStore && node.Value != 5)
        {
            Store(w, type);
            return;
        }
        if (op == AtomicStore || op == Exchange)
        {
            Width(w, bytes);
            Emit(w, bytes == 1 ? 0x0786 : 0x0787, 2); // xchg [rdi],rax
        }
        else if (op == CompareExchange)
        {
            Emit(w, 0xf08948c18948ull, 6); // mov rcx,rax / mov rax,rsi
            Fetch(w, type);
            LockedCompare(w, bytes);
            Id success = LabelId(w);
            Id done = LabelId(w);
            Emit(w, 0x840f, 2);
            Relative(w, success);
            Emit(w, 0xf78948, 3);
            Store(w, type);
            LoadValue(w, 0);
            Jump(w, done);
            Here(w, success);
            LoadValue(w, 1);
            Here(w, done);
            return;
        }
        else if (op <= SubFetch)
        {
            if (op == SubFetch || op == FetchSub) Emit(w, 0xd8f748, 3);
            if (op == AddFetch || op == SubFetch) Emit(w, 0xc18948, 3);
            One(w, 0xf0);
            Width(w, bytes);
            Emit(w, bytes == 1 ? 0x07c00f : 0x07c10f, 3); // lock xadd [rdi],rax
            if (op == AddFetch || op == SubFetch) Emit(w, 0xc80148, 3);
        }
        else
        {
            // CMPXCHG reloads RAX on conflict. Retry with the original
            // mask in RDX and publish only the successfully observed value.
            Emit(w, 0xf88948c28948ull, 6);
            Fetch(w, type);
            Id retry = LabelId(w);
            Here(w, retry);
            Emit(w, 0xc18948, 3);
            if (op == FetchXor || op == XorFetch) Emit(w, 0xd13148, 3);
            else Emit(w, op == FetchAnd || op == AndFetch ? 0xd12148 : 0xd10948, 3);
            LockedCompare(w, bytes);
            Emit(w, 0x850f, 2);
            Relative(w, retry);
            if (op == AndFetch || op == OrFetch || op == XorFetch) Emit(w, 0xc88948, 3);
        }
        Normalize(w, type);
    }
}
