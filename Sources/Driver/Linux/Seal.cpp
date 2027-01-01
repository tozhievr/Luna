/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import Native.Library;
import Native.Linkage;

namespace luna::native
{
    Workspace workspace;

    auto Usage(Workspace& w) noexcept -> int
    {
        Say(w, "usage: luna-seal [-O0..-O3] [-I modules]... [--library family] package publisher-id epoch source.cpp output.seal\n");
        return 64;
    }

    auto Cross(int argc, char** argv) noexcept -> int
    {
        auto& w = workspace;
        w.Optimization = 3;
        w.DirectLeaves = true;
        const char* family = nullptr;
        int i = 1;
        while (i < argc && argv[i][0] == '-')
        {
            const char* flag = argv[i++];
            if (Length(flag) == 3 && flag[1] == 'O' && flag[2] >= '0' && flag[2] <= '3')
                w.Optimization = flag[2] - '0';
            else if (Length(flag) == 2 && flag[1] == 'I' && i < argc && argv[i][0]
                && moduleRootCount < ModuleLimit) moduleRoots[moduleRootCount++] = argv[i++];
            else if (Length(flag) == 9 && Same(flag, "--library", 9) && i < argc && !family)
            {
                family = argv[i++];
                Id n = Length(family);
                if (!n || n > 127) return Usage(w);
                for (Id j = 0; j < n; ++j)
                    if (!Letter(family[j]) && !Digit(family[j]) && family[j] != '.' && family[j] != '-')
                        return Usage(w);
            }
            else return Usage(w);
        }
        if (argc - i != 5) return Usage(w);
        const char* package = argv[i++];
        Id length = Length(package);
        if (!length || length > 127) return Usage(w);
        for (Id j = 0; j < length; ++j)
        {
            char c = package[j];
            if (!Letter(c) && !Digit(c) && c != '.' && c != '-') return Usage(w);
            w.Package[j] = c;
        }
        w.PackageLength = length;
        const char* key = argv[i++];
        if (Length(key) != 64) return Usage(w);
        Byte publisher[32];
        bool present = false;
        for (Id j = 0; j < 32; ++j)
        {
            Id high = Hex(key[j * 2]);
            Id low = Hex(key[j * 2 + 1]);
            if (high >= 16 || low >= 16) return Usage(w);
            publisher[j] = static_cast<Byte>(high * 16 + low);
            if (publisher[j]) present = true;
        }
        if (!present) return Usage(w);
        const char* number = argv[i++];
        Word epoch = 0;
        for (Id j = 0; number[j]; ++j)
        {
            if (!Digit(number[j])) return Usage(w);
            Id digit = number[j] - '0';
            if (epoch > (0xffffffffffffffffull - digit) / 10) return Usage(w);
            epoch = epoch * 10 + digit;
        }
        if (!epoch) return Usage(w);
        const char* path = argv[i++];
        outputPath = argv[i];
        Id n = Length(path);
        if (n < 5 || n > 215 || !Same(path + n - 4, ".cpp", 4)) return Usage(w);
        for (Id j = 0; j < n; ++j) if (path[j] == '/') w.RootLength = j + 1;
        for (Id j = 0; j < w.RootLength; ++j) w.Root[j] = path[j];
        Id source = ModuleId(w, path, n);
        Id bytes = 0;
        if (source && Visit(w, source, false) && Index(w) && CheckGlobals(w) && BindUnits(w))
        {
            if (family)
            {
                if (LibraryProgram(w, catalogue)) bytes = LibraryImage(w, catalogue, family, publisher, epoch);
            }
            else if (SealProgram(w)) bytes = SealImage(w, publisher, epoch);
        }
        if (!bytes || w.Status)
        {
            Report(w);
            return 1;
        }
        if (SaveOutput(w, outputPath, bytes, false)) return 0;
        Say(w, "cannot write output\n");
        return 3;
    }
}

int main(int argc, char** argv)
{
    return luna::native::Cross(argc, argv);
}
