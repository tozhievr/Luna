/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Modules;

export namespace luna::native
{
    Id archiveWindow[65536];

    auto PutWord(Byte* out, Word value) noexcept -> void
    {
        for (Id i = 0; i < 8; ++i) out[i] = static_cast<Byte>(value >> (8 * i));
    }

    auto PutField(Byte* out, const char* text, Id n) noexcept -> Id
    {
        PutWord(out, n);
        for (Id i = 0; i < n; ++i) out[8 + i] = static_cast<Byte>(text[i]);
        return 8 + n;
    }

    // The directory keeps the primary module first. Use the stable discovery
    // order of the dependency graph, never absolute paths or timestamps.
    auto EncodeArchive(Workspace& w) noexcept -> Id
    {
        Id lengths[ModuleLimit]{};
        Id count = 0;
        Id references = 0;
        for (Id i = 1; i <= w.Modules; ++i)
        {
            Id owner = archives.Files[i];
            if (!archives.Thin || !owner) ++count;
            else if (!archives.Providers[owner].Referenced)
            {
                archives.Providers[owner].Referenced = true;
                ++references;
            }
        }
        // The input pool bounds the sum of all body sizes. PackBlock never
        // exceeds that. Allow for both names and references before writing.
        if (SourceLimit + ModuleLimit * 640 + 256 > ImageLimit)
            return Limit(w, "insufficient LBMI output storage");
        Byte* out = w.Image;
        PutWord(out, 0x00000003494d424cull);
        const char* profile = ArchiveProfile();
        Id at = 8 + PutField(out + 8, profile, Length(profile));
        PutWord(out + at, ArchiveSchema);
        PutWord(out + at + 8, count);
        Id codeLength = at + 16;
        PutWord(out + codeLength, 0);
        PutWord(out + at + 24, references);
        at += 32;
        for (Id i = 1; i <= archives.Count; ++i)
        {
            const auto& item = archives.Providers[i];
            if (!item.Referenced) continue;
            at += PutField(out + at, item.Name, item.Length);
            at += PutField(out + at, item.Digest, 64);
        }
        for (Id i = 1; i <= w.Modules; ++i)
        {
            if (archives.Thin && archives.Files[i]) continue;
            const auto& file = w.Files[i];
            char name[224];
            Id n = LogicalName(w, file, name);
            if (!InterfaceName(name, n)) return Fail(w, "invalid LBMI module identity");
            at += PutField(out + at, name, n);
            PutWord(out + at, file.End - file.Start);
            lengths[i] = at + 8;
            PutWord(out + at + 16, 0);
            PutWord(out + at + 24, 0);
            at += 32;
        }
        for (Id i = 1; i <= w.Modules; ++i)
        {
            if (!lengths[i]) continue;
            const auto& file = w.Files[i];
            Id size = PackBlock(w.Source + file.Start, file.End - file.Start, out + at, archiveWindow);
            PutWord(out + lengths[i], size);
            at += size;
        }
        // A full re-export of a declaration-only interface must carry
        // its original implementations. Thin imports retain the digest.
        if (!archives.Thin && bitcode.Modules)
        {
            Id start = at;
            PutWord(out + at, 0x53494d4c);
            at += 4;
            for (Id i = 1; i <= bitcode.Modules; ++i)
            {
                const auto& unit = bitcode.Units[i];
                PutWord(out + at, unit.Size);
                at += 8;
                for (Id j = 0; j < unit.Size; ++j)
                    out[at++] = static_cast<Byte>(w.Source[unit.Start + j]);
            }
            PutWord(out + codeLength, at - start);
        }
        ArchiveDigest(out, at, reinterpret_cast<char*>(out + at));
        return at + 64;
    }

    auto InterfaceSource(const char* path, Id n, bool allowInterface) noexcept -> bool
    {
        if (n < 5 || n > 215) return false;
        if (Same(path + n - 4, ".cpp", 4) || (n > 5 && Same(path + n - 5, ".cppm", 5))) return true;
        return (archives.Emit || allowInterface) && Same(path + n - 4, ".ixx", 4);
    }

    auto InterfaceRoot(Workspace& w, const char* path, Id length) noexcept -> void
    {
        // An implicit file module is relative to the closest explicit
        // module search root, e.g. -I SDK/Linux for Luna/IO.ixx.
        Id best = 0;
        for (Id i = 0; i < moduleRootCount; ++i)
        {
            const char* root = moduleRoots[i];
            Id n = Length(root);
            while (n && (root[n - 1] == '/' || root[n - 1] == '\\')) --n;
            if (n < length && (path[n] == '/' || path[n] == '\\')
                && n + 1 > best && Same(path, root, n)) best = n + 1;
        }
        if (best) w.RootLength = best;
    }

    auto PublishInterface(Workspace& w, const char* path) noexcept -> int
    {
        Id n = EncodeArchive(w);
        if (w.Status)
        {
            Report(w);
            return 1;
        }
        if (SaveOutput(w, path, n, false)) return 0;
        Say(w, "cannot write LBMI output\n");
        return 3;
    }
}
