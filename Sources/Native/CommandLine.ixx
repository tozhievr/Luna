/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Version;
export import Native.Cpu;
export import Native.Host;
export import Native.ArchiveWriter;
export import Native.Linkage;

export namespace luna::native
{
    struct Invocation
    {
        const char* Inputs[ModuleLimit];
        Id Units[ModuleLimit];
        const char* Output;
        const char* Expression;
        const char* Library;
        char DefaultName[224];
        char PlatformRoot[512];
        char SearchRoot[512];
        Id Count;
        Id Target;
        bool Object;
        bool Check;
        bool Runtime;
        bool Executable;
        bool NoLibrary;
        bool Publisher;
    };

    auto Usage(Workspace& w) noexcept -> int
    {
        Say(w, "usage: luna [--target=linux|windows|macos|nextos] [-O0..-O3] [-march=auto|native|x86-64|x86-64-v2|x86-64-v3|x86-64-v4] [-I modules]... [-c|-fsyntax-only] [main.cpp [unit.cpp|module.cppm ...]] [-o output]\n");
        Say(w, "       luna [--print-target-features] [-m[no-]sse2|-msse3|-mssse3|-msse4.1|-msse4.2|-mavx|-mavx2|-mavx512f|-mfma]\n");
        Say(w, "            [-mprefer-vector-width=128|256|512|none] [-f[no-]vectorize] [-ffp-contract=off|on|fast] [-f[no-]associative-math] [-f[no-]fast-math]\n");
        Say(w, "       luna [--std=26|29] [--stdlib-dir=dir|--stdlib=none] [--color=never] --check module.ixx\n");
        Say(w, "       luna --target=nextos [--entry=name] [--vela-package=id] [--vela-page=4096|16384] [--vela-publisher=hex] main.cpp [-o app.vela]\n");
        Say(w, "       luna [--check|--emit=exe] -e source [-o output]\n");
        Say(w, "       luna [--std=26|29] --emit=bmi [--bmi-thin] module.ixx [-o module.bmi]\n");
        Say(w, "       luna [--std=26|29] [-fmodule-file=Name=path.bmi]... [--check|--emit=obj] [--npabi] [--runtime=linux] main.cpp [-o output]\n");
        return 64;
    }

    auto MissingOption(Workspace& w, const char* value) noexcept -> int
    {
        Say(w, "invalid argument: ");
        Say(w, value);
        Say(w, "\n");
        return Usage(w);
    }

    auto Separator(char c) noexcept -> bool
    {
        return c == '/' || c == '\\';
    }

    // The platform PAL precedes its companion SDK/Luna tree. Keep earlier
    // user roots in place, including explicit overrides of individual modules.
    auto PlatformModules(Id target, const char* base, Id end, Id at, char* root, Id capacity) noexcept -> bool
    {
        const char* platform = target == 0 ? "Linux" : target == 1 ? "Windows" :
            target == 2 ? "MacOS" : "NextOS";
        Id prefix = end - 4;
        Id n = Length(platform);
        if (prefix + n >= capacity) return false;
        for (Id i = 0; i < prefix; ++i) root[i] = base[i];
        for (Id i = 0; i <= n; ++i) root[prefix + i] = platform[i];
        for (Id i = 0; i < at; ++i)
            if (EqualOption(moduleRoots[i], root)) return true;
        if (moduleRootCount == ModuleLimit) return false;
        for (Id i = moduleRootCount; i > at; --i) moduleRoots[i] = moduleRoots[i - 1];
        moduleRoots[at] = root;
        ++moduleRootCount;
        return true;
    }

