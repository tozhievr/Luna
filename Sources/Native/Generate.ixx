/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.ByteSearch;

export namespace luna::native
{
    auto Generate(Workspace& w, Id id) noexcept -> void;
    auto TakeElement(Workspace& w, Id type, Id& next) noexcept -> Id;
    auto Initialize(Workspace& w, Id type, Id init, bool zero, bool base = false) noexcept -> void;

    auto PrepareAwaiter(Workspace& w, Id local, Id init) noexcept -> void
    {
        const auto& object = w.Names[local];
        FrameAddress(w, object.Offset);
        Initialize(w, object.TypeId, init, true);
        Track(w, local);
    }

    auto DestroyCoroutine(Workspace& w) noexcept -> void
    {
        Cleanup(w, w.Active.Retained, false);
        Id promise = w.Active.Promise;
        Id type = Plain(w, w.Names[promise].TypeId);
        if (Nontrivial(w, type))
        {
            Emit(w, 0x858b48, 3);
            Emit(w, 0u - w.Names[promise].Offset, 4);
            Destroy(w, type);
        }
        Id live = w.CleanupCount;
        w.CleanupCount = w.Active.Retained;
        Cleanup(w, 0, false);
        w.CleanupCount = live;
        CloseFrame(w);
    }

    auto Suspend(Workspace& w, const Suspension& a) noexcept -> void
    {
        Id depth = w.CleanupCount;
        if (a.Object) PrepareAwaiter(w, a.Object, a.Source);
        PrepareAwaiter(w, a.Awaiter, a.Prepare);
        Id ready = LabelId(w);
        Id cancel = LabelId(w);
        Id resume = a.Final ? 0 : LabelId(w);
        Generate(w, a.Ready);
        Branch(w, ready, true);
        Id slots = w.Depth;
        Id spill = SaveTemporaries(w, slots);
        InstallSuspension(w, resume, cancel);
        Generate(w, a.Suspend);
        Id result = w.Tree[a.Suspend].TypeId;
        if (result == Boolean) Branch(w, ready, false);
        AdjustStack(w, slots, false);
        if (w.Shapes[result].Kind == RecordType)
        {
            // Symmetric transfer releases the current call frame before
            // entering the continuation, even for a long chain of awaits.
            Emit(w, 0x388b48, 3); // mov rdi,[rax]
            One(w, 0x5d);
            Emit(w, 0x27ff, 2); // jmp [rdi]
        }
        else if (result == VoidType || result == Boolean) Emit(w, 0xc35d, 2);
        else Fail(w, "invalid await_suspend return type");

        Here(w, cancel);
        RestoreFrame(w);
        DestroyCoroutine(w);
        if (resume)
        {
            Here(w, resume);
            RestoreFrame(w);
            ReloadTemporaries(w, slots, spill);
        }
        else w.Depth = slots;
        Here(w, ready);
        Generate(w, a.Resume);
        if (w.CleanupCount > depth)
        {
            Push(w);
            Cleanup(w, depth, true);
            Pop(w, 0);
        }
    }

    // Array bounds are evaluated exactly once. Reject overflow before the
    // allocator sees a wrapped size. Only arrays with destructors need a
    // cookie, which sits immediately before the aligned first element.
    auto AllocateStorage(Workspace& w, const Node& node) noexcept -> void
    {
        Id type = w.Shapes[node.TypeId].Base;
        Id bytes = w.Shapes[type].Size;
        Id end = LabelId(w);
        if (node.Third)
        {
            Generate(w, node.Third);
            Emit(w, 0x858948, 3);
            Emit(w, 0u - node.Slot, 4);
            Id invalid = 0;
            if (w.Tree[node.Right].Third)
            {
                invalid = LabelId(w);
                Emit(w, 0x3d48, 2); // cmp rax, explicit element count
                Emit(w, w.Tree[node.Right].Third, 4);
                Emit(w, 0x820f, 2);
                Relative(w, invalid);
            }
            Emit(w, 0xb948, 2);
            Emit(w, (~0ull - node.Value) / bytes, 8);
            Emit(w, 0xc83948, 3); // cmp rax,rcx
            Id valid = LabelId(w);
            Emit(w, 0x860f, 2);
            Relative(w, valid);
            if (invalid) Here(w, invalid);
            if (w.Routines[w.Tree[node.Left].Left].Flags & NoThrow)
            {
                LoadValue(w, 0);
                Jump(w, end);
            }
            else Emit(w, 0x0b0f, 2);
            Here(w, valid);
        }
        Generate(w, node.Left);
        Branch(w, end, false);
        if (!node.Third)
        {
            if (node.Right || NeedsInitialization(w, type))
            {
                Id outer = w.AllocationGuard;
                if (node.Value)
                {
                    FrameStore(w, ULong, node.Slot);
                    w.AllocationGuard = static_cast<Id>(node.Value);
                    w.Tree[w.AllocationGuard].Next = outer;
                }
                Push(w);
                Initialize(w, type, node.Right, true);
                Pop(w, 0);
                w.AllocationGuard = outer;
            }
        }
        else
        {
            Emit(w, 0x8d8b48, 3);
            Emit(w, 0u - node.Slot, 4);
            if (node.Value)
            {
                Offset(w, static_cast<Id>(node.Value));
                Emit(w, 0xf8488948, 4);
            }
            if (node.Right || NeedsInitialization(w, type))
            {
                Emit(w, 0xc98548, 3);
                Emit(w, 0x840f, 2);
                Relative(w, end);
                Push(w);
                // Construct the explicit prefix in source order, then
                // value-initialize the remainder using the saved bound.
                Id clause = w.Tree[node.Right].Left;
                Id done = clause ? LabelId(w) : 0;
                while (clause && !w.Status)
                {
                    Id value = clause;
                    if (w.Tree[node.Right].Flags & Braced) value = TakeElement(w, type, clause);
                    else clause = w.Tree[value].Next;
                    w.Tree[value].Next = 0;
                    Push(w);
                    Initialize(w, type, value, true);
                    Pop(w, 0);
                    Offset(w, bytes);
                    Emit(w, 0x8dff48, 3);
                    Emit(w, 0u - node.Slot, 4);
                }
                if (done)
                {
                    Emit(w, 0x840f, 2);
                    Relative(w, done);
                }
                Id next = LabelId(w);
                Here(w, next);
                Push(w);
                Initialize(w, type, 0, true);
                Pop(w, 0);
                Offset(w, bytes);
                Emit(w, 0x8dff48, 3); // dec qword [rbp-count]
                Emit(w, 0u - node.Slot, 4);
                Emit(w, 0x850f, 2);
                Relative(w, next);
                if (done) Here(w, done);
                Pop(w, 0);
            }
        }
        Here(w, end);
    }

    auto ReleaseStorage(Workspace& w, const Node& node) noexcept -> void
    {
        Id type = w.Shapes[w.Tree[node.Left].TypeId].Base;
        Generate(w, node.Left);
        Id end = LabelId(w);
        Branch(w, end, false);
        if (node.Third && Nontrivial(w, type))
        {
            Id prefix = Align(8, w.Shapes[type].Align);
            Id bytes = w.Shapes[type].Size;
            Push(w);
            Emit(w, 0xf8488b48, 4);
            Emit(w, 0xc96948, 3);
            Emit(w, bytes, 4);
            Emit(w, 0xc80148, 3);
            Id loop = LabelId(w);
            Id done = LabelId(w);
            Here(w, loop);
            Emit(w, 0x24043b48, 4);
            Emit(w, 0x840f, 2);
            Relative(w, done);
            Emit(w, 0x2d48, 2);
            Emit(w, bytes, 4);
            Destroy(w, type);
            Jump(w, loop);
            Here(w, done);
            Pop(w, 0);
            Emit(w, 0x2d48, 2);
            Emit(w, prefix, 4);
        }
        else if (!node.Third && VirtualDestructor(w, type))
        {
            if (w.FrameStates) Fail(w, "virtual deletion requires a CFI signature");
            Id pad = w.Depth & 1;
            AdjustStack(w, pad, true);
            Emit(w, 0x108b48, 3); // mov rdx,[rax]
            Emit(w, 0xe852ff, 3); // call [rdx-24]
            AdjustStack(w, pad, false);
        }
        else if (!node.Third) Destroy(w, type);
        if (node.Slot && !node.Third && VirtualDestructor(w, type))
        {
            Id ordinary = LabelId(w);
            Emit(w, 0x10fa83, 3); // cmp edx,16
            Emit(w, 0x860f, 2);
            Relative(w, ordinary);
            if (!(w.Routines[node.Slot].Flags & MsAbi)) Emit(w, 0xd689, 2); // mov esi,edx
            CallWithObject(w, node.Slot);
            Jump(w, end);
            Here(w, ordinary);
        }
        else if (node.Slot)
        {
            One(w, (w.Routines[node.Slot].Flags & MsAbi) ? 0xba : 0xbe); // mov edx/esi,align
            Emit(w, w.Shapes[type].Align, 4);
        }
        CallWithObject(w, node.Right);
        Here(w, end);
    }

    // Evaluate arguments once, left to right. Reserve the whole outgoing
    // area before evaluation so that nested calls cannot move earlier args.
    // Register arguments are removed from the stack before the call.
    auto PutArgument(Workspace& w, Id slot) noexcept -> void
    {
        Emit(w, 0x24848948, 4); // mov [rsp+disp32],rax
        Emit(w, slot * 8, 4);
    }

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

    auto Terminate(Workspace& w) noexcept -> void
    {
        for (Id i = 1; i <= w.Functions && !w.Status; ++i)
        {
            const auto& fn = w.Routines[i];
            const auto& item = w.Names[fn.SymbolId];
            if (fn.Count || fn.Owner || !fn.Body || item.TypeId != VoidType ||
                !Is(w, item.Name, "terminate") || !Is(w, w.Regions[item.Scope].Owner, "std")) continue;
            One(w, 0xe8);
            Relative(w, Schedule(w, i));
            break;
        }
        Emit(w, 0x0b0f, 2);
    }

