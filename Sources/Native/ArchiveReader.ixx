/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Bitcode;

export namespace luna::native
{
    struct Reader
    {
        const Byte* Bytes;
        Id Position;
        Id End;
    };

    auto ArchiveWord(Reader& r) noexcept -> Word
    {
        if (r.End - r.Position < 8) return ~0ull;
        Word result = 0;
        for (Id i = 0; i < 8; ++i)
            result |= static_cast<Word>(r.Bytes[r.Position++]) << (8 * i);
        return result;
    }

    auto ArchiveField(Reader& r, char* out, Id limit) noexcept -> Id
    {
        Word size = ArchiveWord(r);
        if (!size || size > limit || size > r.End - r.Position) return 0;
        Id n = static_cast<Id>(size);
        for (Id i = 0; i < n; ++i) out[i] = static_cast<char>(r.Bytes[r.Position++]);
        return n;
    }

    auto PinProvider(Workspace& w, const Provider& parent, Reader& r) noexcept -> Id
    {
        char name[224];
        char digest[64];
        Id n = ArchiveField(r, name, 215);
        if (!InterfaceName(name, n) || ArchiveField(r, digest, 64) != 64)
            return Fail(w, "invalid thin LBMI reference");
        for (Id i = 0; i < 64; ++i)
            if (!Digit(digest[i]) && (digest[i] < 'a' || digest[i] > 'f'))
                return Fail(w, "invalid thin LBMI digest");
        Id id = FindProvider(name, n);
        if (!id)
        {
            // The archive supplies a logical name only. A thin dependency
            // lives beside its parent unless the command line maps it.
            Id prefix = 0;
            for (Id i = 0; parent.Path[i]; ++i)
                if (parent.Path[i] == '/' || parent.Path[i] == '\\') prefix = i + 1;
            if (prefix + n + 4 > 220) return Limit(w, "thin LBMI path too long");
            char path[224];
            for (Id i = 0; i < prefix; ++i) path[i] = parent.Path[i];
            for (Id i = 0; i < n; ++i) path[prefix + i] = name[i];
            const char* suffix = ".bmi";
            for (Id i = 0; i <= 4; ++i) path[prefix + n + i] = suffix[i];
            id = MapProvider(w, name, n, path);
            if (!id) return 0;
        }
        auto& item = archives.Providers[id];
        if ((item.Pinned || item.State == 2) && !Same(item.Digest, digest, 64))
            return Fail(w, "stale or conflicting thin LBMI dependency");
        for (Id i = 0; i < 64; ++i) item.Digest[i] = digest[i];
        item.Pinned = true;
        if (!item.State) item.State = 1;
        return id;
    }

    auto ReadSizes(Reader& r, Id& raw, Id& stored, Id& budget) noexcept -> bool
    {
        Word n = ArchiveWord(r);
        Word size = ArchiveWord(r);
        if (n > budget || size > n || n > size * 44) return false;
        raw = static_cast<Id>(n);
        stored = static_cast<Id>(size);
        budget -= raw;
        return true;
    }

    auto ReadBlocks(Workspace& w, Interface& item, Reader& r) noexcept -> bool
    {
        if (!item.Raw || item.Stored > r.End - r.Position)
            return Fail(w, "empty or truncated LBMI source");
        if (w.SourceBytes > SourceLimit - 8 || item.Raw > SourceLimit - 8 - w.SourceBytes)
            return Limit(w, "LBMI source storage exhausted");
        item.Start = w.SourceBytes;
        item.End = item.Start + item.Raw;
        if (!UnpackBlock(r.Bytes + r.Position, item.Stored, w.Source + item.Start, item.Raw))
            return Fail(w, "invalid LBMI source block");
        w.SourceBytes = item.End + 4;
        for (Id i = item.End; i < w.SourceBytes; ++i) w.Source[i] = 0;
        r.Position += item.Stored;
        if (item.Recipe > r.End - r.Position ||
            !UnpackBlock(r.Bytes + r.Position, item.Recipe, nullptr, item.Syntax))
            return Fail(w, "invalid LBMI recipe block");
        r.Position += item.Recipe;
        Id previous = FindInterface(item.Name, item.Length);
        if (previous)
        {
            const auto& other = archives.Units[previous];
            if (item.Raw != other.Raw || !Same(w.Source + item.Start, w.Source + other.Start, item.Raw))
                return Fail(w, "conflicting LBMI definitions");
        }
        return true;
    }