    auto LibraryRoots(Invocation& job) noexcept -> bool
    {
        // A bare -I SDK/Luna is also used with an uninstalled compiler.
        // Other directories called Luna (e.g. a project's modules) are ordinary roots.
        for (Id i = 0; i < moduleRootCount; ++i)
        {
            const char* base = moduleRoots[i];
            Id end = Length(base);
            while (end && Separator(base[end - 1])) --end;
            if (end < 8 || (end > 8 && !Separator(base[end - 9])) ||
                !Same(base + end - 8, "SDK", 3) || !Separator(base[end - 5]) ||
                !Same(base + end - 4, "Luna", 4)) continue;
            if (!PlatformModules(job.Target, base, end, i, job.SearchRoot, sizeof(job.SearchRoot))) return false;
            break;
        }
        if (!job.Library) return true;
        Id end = Length(job.Library);
        while (end && Separator(job.Library[end - 1])) --end;
        if (end >= 4 && (end == 4 || Separator(job.Library[end - 5])) &&
            Same(job.Library + end - 4, "Luna", 4) &&
            !PlatformModules(job.Target, job.Library, end, moduleRootCount,
                job.PlatformRoot, sizeof(job.PlatformRoot))) return false;
        if (moduleRootCount == ModuleLimit) return false;
        moduleRoots[moduleRootCount++] = job.Library;
        return true;
    }

