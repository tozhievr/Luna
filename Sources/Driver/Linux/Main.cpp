/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import Executable;
import Native.Version;

namespace luna::native
{
    Workspace workspace;

    auto EqualOption(const char* value, const char* key) noexcept -> bool
    {
        Id n = Length(value);
        return Length(key) == n && Same(value, key, n);
    }

    auto Usage(Workspace& w) noexcept -> int
    {
        Say(w, "usage: luna [--target=linux|windows|macos] [-O0..-O3] [-march=x86-64-v3|-march=x86-64-v4] [-I modules]... [-c|-fsyntax-only] [main.cpp [unit.cpp ...]] [-o output]\n");
        return 64;
    }

    auto Driver(int argc, char** argv) noexcept -> int
    {
        auto& w = workspace;
        w.DirectLeaves = true;
        w.Optimization = 3;
        const char* inputs[ModuleLimit];
        Id count = 0;
        const char* output = nullptr;
        bool object = false;
        bool check = false;
        Id target = 0; // 0 linux, 1 windows, 2 macos
        for (int i = 1; i < argc; ++i)
        {
            const char* option = argv[i];
            if (Length(option) == 3 && option[0] == '-' && option[1] == 'O'
                && option[2] >= '0' && option[2] <= '3') w.Optimization = option[2] - '0';
            else if (EqualOption(option, "-march=x86-64-v3")) w.VectorBits = 256;
            else if (EqualOption(option, "-march=x86-64-v4")) w.VectorBits = 512;
            else if (EqualOption(option, "--target=linux")) target = 0;
            else if (EqualOption(option, "--target=windows") || EqualOption(option, "--target=win64")) target = 1;
            else if (EqualOption(option, "--target=macos") || EqualOption(option, "--target=darwin")) target = 2;
            else if (EqualOption(option, "-I") && i + 1 < argc && moduleRootCount < ModuleLimit)
            {
                const char* moduleRoot = argv[++i];
                if (!moduleRoot[0]) return Usage(w);
                moduleRoots[moduleRootCount++] = moduleRoot;
            }
            else if (EqualOption(option, "--version") && argc == 2)
            {
                Say(w, CompilerVersion());
                Say(w, " / Linux x86-64 / ELF64\n");
                return 0;
            }
            else if (EqualOption(option, "-fsyntax-only")) check = true;
            else if (EqualOption(option, "-c")) object = true;
            else if (EqualOption(option, "-o") && i + 1 < argc && !output) output = argv[++i];
            else if (option[0] == '-' || count == ModuleLimit - 1) return Usage(w);
            else inputs[count++] = option;
        }
        if (count > 1 && object) return Usage(w);
        const char* input = count ? inputs[0] : nullptr;
        if (!input) object = true;
        if (!object && !output) output = target == 1 ? "a.exe" : "a.out";
        if (target == 1) w.Options |= MsAbiHost | WindowsHost;
        if (target == 2) w.Options |= DarwinHost;
        if (object) w.Options |= ObjectFile;
        Id n = input ? Length(input) : 0;
        if (input && (n < 5 || n > 215 || !Same(input + n - 4, ".cpp", 4))) return Usage(w);
        char objectPath[224];
        if (input && object && !output)
        {
            for (Id i = 0; i < n - 3; ++i) objectPath[i] = input[i];
            objectPath[n - 3] = 'o';
            objectPath[n - 2] = 0;
            output = objectPath;
        }
        outputPath = output;
        if (!count)
        {
            Id source = ModuleId(w, nullptr, 0);
            Visit(w, source, false);
        }
        for (Id unit = 0; unit < count && !w.Status; ++unit)
        {
            const char* path = inputs[unit];
            Id length = Length(path);
            if (length < 5 || length > 215 || !Same(path + length - 4, ".cpp", 4)) return Usage(w);
            w.RootLength = 0;
            for (Id i = 0; i < length; ++i)
            {
                w.Root[i] = path[i];
                if (path[i] == '/') w.RootLength = i + 1;
            }
            Id source = ModuleId(w, path, length);
            if (!source) break;
            if (w.Files[source].State)
            {
                Fail(w, "duplicate translation unit");
                break;
            }
            Visit(w, source, false);
        }
        if (w.Status || !Index(w))
        {
            Report(w);
            return 1;
        }
        if (check) return 0;
        if (object && input)
        {
            Id entry = EntryPoint(w, "main", 0);
            if (!entry) entry = EntryPoint(w, "main", 2);
            if (entry) w.Routines[entry].Flags |= External;
        }
        bool ready = object ? Program(w) : target == 1 ? WindowsProgram(w) : target == 2 ? DarwinProgram(w) : LinuxProgram(w);
        if (!ready)
        {
            Report(w);
            return 1;
        }
        Id bytes = object ? (target == 1 ? CoffObject(w) : ElfObject(w))
            : target == 1 ? PeImage(w) : target == 2 ? MachImage(w) : LinuxImage(w);
        if (w.Status)
        {
            Report(w);
            return 2;
        }
        if (!SaveOutput(w, output, bytes, !object))
        {
            Say(w, "cannot write output\n");
            return 3;
        }
        return 0;
    }
}

int main(int argc, char** argv)
{
    return luna::native::Driver(argc, argv);
}
