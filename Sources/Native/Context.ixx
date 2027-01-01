/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Machine;

export namespace luna::native
{
    // Each context routine is a leaf. R10 holds the buffer. Save only
    // registers preserved by the calling convention of the caller.
    auto ContextRegister(Workspace& w, bool restore, Id reg, Id offset, bool vector = false) noexcept -> void
    {
        if (vector) One(w, 0xf3);
        One(w, static_cast<Byte>((vector ? 0x41 : 0x49) | (reg >= 8 ? 4 : 0)));
        if (vector) One(w, 0x0f);
        One(w, vector ? (restore ? 0x6f : 0x7f) : (restore ? 0x8b : 0x89));
        One(w, static_cast<Byte>(0x82 | ((reg & 7) << 3)));
        Emit(w, offset, 4);
    }

    // The saved stack pointer is the caller's value immediately after
    // the call. The saved instruction address is its continuation.
    auto ContextFunction(Workspace& w, Function& fn) noexcept -> void
    {
        if (w.FrameStates || w.LibraryTarget)
        {
            Fail(w, "nonlocal jumps are unavailable in a sealed image");
            return;
        }
        bool restore = fn.Count == 2;
        bool ms = fn.Flags & MsAbi;
        Here(w, fn.Label);
        fn.Frameless = true;
        Emit(w, ms ? 0xca8949 : 0xfa8949, 3); // mov r10,rcx/rdi
        if (restore)
        {
            Emit(w, ms ? 0xd089 : 0xf089, 2); // mov eax,edx/esi
            Emit(w, 0x01f883, 3);             // cmp eax,1
            Emit(w, 0x00d083, 3);             // adc eax,0 (zero becomes one)
        }
        ContextRegister(w, restore, 3, 0); // rbx
        ContextRegister(w, restore, 5, 8); // rbp
        for (Id reg = 12; reg < 16; ++reg) ContextRegister(w, restore, reg, 16 + (reg - 12) * 8);
        if (ms)
        {
            ContextRegister(w, restore, 6, 64);
            ContextRegister(w, restore, 7, 72);
            for (Id reg = 6; reg < 16; ++reg)
                ContextRegister(w, restore, reg, 80 + (reg - 6) * 16, true);
            Emit(w, restore ? 0x92ae0f41u : 0x9aae0f41u, 4); // ldmxcsr / stmxcsr
            Emit(w, 240, 4);
            Emit(w, restore ? 0xaad941 : 0xbad941, 3); // fldcw / fnstcw
            Emit(w, 244, 4);
        }
        if (restore)
        {
            ContextRegister(w, true, 4, 48); // rsp
            Emit(w, 0x3862ff41, 4);          // jmp qword [r10+56]
        }
        else
        {
            Emit(w, 0x08245c8d4cull, 5); // lea r11,[rsp+8]
            ContextRegister(w, false, 11, 48);
            Emit(w, 0x241c8b4c, 4);     // mov r11,[rsp]
            ContextRegister(w, false, 11, 56);
            Emit(w, 0xc3c031, 3);       // xor eax,eax / ret
        }
        fn.CodeEnd = w.CodeSize;
    }
}
