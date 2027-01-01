/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.ELF;
export import Native.Host;

export namespace luna::native
{
    constexpr Id LinuxBase = 0x400000;

    // clone switches stacks before returning to the child. The parent
    // prepares two words there, an entry point and its context pointer.
    auto LinuxThread(Workspace& w) noexcept -> void
    {
        Emit(w, 0xf28948, 3); // parent_tid = tid
        Emit(w, 0xf28949, 3); // child_tid = tid
        Emit(w, 0xfe8948, 3); // child_stack = stack
        One(w, 0xbf);
        // VM, FS, FILES, SIGHAND, THREAD, SYSVSEM, PARENT_SETTID, CHILD_CLEARTID
        Emit(w, 0x350f00, 4);
        One(w, 0xb8);
        Emit(w, 56, 4);
        Emit(w, 0x050f, 2);
        Emit(w, 0xc08548, 3);
        Emit(w, 0xc30174, 3); // return tid or negative errno to the parent
        Emit(w, 0xd0ff5f58u, 4); // pop rax; pop rdi; call rax
        Emit(w, 0xff31, 2);
        One(w, 0xb8);
        Emit(w, 60, 4); // SYS_exit ends this thread and clears its tid
        Emit(w, 0x0b0f050f, 4);
    }

    // Linux executables and objects that explicitly opt in. The symbols
    // stay local so different module providers can be linked together.
    // Linux expects argument four in R10. Negative errno is returned unchanged.
    auto LinuxRuntime(Workspace& w) noexcept -> void
    {
        for (Id i = 1; i <= w.Functions; ++i)
        {
            auto& fn = w.Routines[i];
            if (fn.Body || bitcode.Bound[i] || !(fn.Flags & External) || (fn.Flags & MsAbi)) continue;
            const auto& symbol = w.Names[fn.SymbolId];
            if (symbol.TypeId != CLong && symbol.TypeId != Long) continue;
            Id name = symbol.Name;
            Id number = 0;
            if (fn.Count == 3 && Is(w, name, "luna_read")) number = 0;
            else if (fn.Count == 3 && Is(w, name, "luna_write")) number = 1;
            else if (fn.Count == 3 && Is(w, name, "luna_open")) number = 2;
            else if (fn.Count == 1 && Is(w, name, "luna_fsync")) number = 74;
            else if (fn.Count == 1 && Is(w, name, "luna_close")) number = 3;
            else if (fn.Count == 2 && Is(w, name, "luna_stat")) number = 4;
            else if (fn.Count == 2 && Is(w, name, "luna_fstat")) number = 5;
            else if (fn.Count == 4 && Is(w, name, "luna_pread")) number = 17;
            else if (fn.Count == 4 && Is(w, name, "luna_pwrite")) number = 18;
            else if (fn.Count == 2 && Is(w, name, "luna_rename")) number = 82;
            else if (fn.Count == 1 && Is(w, name, "luna_unlink")) number = 87;
            else if (fn.Count == 6 && Is(w, name, "luna_mmap")) number = 9;
            else if (fn.Count == 3 && Is(w, name, "luna_mprotect")) number = 10;
            else if (fn.Count == 2 && Is(w, name, "luna_munmap")) number = 11;
            else if (!fn.Count && Is(w, name, "luna_yield")) number = 24;
            else if (!fn.Count && Is(w, name, "luna_fork")) number = 57;
            else if (!fn.Count && Is(w, name, "luna_getpid")) number = 39;
            else if (fn.Count == 1 && Is(w, name, "luna_exit")) number = 60;
            else if (fn.Count == 2 && Is(w, name, "luna_kill")) number = 62;
            else if (fn.Count == 1 && Is(w, name, "luna_exit_group")) number = 231;
            else if (fn.Count == 4 && Is(w, name, "luna_wait4")) number = 61;
            else if (!fn.Count && Is(w, name, "luna_gettid")) number = 186;
            else if (fn.Count == 2 && Is(w, name, "luna_thread"))
            {
                fn.Label = LabelId(w);
                Here(w, fn.Label);
                LinuxThread(w);
                continue;
            }
            else if (fn.Count == 6 && Is(w, name, "luna_futex")) number = 202;
            else if (fn.Count == 2 && Is(w, name, "luna_clock_gettime")) number = 228;
            else if (fn.Count == 3 && Is(w, name, "luna_getrandom")) number = 318;
            else if (fn.Count == 4 && Is(w, name, "luna_pkey_mprotect")) number = 329;
            else if (fn.Count == 2 && Is(w, name, "luna_pkey_alloc")) number = 330;
            else if (fn.Count == 1 && Is(w, name, "luna_pkey_free")) number = 331;
            else continue;
            fn.Label = LabelId(w);
            Here(w, fn.Label);
            if (fn.Count >= 4) Emit(w, 0xca8949, 3);
            One(w, 0xb8);
            Emit(w, number, 4);
            Emit(w, 0xc3050f, 3);
        }
    }

    auto LinuxObject(Workspace& w, bool runtime) noexcept -> bool
    {
        w.CodeSize = ObjectStart;
        w.StaticCleanup = true;
        if (runtime) LinuxRuntime(w);
        return !w.Status && Program(w, w.CodeSize);
    }

