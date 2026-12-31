/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Calling;

export namespace luna::native
{
    // The address exported as coroutine_handle points at the two entry
    // pointers. Spills grow downwards, so RBP-relative local addresses stay
    // stable even when a different thread later resumes the coroutine.
    auto ActivateFrame(Workspace& w, Id allocate, Id incoming) noexcept -> void
    {
        auto& state = w.Active;
        One(w, 0xbf);
        state.SizePatch = w.CodeSize;
        Emit(w, 0, 4);
        One(w, 0xbe);
        Emit(w, state.Alignment, 4);
        One(w, 0xe8);
        Relative(w, allocate);
        Id valid = LabelId(w);
        Branch(w, valid, true);
        Emit(w, 0x0b0f, 2);
        Here(w, valid);
        Emit(w, 0x908d48, 3); // lea rdx,[rax+frame bytes]
        state.OffsetPatch = w.CodeSize;
        Emit(w, 0, 4);
        Emit(w, 0x828948, 3);
        Emit(w, 0u - state.Storage, 4);
        Emit(w, 0xb58d48, 3);
        Emit(w, 0u - incoming, 4);
        Emit(w, 0xba8d48, 3);
        Emit(w, 0u - incoming, 4);
        One(w, 0xb9);
        Emit(w, incoming, 4);
        Emit(w, 0xa4f3, 2);
        Emit(w, 0xec8948, 3); // restore rsp to saved caller rbp
        Emit(w, 0xd58948, 3);
        Emit(w, 0xad8948, 3);
        Emit(w, 0u - w.Names[state.Handle].Offset, 4);
        Id type = Plain(w, w.Names[state.Promise].TypeId);
        Emit(w, 0x858d48, 3);
        Emit(w, Align(16, w.Shapes[type].Align), 4);
        Emit(w, 0x858948, 3);
        Emit(w, 0u - w.Names[state.Promise].Offset, 4);
    }

    auto CloseFrame(Workspace& w) noexcept -> void
    {
        const auto& state = w.Active;
        Emit(w, 0xbd8b48, 3);
        Emit(w, 0u - state.Storage, 4);
        One(w, 0xe8);
        Relative(w, state.Free);
        Emit(w, 0xc35d, 2);
    }

    auto RestoreFrame(Workspace& w) noexcept -> void
    {
        Emit(w, 0xfd894855, 4); // push rbp / mov rbp,rdi
    }

    // Save partially evaluated expressions, including the destination of
    // an initializer. The user stack is released at every suspension.
    auto SaveTemporaries(Workspace& w, Id slots) noexcept -> Id
    {
        if (!slots) return 0;
        Id base = FrameSpace(w, ArrayOf(w, ULong, slots));
        for (Id i = 0; i < slots; ++i)
        {
            Emit(w, 0x24848b48, 4);
            Emit(w, i * 8, 4);
            Emit(w, 0x858948, 3);
            Emit(w, i * 8 - base, 4);
        }
        return base;
    }

    auto ReloadTemporaries(Workspace& w, Id slots, Id base) noexcept -> void
    {
        AdjustStack(w, slots, true);
        for (Id i = 0; i < slots; ++i)
        {
            Emit(w, 0x858b48, 3);
            Emit(w, i * 8 - base, 4);
            Emit(w, 0x24848948, 4);
            Emit(w, i * 8, 4);
        }
    }

    auto InstallSuspension(Workspace& w, Id resume, Id destroy) noexcept -> void
    {
        if (resume) StaticAddress(w, resume);
        else LoadValue(w, 0);
        Emit(w, 0x00458948, 4);
        StaticAddress(w, destroy);
        Emit(w, 0x08458948, 4);
    }

    auto NoopHandle(Workspace& w) noexcept -> void
    {
        if (!w.NoopFrame)
        {
            Id skip = LabelId(w);
            Jump(w, skip);
            Id entry = LabelId(w);
            Here(w, entry);
            One(w, 0xc3);
            Here(w, skip);
            w.NoopFrame = LabelId(w);
            w.ZeroSize = Align(w.ZeroSize, 16);
            Bind(w, w.NoopFrame, ZeroSection, w.ZeroSize);
            w.ZeroSize += 16;
            // Use image-relative addresses, also for a relocated Vela.
            w.NoopEntry = entry;
        }
        StaticAddress(w, w.NoopEntry);
        Emit(w, 0xc28948, 3);
        StaticAddress(w, w.NoopFrame);
        Emit(w, 0x108948, 3);
        Emit(w, 0x08508948, 4);
    }
}