    // Direct Native calls may enter after the public entry's R10 reset.
    // R10 points to storage in the nearest handler's frame. EDX is zero
    // on success. An exception returns its address in RAX, type in EDX
    // and size in the upper half of RDX. No process-wide state is used.
    auto ProtectedCall(Workspace& w, const Function& fn) noexcept -> bool
    {
        return w.NativeHandlers && fn.Body && !fn.VirtualSlot &&
            (!(fn.Flags & MsAbi) || (w.Options & WindowsHost)) &&
            !(fn.Flags & (NoThrow | External | Destructor)) && !IsCoroutine(w, fn);
    }

    auto ProtectedEntry(Workspace& w, Function& fn) noexcept -> Id
    {
        if (!fn.ProtectedEntry) fn.ProtectedEntry = LabelId(w);
        return fn.ProtectedEntry;
    }

    auto ExceptionTarget(Workspace& w) noexcept -> void
    {
        if (!w.ActiveHandler)
        {
            Emit(w, 0x958b4c, 3); // mov r10,[rbp-slot]
            Emit(w, 0u - w.ExceptionTarget, 4);
            return;
        }
        auto& handler = w.Handlers[w.ActiveHandler];
        if (!handler.Spill) handler.Spill = ++w.Routines[w.Current].SpillCount;
        if (w.ExceptionSites == 4096)
        {
            Limit(w, "too many protected calls");
            return;
        }
        Emit(w, 0x958d4c, 3); // lea r10,[rbp-area]
        w.ExceptionSpills[w.ExceptionSites++] = ExceptionSpill{w.Current, handler.Spill, w.CodeSize};
        Emit(w, 0, 4);
    }

    // Branch around construction and unwinding of virtual bases in a
    // subobject constructor. The marker belongs to this subobject.
    auto SkipSharedBases(Workspace& w, Id owner) noexcept -> Id
    {
        Id done = LabelId(w);
        FrameLoad(w, ULong, w.Names[w.Self].Offset);
        Emit(w, 0xb880, 2); // cmp byte [rax+marker],0
        Emit(w, w.Shapes[owner].RootMarker, 4);
        One(w, 0);
        Emit(w, 0x840f, 2);
        Relative(w, done);
        return done;
    }

    auto DestroyPrefix(Workspace& w, Id type, Id address, Id last, bool primary,
                       Id shared, bool explicitCtor) noexcept -> void
    {
        for (Id i = last; i && !w.Status; i = w.Names[i].Previous)
        {
            const auto& field = w.Names[i];
            if (field.VirtualBase || !Nontrivial(w, field.TypeId)) continue;
            FrameLoad(w, ULong, address);
            Offset(w, field.Offset);
            Destroy(w, field.TypeId, (field.Flags & SecondaryBase) != 0);
        }
        if (primary)
        {
            FrameLoad(w, ULong, address);
            Destroy(w, w.Shapes[type].Base, true);
        }
        if (shared)
        {
            Id done = explicitCtor ? SkipSharedBases(w, type) : 0;
            for (Id i = shared; i && !w.Status; i = w.Names[i].Previous)
            {
                const auto& entry = w.Names[i];
                if (!Nontrivial(w, entry.TypeId)) continue;
                FrameLoad(w, ULong, address);
                Offset(w, entry.Offset);
                Destroy(w, entry.TypeId, true);
            }
            if (done) Here(w, done);
        }
    }

    auto CancelPartial(Workspace& w, const PartialObject& part) noexcept -> void
    {
        if (!part.Address) return;
        const auto& shape = w.Shapes[part.TypeId];
        if (shape.Kind == RecordType)
        {
            DestroyPrefix(w, part.TypeId, part.Address, part.Last, part.Primary, part.VirtualTail, false);
            return;
        }
        if (!part.Cursor) return;
        // The cursor points at the element whose constructor failed.
        FrameLoad(w, ULong, part.Address);
        Push(w);
        FrameLoad(w, ULong, part.Cursor);
        Id again = LabelId(w);
        Id done = LabelId(w);
        Here(w, again);
        Emit(w, 0x24043b48, 4);
        Emit(w, 0x840f, 2);
        Relative(w, done);
        Emit(w, 0x2d48, 2);
        Emit(w, w.Shapes[shape.Base].Size, 4);
        Destroy(w, shape.Base);
        Jump(w, again);
        Here(w, done);
        Pop(w, 0);
    }

    // On constructor failure the complete object never became live.
    // Unwind its fully initialized subobjects in reverse declaration order.
    auto CancelConstruction(Workspace& w) noexcept -> void
    {
        const auto& fn = w.Routines[w.Current];
        if (!(fn.Flags & Constructor)) return;
        if (fn.Delegates && w.ConstructedBase)
        {
            // The target constructor completed. A throw in the delegating
            // body destroys the whole object, including its destructor body.
            FrameLoad(w, ULong, w.Names[w.Self].Offset);
            if (w.Shapes[fn.Owner].VirtualBases)
            {
                Id nested = SkipSharedBases(w, fn.Owner);
                Id done = LabelId(w);
                Destroy(w, fn.Owner);
                One(w, 0xe9);
                Relative(w, done);
                Here(w, nested);
                Destroy(w, fn.Owner, true);
                Here(w, done);
            }
            else Destroy(w, fn.Owner);
            return;
        }
        DestroyPrefix(w, fn.Owner, w.Names[w.Self].Offset, w.ConstructedField,
                      w.ConstructedBase, w.ConstructedVirtual, true);
    }

    auto RestoreNonvolatile(Workspace& w) noexcept -> void
    {
        if (w.Routines[w.Current].Flags & MsAbi)
        {
            Emit(w, 0xf87d8b48, 4); // mov rdi,[rbp-8]
            Emit(w, 0xf0758b48, 4); // mov rsi,[rbp-16]
        }
    }

    // Release exactly the objects on the exceptional edge. The normal
    // continuation retains its temporaries and its expression stack.
    auto TransferException(Workspace& w, bool delivered = false) noexcept -> void
    {
        const auto& handler = w.Handlers[w.ActiveHandler];
        Id depth = w.Depth;
        AdjustStack(w, depth, false);
        bool cancel = !w.ActiveHandler && (w.ConstructedField || w.ConstructedBase || w.ConstructedVirtual);
        bool partial = false;
        for (Id i = 0; i < w.InitializationDepth; ++i)
            if (w.Partial[i].Address) partial = true;
        if (w.CleanupCount > handler.Depth || w.TemporaryCount || cancel || w.AllocationGuard || partial)
        {
            Push(w);
            One(w, 0x52);
            ++w.Depth;
            // Subobjects still live in the storage guarded by operator delete.
            for (Id i = w.InitializationDepth; i && !w.Status; --i) CancelPartial(w, w.Partial[i - 1]);
            if (w.AllocationGuard)
            {
                // A second exception during unwinding terminates execution.
                Id active = w.ActiveHandler;
                Id target = w.ExceptionTarget;
                Id guard = w.AllocationGuard;
                w.ActiveHandler = 0;
                w.ExceptionTarget = 0;
                w.AllocationGuard = 0;
                for (Id i = guard; i && !w.Status; i = w.Tree[i].Next) Generate(w, i);
                w.AllocationGuard = guard;
                w.ExceptionTarget = target;
                w.ActiveHandler = active;
            }
            Id temporaries = w.TemporaryCount;
            FinishExpression(w);
            w.TemporaryCount = temporaries;
            Cleanup(w, handler.Depth, false);
            if (cancel) CancelConstruction(w);
            Pop(w, 2);
            Pop(w, 0);
        }
        if (w.ActiveHandler) Jump(w, handler.Label);
        else if (!w.ExceptionTarget) Terminate(w);
        else if (delivered)
        {
            RestoreNonvolatile(w);
            Emit(w, 0xc3c9, 2);
        }
        else
        {
            // A rethrow can refer to the current catch's storage. Copy it
            // before releasing this frame. A public entry has no receiver.
            Id uncaught = LabelId(w);
            Emit(w, 0xc68948, 3); // mov rsi,rax
            FrameLoad(w, ULong, w.ExceptionTarget);
            Branch(w, uncaught, false);
            Emit(w, 0xc78948, 3); // mov rdi,rax
            Emit(w, 0xd18948, 3); // mov rcx,rdx
            Emit(w, 0x20e9c148, 4);
            Emit(w, 0xa4f3, 2);
            RestoreNonvolatile(w);
            Emit(w, 0xc3c9, 2);
            Here(w, uncaught);
            Terminate(w);
        }
        w.Depth = depth;
    }

