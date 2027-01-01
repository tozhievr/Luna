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

    auto ImportName(Workspace& w, Module* primary = nullptr, bool header = false) noexcept -> Id
    {
        char path[224];
        Id length = w.RootLength;
        for (Id i = 0; i < length; ++i) path[i] = w.Root[i];
        auto& unit = w.Files[w.File];
        Id stem = 0;
        if (!header && Take(w, ':'))
        {
            const auto& owner = w.Files[unit.Primary ? unit.Primary : w.File];
            if (!owner.Named || !owner.Stem) return Fail(w, "partition outside a named module");
            stem = owner.Stem;
            if (stem < owner.Prefix || length + (stem - owner.Prefix) >= 215)
                return Limit(w, "partition path too long");
            for (Id i = owner.Prefix; i < stem; ++i) path[length++] = owner.Path[i];
            path[length++] = '-';
        }
        for (;;)
        {
            if (!Take(w, Identifier)) return Fail(w, "expected file-based module name");
            const auto& part = w.Stream[w.Position - 1];
            if (length > 215 || part.Length > 215 - length) return Limit(w, "import path too long");
            for (Id i = 0; i < part.Length; ++i) path[length++] = w.Source[part.Begin + i];
            if (Take(w, '.')) path[length++] = '/';
            else if (header && !stem && Take(w, ':'))
            {
                stem = length;
                path[length++] = '-';
            }
            else break;
        }
        if (!Need(w, ';')) return 0;
        if (header)
        {
            unit.Named = true;
            unit.Prefix = w.RootLength;
            unit.Stem = stem ? stem : length;
        }
        path[length++] = '.';
        path[length++] = 'i';
        path[length++] = 'x';
        path[length++] = 'x';
        // RegisterInput gives explicit inputs priority. Once resolved, a
        // named interface has one identity even across distinct import roots.
        for (Id i = 1; i <= w.Modules; ++i)
        {
            const auto& file = w.Files[i];
            if (!file.Named || (header && i == w.File)) continue;
            if (file.Length - file.Prefix != length - w.RootLength ||
                !Same(file.Path + file.Prefix, path + w.RootLength, length - w.RootLength)) continue;
            if (primary) return Fail(w, "duplicate module interface");
            return i;
        }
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

    auto ModuleHeader(Workspace& w, const Module& file) noexcept -> bool
    {
        w.Position = file.First;
        if (At(w, "module") && w.Stream[w.Position + 1].Kind == ';')
        {
            w.Position += 2;
            if (!At(w, "module") && (!At(w, "export") || !Is(w, w.Position + 1, "module")))
                return Fail(w, "expected named module after global module fragment");
        }
        return true;
    }

    // Register identities before resolving imports so that neither the
    // command-line order nor the physical file name determines visibility.
    auto RegisterInput(Workspace& w, Id id) noexcept -> bool
    {
        auto& file = w.Files[id];
        w.File = id;
        w.Position = 0;
        file.Input = true;
        file.Prefix = w.RootLength;
        if (!Read(w, file, false) || !Scan(w, file, archives.Draft) || !ModuleHeader(w, file)) return false;
        if (Eat(w, "export") && Eat(w, "module")) return ImportName(w, &file, true) == id;
        return true;
    }

    auto InputRoot(Workspace& w, const Module& file) noexcept -> void
    {
        w.RootLength = file.Prefix;
        for (Id i = 0; i < file.Prefix; ++i) w.Root[i] = file.Path[i];
    }

    // Only export import contributes to the transitive interface. A module
    // reached twice shares tokens, names and code, even in a diamond graph.
    auto Visit(Workspace& w, Id id, bool imported) noexcept -> bool
    {
        auto& file = w.Files[id];
        if (file.State == 2) return true;
        if (file.State == 1) return Fail(w, "cyclic module import");
        file.State = 1;
        if (!imported) file.Input = true;
        w.File = id;
        w.Position = 0;
        // A command-line source already occupies its range in the input pool.
        if (!file.First)
        {
            if (!file.End && (imported ? !ReadImport(w, file) : !Read(w, file, false))) return false;
            if (!Scan(w, file, archives.Draft)) return false;
            file.Prefix = w.RootLength;
        }
        if (!ModuleHeader(w, file)) return false;
        file.Exports[id / 64] |= 1ull << (id % 64);
        file.Visible[id / 64] |= 1ull << (id % 64);
        // A named interface may repeat the identity of its import path.
        if (At(w, "export"))
        {
            Id first = w.Position++;
            if (Eat(w, "module"))
            {
                Module* identity = !file.Named && !imported ? &file : nullptr;
                if (ImportName(w, identity, true) != id)
                    return Fail(w, "module name does not match import path");
            }
            else w.Position = first;
        }
        else if (!imported && At(w, "module"))
        {
            // Implementation units name their interface; the body still
            // belongs to this translation unit.
            ++w.Position;
            if (archives.Emit) return Fail(w, "a module implementation is not an interface");
            Id primary = ImportName(w);
            Id resume = w.Position;
            if (!primary) return false;
            if (w.Files[primary].Input) InputRoot(w, w.Files[primary]);
            if (!Visit(w, primary, true)) return false;
            if (w.Files[primary].Input) InputRoot(w, file);
            w.File = id;
            w.Position = resume;
            if (!w.Files[primary].Named) return Fail(w, "expected a primary module interface");
            file.Primary = primary;
            for (Id i = 0; i < ModuleLimit / 64; ++i)
                file.Visible[i] |= w.Files[primary].Exports[i];
        }
        while (!w.Status)
        {
            Id start = w.Position;
            bool reexport = Eat(w, "export");
            if (reexport && file.Primary) return Fail(w, "cannot export from a module implementation");
            if (file.Named && At(w, "module") && w.Stream[w.Position + 1].Kind == ':')
            {
                w.Position = start;
                break;
            }
            if (At(w, "module")) return Fail(w, "module identity comes from the file path");
            if (!Eat(w, "import"))
            {
                w.Position = start;
                break;
            }
            Id dependency = ImportName(w);
            Id resume = w.Position;
            if (!dependency) return false;
            if (dependency == file.Primary) return Fail(w, "implementation already imports its own module");
            if (w.Files[dependency].Input) InputRoot(w, w.Files[dependency]);
            if (!Visit(w, dependency, true)) return false;
            if (w.Files[dependency].Input) InputRoot(w, file);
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
