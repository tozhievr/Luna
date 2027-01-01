/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.PE;
export import Native.MachObject;

export namespace luna::native
{
    auto HostEntry(Workspace& w, const char* name, Id parameters) noexcept -> Id
    {
        for (Id i = 1; i <= w.Functions; ++i)
        {
            const auto& fn = w.Routines[i];
            const auto& symbol = w.Names[fn.SymbolId];
            if (fn.Body && fn.Count == parameters && Is(w, symbol.Name, name)) return i;
        }
        return 0;
    }

    auto DarwinRuntime(Workspace& w) noexcept -> void
    {
        for (Id i = 1; i <= w.Functions; ++i)
        {
            auto& fn = w.Routines[i];
            if (fn.Body || !(fn.Flags & External) || (fn.Flags & MsAbi)) continue;
            const auto& symbol = w.Names[fn.SymbolId];
            if (symbol.TypeId != CLong && symbol.TypeId != Long) continue;
            Id name = symbol.Name;
            Id number = 0;
            if (fn.Count == 3 && Is(w, name, "luna_read")) number = 3;
            else if (fn.Count == 3 && Is(w, name, "luna_write")) number = 4;
            else if (fn.Count == 3 && Is(w, name, "luna_open")) number = 5;
            else if (fn.Count == 1 && Is(w, name, "luna_fsync")) number = 95;
            else if (fn.Count == 1 && Is(w, name, "luna_close")) number = 6;
            else if (fn.Count == 2 && Is(w, name, "luna_stat")) number = 338;
            else if (fn.Count == 2 && Is(w, name, "luna_rename")) number = 128;
            else if (fn.Count == 1 && Is(w, name, "luna_unlink")) number = 10;
            else if (fn.Count == 6 && Is(w, name, "luna_mmap")) number = 197;
            else if (fn.Count == 3 && Is(w, name, "luna_mprotect")) number = 74;
            else if (fn.Count == 2 && Is(w, name, "luna_munmap")) number = 73;
            else if (!fn.Count && Is(w, name, "luna_yield")) number = 158;
            else if (fn.Count == 1 && Is(w, name, "luna_exit")) number = 1;
            else if (!fn.Count && Is(w, name, "luna_getpid")) number = 20;
            else if (fn.Count == 3 && Is(w, name, "luna_kill")) number = 37;
            else if (!fn.Count && Is(w, name, "luna_gettid")) number = 286;
            else if (fn.Count == 2 && Is(w, name, "luna_clock_gettime")) number = 266;
            else if (fn.Count == 3 && Is(w, name, "luna_getrandom")) number = 500;
            else continue;
            fn.Label = LabelId(w);
            Here(w, fn.Label);
            if (fn.Count >= 4) Emit(w, 0xca8949, 3);
            One(w, 0xb8);
            Emit(w, 0x2000000 + number, 4);
            Emit(w, 0x050f, 2);
            // Darwin sets CF on failure. Only errno must change sign.
            Emit(w, 0x0373, 2); // jnc to ret
            Emit(w, 0xd8f748, 3); // neg rax
            One(w, 0xc3);
        }
    }

    auto DarwinProgram(Workspace& w) noexcept -> bool
    {
        Id mainId = EntryPoint(w, "main", 0);
        if (!mainId) mainId = EntryPoint(w, "main", 2);
        if (!mainId) return Fail(w, "expected int main() or int main(int, char**)");
        const auto& fn = w.Routines[mainId];
        if (w.Names[fn.SymbolId].TypeId != Int || (fn.Flags & MsAbi))
            return Fail(w, "invalid main signature");
        w.CodeSize = DarwinHeader;
        w.StaticCleanup = true;
        w.InitLabel = LabelId(w);
        DarwinRuntime(w);
        for (Id i = 1; i <= w.Symbols && !w.Status; ++i)
        {
            if (RootGlobal(w, w.Names[i])) GlobalLabel(w, i);
        }
        Id mainLabel = Schedule(w, mainId);
        if (!FinishProgram(w)) return false;
        w.Entry = w.CodeSize;
        Emit(w, 0xf0e48348, 4); // and rsp,-16 before init, main and cleanup
        One(w, 0x57);
        One(w, 0x56);
        One(w, 0xe8);
        Relative(w, w.InitLabel);
        One(w, 0x5e);
        One(w, 0x5f);
        One(w, 0xe8);
        Relative(w, mainLabel);
        if (w.FiniLabel)
        {
            Emit(w, 0xc389, 2); // keep status in ebx across cleanup
            One(w, 0xe8);
            Relative(w, w.FiniLabel);
            Emit(w, 0xdf89, 2);
        }
        else Emit(w, 0xc789, 2);
        One(w, 0xb8);
        Emit(w, 0x2000001, 4);
        Emit(w, 0x0b0f050f, 4);
        return !w.Status;
    }