    auto ParseCommand(Workspace& w, Invocation& job, Id host, int argc, char** argv) noexcept -> int
    {
        job.Target = host;
        w.DirectLeaves = true;
        w.Optimization = 3;
        w.Contract = true;
        CpuOptions cpu{};
        for (int i = 1; i < argc; ++i)
        {
            const char* option = argv[i];
            Id n = Length(option);
            if (n == 3 && option[0] == '-' && option[1] == 'O'
                && option[2] >= '0' && option[2] <= '3') w.Optimization = option[2] - '0';
            else if (EqualOption(option, "-fno-vectorize")) w.NoVectorize = true;
            else if (EqualOption(option, "-fvectorize")) w.NoVectorize = false;
            else if (EqualOption(option, "-ffp-contract=off") || EqualOption(option, "-ffp-contract=on")
                || EqualOption(option, "-ffp-contract=fast"))
            {
                w.Contract = !EqualOption(option, "-ffp-contract=off");
                w.FastContract = EqualOption(option, "-ffp-contract=fast");
            }
            else if (EqualOption(option, "-ffast-math") || EqualOption(option, "-fno-fast-math"))
            {
                w.FastContract = EqualOption(option, "-ffast-math");
                w.Reassociate = w.FastContract;
                w.Contract = true;
            }
            else if (EqualOption(option, "-fassociative-math")) w.Reassociate = true;
            else if (EqualOption(option, "-fno-associative-math")) w.Reassociate = false;
            else if (EqualOption(option, "--print-target-features")) cpu.Print = true;
            else if (n > 2 && option[0] == '-' && option[1] == 'm')
            {
                if (!CpuFlag(cpu, option, n)) return MissingOption(w, option);
            }
            else if (EqualOption(option, "--target=linux")) job.Target = 0;
            else if (EqualOption(option, "--target=windows") || EqualOption(option, "--target=win64")) job.Target = 1;
            else if (EqualOption(option, "--target=macos") || EqualOption(option, "--target=darwin")) job.Target = 2;
            else if (EqualOption(option, "--target=nextos")) job.Target = 3;
            else if (n >= 8 && Same(option, "--entry=", 8))
            {
                if (!SetEntryName(w, option + 8, n - 8)) return MissingOption(w, option);
            }
            else if (n >= 15 && Same(option, "--vela-package=", 15))
            {
                if (!SetPackage(w, option + 15, n - 15)) return MissingOption(w, option);
            }
            else if (n >= 12 && Same(option, "--vela-page=", 12))
            {
                if (w.PageSize) return MissingOption(w, option);
                if (EqualOption(option + 12, "4096")) w.PageSize = 4096;
                else if (EqualOption(option + 12, "16384")) w.PageSize = 16384;
                else return MissingOption(w, option);
            }
            else if (n >= 17 && Same(option, "--vela-publisher=", 17))
            {
                if (job.Publisher || n != 17 + 2 * sizeof(w.Publisher)) return MissingOption(w, option);
                for (Id j = 0; j < sizeof(w.Publisher); ++j)
                {
                    Id high = Hex(option[17 + j * 2]);
                    Id low = Hex(option[18 + j * 2]);
                    if (high > 15 || low > 15) return MissingOption(w, option);
                    w.Publisher[j] = static_cast<Byte>((high << 4) | low);
                }
                job.Publisher = true;
            }
            else if (EqualOption(option, "--std=26") || EqualOption(option, "-std=c++26")) archives.Draft = false;
            else if (EqualOption(option, "--std=29") || EqualOption(option, "-std=c++29")) archives.Draft = true;
            else if (EqualOption(option, "--emit=bmi")) archives.Emit = true;
            else if (EqualOption(option, "--emit=exe")) job.Executable = true;
            else if (EqualOption(option, "--stdlib=none")) job.NoLibrary = true;
            else if (n > 13 && Same(option, "--stdlib-dir=", 13)) job.Library = option + 13;
            else if (EqualOption(option, "-e") && !job.Expression && i + 1 < argc)
                job.Expression = argv[++i];
            else if (EqualOption(option, "--runtime=linux")) job.Runtime = true;
            else if (EqualOption(option, "--npabi")) w.Options |= AbiInfo;
            else if (EqualOption(option, "--bmi-thin")) archives.Thin = true;
            else if (n >= 14 && Same(option, "-fmodule-file=", 14))
            {
                if (!ArchiveMapping(w, option + 14))
                {
                    Report(w);
                    return 1;
                }
            }
            else if ((n >= 2 && Same(option, "-I", 2)) || (n >= 14 && Same(option, "-fmodule-path=", 14)))
            {
                if (moduleRootCount == ModuleLimit) return Usage(w);
                const char* root = option + (option[1] == 'I' ? 2 : 14);
                if (n == 2 && i + 1 < argc) root = argv[++i];
                if (!root[0]) return MissingOption(w, option);
                moduleRoots[moduleRootCount++] = root;
            }
            else if (EqualOption(option, "--version") || EqualOption(option, "-V"))
            {
                Say(w, CompilerVersion());
                Say(w, host == 0 ? " / Linux x86-64 / ELF64\n" :
                    host == 1 ? " / Windows x86-64 / PE32+\n" : " / macOS x86-64 / Mach-O\n");
                return 0;
            }
            else if (EqualOption(option, "--help") || EqualOption(option, "-h"))
            {
                Usage(w);
                return 0;
            }
            // Native diagnostics are plain text on every host.
            else if (EqualOption(option, "--color=never")) continue;
            else if (EqualOption(option, "-fsyntax-only")) job.Check = true;
            else if (EqualOption(option, "--check"))
            {
                job.Check = true;
                w.Options |= CheckBodies;
            }
            else if (EqualOption(option, "-c") || EqualOption(option, "--emit=obj")) job.Object = true;
            else if (EqualOption(option, "-o") && i + 1 < argc && !job.Output) job.Output = argv[++i];
            else if (option[0] == '-' || job.Count == ModuleLimit - 1) return MissingOption(w, option);
            else job.Inputs[job.Count++] = option;
        }
        if (host != 0 && job.Target != host) return Usage(w);
        if (!SelectCpu(w, cpu, job.Target == host))
        {
            Say(w, "unsupported architecture for target: ");
            Say(w, cpu.Architecture);
            Say(w, "\n");
            return 64;
        }
        if (cpu.Print) return PrintCpu(w, cpu, job.Target);
        if (!job.NoLibrary && !LibraryRoots(job)) return Usage(w);
        if (job.Executable && (job.Check || job.Object || archives.Emit)) return Usage(w);
        if (job.Expression && (job.Count || !job.Expression[0])) return Usage(w);
        if (archives.Thin && !archives.Emit) return Usage(w);
        if (archives.Emit && (job.Count != 1 || job.Object || job.Check)) return Usage(w);
        if (job.Count > 1 && job.Object) return Usage(w);
        if (job.Target == 1) w.Options |= MsAbiHost | WindowsHost;
        if (job.Target == 2) w.Options |= DarwinHost;
        if (!job.Count && !job.Expression && !job.Executable) job.Object = true;
        if ((w.EntryName[0] || w.PackageLength || w.PageSize || job.Publisher)
            && (job.Target != 3 || job.Object || job.Check || archives.Emit))
            return Usage(w);
        if (job.Target == 3)
        {
            w.Options |= NextOSHost;
            if (!w.PackageLength) SetPackage(w, "dev.local.app", 13);
            if (!job.Output && !job.Object && !archives.Emit && !job.Check) job.Output = "a.vela";
        }
        archives.Platform = job.Target;
        if (!job.Output && !job.Count && !job.Object && !job.Check)
            job.Output = job.Target == 1 ? "a.exe" : "a.out";
        if (job.Runtime && (!job.Object || job.Target != 0 || job.Check)) return Usage(w);
        if ((w.Options & AbiInfo) && (!job.Object || job.Target >= 2 || job.Check)) return Usage(w);
        if (job.Object) w.Options |= ObjectFile;
        for (Id i = 0; i < job.Count; ++i)
            if (!InterfaceSource(job.Inputs[i], Length(job.Inputs[i]), job.Check || job.Count > 1)) return MissingOption(w, job.Inputs[i]);
        if (!job.Output && job.Count)
        {
            if (job.Object || archives.Emit)
            {
                Id n = Length(job.Inputs[0]);
                n -= Same(job.Inputs[0] + n - 5, ".cppm", 5) ? 4 : 3;
                for (Id i = 0; i < n; ++i) job.DefaultName[i] = job.Inputs[0][i];
                const char* ext = archives.Emit ? "bmi" : job.Target == 1 ? "obj" : "o";
                for (Id i = 0; i <= Length(ext); ++i) job.DefaultName[n + i] = ext[i];
                job.Output = job.DefaultName;
            }
            else job.Output = job.Target == 1 ? "a.exe" : "a.out";
        }
        outputPath = job.Output;
        return -1;
    }

