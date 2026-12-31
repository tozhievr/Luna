/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Workspace;

export namespace luna::native
{
    auto Print(Workspace& w, const char* value, Id size) noexcept -> void
    {
        if (w.Studio)
        {
            w.IO.Submit(next::abi::OpCode::LunaJob, w.Studio,
                static_cast<Word>(next::abi::LunaCommand::Diagnostic),
                reinterpret_cast<Word>(value), size);
            return;
        }
        if (!w.Log) return;
        Id i = 0;
        while (i < size)
        {
            Id n = size - i;
            if (n > 1024) n = 1024;
            auto sent = w.IO.Submit(next::abi::OpCode::Write, w.Log,
                reinterpret_cast<Word>(value + i), n);
            if (sent <= 0 || static_cast<Word>(sent) > n) return;
            i += sent;
        }
    }

    // Yield at completed compiler work boundaries. A stalled loop never
    // reaches this call, so the system can still detect a genuine hang.
    auto Cooperate(Workspace& w) noexcept -> void
    {
        w.IO.Yield();
    }

    auto Read(Workspace& w, Module& file, bool imported) noexcept -> bool
    {
        if (w.Studio)
        {
            // Studio delegates one document. Imports must never fall back
            // to arbitrary files in the user's home directory.
            if (w.Modules != 1) return Fail(w, "module missing from editor snapshot", 6);
            auto count = w.IO.Submit(next::abi::OpCode::LunaJob, w.Studio,
                static_cast<Word>(next::abi::LunaCommand::ReadSource),
                reinterpret_cast<Word>(w.Source), SourceLimit - 8);
            if (count <= 0 || static_cast<Word>(count) > SourceLimit - 8)
                return Fail(w, "cannot read editor snapshot", 6);
            file.Start = 0;
            file.End = static_cast<Id>(count);
            w.SourceBytes = file.End + 4;
            return true;
        }
        auto handle = w.IO.Submit(next::abi::OpCode::FsOpen, w.Fs,
            reinterpret_cast<Word>(file.Path), file.Length, 1);
        // Only an identifier-based import may search the installed SDK.
        // Explicit translation units, missing manifests, I/O errors and
        // sealed Studio snapshots must never fall back to a different file.
        if (imported && w.InstalledSDK &&
            handle == static_cast<Signed>(next::abi::Status::NotFound))
        {
            const char* base = "/Library/Developer/SDKs/NextOS.sdk/Modules/";
            Id prefix = Length(base);
            char target[224];
            if (file.Length <= w.RootLength || file.Length - w.RootLength > sizeof(target) - prefix)
                return Limit(w, "installed SDK path too long");
            for (Id i = 0; i < prefix; ++i) target[i] = base[i];
            Id count = file.Length - w.RootLength;
            for (Id i = 0; i < count; ++i) target[prefix + i] = file.Path[w.RootLength + i];
            handle = w.IO.Submit(next::abi::OpCode::FsOpen, w.Fs,
                reinterpret_cast<Word>(target), prefix + count, 1);
        }
        if (handle < 0)
        {
            Fail(w, "cannot open source", 6);
            return false;
        }
        file.Start = w.SourceBytes;
        while (!w.Status)
        {
            if (w.SourceBytes >= SourceLimit - 8)
            {
                Limit(w, "source storage exhausted");
                break;
            }
            Id limit = SourceLimit - 8 - w.SourceBytes;
            if (limit > 65536) limit = 65536;
            auto result = w.IO.Submit(next::abi::OpCode::FsRead, w.Fs, handle,
                reinterpret_cast<Word>(w.Source + w.SourceBytes), limit);
            if (result < 0 || static_cast<Word>(result) > limit)
            {
                Fail(w, "source read failed", 6);
                break;
            }
            if (!result) break;
            w.SourceBytes += result;
        }
        file.End = w.SourceBytes;
        w.SourceBytes += 4;
        if (w.IO.Submit(next::abi::OpCode::FsClose, w.Fs, handle, 0))
            Fail(w, "source close failed", 6);
        return !w.Status;
    }

    // Write a new file in the same directory and atomically publish it.
    // Neither a stale output nor an unrelated .tmp file may be overwritten.
    auto Publish(Workspace& w, char* path, Id n, Id size) noexcept -> bool
    {
        if (w.Studio)
            return w.IO.Submit(next::abi::OpCode::LunaJob, w.Studio,
                static_cast<Word>(next::abi::LunaCommand::Publish),
                reinterpret_cast<Word>(w.Image), size) == 0;
        char temporary[232];
        for (Id i = 0; i < n; ++i) temporary[i] = path[i];
        temporary[n] = '.';
        temporary[n + 1] = 't';
        temporary[n + 2] = 'm';
        temporary[n + 3] = 'p';
        auto handle = w.IO.Submit(next::abi::OpCode::FsOpen, w.Fs,
            reinterpret_cast<Word>(temporary), n + 4, 22);
        if (handle < 0) return false;
        bool written = w.IO.WriteAll(w.Fs, handle, w.Image, size);
        auto closed = w.IO.Submit(next::abi::OpCode::FsClose, w.Fs, handle, 0);
        if (!closed && written && !w.IO.Submit(next::abi::OpCode::FsRename,
            w.Fs, reinterpret_cast<Word>(temporary), n + 4,
            reinterpret_cast<Word>(path), n)) return true;
        w.IO.Submit(next::abi::OpCode::FsRemove, w.Fs, reinterpret_cast<Word>(temporary), n + 4);
        return false;
    }
}
