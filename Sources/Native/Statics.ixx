/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Generate;

export namespace luna::native
{
    // A block static is initialized on first passage through its declaration.
    // 0 = unclaimed, 1 = constructing, 2 = published. On x86-64 the release
    // store and the observing load require no additional memory fence.
    auto StaticLocal(Workspace& w, Id symbol) noexcept -> void
    {
        auto& object = w.Names[symbol];
        Id type = object.TypeId;
        // A lazily parsed derived class already has its base size. Resolve
        // fields, alignment and constructors before deciding whether a guard
        // is necessary or placing it directly after the complete object.
        Complete(w, type);
        if (w.Status || (object.Flags & Immediate)) return;
        if (EmptyInitializer(w, object.Init) && !NeedsInitialization(w, type)) return;
        const auto& shape = w.Shapes[type];
        Id alignment = object.Alignment > shape.Align ? object.Alignment : shape.Align;
        Id offset = Align(w.ZeroSize, alignment);
        if (shape.Size > 0x7ffffff0u - offset)
        {
            Limit(w, "static local storage exhausted");
            return;
        }
        object.Label = LabelId(w);
        Bind(w, object.Label, ZeroSection, offset);
        Id guard = LabelId(w);
        w.ZeroSize = Align(offset + shape.Size, 4);
        Bind(w, guard, ZeroSection, w.ZeroSize);
        w.ZeroSize += 4;

        Id wait = LabelId(w);
        Id enter = LabelId(w);
        Id done = LabelId(w);
        StaticAddress(w, guard);
        Emit(w, 0xc78948, 3);
        Here(w, wait);
        Emit(w, 0x023f83, 3); // cmp dword [rdi],2
        Emit(w, 0x840f, 2);
        Relative(w, done);
        Emit(w, 0xc031, 2);
        One(w, 0xb9);
        Emit(w, 1, 4);
        Emit(w, 0x0fb10ff0, 4); // lock cmpxchg [rdi],ecx
        Emit(w, 0x840f, 2);
        Relative(w, enter);
        Emit(w, 0x90f3, 2);
        Jump(w, wait);
        Here(w, enter);
        Id value = 0;
        if (!EmptyInitializer(w, object.Init))
            value = DefaultExpression(w, object.Init, object.Scope, object.ModuleId);
        StaticAddress(w, object.Label);
        Initialize(w, type, value, false);
        StaticAddress(w, guard);
        Emit(w, 0x00c7, 2);
        Emit(w, 2, 4);
        Here(w, done);
    }
}