    auto LinuxProgram(Workspace& w) noexcept -> bool
    {
        Id mainId = EntryPoint(w, "main", 0);
        if (!mainId) mainId = EntryPoint(w, "main", 2);
        if (!mainId) return Fail(w, "expected int main() or int main(int, char**)");
        const auto& fn = w.Routines[mainId];
        if (w.Names[fn.SymbolId].TypeId != Int || (fn.Flags & MsAbi))
            return Fail(w, "invalid main signature");
        if (fn.Count)
        {
            Id argv = w.Arguments[fn.First + 1].TypeId;
            if (w.Arguments[fn.First].TypeId != Int || w.Shapes[argv].Kind != PointerType ||
                w.Shapes[w.Shapes[argv].Base].Kind != PointerType ||
                w.Shapes[w.Shapes[argv].Base].Base != Char) return Fail(w, "invalid main parameters");
        }
        w.CodeSize = 4096;
        w.StaticCleanup = true;
        w.InitLabel = LabelId(w);
        LinuxRuntime(w);
        // Even an unread global can have observable initialization effects.
        for (Id i = 1; i <= w.Symbols && !w.Status; ++i)
        {
            if (RootGlobal(w, w.Names[i])) GlobalLabel(w, i);
        }
        Id mainLabel = Schedule(w, mainId);
        if (!FinishProgram(w)) return false;
        w.Entry = w.CodeSize;
        One(w, 0xe8);
        Relative(w, w.InitLabel);
        Emit(w, 0x243c8b48, 4); // mov rdi,[rsp]
        Emit(w, 0x0824748d48ull, 5); // lea rsi,[rsp+8]
        One(w, 0xe8);
        Relative(w, mainLabel);
        if (w.FiniLabel)
        {
            Emit(w, 0xc389, 2); // mov ebx,eax
            One(w, 0xe8);
            Relative(w, w.FiniLabel);
            Emit(w, 0xdf89, 2); // mov edi,ebx
        }
        else Emit(w, 0xc789, 2); // mov edi,eax
        One(w, 0xb8);
        Emit(w, 231, 4);
        Emit(w, 0x0b0f050f, 4); // exit_group, ud2
        return !w.Status;
    }

    auto LinuxSegment(Workspace& w, Id index, Id flags, Id start, Id bytes, Id span) noexcept -> void
    {
        Byte* header = w.Image + 64 + index * 56;
        Little(header, 1, 4);
        Little(header + 4, flags, 4);
        Little(header + 8, start, 8);
        Little(header + 16, LinuxBase + start, 8);
        Little(header + 24, LinuxBase + start, 8);
        Little(header + 32, bytes, 8);
        Little(header + 40, span, 8);
        Little(header + 48, 4096, 8);
    }

    auto LinuxImage(Workspace& w) noexcept -> Id
    {
        Id ro = Align(w.CodeSize, 4096);
        Id rw = ro + Align(w.ReadOnlySize, 4096);
        Id zero = rw + Align(w.DataSize, 4096);
        if (zero > ImageLimit || w.ZeroSize > 0x7fffffffu - zero)
            return Limit(w, "Linux image exceeds address range");
        Id base[5]{};
        base[TextSection] = 0;
        base[ConstSection] = ro;
        base[DataSection] = zero - DataLimit;
        base[ZeroSection] = zero;
        for (Id i = 0; i < w.ReadOnlySize; ++i) w.Image[ro + i] = w.Data[i];
        for (Id i = 0; i < w.DataSize; ++i) w.Image[zero - w.DataSize + i] = w.Data[DataLimit - w.DataSize + i];
        for (Id i = 0; i < w.Fixups; ++i)
        {
            const auto& ref = w.References[i];
            const auto& label = w.Labels[ref.Target];
            if (!label.Section || label.Section > ZeroSection) return Fail(w, "unresolved Linux symbol");
            Id target = base[label.Section] + label.Offset;
            if (ref.Section)
            {
                if (ref.Section != DataSection && ref.Section != ConstSection) return Fail(w, "invalid data relocation");
                Id site = base[ref.Section] + ref.Site;
                if (site < ro || site > zero - 8) return Fail(w, "relocation outside data");
                Word address = LinuxBase + static_cast<Word>(target) + static_cast<int>(ref.Addend);
                Little(w.Image + site, address, 8);
            }
            else Little(w.Image + ref.Site, target + ref.Addend - ref.Site - 4, 4);
        }
        Id count = 0;
        LinuxSegment(w, count++, 5, 0, ro, ro);
        if (ro < rw) LinuxSegment(w, count++, 4, ro, rw - ro, rw - ro);
        if (rw < zero || w.ZeroSize) LinuxSegment(w, count++, 6, rw, zero - rw, zero - rw + w.ZeroSize);
        Byte* stack = w.Image + 64 + 56 * count++;
        Little(stack, 0x6474e551, 4); // PT_GNU_STACK
        Little(stack + 4, 6, 4);
        Little(w.Image, 0x00010102464c457full, 8);
        Little(w.Image + 16, 2, 2);
        Little(w.Image + 18, 62, 2);
        Little(w.Image + 20, 1, 4);
        Little(w.Image + 24, LinuxBase + w.Entry, 8);
        Little(w.Image + 32, 64, 8);
        Little(w.Image + 52, 64, 2);
        Little(w.Image + 54, 56, 2);
        Little(w.Image + 56, count, 2);
        return zero;
    }
}