    auto DecodeArchive(Workspace& w, Id index, Id size) noexcept -> bool
    {
        auto& file = archives.Providers[index];
        const char* text = reinterpret_cast<const char*>(w.Image);
        if (size < 72 || !Same(text, "LBMI", 4))
            return Fail(w, "expected a Luna LBMI archive");
        char digest[64];
        ArchiveDigest(w.Image, size - 64, digest);
        if (!Same(digest, text + size - 64, 64)) return Fail(w, "invalid LBMI digest");
        if (file.Pinned && !Same(digest, file.Digest, 64)) return Fail(w, "stale thin LBMI dependency");
        for (Id i = 0; i < 64; ++i) file.Digest[i] = digest[i];
        bool legacy = w.Image[4] == 2;
        if ((!legacy && w.Image[4] != 3) || w.Image[5] || w.Image[6] || w.Image[7])
            return Fail(w, "unsupported LBMI version");
        Reader r{};
        r.Bytes = w.Image;
        r.Position = 8;
        r.End = size - 64;
        char profile[64];
        Id length = ArchiveField(r, profile, 64);
        const char* expected = ArchiveProfile();
        if (length != Length(expected) || !Same(profile, expected, length))
            return Fail(w, "incompatible LBMI platform or language revision");
        if (!legacy && ArchiveWord(r) != ArchiveSchema) return Fail(w, "incompatible LBMI schema");
        Word count = ArchiveWord(r);
        Word code = legacy ? 0 : ArchiveWord(r);
        Word references = legacy ? 0 : ArchiveWord(r);
        if (!count || count >= ModuleLimit - archives.Entries || references >= ModuleLimit || code > r.End)
            return Fail(w, "invalid LBMI directory");
        bool pinned[ModuleLimit]{};
        for (Id i = 0; i < references; ++i)
        {
            Id id = PinProvider(w, file, r);
            if (!id || id == index || pinned[id]) return Fail(w, "invalid thin LBMI dependency");
            pinned[id] = true;
        }
        Id before = archives.Entries;
        Id budget = 512u * 1024 * 1024;
        bool present = false;
        for (Id i = 0; i < count; ++i)
        {
            auto& item = archives.Units[++archives.Entries];
            item.Owner = index;
            item.Length = ArchiveField(r, item.Name, 215);
            if (!InterfaceName(item.Name, item.Length) || pinned[FindProvider(item.Name, item.Length)])
                return Fail(w, "invalid LBMI interface name");
            for (Id j = before + 1; j < archives.Entries; ++j)
            {
                const auto& prior = archives.Units[j];
                if (prior.Length == item.Length && Same(prior.Name, item.Name, item.Length))
                    return Fail(w, "duplicate LBMI interface");
            }
            if (file.Length == item.Length && Same(file.Name, item.Name, file.Length)) present = true;
            if (legacy)
            {
                Word n = ArchiveWord(r);
                if (n > SourceLimit) return Fail(w, "invalid LBMI v2 source size");
                item.Raw = static_cast<Id>(n);
                item.Stored = item.Raw;
                if (!ReadBlocks(w, item, r)) return false;
            }
            else if (!ReadSizes(r, item.Raw, item.Stored, budget) ||
                     !ReadSizes(r, item.Syntax, item.Recipe, budget))
                return Fail(w, "invalid LBMI block sizes");
        }
        if (!present) return Fail(w, "requested module is absent from LBMI");
        if (legacy)
        {
            Word linked = ArchiveWord(r);
            code = r.End - r.Position;
            if (linked > 1 || code < 8 || !Same(text + r.Position, "LMIR", 4))
                return Fail(w, "invalid LBMI v2 trailer");
        }
        else
        {
            for (Id i = before + 1; i <= archives.Entries; ++i)
                if (!ReadBlocks(w, archives.Units[i], r)) return false;
        }
        if (code != r.End - r.Position) return Fail(w, "invalid LBMI payload size");
        if (code >= 4 && Same(text + r.Position, "LMIS", 4))
        {
            r.Position += 4;
            if (r.Position == r.End) return Fail(w, "empty LMIS collection");
            while (r.Position < r.End)
            {
                Word n = ArchiveWord(r);
                if (n > r.End - r.Position) return Fail(w, "invalid LMIS record");
                if (!DecodeBitcode(w, index, r.Bytes + r.Position, static_cast<Id>(n))) return false;
                r.Position += static_cast<Id>(n);
            }
        }
        else if (code && !DecodeBitcode(w, index, r.Bytes + r.Position, static_cast<Id>(code))) return false;
        file.State = 2;
        return true;
    }

    // Read via the host's normal file layer, including its output-alias
    // check. The image is available as scratch until code emission begins.
    auto ReadArchive(Workspace& w, Id index) noexcept -> bool
    {
        const auto& item = archives.Providers[index];
        Module input{};
        input.Length = Length(item.Path);
        for (Id i = 0; i <= input.Length; ++i) input.Path[i] = item.Path[i];
        if (!Read(w, input, false)) return Fail(w, "cannot read LBMI provider");
        Id size = input.End - input.Start;
        for (Id i = 0; i < size; ++i) w.Image[i] = static_cast<Byte>(w.Source[input.Start + i]);
        w.SourceBytes = input.Start;
        bool ok = DecodeArchive(w, index, size);
        for (Id i = 0; i < size; ++i) w.Image[i] = 0;
        return ok;
    }

    auto ReadImport(Workspace& w, Module& file) noexcept -> bool
    {
        if (!archives.Count) return Read(w, file, true);
        char name[224];
        Id n = LogicalName(w, file, name);
        Id index = FindProvider(name, n);
        if (index && !archives.Providers[index].State)
        {
            archives.Providers[index].State = 1;
            // An explicit mapping can precede the archive that depends on
            // it. Drain the queue irrespective of the command line order.
            Id next = index;
            while (next)
            {
                if (!ReadArchive(w, next)) return false;
                next = 0;
                for (Id i = 1; i <= archives.Count; ++i)
                    if (archives.Providers[i].State == 1) next = i;
            }
        }
        Id found = FindInterface(name, n);
        if (!found) return Read(w, file, true);
        const auto& unit = archives.Units[found];
        file.Start = unit.Start;
        file.End = unit.End;
        archives.Files[w.File] = unit.Owner;
        return true;
    }
}
