/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Tokens;
export import Native.ArchiveBlocks;
export import Native.ArchiveDigest;

export namespace luna::native
{
    // LBMI v3. Native keeps complete module bodies, so templates and
    // overloads are compiled in the consuming session. The recipe and
    // linked-code fields are optional. The v3 schema belongs to the wire.
    constexpr Word ArchiveSchema = 0xaa50f1ebf6b271c0ull;

    struct Provider
    {
        char Name[224];
        char Path[224];
        char Digest[64];
        Id Length;
        Id State;
        bool Pinned;
        bool Referenced;
    };

    struct Interface
    {
        char Name[224];
        Id Length;
        Id Start;
        Id End;
        Id Owner;
        Id Raw;
        Id Stored;
        Id Syntax;
        Id Recipe;
    };

    struct ArchiveSet
    {
        Provider Providers[ModuleLimit];
        Interface Units[ModuleLimit];
        Id Files[ModuleLimit];
        Id Count;
        Id Entries;
        Id Platform;
        bool Draft;
        bool Emit;
        bool Thin;
    };

    ArchiveSet archives;

    auto ArchiveProfile() noexcept -> const char*
    {
        if (archives.Platform == 1)
            return archives.Draft ? "win11:1:0:false:false" : "win11:0:0:false:false";
        if (archives.Platform == 3)
            return archives.Draft ? "nextos:1:0:false:false" : "nextos:0:0:false:false";
        if (archives.Platform == 2)
            return archives.Draft ? "macos:1:0:false:false" : "macos:0:0:false:false";
        return archives.Draft ? "linux:1:0:false:false" : "linux:0:0:false:false";
    }

    auto InterfaceName(const char* text, Id n) noexcept -> bool
    {
        if (!n || n > 215) return false;
        bool first = true;
        for (Id i = 0; i < n; ++i)
        {
            char c = text[i];
            if (!Letter(c) && (first || (!Digit(c) && c != '.'))) return false;
            first = c == '.';
        }
        return !first;
    }

    auto LogicalName(Workspace& w, const Module& file, char* name) noexcept -> Id
    {
        if (file.Length <= w.RootLength + 4) return 0;
        Id n = file.Length - w.RootLength - 4;
        for (Id i = 0; i < n; ++i)
        {
            char c = file.Path[w.RootLength + i];
            name[i] = c == '/' || c == '\\' ? '.' : c;
        }
        name[n] = 0;
        return n;
    }

    auto FindProvider(const char* name, Id length) noexcept -> Id
    {
        for (Id i = 1; i <= archives.Count; ++i)
        {
            const auto& item = archives.Providers[i];
            if (item.Length == length && Same(name, item.Name, length)) return i;
        }
        return 0;
    }

    auto FindInterface(const char* name, Id length) noexcept -> Id
    {
        for (Id i = 1; i <= archives.Entries; ++i)
        {
            const auto& item = archives.Units[i];
            if (item.Length == length && Same(name, item.Name, length)) return i;
        }
        return 0;
    }

    auto MapProvider(Workspace& w, const char* name, Id n, const char* path) noexcept -> Id
    {
        if (!InterfaceName(name, n)) return Fail(w, "invalid LBMI module name");
        if (FindProvider(name, n)) return Fail(w, "duplicate LBMI mapping");
        if (archives.Count + 1 >= ModuleLimit) return Limit(w, "too many LBMI providers");
        Id length = Length(path);
        if (!length || length > 220) return Fail(w, "invalid LBMI file path");
        Id index = ++archives.Count;
        auto& file = archives.Providers[index];
        file.Length = n;
        for (Id i = 0; i < n; ++i) file.Name[i] = name[i];
        for (Id i = 0; i <= length; ++i) file.Path[i] = path[i];
        return index;
    }

    auto ArchiveMapping(Workspace& w, const char* value) noexcept -> bool
    {
        Id n = 0;
        while (value[n] && value[n] != '=') ++n;
        if (value[n] != '=') return Fail(w, "expected -fmodule-file=Name=path");
        return MapProvider(w, value, n, value + n + 1) != 0;
    }
}
