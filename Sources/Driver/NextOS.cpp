/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Native.Driver;
import Core.Emitter;
import Core.Modules;
import pal.nextos.process;

using namespace luna;
using namespace next::abi;

Session session;
Modules modules;
Emitter emitter;
pal::ProcessQueue ProcessIO;

struct Diagnostics
{
    CapHandle sink = 0;
    bool failed = false;

    auto operator()(Text message) -> void
    {
        if (!sink || failed) return;
        for (unsigned i = 0; i < message.size();)
        {
            auto length = message.size() - i;
            if (length > 1024) length = 1024;
            const char* bytes = &message[i];
            auto reply = ProcessIO.Submit(OpCode::Write, sink,
                reinterpret_cast<next::abi::u64>(bytes), length, 0);
            if (reply <= 0 || static_cast<next::abi::u64>(reply) > length)
            {
                failed = true;
                return;
            }
            i += reply;
        }
    }
};

struct Request
{
    char app[127];
    char path[96];
    unsigned idLength = 0;
    unsigned length = 0;

    // Only the first space separates arguments. Keep spaces in the
    // source path and leave room for the longer .vela extension.
    auto Parse(const char* args, unsigned capacity) -> bool
    {
        unsigned i = 0;
        auto option = text("--cache-dir ");
        while (i < capacity && i < option.size() && args[i] == option[i]) ++i;
        if (i == option.size())
        {
            unsigned start = i;
            while (i < capacity && args[i] && args[i] != ' ') ++i;
            if (i == capacity || args[i] != ' ' || !modules.cache.Set(args + start, i - start)
                || modules.cache.directory + 41 >= sizeof(path)) return false;
            ++i;
        }
        else i = 0;
        while (i < capacity && args[i] && args[i] != ' ')
        {
            if (idLength == sizeof(app)) return false;
            app[idLength++] = args[i++];
        }
        if (i == capacity || args[i] != ' ') return false;
        ++i;
        while (i < capacity && args[i])
        {
            if (length >= sizeof(path) - 2) return false;
            path[length++] = args[i++];
        }
        if (i == capacity || length < 6 || path[0] != '/') return false;
        return skarn::ValidAppId(written(buffer(app), idLength))
            && skarn::Equal(written(buffer(path), length).sub(length - 4, 4), text(".cpp"));
    }

    auto OutputPath() -> void
    {
        path[length - 3] = 'v';
        path[length - 2] = 'e';
        path[length - 1] = 'l';
        path[length++] = 'a';
    }
};

struct Files
{
    CapHandle fs = 0;

    auto operator()(char* path, unsigned length, char* data, unsigned capacity, unsigned& n) -> int
    {
        return Transfer(path, length, data, capacity, n, false);
    }

    auto Store(char* path, char* temporary, unsigned length, char* data, unsigned n) -> void
    {
        unsigned used = n + 1;
        int status = Transfer(temporary, length + 4, data, n, used, true);
        if (used > n) return;
        auto temp = reinterpret_cast<next::abi::u64>(temporary);
        if (status || ProcessIO.Submit(OpCode::FsRename, fs, temp, length + 4,
            reinterpret_cast<next::abi::u64>(path), length, kRenameReplaceFile) != 0)
            ProcessIO.Submit(OpCode::FsRemove, fs, temp, length + 4);
    }

    auto Transfer(char* path, unsigned length, char* bytes, unsigned capacity,
                  unsigned& used, bool output) -> int
    {
        constexpr unsigned readOnly = 1;
        constexpr unsigned createExclusive = 2 | 4 | 16;
        auto opened = ProcessIO.Submit(OpCode::FsOpen, fs,
            reinterpret_cast<next::abi::u64>(path), length,
            output ? createExclusive : readOnly);
        if (opened < 0) return 6;
        auto fd = static_cast<next::abi::u64>(opened);
        int status = 0;
        used = 0;
        char extra = 0;
        for (;;)
        {
            if (output && used == capacity) break;
            bool full = !output && used == capacity;
            unsigned remaining = capacity - used;
            if (full) remaining = 1;
            auto data = bytes + used;
            auto reply = ProcessIO.Submit(output ? OpCode::FsWrite : OpCode::FsRead,
                fs, fd, reinterpret_cast<next::abi::u64>(full ? &extra : data), remaining);
            if (reply < 0 || static_cast<next::abi::u64>(reply) > remaining
                || (output && !reply))
            {
                status = 6;
                break;
            }
            if (!reply) break;
            if (full)
            {
                status = 3;
                break;
            }
            used += reply;
        }
        auto closed = ProcessIO.Submit(OpCode::FsClose, fs, fd, 0, 0);
        if (closed != 0) return 6;
        return status;
    }
};

auto Compile(const StartupInfo& info) -> int
{
    Diagnostics diagnostics{};
    diagnostics.sink = ProcessIO.Capability(CapType::Stdout);
    Request request{};
    bool valid = info.full_args[0] ? request.Parse(info.full_args, sizeof(info.full_args))
                                   : request.Parse(info.args, sizeof(info.args));
    if (!valid)
    {
        diagnostics(text("usage: Luna [--cache-dir /dir] <app.id> /path/source.cpp\n"));
        return 64;
    }
    Files files{};
    files.fs = ProcessIO.Capability(CapType::Fs);
    if (!files.fs)
    {
        diagnostics(text("missing filesystem capability\n"));
        return 6;
    }
    unsigned used = 0;
    int status = files(request.path, request.length, session.source, Session::sourceLimit, used);
    if (status)
    {
        diagnostics(status == 3 ? text("source exceeds 65536 bytes\n") : text("source read failed\n"));
        return status;
    }
    auto file = written(buffer(request.path), request.length);
    status = modules.Prepare(session, file, used, files, diagnostics, emitter, true);
    if (!status) status = session.Analyze(used, file, diagnostics);
    if (diagnostics.failed) return 4;
    if (status) return status;
    status = emitter.Emit(session, diagnostics, true, written(buffer(request.app), request.idLength));
    if (status) return status;
    request.OutputPath();
    status = files.Transfer(request.path, request.length, session.output, emitter.size, used, true);
    if (status) diagnostics(text("cannot create or write output image\n"));
    return status;
}

int start(void* page)
{
    auto info = static_cast<const StartupInfo*>(page);
    if (!info || info->magic != kStartupMagic || info->ncaps > 16) return 64;
    // Both drivers share one Vela entry. The explicit system profile
    // selects freestanding code generation without changing the user CLI.
    const char* command = info->full_args[0] ? info->full_args : info->args;
    if (luna::native::Same(command, "--system ", 9)) return luna::native::Run(page);
    ProcessIO.startup = info;
    int status = Compile(*info);
    return ProcessIO.Exit(status);
}
