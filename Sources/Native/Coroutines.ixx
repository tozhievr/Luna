/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Statics;

export namespace luna::native
{
    auto IsCoroutine(Workspace& w, const Function& fn) noexcept -> bool
    {
        for (Id i = fn.Body; i < fn.End; ++i)
        {
            if (Is(w, i, "co_return") || Is(w, i, "co_await") || Is(w, i, "co_yield"))
                return true;
            if (w.Stream[i].Kind != '[') continue;
            Id next = w.Stream[i].Link + 1;
            if (w.Stream[next].Kind == '(') next = w.Stream[next].Link + 1;
            if (Is(w, next, "mutable")) ++next;
            if (Is(w, next, "noexcept")) ++next;
            if (w.Stream[next].Kind == Arrow)
            {
                while (next < fn.End && w.Stream[next].Kind != '{'
                    && w.Stream[next].Kind != ';') ++next;
            }
            if (w.Stream[next].Kind == '{') i = w.Stream[next].Link;
        }
        return false;
    }

    auto RuntimeHook(Workspace& w, const char* name, Id parameters) noexcept -> Id
    {
        Id declaration = 0;
        for (Id i = 1; i <= w.Functions; ++i)
        {
            const auto& fn = w.Routines[i];
            if (!(fn.Flags & External) || fn.Count != parameters) continue;
            if (Is(w, w.Names[fn.SymbolId].Name, name))
            {
                if (fn.Body) return Schedule(w, i);
                declaration = i;
            }
        }
        if (declaration) return Schedule(w, declaration);
        return Fail(w, "coroutine allocation hooks are missing");
    }

    auto BeginCoroutine(Workspace& w, const Function& fn) noexcept -> void
    {
        auto& state = w.Active;
        Id task = w.Names[fn.SymbolId].TypeId;
        Complete(w, task);
        Id promise = w.Names[MemberNamed(w, task, "promise_type")].TypeId;
        Id handle = w.Names[MemberNamed(w, task, "handle_type")].TypeId;
        Complete(w, promise);
        Complete(w, handle);
        if (!promise || !w.Result || w.Shapes[handle].Size != 8)
        {
            Fail(w, "coroutine result needs a promise and a single-word handle");
            return;
        }
        const auto& shape = w.Shapes[promise];
        Id allocate = RuntimeHook(w, "next_os_alloc", 2);
        state.Free = RuntimeHook(w, "next_os_free", 1);
        state.Alignment = shape.Align > 16 ? shape.Align : 16;
        state.HeaderBytes = state.Alignment + shape.Size;
        state.Finish = LabelId(w);
        Id incoming = w.Frame;
        state.Storage = FrameSpace(w, ULong);
        state.Handle = SavedObject(w, handle);
        state.Promise = SavedObject(w, ReferenceTo(w, promise));
        ActivateFrame(w, allocate, incoming);

        // The ordinary ABI borrows the caller's by-value argument slots.
        // A coroutine must retain its own copy after returning to its caller.
        for (Id i = 0; i < fn.Count; ++i)
        {
            const auto& arg = w.Arguments[fn.First + i];
            if (!arg.Name || w.Shapes[arg.TypeId].Kind != RecordType) continue;
            Id borrowed = Lookup(w, w.ScopeId, arg.Name);
            Id copy = SavedObject(w, arg.TypeId);
            PrepareAwaiter(w, copy, Variable(w, borrowed));
            w.Names[borrowed].TypeId = arg.TypeId;
            w.Names[borrowed].Offset = w.Names[copy].Offset;
        }
        state.Retained = w.CleanupCount;
        Generate(w, AddressOf(w, Variable(w, state.Promise)));
        Initialize(w, promise, 0, true);
        Id object = Protocol(w, state.Promise, "get_return_object");
        Generate(w, Variable(w, w.Result));
        Initialize(w, task, object, true);
        Id first = Protocol(w, state.Promise, "initial_suspend");
        Generate(w, Await(w, first));
    }

    auto CoroutineReturn(Workspace& w, Id value) noexcept -> void
    {
        auto& state = w.Active;
        if (!state.Handle)
        {
            Fail(w, "co_return outside coroutine");
            return;
        }
        Id call = Protocol(w, state.Promise, value ? "return_value" : "return_void", value);
        Generate(w, call);
        Cleanup(w, state.Retained, false);
        Jump(w, state.Finish);
    }

    auto EndCoroutine(Workspace& w) noexcept -> void
    {
        auto& state = w.Active;
        Id promise = Plain(w, w.Names[state.Promise].TypeId);
        if (MemberNamed(w, promise, "return_void"))
            Generate(w, Protocol(w, state.Promise, "return_void"));
        else Emit(w, 0x0b0f, 2);
        Here(w, state.Finish);
        Id last = Protocol(w, state.Promise, "final_suspend");
        Generate(w, Await(w, last, true));
        DestroyCoroutine(w);
        Id extent = Align(w.Frame, state.Alignment);
        Little(w.Image + state.OffsetPatch, extent, 4);
        Little(w.Image + state.SizePatch, extent + state.HeaderBytes, 4);
    }
}