    // Root checking in local free functions and follow all reachable
    // instantiations. External declarations do not require a linked body.
    auto CheckUnit(Workspace& w) noexcept -> int
    {
        if (!(w.Options & CheckBodies)) return 0;
        w.Options |= ObjectFile;
        w.CodeSize = ObjectStart;
        w.InitLabel = LabelId(w);
        Id last = w.Functions;
        for (Id i = 1; i <= last && !w.Status; ++i)
        {
            const auto& fn = w.Routines[i];
            if (!fn.Body || fn.Owner || (fn.Origin && !fn.ExplicitDefinition) ||
                Abbreviated(w, fn.SymbolId)) continue;
            Id file = w.Names[fn.SymbolId].ModuleId;
            if (file && !w.Files[file].Input) continue;
            Schedule(w, i);
        }
        if (FinishProgram(w)) return 0;
        Report(w);
        return 1;
    }

    // Ordinary new and delete need the SDK's global operators even without
    // an import. Resolve them privately, leaving the user's imports intact.
    auto UsesHeap(Workspace& w) noexcept -> bool
    {
        for (Id id = 1; id <= w.Modules; ++id)
        {
            w.File = id;
            const auto& file = w.Files[id];
            for (Id i = file.Body; i < file.Last; ++i)
            {
                if (w.Stream[i].Kind != Identifier) continue;
                bool release = Is(w, i, "delete");
                if (!release && !Is(w, i, "new")) continue;
                if (i > file.Body && (Is(w, i - 1, "operator") ||
                    (release && w.Stream[i - 1].Kind == '='))) continue;
                if (!release && w.Stream[i + 1].Kind == '(') continue;
                Id action = release ? (w.Stream[i + 1].Kind == '[' ? 2103 : 2101) : 2100;
                if (!Find(w, 1, OperatorBase + action)) return true;
            }
        }
        return false;
    }

