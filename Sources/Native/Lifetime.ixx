/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Atomics;

export namespace luna::native
{
    // A destructor or deallocator receives the object as its first
    // argument. Windows also reserves four home slots for the callee.
    auto CallWithObject(Workspace& w, Id target) noexcept -> void
    {
        bool ms = w.Routines[target].Flags & MsAbi;
        Id slots = (w.Depth & 1) + (ms ? 4 : 0);
        Emit(w, ms ? 0xc18948 : 0xc78948, 3);
        AdjustStack(w, slots, true);
        One(w, 0xe8);
        Relative(w, Schedule(w, target));
        AdjustStack(w, slots, false);
    }

    // Preserve the original address across a destructor call. Destruction
    // proceeds from the most derived object to members and then the base.
    auto Destroy(Workspace& w, Id type, bool base = false) noexcept -> void
    {
        if (!Nontrivial(w, type) || w.Status) return;
        const auto& t = w.Shapes[type];
        Push(w);
        if (t.Kind == ArrayType)
        {
            Offset(w, t.Size);
            Id again = LabelId(w);
            Here(w, again);
            Emit(w, 0x2d48, 2);
            Emit(w, w.Shapes[t.Base].Size, 4);
            Destroy(w, t.Base);
            Emit(w, 0x24043b48, 4);
            Emit(w, 0x850f, 2);
            Relative(w, again);
        }
        else
        {
            if (t.Destructor && !(w.Routines[t.Destructor].Flags & Defaulted))
                CallWithObject(w, t.Destructor);
            if (!(t.Flags & UnionType))
            {
                for (Id i = t.Last; i && !w.Status; i = w.Names[i].Previous)
                {
                    const auto& field = w.Names[i];
                    if (field.VirtualBase || !Nontrivial(w, field.TypeId)) continue;
                    Emit(w, 0x24048b48, 4);
                    Offset(w, field.Offset);
                    Destroy(w, field.TypeId, (field.Flags & SecondaryBase) != 0);
                }
            }
            if (t.Base && !t.VirtualBase && Nontrivial(w, t.Base))
            {
                Emit(w, 0x24048b48, 4);
                Destroy(w, t.Base, true);
            }
            // Only the most-derived object owns the shared subobjects.
            for (Id i = base ? 0 : t.VirtualTail; i && !w.Status; i = w.Names[i].Previous)
            {
                const auto& entry = w.Names[i];
                if (!Nontrivial(w, entry.TypeId)) continue;
                Emit(w, 0x24048b48, 4);
                Offset(w, entry.Offset);
                Destroy(w, entry.TypeId, true);
            }
        }
        Pop(w, 0);
    }

    auto Track(Workspace& w, Id local) noexcept -> void
    {
        if (!Nontrivial(w, w.Names[local].TypeId)) return;
        if (w.CleanupCount == 4096)
        {
            Limit(w, "too many live destructors");
            return;
        }
        w.Cleanups[w.CleanupCount++] = local;
    }

    // The producer of a record may be elided into the final destination.
    // All other materialized values belong to their full expression.
    // Conditional producers need one bit of liveness each, since the
    // corresponding branch might never execute. Reuse guard slots across
    // expressions and emit the initialization only for functions using them.
    auto BeginLifetimes(Workspace& w) noexcept -> void
    {
        w.TemporaryCount = 0;
        w.ConditionalDepth = 0;
        w.Destination = 0;
        w.Extending = 0;
        w.GuardCount = 0;
        w.GuardPatch = w.CodeSize;
        Emit(w, 0x441f0f, 5); // five-byte nop
    }

    auto GuardValue(Workspace& w, Id slot, Id value) noexcept -> void
    {
        Emit(w, 0x85c6, 2); // mov byte ptr [rbp-slot],value
        Emit(w, 0u - slot, 4);
        One(w, static_cast<Byte>(value));
    }