    auto Invoke(Workspace& w, Id id) noexcept -> void
    {
        const auto& node = w.Tree[id];
        const auto& fn = w.Routines[node.Left];
        Id count = fn.Count;
        if (node.Slot) ++count;
        if (node.Third) ++count;
        bool ms = fn.Flags & MsAbi;
        CallLayout layout;
        Id hidden = count - fn.Count;
        Id suffix = 0;
        if (fn.Flags & Variadic)
        {
            suffix = node.Right;
            for (Id i = 0; i < fn.Count; ++i) suffix = w.Tree[suffix].Next;
            for (Id arg = suffix; arg; arg = w.Tree[arg].Next) ++count;
        }
        Classify(w, fn, hidden, layout, suffix);
        if (w.Status) return;
        Id regs = layout.Registers;
        Id padding = (w.Depth + count - regs) & 1;
        Id extra = node.Value ? 1 : 0;
        AdjustStack(w, count + padding + extra, true);
        Id slot = 0;
        if (node.Value)
        {
            Generate(w, static_cast<Id>(node.Value));
            PutArgument(w, 0);
        }
        if (node.Slot)
        {
            FrameAddress(w, node.Slot);
            PutArgument(w, extra + layout.Slot[slot++]);
        }
        if (node.Third)
        {
            Generate(w, node.Third);
            PutArgument(w, extra + layout.Slot[slot++]);
        }
        for (Id argument = node.Right; argument && !w.Status; argument = w.Tree[argument].Next)
        {
            Generate(w, argument);
            PutArgument(w, extra + layout.Slot[slot++]);
        }
        if (slot != count) Fail(w, "inconsistent outgoing argument count");
        if (extra) Pop(w, 11);
        else if (fn.VirtualSlot)
        {
            // Use the saved receiver. Re-evaluating the expression can
            // both change the result and repeat a hardware operation.
            if (node.Slot) Emit(w, 0x08245c8b4cull, 5);
            else Emit(w, 0x241c8b4c, 4);
            Emit(w, 0x1b8b4d, 3);
            Emit(w, 0x9b8b4d, 3);
            Emit(w, (fn.VirtualSlot - 1) * 8, 4);
        }
        LoadRegisters(w, layout, count, ms, fn.Flags & Variadic);
        bool guarded = !extra && (w.ActiveHandler || w.ExceptionTarget) && ProtectedCall(w, fn);
        if (guarded) ExceptionTarget(w);
        Id site = w.CodeSize;
        if (w.FrameStates && (fn.VirtualSlot || (extra && !w.LibraryTarget)))
            Fail(w, "indirect call requires a CFI signature");
        if (extra && w.LibraryTarget)
        {
            // In a closed library the target is a member of a finite set of
            // address-taken functions. Lower the call to a direct dispatch.
            auto& gate = w.Routines[node.Left];
            if (!gate.CallGate)
            {
                gate.CallGate = LabelId(w);
                gate.GateResult = node.TypeId;
            }
            One(w, 0xe8);
            Relative(w, gate.CallGate);
        }
        else if (extra || fn.VirtualSlot) Emit(w, 0xd3ff41, 3); // call r11
        else
        {
            One(w, 0xe8);
            Id target = Schedule(w, node.Left);
            if (guarded) target = ProtectedEntry(w, w.Routines[node.Left]);
            Relative(w, target);
        }
        if (!(fn.Flags & NoThrow)) Landing(w, site);
        AdjustStack(w, count + padding - regs + (ms ? 4 : 0), false);
        if (guarded)
        {
            Id normal = LabelId(w);
            Emit(w, 0xd285, 2); // test edx,edx
            Emit(w, 0x840f, 2);
            Relative(w, normal);
            TransferException(w, true);
            Here(w, normal);
        }
        if (!(node.Flags & LValue) && Floating(node.TypeId)) RealResult(w, node.TypeId);
        else if (!(node.Flags & LValue) && !node.Slot && (extra || !fn.Body))
        {
            if (node.TypeId == Boolean) Emit(w, 0xc0b60f, 3);
            else Normalize(w, node.TypeId);
        }
        if (node.Slot)
        {
            FrameAddress(w, node.Slot);
            Materialize(w, id);
        }
    }

    auto Location(Workspace& w, Id id) noexcept -> void
    {
        const auto& node = w.Tree[id];
        Id type = 0;
        if (node.Op == VariableNode)
        {
            const auto& item = w.Names[node.Left];
            if (item.Kind == Local) FrameAddress(w, item.Offset);
            else StaticAddress(w, GlobalLabel(w, node.Left));
            type = item.TypeId;
        }
        else if (node.Op == MemberNode)
        {
            const auto& field = w.Names[node.Right];
            Generate(w, node.Left);
            Offset(w, field.Offset);
            type = field.TypeId;
        }
        else if (node.Op == IndirectNode) Generate(w, node.Left);
        else if (node.Op == '?')
        {
            Id alternate = LabelId(w);
            Id end = LabelId(w);
            Generate(w, node.Left);
            Branch(w, alternate, false);
            ++w.ConditionalDepth;
            Location(w, node.Right);
            Jump(w, end);
            Here(w, alternate);
            Location(w, node.Third);
            --w.ConditionalDepth;
            Here(w, end);
        }
        else if (node.Op == CallNode) Invoke(w, id);
        else if (node.Op == '=' && w.Shapes[node.TypeId].Kind == RecordType) Generate(w, id);
        else if (node.Op == StringNode) StaticAddress(w, StringData(w, node.Left, node.Right));
        else if (node.Op == TemporaryNode || node.Op == ListNode)
        {
            if (!node.Slot) Fail(w, "missing object storage");
            FrameAddress(w, node.Slot);
            Initialize(w, node.TypeId, node.Op == ListNode ? id : node.Left, true);
            if (node.Op == TemporaryNode && node.Right) Generate(w, node.Right);
            FrameAddress(w, node.Slot);
            Materialize(w, id);
        }
        else Fail(w, "expression has no storage");
        if (w.Shapes[type].Kind == ReferenceType) Fetch(w, type);
    }

    // A list constructor only takes priority if every clause can
    // initialize its element type. Otherwise perform ordinary overload
    // resolution on the original clauses (e.g. a string literal cannot
    // initialize a single char, but it can bind a pointer parameter).
    auto ListElement(Workspace& w, Id element, Id node) noexcept -> bool
    {
        const auto& value = w.Tree[node];
        if (value.Op == ListNode && !value.TypeId) return true;
        Id source = value.TypeId;
        Id actual = Decay(w, source);
        if (actual == element || DerivedFrom(w, actual, element) ||
            w.Shapes[actual].Conversion == element) return true;
        if (w.Shapes[element].Kind == PointerType && value.Op == ImmediateNode &&
            !value.Value && actual != Boolean && !Floating(actual)) return true;
        return Constructible(w, element, &source, 1, false, false);
    }

    // Back initializer_list with a properly aligned local array. The
    // list object is just a view over that array for the duration of the call.
    auto ListArgument(Workspace& w, Id type, Id first) noexcept -> Id
    {
        Id ctor = Find(w, w.Shapes[type].Scope, OperatorBase + '{');
        for (Id id = ctor; id; id = w.Names[id].Next)
        {
            const auto& item = w.Names[id];
            if (item.Name != OperatorBase + '{' || item.Scope != w.Shapes[type].Scope ||
                item.Kind != Routine) continue;
            const auto& fn = w.Routines[item.Offset];
            if (!fn.Count || (fn.Count > 1 && !w.Arguments[fn.First + 1].Init)) continue;
            Id target = Plain(w, w.Arguments[fn.First].TypeId);
            Id instance = w.Shapes[target].Generic;
            if (!instance) continue;
            const auto& generic = w.Instances[instance];
            Id name = w.Names[w.Patterns[generic.PatternId].SymbolId].Name;
            if (!Is(w, name, "initializer_list")) continue;
            if (!generic.KeyCount) continue;
            Id element = static_cast<Id>(generic.Keys[0]);
            Id count = 0;
            Id node = first;
            while (node && ListElement(w, element, node))
            {
                ++count;
                node = w.Tree[node].Next;
            }
            if (node) continue;
            Id storage = ArrayOf(w, element, count);
            Id array = Make(w, ListNode, storage, first);
            w.Tree[array].Slot = FrameSpace(w, storage);
            Id data = Make(w, ReinterpretNode, PointerTo(w, element), array);
            w.Tree[data].Next = Value(w, ULong, count);
            Id list = Make(w, ListNode, target, data);
            w.Tree[list].Slot = FrameSpace(w, target);
            return list;
        }
        if (w.Shapes[type].Inherited) return ListArgument(w, w.Shapes[type].Inherited, first);
        return first;
    }

    // RAX holds the complete object throughout the walk. Each base
    // uses signed displacements relative to its own address, even when
    // a shared subobject is located before it in the complete object.
    auto InstallBaseLinks(Workspace& w, Id root, Id type, Id offset) noexcept -> void
    {
        const auto& shape = w.Shapes[type];
        if (!shape.VirtualBases) return;
        Emit(w, 0x80c6, 2); // mov byte [rax+marker],isRoot
        Emit(w, offset + shape.RootMarker, 4);
        One(w, root == type);
        for (Id i = shape.VirtualBases; i && !w.Status; i = w.Names[i].Member)
        {
            const auto& item = w.Names[i];
            Id target = VirtualPosition(w, root, item.TypeId);
            Emit(w, 0x80c7, 2); // mov dword [rax+slot],displacement
            Emit(w, offset + item.Value, 4);
            Emit(w, target - offset, 4);
        }
        if (shape.Base && !shape.VirtualBase) InstallBaseLinks(w, root, shape.Base, offset);
        for (Id i = shape.First; i && (w.Names[i].Flags & SecondaryBase); i = w.Names[i].Member)
        {
            const auto& field = w.Names[i];
            if (!field.VirtualBase) InstallBaseLinks(w, root, field.TypeId, offset + field.Offset);
        }
    }

    auto CompleteLinks(Workspace& w, Id type) noexcept -> void
    {
        InstallBaseLinks(w, type, type, 0);
        for (Id i = w.Shapes[type].VirtualBases; i && !w.Status; i = w.Names[i].Member)
            InstallBaseLinks(w, type, w.Names[i].TypeId, w.Names[i].Offset);
    }

    auto InitializeMember(Workspace& w, const Symbol& field, Id value, bool zero) noexcept -> void
    {
        if (!field.BitWidth)
        {
            Initialize(w, field.TypeId, value, zero, (field.Flags & SecondaryBase) != 0);
            return;
        }
        if (w.Tree[value].Op == ListNode)
        {
            value = w.Tree[value].Left;
            if (w.Tree[value].Next) Fail(w, "too many bit-field initializers");
        }
        Push(w);
        if (value) Generate(w, Convert(w, field.TypeId, value));
        else LoadValue(w, 0);
        Pop(w, 7);
        StoreBits(w, field);
    }