    auto AllocationSupport(Workspace& w, const Invocation& job) noexcept -> bool
    {
        if (job.NoLibrary || !job.Library || archives.Emit || !UsesHeap(w)) return true;
        const char* suffix = "std/exception.ixx";
        Id length = Length(suffix);
        if (w.RootLength + length > 220) return Limit(w, "allocation module path too long");
        char name[224];
        for (Id i = 0; i < w.RootLength; ++i) name[i] = w.Root[i];
        for (Id i = 0; i < length; ++i) name[w.RootLength + i] = suffix[i];
        Id first = w.Sorted;
        w.AllocationModule = ModuleId(w, name, w.RootLength + length);
        return w.AllocationModule && Visit(w, w.AllocationModule, true) && Index(w, first);
    }

    auto PrepareCommand(Workspace& w, Invocation& job, Id host, int argc, char** argv) noexcept -> int
    {
        int result = ParseCommand(w, job, host, argc, argv);
        if (result >= 0) return result;
        if (!job.Count)
        {
            Id source = job.Expression ? ModuleId(w, "<command-line>", 14) : ModuleId(w, nullptr, 0);
            if (job.Expression)
            {
                Id length = Length(job.Expression);
                if (length > SourceLimit - 8) return Usage(w);
                for (Id i = 0; i < length; ++i) w.Source[i] = job.Expression[i];
                w.Files[source].End = length;
                w.SourceBytes = length + 4;
            }
            w.Files[source].Input = true;
            Visit(w, source, false);
        }
        for (Id unit = 0; unit < job.Count && !w.Status; ++unit)
        {
            const char* path = job.Inputs[unit];
            Id length = Length(path);
            w.RootLength = 0;
            for (Id i = 0; i < length; ++i)
            {
                w.Root[i] = path[i];
                if (path[i] == '/' || path[i] == '\\') w.RootLength = i + 1;
            }
            if (archives.Emit || !Same(path + length - 4, ".cpp", 4))
                InterfaceRoot(w, path, length);
            Id source = ModuleId(w, path, length);
            if (!source) break;
            if (w.Files[source].Input)
            {
                Fail(w, "duplicate translation unit");
                break;
            }
            job.Units[unit] = source;
            if (!RegisterInput(w, source)) break;
        }
        for (Id unit = 0; unit < job.Count && !w.Status; ++unit)
        {
            Id source = job.Units[unit];
            InputRoot(w, w.Files[source]);
            Visit(w, source, false);
        }
        if (w.Status || !Index(w) || !AllocationSupport(w, job))
        {
            Report(w);
            return 1;
        }
        if (!CheckGlobals(w) || (!archives.Emit && !BindUnits(w)))
        {
            Report(w);
            return 1;
        }
        BindBitcode(w);
        if (archives.Emit) return PublishInterface(w, job.Output);
        if (job.Check) return CheckUnit(w);
        if (job.Object && (job.Count || job.Expression))
        {
            Id entry = EntryPoint(w, "main", 0);
            if (!entry) entry = EntryPoint(w, "main", 2);
            if (entry) w.Routines[entry].Flags |= External;
        }
        return -1;
    }

    auto FinishCommand(Workspace& w, const Invocation& job, bool ready, Id bytes) noexcept -> int
    {
        if (!ready || w.Status)
        {
            Report(w);
            return ready ? 2 : 1;
        }
        if (SaveOutput(w, job.Output, bytes, !job.Object)) return 0;
        Say(w, "cannot write output\n");
        return 3;
    }
}