    auto EndLifetimes(Workspace& w) noexcept -> void
    {
        if (w.Status || !w.GuardCount) return;
        // No ABI registers or flags are clobbered by the local stub.
        w.Image[w.GuardPatch] = 0xe8;
        Little(w.Image + w.GuardPatch + 1, w.CodeSize - w.GuardPatch - 5, 4);
        for (Id i = 0; i < w.GuardCount; ++i) GuardValue(w, w.GuardSlots[i], 0);
        One(w, 0xc3);
    }

    auto Materialize(Workspace& w, Id id) noexcept -> void
    {
        const auto& node = w.Tree[id];
        if (!node.Slot || w.Destination == id || !Nontrivial(w, node.TypeId)) return;
        if (w.Extending == id)
        {
            Id local = Declare(w, w.ScopeId, 0, Local, node.TypeId, 0);
            w.Names[local].Offset = node.Slot;
            Track(w, local);
            return;
        }
        if (w.TemporaryCount >= 4096)
        {
            Limit(w, "too many temporaries in a full expression");
            return;
        }
        Id guard = 0;
        if (w.ConditionalDepth)
        {
            // A full expression can be evaluated repeatedly in a loop.
            while (w.GuardCount <= w.TemporaryCount)
                w.GuardSlots[w.GuardCount++] = FrameSpace(w, Boolean);
            guard = w.GuardSlots[w.TemporaryCount];
            GuardValue(w, guard, 1);
        }
        w.Temporaries[w.TemporaryCount++] = Materialized{id, guard};
    }

    auto FinishExpression(Workspace& w, bool preserve = false) noexcept -> void
    {
        if (!w.TemporaryCount || w.Status) return;
        if (preserve) Push(w);
        while (w.TemporaryCount && !w.Status)
        {
            const auto& temp = w.Temporaries[--w.TemporaryCount];
            const auto& node = w.Tree[temp.Object];
            Id skip = 0;
            if (temp.Guard)
            {
                skip = LabelId(w);
                Emit(w, 0xbd80, 2);
                Emit(w, 0u - temp.Guard, 4);
                One(w, 0);
                Emit(w, 0x840f, 2);
                Relative(w, skip);
                GuardValue(w, temp.Guard, 0);
            }
            FrameAddress(w, node.Slot);
            Destroy(w, node.TypeId);
            if (skip) Here(w, skip);
        }
        if (preserve) Pop(w, 0);
    }

    constexpr Id CatchCleanup = 0x80000000u;

    auto ReleaseException(Workspace& w, Id id) noexcept -> void
    {
        if (w.Rethrowing == id) return;
        const auto& handler = w.Handlers[id];
        if (!w.ReleaseException) w.ReleaseException = LabelId(w);
        Id pad = w.Depth & 1;
        AdjustStack(w, pad, true);
        Emit(w, 0xbd8b48, 3); // mov rdi,[rbp-object]
        Emit(w, 0u - handler.Object, 4);
        Emit(w, 0x958b, 2); // mov edx,[rbp-type]
        Emit(w, 0u - handler.TypeSlot, 4);
        One(w, 0xe8);
        Relative(w, w.ReleaseException);
        AdjustStack(w, pad, false);
    }

    // A branch emits the cleanups on its own edge without consuming the
    // lexical stack. Another path may still use any of these objects.
    auto Cleanup(Workspace& w, Id depth, bool leave) noexcept -> void
    {
        Id i = w.CleanupCount;
        while (i > depth && !w.Status)
        {
            Id local = w.Cleanups[--i];
            if (local & CatchCleanup)
            {
                ReleaseException(w, local & ~CatchCleanup);
                continue;
            }
            if (!local)
            {
                // The catch parameter is owned by the exception runtime.
                Id pad = w.Depth & 1;
                AdjustStack(w, pad, true);
                One(w, 0xe8);
                Relative(w, w.EndCatch);
                AdjustStack(w, pad, false);
                continue;
            }
            const auto& object = w.Names[local];
            FrameAddress(w, object.Offset);
            Destroy(w, object.TypeId);
        }
        if (leave) w.CleanupCount = depth;
    }
}