    auto InitializeObject(Workspace& w, Id type, Id init, bool zero, bool base) noexcept -> void;

    auto Initialize(Workspace& w, Id type, Id init, bool zero, bool base) noexcept -> void
    {
        if (w.Status) return;
        if (w.InitializationDepth >= 128)
        {
            DisplayType(w, type);
            Say(w, " from ");
            DisplayType(w, w.Tree[init].TypeId);
            Say(w, "\n");
            Limit(w, "initialization recursion limit");
            return;
        }
        w.Partial[w.InitializationDepth] = PartialObject{};
        ++w.InitializationDepth;
        InitializeObject(w, type, init, zero, base);
        --w.InitializationDepth;
    }

    // Bind the already-evaluated address in RAX, so that lowering the
    // individual subobjects cannot repeat calls or indexing side effects.
    auto SaveAddress(Workspace& w, Id type) noexcept -> Id
    {
        Id pointer = PointerTo(w, type);
        Id id = Declare(w, w.ScopeId, 0, Local, pointer, 0);
        Id slot = FrameSpace(w, pointer);
        w.Names[id].Offset = slot;
        Emit(w, 0x858948, 3);
        Emit(w, 0u - slot, 4);
        return id;
    }

    auto Subobject(Workspace& w, Id owner, Id type, Id offset) noexcept -> Id
    {
        Id value = Variable(w, owner);
        Id pointer = PointerTo(w, type);
        auto address = Make(w, offset ? AdjustNode : ReinterpretNode, pointer, value, offset);
        return Dereference(w, address);
    }

    auto MemberTransfer(Workspace& w, Id dest, Id src, Id type, Id offset,
                        bool moving, bool assign) noexcept -> void
    {
        Id target = Subobject(w, dest, type, offset);
        Id value = Subobject(w, src, type, offset);
        if (moving) w.Tree[value].Flags |= Expiring;
        if (assign) Generate(w, Combine(w, '=', target, value));
        else
        {
            Location(w, target);
            Initialize(w, type, value, true);
        }
    }

    // Only adjacent trivial members may be combined into a byte copy.
    // In particular an aggregate containing vector or unique_ptr must
    // transfer each owner's storage before the old aggregate is destroyed.
    auto TrivialRange(Workspace& w, Id dest, Id src, Id first, Id end) noexcept -> void
    {
        if (end <= first) return;
        Generate(w, Variable(w, src));
        Offset(w, first);
        Push(w);
        Generate(w, Variable(w, dest));
        Offset(w, first);
        Emit(w, 0xc78948, 3);
        Pop(w, 6);
        FixedBytes(w, end - first, false);
    }

    // Copy only the non-virtual portion of this subobject. The destination
    // may belong to a different complete type and must keep its own links.
    auto TransferPrefix(Workspace& w, Id dest, Id src, Id type, Id offset,
                        bool moving, bool assign) noexcept -> void
    {
        const auto& shape = w.Shapes[type];
        if (!shape.VirtualBases)
        {
            if (TrivialCopy(w, type)) TrivialRange(w, dest, src, offset, offset + shape.Size);
            else MemberTransfer(w, dest, src, type, offset, moving, assign);
            return;
        }
        if (shape.Base && !shape.VirtualBase)
            TransferPrefix(w, dest, src, shape.Base, offset, moving, assign);
        for (Id id = shape.First; id && !w.Status; id = w.Names[id].Member)
        {
            const auto& field = w.Names[id];
            if (field.VirtualBase) continue;
            Id part = offset + field.Offset;
            if (field.Flags & SecondaryBase)
                TransferPrefix(w, dest, src, field.TypeId, part, moving, assign);
            else if (w.Shapes[field.TypeId].Kind == ReferenceType || TrivialCopy(w, field.TypeId))
                TrivialRange(w, dest, src, part, part + w.Shapes[field.TypeId].Size);
            else MemberTransfer(w, dest, src, field.TypeId, part, moving, assign);
        }
    }

    auto SharedAddress(Workspace& w, Id object, Id slot) noexcept -> Id
    {
        Id type = w.Names[slot].TypeId;
        Id address = Make(w, AdjustNode, PointerTo(w, type), Variable(w, object), 0);
        w.Tree[address].Value = slot;
        Generate(w, address);
        return SaveAddress(w, type);
    }

    auto ImplicitTransfer(Workspace& w, Id type, Id init, bool assign, bool base = false) noexcept -> void
    {
        const auto& shape = w.Shapes[type];
        Push(w);
        Id dest = SaveAddress(w, type);
        if (shape.VirtualBases && !base && !assign) CompleteLinks(w, type);
        Generate(w, init);
        Id src = SaveAddress(w, type);
        bool moving = !Stable(w, init);
        if (shape.VirtualBases)
        {
            for (Id i = base ? 0 : shape.VirtualBases; i && !w.Status; i = w.Names[i].Member)
            {
                Id target = SharedAddress(w, dest, i);
                Id source = SharedAddress(w, src, i);
                TransferPrefix(w, target, source, w.Names[i].TypeId, 0, moving, assign);
            }
            TransferPrefix(w, dest, src, type, 0, moving, assign);
        }
        else if (shape.Kind == ArrayType)
        {
            // Emit one loop body even for large arrays of owning objects.
            if (shape.Count)
            {
                Offset(w, shape.Size);
                Push(w);
                Id again = LabelId(w);
                Here(w, again);
                MemberTransfer(w, dest, src, shape.Base, 0, moving, assign);
                Id size = w.Shapes[shape.Base].Size;
                Generate(w, Variable(w, dest));
                Offset(w, size);
                Emit(w, 0x858948, 3);
                Emit(w, 0u - w.Names[dest].Offset, 4);
                Generate(w, Variable(w, src));
                Offset(w, size);
                Emit(w, 0x858948, 3);
                Emit(w, 0u - w.Names[src].Offset, 4);
                Emit(w, 0x24043b48, 4);
                Emit(w, 0x850f, 2);
                Relative(w, again);
                Pop(w, 0);
            }
        }
        else
        {
            Id first = 0;
            if (shape.Base && !TrivialCopy(w, shape.Base))
            {
                MemberTransfer(w, dest, src, shape.Base, 0, moving, assign);
                first = w.Shapes[shape.Base].Size;
            }
            for (Id id = shape.First; id && !w.Status; id = w.Names[id].Member)
            {
                const auto& field = w.Names[id];
                const auto& part = w.Shapes[field.TypeId];
                if (part.Kind == ReferenceType || TrivialCopy(w, field.TypeId)) continue;
                TrivialRange(w, dest, src, first, field.Offset);
                MemberTransfer(w, dest, src, field.TypeId, field.Offset, moving, assign);
                first = field.Offset + part.Size;
            }
            TrivialRange(w, dest, src, first, shape.Size);
        }
        Pop(w, 0);
    }

    // Build an implicit braced list only when several initializer clauses
    // belong to one aggregate. A named object or a string remains one value.
    auto TakeElement(Workspace& w, Id type, Id& next) noexcept -> Id
    {
        Id current = next;
        const auto& node = w.Tree[current];
        const auto& shape = w.Shapes[type];
        if (!current || node.Op == ListNode || node.Op == DesignatedNode ||
            node.TypeId == type || w.Shapes[node.TypeId].Conversion == type ||
            (shape.Kind == ArrayType && CharacterArray(shape.Base) && node.Op == StringNode) || !AggregateElements(w, type))
        {
            next = node.Next;
            return current;
        }
        Id first = 0;
        Id last = 0;
        Id field = shape.First;
        for (Id i = 0; next && !w.Status && (field || i < shape.Count); ++i)
        {
            Id member = field ? w.Names[field].TypeId : shape.Base;
            Id value = TakeElement(w, member, next);
            AppendNode(w, first, last, value);
            if (field) field = w.Names[field].Member;
        }
        if (last) w.Tree[last].Next = 0;
        return Make(w, ListNode, 0, first);
    }

