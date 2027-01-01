/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Core.Emitter;
import Core.Modules;
import pal.io;

using namespace luna;

Session session;
Modules modules;
Emitter emitter;

struct Diagnostics
{
    bool failed = false;

    auto operator()(Text message) -> void
    {
        for (unsigned i = 0; i < message.size();)
        {
            auto n = pal::console_write_stderr(&message[i], message.size() - i);
            if (!n)
            {
                failed = true;
                return;
            }
            i += n;
        }
    }
};

auto EmitImage(Diagnostics& diagnostics, bool vela, Text appId) -> int
{
    int status = emitter.Emit(session, diagnostics, vela, appId);
    if (status) return status;
    // Never mix diagnostics with the binary stream. A pipe may accept
    // only a prefix of the object, even when encoding succeeded.
    for (unsigned i = 0; i < emitter.size;)
    {
        auto n = pal::console_write_stdout(session.output + i, emitter.size - i);
        if (!n) return 6;
        i += n;
    }
    return 0;
}

auto Matches(const char* argument, Text flag) -> bool
{
    unsigned i = 0;
    while (i < flag.size() && argument[i] == flag[i]) ++i;
    return i == flag.size() && !argument[i];
}

auto Read(char* path, char* destination, unsigned limit, unsigned& n) -> int
{
    pal::file_handle file{};
    if (path && !pal::pal_ok(pal::open_file(path, pal::open_flags{}, file)))
    {
        return 6;
    }
    int status = 0;
    for (;;)
    {
        // Read one extra byte at the limit to distinguish exact fit from
        // truncation without placing a terminator outside the arena.
        char extra = 0;
        bool full = n == limit;
        char* data = full ? &extra : destination + n;
        unsigned capacity = full ? 1 : limit - n;
        pal::u64 bytes = 0;
        if (!path)
        {
            bytes = pal::console_read_stdin(data, capacity);
        }
        else if (!pal::pal_ok(pal::read_file(file, data, capacity, bytes)))
        {
            status = 6;
            break;
        }
        if (!bytes) break;
        if (full)
        {
            status = 3;
            break;
        }
        n += bytes;
    }
    if (path && !pal::pal_ok(pal::close_file(file))) return 6;
    return status;
}

struct ModuleReader
{
    auto Store(char* path, char* temporary, unsigned length, char* data, unsigned n) -> void
    {
        pal::open_flags flags{};
        flags.read = false;
        flags.write = true;
        flags.create_new = true;
        pal::file_handle file{};
        if (!pal::pal_ok(pal::open_file(temporary, flags, file))) return;
        unsigned used = 0;
        while (used < n)
        {
            pal::u64 amount = 0;
            if (!pal::pal_ok(pal::write_file(file, data + used, n - used, amount))
                || !amount || amount > n - used) break;
            used += amount;
        }
        if (!pal::pal_ok(pal::close_file(file)) || used != n
            || !pal::pal_ok(pal::rename_path(temporary, path))) pal::remove_path(temporary);
    }

    auto operator()(char* path, unsigned length, char* data, unsigned capacity, unsigned& n) -> int
    {
        return Read(path, data, capacity, n);
    }
};

auto main(int argc, char** argv) -> int
{
    Diagnostics diagnostics{};
    bool vela = argc >= 2 && Matches(argv[1], text("--emit=vela"));
    bool emit = vela || (argc >= 2 && Matches(argv[1], text("--emit=obj")));
    int index = 2;
    char id[127];
    auto appId = text("dev.luna.local");
    if (vela && argc > index && Matches(argv[index], text("--app-id")))
    {
        ++index;
        if (argc == index)
        {
            diagnostics(text("missing application ID\n"));
            return 64;
        }
        unsigned n = 0;
        while (argv[index][n] && n < sizeof(id))
        {
            id[n] = argv[index][n];
            ++n;
        }
        appId = written(buffer(id), n);
        if (argv[index][n] || !skarn::ValidAppId(appId))
        {
            diagnostics(text("invalid Vela application ID\n"));
            return 64;
        }
        ++index;
    }
    if (vela && argc > index && Matches(argv[index], text("--cache-dir")))
    {
        ++index;
        if (argc == index) return 64;
        unsigned n = 0;
        while (argv[index][n]) ++n;
        if (!modules.cache.Set(argv[index++], n)) return 64;
    }
    if (argc > index + 1 || (argc >= 2 && !emit && !Matches(argv[1], text("--check"))))
    {
        diagnostics(text("usage: test_core_driver [--check|--emit=obj|--emit=vela] [--app-id id] [--cache-dir /dir] [source.cpp]\n"));
        return 64;
    }
    char* path = argc > index ? argv[index] : nullptr;
    unsigned n = 0;
    int status = Read(path, session.source, Session::sourceLimit, n);
    if (status)
    {
        diagnostics(status == 3 ? text("source exceeds 65536 bytes\n") : text("source read failed\n"));
        return status;
    }
    char filename[4096];
    auto file = text("<stdin>");
    if (path)
    {
        unsigned length = 0;
        while (path[length])
        {
            if (length == sizeof(filename)) return 6;
            filename[length] = path[length];
            ++length;
        }
        file = written(buffer(filename), length);
    }
    ModuleReader reader{};
    status = modules.Prepare(session, file, n, reader, diagnostics, emitter, vela);
    if (!status) status = session.Analyze(n, file, diagnostics);
    if (diagnostics.failed) return 4;
    if (status || !emit) return status;
    return EmitImage(diagnostics, vela, appId);
}