    auto WindowsExit(Workspace& w) noexcept -> void
    {
        // PEB walk, kernel32 export lookup and ExitProcess. RIP-relative
        // strings sit at the end of this stub, so the blob is position independent.
        Emit(w, 0x48f0e48348cf8941, 8);
        Emit(w, 0x25048b486520ec83, 8);
        Emit(w, 0x0fc0854800000060, 8);
        Emit(w, 0x408b48000000f084, 8);
        Emit(w, 0x00e3840fc0854818, 8);
        Emit(w, 0x8b4820708d480000, 8);
        Emit(w, 0x00d3840ff339481e, 8);
        Emit(w, 0xf983484bb70f0000, 8);
        Emit(w, 0x4850538b483a7518, 8);
        Emit(w, 0xb70fc9313174d285, 8);
        Emit(w, 0x83087241f8834a04, 8);
        Emit(w, 0x4c20c08303775af8, 8);
        Emit(w, 0x0f45000000a9058d, 8);
        Emit(w, 0x0d75c83944080cb6, 8);
        Emit(w, 0x48d7720cf983c1ff, 8);
        Emit(w, 0x1b8b4805eb207b8b, 8);
        Emit(w, 0x82840fff8548afeb, 8);
        Emit(w, 0x5a4d3f8166000000, 8);
        Emit(w, 0x048d4c3c478b7b75, 8);
        Emit(w, 0x0000455038814107, 8);
        Emit(w, 0x000088808b416b75, 8);
        Emit(w, 0x0c8d4c6074c08500, 8);
        Emit(w, 0x598b4518518b4507, 8);
        Emit(w, 0x24618b45fb014920, 8);
        Emit(w, 0x491c698b45fc0149, 8);
        Emit(w, 0x73d13944c931fd01, 8);
        Emit(w, 0x348d488b048b413c, 8);
        Emit(w, 0x003a058d4cd23107, 8);
        Emit(w, 0x0c8a4516048a0000, 8);
        Emit(w, 0x84450975c8384410, 8);
        Emit(w, 0xffe4ebc2ff0874c9, 8);
        Emit(w, 0x4c04b70f41d1ebc1, 8);
        Emit(w, 0xf801480085448b41, 8);
        Emit(w, 0x6bfeebd0fff98944, 8);
        Emit(w, 0x2e32336c656e7265, 8);
        Emit(w, 0x74697845006c6c64, 8);
        Emit(w, 0x00737365636f7250, 8);
    }

    auto WindowsProgram(Workspace& w) noexcept -> bool
    {
        Id mainId = EntryPoint(w, "main", 0);
        if (!mainId) mainId = EntryPoint(w, "main", 2);
        if (!mainId) return Fail(w, "expected int main() or int main(int, char**)");
        const auto& fn = w.Routines[mainId];
        if (w.Names[fn.SymbolId].TypeId != Int || !(fn.Flags & MsAbi))
            return Fail(w, "invalid main signature");
        w.CodeSize = WindowsHeader;
        w.StaticCleanup = true;
        w.InitLabel = LabelId(w);
        Id halt = LabelId(w);
        Here(w, halt);
        WindowsExit(w);
        for (Id i = 1; i <= w.Symbols && !w.Status; ++i)
        {
            if (RootGlobal(w, w.Names[i])) GlobalLabel(w, i);
        }
        Id prepare = HostEntry(w, "luna_host_init", 0);
        Id argcId = HostEntry(w, "luna_host_argc", 0);
        Id argvId = HostEntry(w, "luna_host_argv", 0);
        Id exitId = HostEntry(w, "luna_host_exit", 1);
        if (prepare) prepare = Schedule(w, prepare);
        if (argcId && argvId && fn.Count)
        {
            argcId = Schedule(w, argcId);
            argvId = Schedule(w, argvId);
        }
        if (exitId) exitId = Schedule(w, exitId);
        Id mainLabel = Schedule(w, mainId);
        if (!FinishProgram(w)) return false;
        w.Entry = w.CodeSize;
        Emit(w, 0xf0e48348, 4); // and rsp, -16
        Emit(w, 0x20ec8348, 4); // sub rsp, 32
        if (prepare)
        {
            One(w, 0xe8);
            Relative(w, prepare);
        }
        One(w, 0xe8);
        Relative(w, w.InitLabel);
        if (fn.Count && argcId && argvId)
        {
            One(w, 0xe8);
            Relative(w, argcId);
            Emit(w, 0xc18948, 3);
            One(w, 0xe8);
            Relative(w, argvId);
            Emit(w, 0xc28948, 3);
        }
        One(w, 0xe8);
        Relative(w, mainLabel);
        if (w.FiniLabel)
        {
            Emit(w, 0xc389, 2); // keep status in ebx across cleanup
            One(w, 0xe8);
            Relative(w, w.FiniLabel);
            Emit(w, 0xd989, 2);
        }
        else Emit(w, 0xc189, 2);
        if (exitId)
        {
            One(w, 0xe8);
            Relative(w, exitId);
        }
        One(w, 0xe8);
        Relative(w, halt);
        Emit(w, 0xfeeb, 2);
        return !w.Status;
    }
}