    auto InitializeObject(Workspace& w, Id type, Id init, bool zero, bool base) noexcept -> void
    {
        if (w.Status) return;
        const auto& shape = w.Shapes[type];
        bool list = w.Tree[init].Op == ListNode;
        bool aggregate = shape.Kind == RecordType || shape.Kind == ArrayType;
        if (shape.Kind == ArrayType && CharacterArray(shape.Base))
        {
            // The optional braces surround the initializer for the entire
            // character array. Copy exactly the literal including its null
            // terminator. A wider destination must never read adjacent data.
            Id source = list ? w.Tree[init].Left : init;
            if (w.Tree[source].Op == StringNode)
            {
                Id literal = w.Tree[source].TypeId;
                Id bytes = w.Shapes[literal].Size;
                if (bytes > shape.Size || (list && w.Tree[source].Next) ||
                    w.Shapes[w.Shapes[literal].Base].Size != w.Shapes[shape.Base].Size)
                {
                    Fail(w, "string exceeds array bound or has trailing initializers");
                    return;
                }
                Push(w);
                Generate(w, source);
                Pop(w, 7);
                Store(w, literal);
                if (bytes < shape.Size)
                {
                    Push(w);
                    Offset(w, bytes);
                    Clear(w, shape.Size - bytes);
                    Pop(w, 0);
                }
                return;
            }
        }
        if (list && shape.Kind == RecordType && w.Tree[init].Left)
        {
            Id only = w.Tree[init].Left;
            if (!w.Tree[only].Next && (SameValueType(w, w.Tree[only].TypeId, type) ||
                w.Shapes[w.Tree[only].TypeId].Conversion == type))
            {
                init = only;
                list = false;
            }
        }
        if (shape.Kind == RecordType && init && w.Shapes[w.Tree[init].TypeId].Conversion == type)
        {
            const auto& source = w.Shapes[w.Tree[init].TypeId];
            Id method = Find(w, source.Scope, ConversionBase + type);
            init = Call(w, method, AddressOf(w, init), 0);
            list = false;
        }
        if (shape.Kind == RecordType && w.Tree[init].Op == '?' &&
            SameValueType(w, w.Tree[init].TypeId, type) && Nontrivial(w, type))
        {
            // A conditional can choose a borrowed lvalue on one side and a
            // prvalue on the other. Initialize in the selected arm so only
            // the borrowed value is copied and only the prvalue is elided.
            Id otherwise = LabelId(w);
            Id done = LabelId(w);
            Push(w);
            Generate(w, w.Tree[init].Left);
            Branch(w, otherwise, false);
            ++w.ConditionalDepth;
            Emit(w, 0x24048b48, 4);
            Initialize(w, type, w.Tree[init].Right, zero, base);
            Jump(w, done);
            Here(w, otherwise);
            Emit(w, 0x24048b48, 4);
            Initialize(w, type, w.Tree[init].Third, zero, base);
            --w.ConditionalDepth;
            Here(w, done);
            Pop(w, 0);
            return;
        }
        if (shape.Kind == RecordType && shape.Constructor && init && !list &&
            SameValueType(w, w.Tree[init].TypeId, type) && (w.Tree[init].Flags & LValue))
        {
            // A named object owns its storage. Copying its bytes into a
            // placement-new destination would leave both destructors with
            // the same allocation. A prvalue can still be elided.
            Id method = Find(w, shape.Scope, OperatorBase + '{');
            Id next = w.Tree[init].Next;
            w.Tree[init].Next = 0;
            Id ctor = Select(w, method, init, false);
            const auto& fn = w.Routines[ctor];
            if (ctor && fn.Count && !(fn.Flags & Defaulted) &&
                SameValueType(w, Plain(w, w.Arguments[fn.First].TypeId), type))
            {
                init = Make(w, ListNode, type, init);
                list = true;
            }
            else w.Tree[init].Next = next;
        }
        // A constructor template has no routine until its arguments have
        // been deduced. It still participates in copy-initialization.
        Id declared = shape.Kind == RecordType && init ? Find(w, shape.Scope, OperatorBase + '{') : 0;
        bool generic = w.Names[declared].Kind == GenericFunction && w.Names[declared].Scope == shape.Scope;
        if (shape.Kind == RecordType && (shape.Constructor || shape.Inherited || generic) && init &&
            w.Tree[init].TypeId && !SameValueType(w, w.Tree[init].TypeId, type) &&
            !DerivedFrom(w, w.Tree[init].TypeId, type))
        {
            // A converting constructor initializes the destination in place.
            // A scalar or string literal cannot be copied as a whole record.
            Id arg = init;
            w.Tree[arg].Next = 0;
            init = Make(w, ListNode, type, arg);
            list = true;
        }
        if (shape.Kind == RecordType && init && !list)
        {
            Id source = w.Tree[init].TypeId;
            if (!SameValueType(w, source, type) && DerivedFrom(w, source, type))
            {
                if (!CheckBasePath(w, source, type)) return;
                init = Dereference(w, AdjustPointer(w, AddressOf(w, init), type));
            }
        }
        if (aggregate && init && !list && SameValueType(w, w.Tree[init].TypeId, type) &&
            (w.Tree[init].Flags & LValue) && !(shape.Flags & UnionType) &&
            !TrivialCopy(w, type))
        {
            ImplicitTransfer(w, type, init, false, base);
            return;
        }
        if (shape.Kind == ReferenceType && list && !w.Tree[init].TypeId &&
            w.Shapes[shape.Base].Kind == RecordType)
        {
            Id first = w.Tree[init].Left;
            if (!first || w.Tree[first].Next || !DerivedFrom(w, w.Tree[first].TypeId, shape.Base))
            {
                w.Tree[init].TypeId = shape.Base;
                w.Tree[init].Slot = FrameSpace(w, shape.Base);
            }
        }
        if (!aggregate && list && !(shape.Kind == ReferenceType && w.Tree[init].TypeId))
        {
            init = w.Tree[init].Left;
            if (w.Tree[init].Next) Fail(w, "too many scalar initializers");
        }
        if ((!aggregate && init) || (aggregate && init && !list))
        {
            Push(w);
            if (shape.Kind == ReferenceType || shape.Kind == PointerType)
                Generate(w, Convert(w, type, init));
            else
            {
                Id outer = w.Destination;
                if (aggregate) w.Destination = init;
                Generate(w, aggregate ? init : Scalar(w, init));
                w.Destination = outer;
            }
            if (!aggregate && shape.Kind != ReferenceType) Cast(w, w.Tree[init].TypeId, type);
            Pop(w, 7);
            Store(w, type);
            return;
        }
        if (!aggregate)
        {
            if (zero) Clear(w, shape.Size);
            return;
        }
        Push(w);
        if (zero && !EmptyObject(shape)) Clear(w, base ? BaseExtent(shape) : shape.Size);
        if (shape.VirtualBases && !base)
        {
            Emit(w, 0x24048b48, 4); // reload complete object
            CompleteLinks(w, type);
        }
        Id next = w.Tree[init].Left;
        bool construct = !(list && (w.Tree[init].Flags & Evaluated)) &&
            (shape.Constructor != 0 || (next && generic));
        if (shape.DispatchCount)
        {
            if (!base && AbstractClass(w, type))
            {
                Fail(w, "cannot instantiate abstract class");
                return;
            }
            Emit(w, 0x243c8b48, 4);
            StaticAddress(w, DispatchTable(w, type));
            Store(w, ULong);
        }
        if (construct && next && (w.Tree[init].Flags & Braced))
            next = ListArgument(w, type, next);
        if (construct && !next)
        {
            Id ctor = Select(w, Find(w, shape.Scope, OperatorBase + '{'), 0);
            if (w.Routines[ctor].Flags & Defaulted) construct = false;
        }
        auto& part = w.Partial[w.InitializationDepth - 1];
        if (!construct && (w.ActiveHandler || w.ExceptionTarget) && Nontrivial(w, type))
        {
            part.TypeId = type;
            part.Address = FrameSpace(w, ULong);
            Emit(w, 0x24048b48, 4);
            FrameStore(w, ULong, part.Address);
            if (shape.Kind == ArrayType) part.Cursor = FrameSpace(w, ULong);
        }
        if (!construct && !base && shape.VirtualBases)
        {
            for (Id i = shape.VirtualBases; i && !w.Status; i = w.Names[i].Member)
            {
                const auto& entry = w.Names[i];
                if (NeedsInitialization(w, entry.TypeId))
                {
                    Emit(w, 0x24048b48, 4);
                    Offset(w, entry.Offset);
                    Initialize(w, entry.TypeId, 0, false, true);
                }
                part.VirtualTail = i;
            }
        }
        if (construct)
        {
            Id temp = FrameSpace(w, PointerTo(w, type));
            Emit(w, 0x24048b48, 4); // reload destination
            Emit(w, 0x858948, 3);
            Emit(w, 0u - temp, 4);
            Id symbol = Declare(w, w.ScopeId, 0, Local, PointerTo(w, type), 0);
            w.Names[symbol].Offset = temp;
            Id constructor = Find(w, shape.Scope, OperatorBase + '{');
            Id parent = shape.Inherited;
            while (parent && !Select(w, constructor, next, false))
            {
                constructor = Find(w, w.Shapes[parent].Scope, OperatorBase + '{');
                parent = w.Shapes[parent].Inherited;
            }
            Id call = Call(w, constructor, Variable(w, symbol), next);
            if (w.Tree[call].Op == ListNode && (w.Tree[call].Flags & Evaluated))
            {
                // The immediate constructor already ran in the constant
                // evaluator. Write its field values into the destination.
                Pop(w, 0);
                Initialize(w, type, call, false, base);
                return;
            }
            Generate(w, call);
            next = 0;
        }
        else if (shape.Kind == RecordType)
        {
            if (shape.Base && !shape.VirtualBase && (next || NeedsInitialization(w, shape.Base)))
            {
                Emit(w, 0x24048b48, 4);
                Id parent = next;
                if (next && shape.Inherited)
                {
                    // Pass the entire argument list to the base constructor.
                    // Derived members still receive their own initializers.
                    parent = Make(w, ListNode, shape.Base, next);
                    w.Tree[parent].Flags = w.Tree[init].Flags;
                    next = 0;
                }
                else if (w.Tree[next].Op == DesignatedNode)
                {
                    Id end = archives.Draft ? CheckList(w, shape.Base, next, false) : next;
                    Id first = end == next ? 0 : next;
                    if (first)
                    {
                        Id last = first;
                        while (w.Tree[last].Next != end) last = w.Tree[last].Next;
                        w.Tree[last].Next = 0;
                    }
                    parent = Make(w, ListNode, shape.Base, first);
                    next = end;
                }
                else if (next) next = w.Tree[next].Next;
                Initialize(w, shape.Base, parent, false, true);
                if (shape.DispatchCount)
                {
                    Emit(w, 0x243c8b48, 4);
                    StaticAddress(w, DispatchTable(w, type));
                    Store(w, ULong);
                }
            }
            part.Primary = shape.Base && !shape.VirtualBase;
            Id receiver = 0;
            for (Id id = shape.First; id && !w.Status; id = w.Names[id].Member)
            {
                if (w.Names[id].VirtualBase) continue;
                Id selected = id;
                if (w.Tree[next].Op == DesignatedNode && w.Names[id].AnonymousUnion)
                {
                    Id alias = Find(w, shape.Scope, w.Tree[next].Right);
                    if (w.Names[alias].AnonymousUnion == id) selected = alias;
                }
                const auto& field = w.Names[selected];
                Id value = 0;
                if (w.Tree[next].Op == DesignatedNode)
                {
                    if (w.Tree[next].Right == field.Name)
                    {
                        value = w.Tree[next].Left;
                        next = w.Tree[next].Next;
                    }
                    else if (shape.Flags & UnionType) continue;
                }
                else if (next) value = TakeElement(w, field.TypeId, next);
                if (!value && !EmptyInitializer(w, field.Init))
                {
                    // A default member initializer may refer to earlier
                    // members of this aggregate, including during new T{}.
                    if (!receiver)
                    {
                        Id pointer = PointerTo(w, type);
                        receiver = Declare(w, w.ScopeId, 0, Local, pointer, 0);
                        w.Names[receiver].Offset = FrameSpace(w, pointer);
                        Emit(w, 0x24048b48, 4);
                        Emit(w, 0x858948, 3);
                        Emit(w, 0u - w.Names[receiver].Offset, 4);
                    }
                    Id outer = w.Self;
                    w.Self = receiver;
                    value = DefaultExpression(w, field.Init, field.Scope, field.ModuleId);
                    w.Self = outer;
                }
                else if (!value && !NeedsInitialization(w, field.TypeId))
                {
                    part.Last = id;
                    continue;
                }
                Emit(w, 0x24048b48, 4);
                Offset(w, field.Offset);
                InitializeMember(w, field, value, false);
                part.Last = id;
                if (shape.Flags & UnionType) break;
            }
        }
        else
        {
            Id i = 0;
            for (; i < shape.Count && next && !w.Status; ++i)
            {
                Emit(w, 0x24048b48, 4);
                Offset(w, i * w.Shapes[shape.Base].Size);
                Id value = TakeElement(w, shape.Base, next);
                if (part.Cursor) FrameStore(w, ULong, part.Cursor);
                Initialize(w, shape.Base, value, false);
            }
            if (i < shape.Count && NeedsInitialization(w, shape.Base))
            {
                // Arrays of nontrivial elements need an actual loop, even
                // when aggregate initialization supplies no explicit values.
                Emit(w, 0x24048b48, 4);
                Offset(w, shape.Size);
                Push(w);
                Emit(w, 0x0824448b48ull, 5);
                Offset(w, i * w.Shapes[shape.Base].Size);
                Id again = LabelId(w);
                Here(w, again);
                if (part.Cursor) FrameStore(w, ULong, part.Cursor);
                Push(w);
                Initialize(w, shape.Base, 0, false);
                Pop(w, 0);
                Offset(w, w.Shapes[shape.Base].Size);
                Emit(w, 0x24043b48, 4);
                Emit(w, 0x850f, 2);
                Relative(w, again);
                Pop(w, 0);
            }
        }
        if (next) Fail(w, "too many aggregate initializers");
        Pop(w, 0);
    }

