/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.ArchiveReader;

export namespace luna::native
{
    auto ModuleId(Workspace& w, const char* path, Id length) noexcept -> Id
    {
        for (Id i = 1; i <= w.Modules; ++i)
        {
            const auto& file = w.Files[i];
            if (file.Length == length && Same(file.Path, path, length)) return i;
        }
        if (w.Modules + 1 >= ModuleLimit) return Limit(w, "module storage exhausted");
        if (length > 220) return Limit(w, "module path too long");
        Id id = ++w.Modules;
        auto& file = w.Files[id];
        file.Length = length;
        for (Id i = 0; i < length; ++i) file.Path[i] = path[i];
        return id;
    }

    auto ImportName(Workspace& w, Module* primary = nullptr) noexcept -> Id
    {
        char path[224];
        Id length = w.RootLength;
        for (Id i = 0; i < length; ++i) path[i] = w.Root[i];
        for (;;)
        {
            if (!Take(w, Identifier)) return Fail(w, "expected file-based module name");
            const auto& part = w.Stream[w.Position - 1];
            if (length > 215 || part.Length > 215 - length) return Limit(w, "import path too long");
            for (Id i = 0; i < part.Length; ++i) path[length++] = w.Source[part.Begin + i];
            if (!Take(w, '.')) break;
            path[length++] = '/';
        }
        if (!Need(w, ';')) return 0;
        path[length++] = '.';
        path[length++] = 'i';
        path[length++] = 'x';
        path[length++] = 'x';
        if (primary)
        {
            // A primary interface can be compiled under any source name.
            // Use its declared identity for the archive and cycle checks.
            for (Id i = 0; i < length; ++i) primary->Path[i] = path[i];
            primary->Path[length] = 0;
            primary->Length = length;
            return w.File;
        }
        return ModuleId(w, path, length);
    }

    // Only export import contributes to the transitive interface. A module
    // reached twice shares tokens, names and code, even in a diamond graph.
    auto Visit(Workspace& w, Id id, bool imported, bool primary = false) noexcept -> bool
    {
        auto& file = w.Files[id];
        if (file.State == 2) return true;
        if (file.State == 1) return Fail(w, "cyclic module import");
        file.State = 1;
        w.File = id;
        w.Position = 0;
        // A command-line source already occupies its range in the input pool.
        if (!file.End && (imported ? !ReadImport(w, file) : !Read(w, file, false))) return false;
        if (!Scan(w, file)) return false;
        w.Position = file.First;
        file.Exports[id / 64] |= 1ull << (id % 64);
        file.Visible[id / 64] |= 1ull << (id % 64);
        // A named interface may repeat the identity of its import path.
        if ((imported || primary) && At(w, "export"))
        {
            Id first = w.Position++;
            if (Eat(w, "module"))
            {
                file.Named = true;
                if (ImportName(w, primary ? &file : nullptr) != id)
                    return Fail(w, "module name does not match import path");
            }
            else w.Position = first;
        }
        while (!w.Status)
        {
            Id start = w.Position;
            bool reexport = Eat(w, "export");
            if (At(w, "module")) return Fail(w, "module identity comes from the file path");
            if (!Eat(w, "import"))
            {
                w.Position = start;
                break;
            }
            Id dependency = ImportName(w);
            Id resume = w.Position;
            if (!dependency || !Visit(w, dependency, true)) return false;
            w.File = id;
            w.Position = resume;
            for (Id i = 0; i < ModuleLimit / 64; ++i)
            {
                auto bits = w.Files[dependency].Exports[i];
                file.Visible[i] |= bits;
                if (reexport) file.Exports[i] |= bits;
            }
        }
        file.Body = w.Position;
        w.Order[w.Sorted++] = id;
        file.State = 2;
        return !w.Status;
    }

    auto Load(Workspace& w, const char* path, Id length) noexcept -> bool
    {
        if (length < 6 || length > 215 || path[0] != '/'
            || !Same(path + length - 4, ".cpp", 4)) return Fail(w, "expected an absolute .cpp path");
        for (Id i = 0; i < length; ++i)
        {
            w.Root[i] = path[i];
            if (path[i] == '/') w.RootLength = i + 1;
        }
        return Visit(w, ModuleId(w, path, length), false);
    }

    // Additional translation units share the module cache, not lexical
    // visibility. The list is relative to the primary source's workspace.
    auto LoadUnits(Workspace& w) noexcept -> bool
    {
        char path[224];
        Id root = w.RootLength;
        for (Id i = 0; i < root; ++i) path[i] = w.Root[i];
        const auto& source = w.Files[1];
        Id stem = source.Length - 4;
        Module manifest{};
        manifest.Length = stem + 6;
        const char* suffix = ".units";
        for (Id i = 0; i < stem; ++i) manifest.Path[i] = source.Path[i];
        for (Id i = 0; i < 6; ++i) manifest.Path[stem + i] = suffix[i];
        if (!Read(w, manifest, false)) return false;
        Id next = manifest.Start;
        while (next < manifest.End && !w.Status)
        {
            Id length = root;
            while (next < manifest.End && w.Source[next] != '\n')
            {
                char c = w.Source[next++];
                if (length >= 215 || (!Letter(c) && !Digit(c) && c != '.' && c != '/'))
                    return Fail(w, "invalid translation unit path");
                if ((length == root || path[length - 1] == '/') && !Letter(c))
                    return Fail(w, "invalid translation unit component");
                path[length++] = c;
            }
            ++next;
            if (length == root) continue;
            if (length < root + 5 || (!Same(path + length - 4, ".cpp", 4)
                && !Same(path + length - 4, ".ixx", 4)))
                return Fail(w, "expected a .cpp or .ixx translation unit");
            Id id = ModuleId(w, path, length);
            if (!id || w.Files[id].State || !Visit(w, id, false)) return Fail(w, "duplicate translation unit");
        }
        return !w.Status;
    }
}
