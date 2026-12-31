/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Image;
export import Native.ELF;
export import Native.COFF;

export namespace luna::native
{
    auto Compile(Workspace& w, const char* args, Id capacity) noexcept -> int
    {
        if (capacity >= 9 && Same(args, "--system ", 9))
        {
            args += 9;
            capacity -= 9;
        }
        if (capacity >= 4 && Same(args, "-O", 2) && args[2] >= '0' && args[2] <= '3' && args[3] == ' ')
        {
            w.DirectLeaves = true;
            w.Optimization = args[2] - '0';
            args += 4;
            capacity -= 4;
        }
        if (capacity >= 9 && Same(args, "--object ", 9))
        {
            w.Options = ObjectFile;
            args += 9;
            capacity -= 9;
        }
        else if (capacity >= 6 && Same(args, "--pie ", 6))
        {
            w.Options = ObjectFile | PieFile;
            args += 6;
            capacity -= 6;
        }
        else if (capacity >= 7 && Same(args, "--coff ", 7))
        {
            w.Options = ObjectFile | FirmwareFile;
            args += 7;
            capacity -= 7;
        }
        if (capacity >= 8 && Same(args, "--entry=", 8))
        {
            if (w.Options & ObjectFile) return 64;
            Id at = 8;
            while (at < capacity && args[at] != ' ')
            {
                char c = args[at];
                if (at - 8 + 1 >= sizeof(w.EntryName)
                    || (!Letter(c) && c != '_' && (at == 8 || !Digit(c)))) return 64;
                w.EntryName[at - 8] = c;
                ++at;
            }
            if (at == 8 || at == capacity) return 64;
            w.EntryName[at - 8] = 0;
            args += at + 1;
            capacity -= at + 1;
        }
        if (capacity >= 6 && Same(args, "--sdk ", 6))
        {
            w.InstalledSDK = true;
            args += 6;
            capacity -= 6;
        }
        bool units = capacity >= 8 && Same(args, "--units ", 8);
        if (units)
        {
            args += 8;
            capacity -= 8;
        }
        Id end = 0;
        while (end < capacity && args[end]) ++end;
        if (end == capacity) return 64;
        Id n = 0;
        while (n < end && args[n] != ' ')
        {
            char c = args[n];
            if (n == 127 || (!Letter(c) && !Digit(c) && c != '.' && c != '-')) return 64;
            w.Package[n] = c;
            ++n;
        }
        if (!n || n == end) return 64;
        w.PackageLength = n;
        if (!Load(w, args + n + 1, end - n - 1)) return w.Status;
        if (units && !LoadUnits(w)) return w.Status;
        if (!Index(w)) return w.Status;
        if (!Program(w)) return w.Status;
        Say(w, "Luna modules ");
        Decimal(w, w.Modules);
        Say(w, " tokens ");
        Decimal(w, w.Tokens);
        Say(w, " functions ");
        Decimal(w, w.Compiled);
        Say(w, "\n");
        Id size = 0;
        if (w.Options & FirmwareFile) size = CoffObject(w);
        else if (w.Options & ObjectFile) size = ElfObject(w);
        else size = Image(w);
        if (w.Status) return w.Status;
        auto& output = w.Files[1];
        Id tail = output.Length - 3;
        const char* suffix = "vela";
        if (w.Options & FirmwareFile) suffix = "obj";
        else if (w.Options & ObjectFile) suffix = "o";
        Id length = Length(suffix);
        for (Id i = 0; i < length; ++i) output.Path[tail + i] = suffix[i];
        if (!Publish(w, output.Path, tail + length, size))
        {
            Fail(w, "cannot publish compiler output", 6);
            return w.Status;
        }
        return 0;
    }

    auto Map(pal::ProcessQueue& io, Word vm, Word bytes) noexcept -> Word
    {
        auto memory = io.Submit(next::abi::OpCode::VmMap, vm, bytes,
            static_cast<Word>(next::abi::VmRights::RW));
        return memory > 0 ? static_cast<Word>(memory) : 0;
    }

    auto Unmap(pal::ProcessQueue& io, Word vm, Word address, Word bytes) noexcept -> bool
    {
        return io.Submit(next::abi::OpCode::VmUnmap, vm, address, bytes) == 0;
    }