    auto RealArgument(Workspace& w, Id id, Id type) noexcept -> void
    {
        Generate(w, id);
        Cast(w, Decay(w, w.Tree[id].TypeId), type);
    }

    auto FusedExpression(Workspace& w, const Node& node) noexcept -> bool
    {
        bool explicitFma = node.Op == FmaNode;
        Id type = explicitFma ? node.TypeId : node.Third;
        if (!explicitFma && ((node.Op != '+' && node.Op != '-') || !CanContract(w, type))) return false;
        bool first = explicitFma || TypedProduct(w, node.Left, type);
        if (!first && !TypedProduct(w, node.Right, type)) return false;
        const auto& product = explicitFma ? node : w.Tree[first ? node.Left : node.Right];
        // Keep both intermediate operands live over nested function calls.
        RealArgument(w, first ? product.Left : node.Left, type);
        Push(w);
        RealArgument(w, first ? product.Right : product.Left, type);
        Push(w);
        RealArgument(w, explicitFma ? node.Third : first ? node.Right : product.Right, type);
        Emit(w, 0xd06e0f4866ull, 5); // movq xmm2,rax
        Pop(w, 1);
        Pop(w, 0);
        Emit(w, 0xc96e0f4866ull, 5);
        Emit(w, 0xc06e0f4866ull, 5);
        FusedReal(w, type, node.Op == '-', first);
        RealResult(w, type);
        return true;
    }

    auto FusedAssignment(Workspace& w, const Node& node) noexcept -> bool
    {
        if (node.Op != Compound + '+' && node.Op != Compound + '-') return false;
        const auto& product = w.Tree[node.Right];
        Id type = product.TypeId;
        if (!CanContract(w, type) || !TypedProduct(w, node.Right, type)
            || !Floating(node.TypeId) || Common(w, node.TypeId, type) != type) return false;
        // Evaluate the two factors before the destination and compute its
        // address exactly once, including for a[i++] and volatile objects.
        RealArgument(w, product.Left, type);
        Push(w);
        RealArgument(w, product.Right, type);
        Push(w);
        Location(w, node.Left);
        Push(w);
        FetchObject(w, node.Left, node.TypeId);
        Cast(w, node.TypeId, type);
        Pop(w, 7);
        Pop(w, 2);
        Pop(w, 1);
        Emit(w, 0xd26e0f4866ull, 5); // movq xmm2,rdx
        Emit(w, 0xc96e0f4866ull, 5);
        Emit(w, 0xc06e0f4866ull, 5);
        FusedReal(w, type, node.Op == Compound + '-', false);
        RealResult(w, type);
        Cast(w, type, node.TypeId);
        StoreObject(w, node.Left, node.TypeId);
        return true;
    }

    auto Assignment(Workspace& w, const Node& node) noexcept -> void
    {
        if (FusedAssignment(w, node)) return;
        Id type = node.TypeId;
        if (node.Op == '=' && w.Tree[node.Right].Op != ListNode)
        {
            Id slot = ScalarSlot(w, node.Left);
            if (slot)
            {
                Generate(w, node.Right);
                Normalize(w, type);
                FrameStore(w, type, slot);
                return;
            }
        }
        const auto& shape = w.Shapes[type];
        // In E1 = E2 and E1 op= E2 the right operand is sequenced
        // before the left. Keep it across calls made by the subscript.
        if (node.Op == '=' && shape.Kind != RecordType && shape.Kind != ArrayType &&
            w.Tree[node.Right].Op != ListNode)
        {
            Generate(w, node.Right);
            Push(w);
            Location(w, node.Left);
            Emit(w, 0xc78948, 3); // mov rdi,rax
            Pop(w, 0);
            Normalize(w, type);
            StoreObject(w, node.Left, type);
            return;
        }
        if (node.Op == '=') Location(w, node.Left);
        if (node.Op == '=' && (shape.Kind == RecordType || shape.Kind == ArrayType) &&
            w.Tree[node.Right].Op != ListNode && SameValueType(w, w.Tree[node.Right].TypeId, type) &&
            !(shape.Flags & UnionType) && !TrivialCopy(w, type))
        {
            ImplicitTransfer(w, type, node.Right, true);
            return;
        }
        if (node.Op == '=')
        {
            Push(w);
            if (w.Tree[node.Right].Op == ListNode)
            {
                Id member = BitMember(w, node.Left);
                if (member) InitializeMember(w, w.Names[member], node.Right, true);
                else Initialize(w, type, node.Right, true);
                Pop(w, 0);
                FetchObject(w, node.Left, type);
                return;
            }
            Id outer = w.Destination;
            if (w.Shapes[type].Kind == RecordType) w.Destination = node.Right;
            Generate(w, node.Right);
            w.Destination = outer;
        }
        else
        {
            // E1 op= E2 computes in the promoted arithmetic type and
            // converts only the result back to E1. Keep the address on
            // the stack so a subscript or function call runs just once.
            Id op = node.Op - Compound;
            Id right = Decay(w, w.Tree[node.Right].TypeId);
            bool pointer = w.Shapes[type].Kind == PointerType;
            bool shift = op == ShiftLeft || op == ShiftRight;
            Id operation = Common(w, type, shift ? Int : right);
            Generate(w, node.Right);
            if (pointer && (op == '+' || op == '-'))
                Scale(w, w.Shapes[w.Shapes[type].Base].Size);
            else if (!shift) Cast(w, right, operation);
            Push(w);
            Location(w, node.Left);
            Pop(w, 1);
            Push(w);
            FetchObject(w, node.Left, type);
            Cast(w, type, operation);
            if (Floating(operation))
            {
                RealOperation(w, op, operation);
                Cast(w, operation, type);
            }
            else Calculate(w, op, IsSigned(w, operation));
        }
        if (w.Shapes[type].Kind != RecordType) Normalize(w, type);
        Pop(w, 7);
        StoreObject(w, node.Left, type);
    }

    auto Step(Workspace& w, const Node& node) noexcept -> void
    {
        Location(w, node.Left);
        Emit(w, 0xc78948, 3); // mov rdi,rax
        FetchObject(w, node.Left, node.TypeId);
        if (node.Op == PostfixNode) Push(w);
        if (Floating(node.TypeId))
        {
            // Add one unit of value, not one unit in the representation.
            Emit(w, 0xb948, 2); // mov rcx, encoding of 1.0
            Emit(w, node.TypeId == Float ? 0x3f800000ull : 0x3ff0000000000000ull, 8);
            RealOperation(w, node.Right == PlusPlus ? '+' : '-', node.TypeId);
        }
        else
        {
            Id step = 1;
            const auto& type = w.Shapes[node.TypeId];
            if (type.Kind == PointerType) step = w.Shapes[type.Base].Size;
            Emit(w, node.Right == PlusPlus ? 0x0548 : 0x2d48, 2);
            Emit(w, step, 4);
        }
        Normalize(w, node.TypeId);
        StoreObject(w, node.Left, node.TypeId);
        if (node.Op == PostfixNode) Pop(w, 0);
    }

