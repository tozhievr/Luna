/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Workspace;

export namespace luna::native
{
    extern "C" long luna_read(long fd, void* buffer, unsigned long bytes);
    extern "C" long luna_write(long fd, const void* buffer, unsigned long bytes);
    extern "C" long luna_open(const char* path, long flags, long mode);
    extern "C" long luna_close(long fd);
    extern "C" long luna_rename(const char* source, const char* destination);
    extern "C" long luna_unlink(const char* path);

    const char* moduleRoots[ModuleLimit];
    Id moduleRootCount;
    const char* outputPath;
    extern "C" long luna_stat(const char* path, void* metadata);

    auto HostOpen(const char* path, long flags, long mode) noexcept -> long
    {
        long translated = flags & 3;
        if (flags & 64) translated |= 0x200;
        if (flags & 128) translated |= 0x800;
        if (flags & 512) translated |= 0x400;
        if (flags & 1024) translated |= 8;
        return luna_open(path, translated, mode);
    }

    auto SameFile(const char* a, const char* b) noexcept -> bool
    {
        if (!a || !b) return false;
        Word first[18];
        Word second[18];
        if (luna_stat(a, first) || luna_stat(b, second)) return false;
        return first[0] == second[0] && first[1] == second[1];
    }

    auto Send(long fd, const Byte* data, Id bytes) noexcept -> bool
    {
        Id done = 0;
        while (done < bytes)
        {
            long count = luna_write(fd, data + done, bytes - done);
            if (count == -4) continue;
            if (count <= 0) return false;
            done += static_cast<Id>(count);
        }
        return true;
    }

    auto Print(Workspace&, const char* data, Id size) noexcept -> void
    {
        Send(2, reinterpret_cast<const Byte*>(data), size);
    }

    auto Cooperate(Workspace&) noexcept -> void
    {
    }

    auto Read(Workspace& w, Module& file, bool imported) noexcept -> bool
    {
        if (imported && w.Files[1].Path[0] == 0)
            return Fail(w, "imports require a source file");
        long fd = 0;
        const char* path = file.Path;
        char alternate[512];
        if (file.Length) fd = HostOpen(path, 0, 0);
        for (Id root = 0; imported && fd == -2 && root < moduleRootCount; ++root)
        {
            const char* moduleRoot = moduleRoots[root];
            Id prefix = Length(moduleRoot);
            Id suffix = file.Length - w.RootLength;
            if (prefix + suffix + 2 > sizeof(alternate)) return Limit(w, "module path too long");
            for (Id i = 0; i < prefix; ++i) alternate[i] = moduleRoot[i];
            alternate[prefix++] = '/';
            for (Id i = 0; i < suffix; ++i) alternate[prefix + i] = file.Path[w.RootLength + i];
            alternate[prefix + suffix] = 0;
            path = alternate;
            fd = HostOpen(path, 0, 0);
        }
        if (fd < 0) return Fail(w, "cannot open source");
        if (file.Length && SameFile(path, outputPath))
        {
            luna_close(fd);
            return Fail(w, "output overlaps a source file");
        }
        file.Start = w.SourceBytes;
        while (!w.Status)
        {
            if (w.SourceBytes >= SourceLimit - 8)
            {
                Limit(w, "source storage exhausted");
                break;
            }
            long n = luna_read(fd, w.Source + w.SourceBytes, SourceLimit - 8 - w.SourceBytes);
            if (n == -4) continue;
            if (n < 0) Fail(w, "source read failed");
            if (n <= 0) break;
            w.SourceBytes += static_cast<Id>(n);
        }
        if (file.Length) luna_close(fd);
        file.End = w.SourceBytes;
        w.SourceBytes += 4;
        if (file.End == file.Start) return Fail(w, "empty input");
        return !w.Status;
    }

    auto SaveOutput(Workspace& w, const char* path, Id size, bool executable) noexcept -> bool
    {
        if (!path) return Send(1, w.Image, size);
        Id n = Length(path);
        if (!n || n > 4000) return false;
        char temporary[4096];
        for (Id i = 0; i < n; ++i) temporary[i] = path[i];
        const char* suffix = ".luna.tmp";
        for (Id i = 0; i <= 9; ++i) temporary[n + i] = suffix[i];
        long fd = HostOpen(temporary, 193, executable ? 511 : 438);
        if (fd < 0) return false;
        bool ok = Send(fd, w.Image, size);
        if (luna_close(fd) == 0 && ok && luna_rename(temporary, path) == 0) return true;
        luna_unlink(temporary);
        return false;
    }
}