    auto OpenWorkspace(pal::ProcessQueue& io, Word vm, Word fs) noexcept -> Workspace*
    {
        Word memory = Map(io, vm, sizeof(Workspace));
        if (!memory) return nullptr;
        auto* w = reinterpret_cast<Workspace*>(memory);
        w->IO = io;
        w->Fs = fs;
        w->Log = io.Capability(next::abi::CapType::Stdout);
        return w;
    }

    // A batch shares the process and its capabilities. Each output has
    // its own mapping. Dropping that mapping reclaims every compiler pool
    // and prevents an earlier project from leaking names into a later one.
    auto Batch(pal::ProcessQueue& io, Word vm, Word fs, const char* path, Id capacity) noexcept -> int
    {
        Module file{};
        if (!capacity || path[0] != '/') return 64;
        while (file.Length < capacity && path[file.Length])
        {
            if (file.Length >= 215) return 64;
            file.Path[file.Length] = path[file.Length];
            ++file.Length;
        }
        if (file.Length == capacity) return 64;
        auto* loader = OpenWorkspace(io, vm, fs);
        if (!loader) return 3;
        bool read = Read(*loader, file, false);
        if (!read) Report(*loader);
        io = loader->IO;
        Id bytes = file.End + 1;
        Word address = read ? Map(io, vm, bytes) : 0;
        auto* lines = reinterpret_cast<char*>(address);
        if (address)
        {
            for (Id i = 0; i < file.End; ++i) lines[i] = loader->Source[i];
            lines[file.End] = 0;
        }
        if (!Unmap(io, vm, reinterpret_cast<Word>(loader), sizeof(Workspace))) return 6;
        if (!read) return 6;
        if (!address) return 3;
        Id total = 0;
        bool empty = true;
        for (Id at = 0; at < file.End; ++at)
        {
            if (lines[at] == '\n') empty = true;
            else if (lines[at] != '\r' && empty)
            {
                ++total;
                empty = false;
            }
        }
        io.Progress(0, total);
        Id cursor = 0;
        Id count = 0;
        int status = 0;
        while (cursor < file.End && !status)
        {
            Id start = cursor;
            while (cursor < file.End && lines[cursor] != '\n')
            {
                if (!lines[cursor]) status = 64;
                ++cursor;
            }
            if (status) break;
            Id end = cursor;
            lines[cursor++] = 0;
            if (end > start && lines[end - 1] == '\r') lines[--end] = 0;
            if (start == end) continue;
            auto* job = OpenWorkspace(io, vm, fs);
            if (!job)
            {
                status = 3;
                break;
            }
            Say(*job, "Luna job ");
            Decimal(*job, ++count);
            Say(*job, " ");
            Print(*job, lines + start, end - start);
            Say(*job, "\n");
            status = Compile(*job, lines + start, end - start + 1);
            Report(*job);
            io = job->IO;
            if (!Unmap(io, vm, reinterpret_cast<Word>(job), sizeof(Workspace))) status = 6;
            if (!status) io.Progress(count, total);
        }
        if (!Unmap(io, vm, address, bytes)) return 6;
        if (!count && !status) return 64;
        return status;
    }

    auto Run(void* page) noexcept -> int
    {
        const auto* info = static_cast<const next::abi::StartupInfo*>(page);
        if (!info || info->magic != next::abi::kStartupMagic || info->ncaps > 16) return 64;
        pal::ProcessQueue io{};
        io.startup = info;
        auto vm = io.Capability(next::abi::CapType::Vm);
        auto fs = io.Capability(next::abi::CapType::Fs);
        const char* command = info->full_args[0] ? info->full_args : info->args;
        Id capacity = info->full_args[0] ? sizeof(info->full_args) : sizeof(info->args);
        bool studio = Same(command, "--system --studio", 18);
        if (!vm || (!fs && !studio)) return io.Exit(6);
        if (Same(command, "--system --batch ", 17))
        {
            int status = Batch(io, vm, fs, command + 17, capacity - 17);
            return io.Exit(status);
        }
        auto* w = OpenWorkspace(io, vm, fs);
        if (!w) return io.Exit(3);
        if (studio)
        {
            w->Studio = vm;
            command = "dev.nextos.studio /main.cpp";
            capacity = Length(command) + 1;
        }
        int status = Compile(*w, command, capacity);
        Report(*w);
        io = w->IO;
        if (!Unmap(io, vm, reinterpret_cast<Word>(w), sizeof(Workspace))) return io.Exit(6);
        return io.Exit(status);
    }
}