    auto Arithmetic(Workspace& w, const Node& node) noexcept -> void
    {
        if (FusedExpression(w, node)) return;
        Id a = Decay(w, w.Tree[node.Left].TypeId);
        Id b = Decay(w, w.Tree[node.Right].TypeId);
        bool pa = w.Shapes[a].Kind == PointerType;
        bool pb = w.Shapes[b].Kind == PointerType;
        bool adjust = node.Op == '+' || node.Op == '-';
        Generate(w, node.Left);
        if (adjust && !pa && pb) Scale(w, w.Shapes[w.Shapes[b].Base].Size);
        else Cast(w, a, node.Third);
        if (!pa && !pb && DirectRight(w, node)) return;
        Push(w);
        Generate(w, node.Right);
        if (adjust && pa && !pb) Scale(w, w.Shapes[w.Shapes[a].Base].Size);
        else Cast(w, b, node.Third);
        Emit(w, 0xc18948, 3);
        Pop(w, 0);
        if (Floating(node.Third))
        {
            RealOperation(w, node.Op, node.Third);
            return;
        }
        Calculate(w, node.Op, IsSigned(w, node.Third));
        if (pa && pb && node.Op == '-')
        {
            Id size = w.Shapes[w.Shapes[a].Base].Size;
            if (size != 1)
            {
                One(w, 0xb9);
                Emit(w, size, 4);
                Calculate(w, '/', true);
            }
        }
        if (node.TypeId != Boolean) Normalize(w, node.TypeId);
    }

    auto CastLabel(Workspace& w, Id source, Id target) noexcept -> Id
    {
        for (Id i = 0; i < w.CastCount; ++i)
            if (w.Casts[i].Source == source && w.Casts[i].Destination == target) return w.Casts[i].Label;
        if (w.CastCount == FunctionLimit) return Limit(w, "dynamic_cast table exhausted");
        auto& cast = w.Casts[w.CastCount++];
        cast.Source = source;
        cast.Destination = target;
        cast.Label = LabelId(w);
        return cast.Label;
    }

    auto Generate(Workspace& w, Id id) noexcept -> void
    {
        if (w.Status) return;
        const auto& node = w.Tree[id];
        Id op = node.Op;
        if (op == AwaitNode) Suspend(w, w.Awaits[node.Left]);
        else if (op == NoopNode) NoopHandle(w);
        else if (op == StaticObjectNode) StaticAddress(w, StaticObjectLabel(w, node.Left));
        else if (op == ImmediateNode) LoadValue(w, node.Value);
        else if (op == FunctionNode)
        {
            auto& fn = w.Routines[node.Left];
            fn.AddressTaken = true;
            if (fn.VirtualSlot)
            {
                if (!fn.VirtualThunk) fn.VirtualThunk = LabelId(w);
                StaticAddress(w, fn.VirtualThunk);
            }
            else StaticAddress(w, Schedule(w, node.Left));
        }
        else if (op == AddressNode) Location(w, node.Left);
        else if (op == ListNode || op == TemporaryNode) Location(w, id);
        else if (op == CallNode)
        {
            Invoke(w, id);
            if (node.Flags & LValue) Fetch(w, node.TypeId);
        }
        else if (node.Flags & LValue)
        {
            Id slot = ScalarSlot(w, id);
            if (slot) FrameLoad(w, node.TypeId, slot);
            else
            {
                Location(w, id);
                FetchObject(w, id, node.TypeId);
            }
        }
        else if (op == Population || op == PopulationWide)
        {
            Generate(w, node.Left);
            if (w.Optimization && (w.Features & CpuPopcnt))
            {
                One(w, 0xf3);
                if (op == PopulationWide) One(w, 0x48);
                Emit(w, 0xc0b80f, 3);
                return;
            }
            // Clear the lowest set bit per iteration on baseline x86-64.
            if (op == PopulationWide) One(w, 0x48);
            Emit(w, 0xc289, 2);       // mov edx,eax
            Emit(w, 0xc031, 2);       // xor eax,eax
            Emit(w, 0xd28548, 3);     // test rdx,rdx
            Emit(w, 0x0b74, 2);       // jz done
            Emit(w, 0xff4a8d48, 4);   // lea rcx,[rdx-1]
            Emit(w, 0xc0ff, 2);       // inc eax
            Emit(w, 0xca2148, 3);     // and rdx,rcx
            Emit(w, 0xf575, 2);       // jnz loop
        }
        else if (op == Leading || op == LeadingWide)
        {
            Generate(w, node.Left);
            if (op == LeadingWide) One(w, 0x48);
            Emit(w, 0xc0bd0f, 3);
            Emit(w, op == LeadingWide ? 0x3ff083 : 0x1ff083, 3);
        }
        else if (op == AbsInt)
        {
            Generate(w, node.Left);
            Emit(w, 0xd029d03199ull, 5); // cdq / xor eax,edx / sub eax,edx
            Normalize(w, Int);
        }
        else if (op == Reverse || op == SwapBytes || op == SwapWide)
        {
            Generate(w, node.Left);
            if (op == Reverse)
            {
                // Exchange adjacent bits, pairs and nibbles within each
                // byte. BSWAP then reverses the order of the bytes.
                for (Id bits = 1; bits <= 4; bits *= 2)
                {
                    Id mask = bits == 1 ? 0x55555555u : bits == 2 ? 0x33333333u : 0x0f0f0f0fu;
                    Emit(w, 0xe9c1c189, 4);
                    One(w, static_cast<Byte>(bits));
                    Emit(w, 0xe181, 2);
                    Emit(w, mask, 4);
                    One(w, 0x25);
                    Emit(w, mask, 4);
                    Emit(w, 0xe0c1, 2);
                    One(w, static_cast<Byte>(bits));
                    Emit(w, 0xc809, 2);
                }
            }
            if (op == SwapWide) One(w, 0x48);
            Emit(w, 0xc80f, 2);
        }
        else if (op == CountZeros || op == CountZeros32)
        {
            Generate(w, node.Left);
            if (w.Optimization && (w.Features & CpuBmi)) One(w, 0xf3); // tzcnt
            if (op == CountZeros) One(w, 0x48);
            Emit(w, 0xc0bc0f, 3); // bsf
        }
        else if (op == Fence || op == SignalFence)
        {
            // Native emits memory accesses in order. On x86-64 only a
            // sequentially consistent thread fence needs a hardware barrier.
            // Always evaluate a dynamic order, even for a signal fence.
            const auto& order = w.Tree[node.Left];
            bool dynamic = order.Op != ImmediateNode;
            if (dynamic) Generate(w, node.Left);
            if (op == Fence && (dynamic || order.Value == 5))
            {
                Id done = 0;
                if (dynamic)
                {
                    done = LabelId(w);
                    Emit(w, 0x05f883, 3); // cmp eax,5
                    Emit(w, 0x850f, 2);
                    Relative(w, done);
                }
                Emit(w, 0xf0ae0f, 3);
                if (done) Here(w, done);
            }
        }
        else if (op == AtomicLoad)
        {
            Generate(w, node.Left);
            Fetch(w, node.TypeId);
        }
        else if ((op >= AtomicStore && op <= OrFetch) || op == FetchXor || op == XorFetch)
        {
            Generate(w, node.Left);
            Push(w);
            if (node.Third)
            {
                Generate(w, node.Third);
                Push(w);
            }
            Generate(w, node.Right);
            if (node.Third) Pop(w, 6);
            Pop(w, 7);
            AtomicOperation(w, node);
        }
        else if (op == DestroyNode)
        {
            Generate(w, node.Left);
            Destroy(w, node.Right);
        }
        else if (op == AllocationNode) AllocateStorage(w, node);
        else if (op == DeallocationNode) ReleaseStorage(w, node);
        else if (op == PlacementNode)
        {
            Generate(w, node.Left);
            Push(w);
            Initialize(w, w.Shapes[node.TypeId].Base, node.Right, true);
            Pop(w, 0);
        }
        else if (op == DoneNode || op == ResumeNode || op == DeleteFrameNode)
        {
            // A suspended frame begins with resume and destroy pointers.
            // Final suspend clears the resume pointer.
            Generate(w, node.Left);
            if (op == DoneNode)
            {
                Emit(w, 0x00388348, 4);
                Emit(w, 0xc0940f, 3);
                Emit(w, 0xc0b60f, 3);
            }
            else
            {
                Id pad = w.Depth & 1;
                AdjustStack(w, pad, true);
                Emit(w, 0xc78948, 3);
                if (op == ResumeNode) Emit(w, 0x10ff, 2);
                else Emit(w, 0x0850ff, 3);
                AdjustStack(w, pad, false);
            }
        }
        else if (op == CompareBytesNode || op == FindByteNode)
        {
            Generate(w, node.Left);
            Push(w);
            Generate(w, node.Right);
            Push(w);
            Generate(w, node.Third);
            Emit(w, 0xc18948, 3);
            Pop(w, op == CompareBytesNode ? 7 : 0);
            Pop(w, 6);
            ByteSearch(w, op == CompareBytesNode);
        }
        else if ((op == CopyNode || op == FillNode || op == MoveBytesNode)
            && w.Tree[node.Third].Op == ImmediateNode && TransferWidth(w, w.Tree[node.Third].Value))
        {
            Id bytes = static_cast<Id>(w.Tree[node.Third].Value);
            bool fill = op == FillNode;
            bool zero = fill && w.Tree[node.Right].Op == ImmediateNode && !(w.Tree[node.Right].Value & 255u);
            Generate(w, node.Left);
            Push(w);
            if (!zero) Generate(w, node.Right);
            if (!fill) Emit(w, 0xc68948, 3);
            Pop(w, 7);
            VectorBytes(w, bytes, TransferWidth(w, bytes), fill, zero);
            Emit(w, 0xf88948, 3);
        }
        else if (op == CopyNode || op == FillNode || op == MoveBytesNode)
        {
            Generate(w, node.Left);
            Push(w);
            Generate(w, node.Right);
            Push(w);
            Generate(w, node.Third);
            Emit(w, 0xc18948, 3);
            Pop(w, op == FillNode ? 0 : 6);
            Pop(w, 7);
            Emit(w, 0xfa8948, 3); // mov rdx,rdi
            if (op == MoveBytesNode)
            {
                Id forward = LabelId(w);
                Id done = LabelId(w);
                // Unsigned (dst - src) < count is exactly the overlap
                // requiring a backwards copy. Never leave DF set.
                Emit(w, 0xf88948, 3);
                Emit(w, 0xf02948, 3);
                Emit(w, 0xc83948, 3);
                Emit(w, 0x830f, 2);
                Relative(w, forward);
                Emit(w, 0xff0f7c8d48ull, 5);
                Emit(w, 0xff0e748d48ull, 5);
                Emit(w, 0xfca4f3fd, 4);
                Jump(w, done);
                Here(w, forward);
                Emit(w, 0xa4f3, 2);
                Here(w, done);
            }
            else Emit(w, op == CopyNode ? 0xa4f3 : 0xaaf3, 2);
            Emit(w, 0xd08948, 3);
        }
        else if (op == FrameNode) Emit(w, 0xe88948, 3); // mov rax,rbp
        else if (op == ClockNode)
        {
            Emit(w, 0x310f, 2); // rdtsc
            Emit(w, 0x20e2c148, 4);
            Emit(w, 0xd00948, 3); // combine EDX:EAX
        }
        else if (op == XgetbvNode)
        {
            Generate(w, node.Left);
            Emit(w, 0xd0010fc189ull, 5); // mov ecx,eax; xgetbv
            Emit(w, 0x20e2c148, 4);
            Emit(w, 0xd00948, 3);
        }
        else if (op == CpuIdEaxNode || op == CpuIdEbxNode || op == CpuIdEcxNode)
        {
            Generate(w, node.Left);
            One(w, 0x53); // preserve RBX
            Emit(w, 0xa20fc931, 4); // xor ecx,ecx; cpuid
            if (op == CpuIdEbxNode) Emit(w, 0xd889, 2);
            if (op == CpuIdEcxNode) Emit(w, 0xc889, 2);
            One(w, 0x5b);
        }
        else if (op == ReadPkruNode) Emit(w, 0xee010fc931ull, 5);
        else if (op == WritePkruNode)
        {
            Generate(w, node.Left);
            Emit(w, 0xef010fd231c931ull, 7);
        }
        else if (op == LoadGsNode)
        {
            Generate(w, node.Left);
            Emit(w, 0x008b4865ull, 4); // mov rax, gs:[rax]
        }
        else if (op == HostCallNode)
        {
            Id args[7]{};
            Id count = 0;
            for (Id i = node.Left; i && count < 7; i = w.Tree[i].Next) args[count++] = i;
            bool ms = w.Options & MsAbiHost;
            Id payload = count ? count - 1 : 0;
            Id regs = ms ? 4 : 6;
            Id stacked = payload > regs ? payload - regs : 0;
            Id shadow = ms ? 4 : 0;
            Id outgoing = shadow + stacked;
            Id padding = (w.Depth + count + outgoing) & 1;
            AdjustStack(w, count + outgoing + padding, true);
            for (Id i = 0; i < count; ++i)
            {
                Generate(w, args[i]);
                PutArgument(w, outgoing + i);
            }
            for (Id i = 0; i < payload && i < regs; ++i)
            {
                Emit(w, 0x24848b48, 4);
                Emit(w, (outgoing + i + 1) * 8, 4);
                if (ms)
                {
                    if (i == 0) Emit(w, 0xc18948, 3);
                    else if (i == 1) Emit(w, 0xc28948, 3);
                    else if (i == 2) Emit(w, 0xc08949, 3);
                    else Emit(w, 0xc18949, 3);
                }
                else if (i == 0) Emit(w, 0xc78948, 3);
                else if (i == 1) Emit(w, 0xc68948, 3);
                else if (i == 2) Emit(w, 0xc28948, 3);
                else if (i == 3) Emit(w, 0xc18948, 3);
                else if (i == 4) Emit(w, 0xc08949, 3);
                else Emit(w, 0xc18949, 3);
            }
            for (Id i = 0; i < stacked; ++i)
            {
                Emit(w, 0x24848b48, 4);
                Emit(w, (outgoing + regs + i + 1) * 8, 4);
                Emit(w, 0x24848948, 4);
                Emit(w, (shadow + i) * 8, 4);
            }
            Emit(w, 0x24848b48, 4); // mov rax,[rsp+disp32]
            Emit(w, outgoing * 8, 4);
            Emit(w, 0xd0ff, 2);
            AdjustStack(w, count + outgoing + padding, false);
        }
        else if (op == PauseNode) Emit(w, 0x90f3, 2);
        else if (op == TrapNode)
        {
            if (node.Left) One(w, 0xcc); // int3
            else Emit(w, 0x0b0f, 2); // ud2
        }
        else if (op == PostfixNode || op == PrefixNode) Step(w, node);
        else if (op == BitCastNode)
        {
            Generate(w, node.Left);
            Normalize(w, node.TypeId);
        }
        else if (op == ReinterpretNode) Generate(w, node.Left);
        else if (op == DynamicCastNode)
        {
            Generate(w, node.Left);
            One(w, 0xe8);
            Relative(w, CastLabel(w, node.Right, Unqualified(w, w.Shapes[node.TypeId].Base)));
        }
        else if (op == AdjustNode)
        {
            Generate(w, node.Left);
            Id done = LabelId(w);
            Branch(w, done, false);
            if (node.Value)
            {
                Emit(w, 0x886348, 3); // movsxd rcx,[rax+slot]
                Emit(w, w.Names[node.Value].Value, 4);
                Emit(w, 0xc80148, 3); // add rax,rcx
            }
            Offset(w, node.Right);
            Here(w, done);
        }
        else if (op == FmaNode) FusedExpression(w, node);
        else if (op == RoundingNode)
        {
            Push(w);
            Emit(w, 0x241cae0f, 4); // stmxcsr [rsp]
            Pop(w, 0);
            Emit(w, 0x03e0830de8c1ull, 6); // MXCSR.RC is bits 13..14
        }
        else if (op == SquareRootNode || op == RoundNode)
        {
            Generate(w, node.Left);
            Emit(w, 0xc06e0f4866ull, 5);
            bool single = node.TypeId == Float;
            bool vex = w.Optimization && (w.Features & CpuAvx);
            if (op == RoundNode)
            {
                if (vex) Emit(w, single ? 0xc00a79e3c4ull : 0xc00b79e3c4ull, 5);
                else Emit(w, single ? 0xc00a3a0f66ull : 0xc00b3a0f66ull, 5);
                One(w, static_cast<Byte>(node.Right));
            }
            else if (vex) Emit(w, single ? 0xc051fac5 : 0xc051fbc5, 4);
            else Emit(w, single ? 0xc0510ff3 : 0xc0510ff2, 4);
            RealResult(w, node.TypeId);
        }
        else if (op == ConvertNode)
        {
            Generate(w, node.Left);
            Cast(w, w.Tree[node.Left].TypeId, node.TypeId);
        }
        else if (op == NegateNode && Floating(node.TypeId))
        {
            Generate(w, node.Left);
            Emit(w, 0xf8ba0f48, 4); // btc rax,sign-bit
            One(w, node.TypeId == Float ? 31 : 63);
        }
        else if (op == NegateNode || op == InvertNode || op == NotNode)
        {
            Generate(w, node.Left);
            if (op == NegateNode) Emit(w, 0xd8f748, 3);
            if (op == InvertNode) Emit(w, 0xd0f748, 3);
            if (op == NotNode)
            {
                Emit(w, 0xc0940fc08548ull, 6);
                Emit(w, 0xc0b60f, 3);
            }
            else Normalize(w, node.TypeId);
        }
        else if (op == Both || op == Either)
        {
            Id end = LabelId(w);
            Generate(w, node.Left);
            Branch(w, end, op == Either);
            ++w.ConditionalDepth;
            Generate(w, node.Right);
            --w.ConditionalDepth;
            Here(w, end);
            Normalize(w, Boolean);
        }
        else if (op == '?')
        {
            Id alternate = LabelId(w);
            Id end = LabelId(w);
            Generate(w, node.Left);
            Branch(w, alternate, false);
            ++w.ConditionalDepth;
            Generate(w, node.Right);
            Jump(w, end);
            Here(w, alternate);
            Generate(w, node.Third);
            --w.ConditionalDepth;
            Here(w, end);
            if (w.Shapes[node.TypeId].Kind != RecordType) Normalize(w, node.TypeId);
        }
        else if (op == CompareArrayNode)
        {
            Id loop = LabelId(w);
            Id end = LabelId(w);
            Generate(w, node.Left);
            Here(w, loop);
            Generate(w, node.Right);
            Branch(w, end, false);
            Generate(w, node.Third);
            Branch(w, loop, true);
            LoadValue(w, 1);
            Here(w, end);
        }
        else if (op == SequenceNode)
        {
            Generate(w, node.Left);
            Generate(w, node.Right);
        }
        else if (Precedence(op) == 1) Assignment(w, node);
        else if (op && op < Compound) Arithmetic(w, node);
        else Fail(w, "unknown expression operation");
    }
}
