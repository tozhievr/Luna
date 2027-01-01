/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export namespace luna::host
{
    unsigned long long k32;
    unsigned long long pGetStdHandle;
    unsigned long long pReadFile;
    unsigned long long pWriteFile;
    unsigned long long pFlushFileBuffers;
    unsigned long long pCreateFileA;
    unsigned long long pCloseHandle;
    unsigned long long pDeleteFileA;
    unsigned long long pMoveFileA;
    unsigned long long pMoveFileExA;
    unsigned long long pGetFileAttributesExA;
    unsigned long long pExitProcess;
    unsigned long long stdio[3];
    unsigned long long files[64];
    int argcValue;
    char* argvValue[64];
    char argText[2048];
    unsigned wrote;

    auto load64(unsigned long long address) noexcept -> unsigned long long
    {
        return *reinterpret_cast<unsigned long long*>(address);
    }

    auto load32(unsigned long long address) noexcept -> unsigned
    {
        return *reinterpret_cast<unsigned*>(address);
    }

    auto load16(unsigned long long address) noexcept -> unsigned
    {
        return *reinterpret_cast<unsigned short*>(address);
    }

    auto match_dll(unsigned long long buffer, unsigned length, const char* name) noexcept -> bool
    {
        unsigned n = 0;
        while (name[n]) ++n;
        if (length != n * 2) return false;
        for (unsigned i = 0; i < n; ++i)
        {
            unsigned ch = load16(buffer + i * 2);
            char c = name[i];
            if (ch >= 'A' && ch <= 'Z') ch += 32;
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
            if (ch != static_cast<unsigned char>(c)) return false;
        }
        return true;
    }

    auto find_module(const char* dll) noexcept -> unsigned long long
    {
        unsigned long long peb = __luna_load_gs64(0x60);
        if (!peb) return 0;
        unsigned long long ldr = load64(peb + 0x18);
        if (!ldr) return 0;
        unsigned long long head = ldr + 0x20;
        unsigned long long link = load64(head);
        for (unsigned n = 0; link && link != head && n < 256; ++n)
        {
            unsigned long long entry = link - 0x10;
            unsigned length = load16(entry + 0x58);
            unsigned long long buffer = load64(entry + 0x60);
            if (buffer && match_dll(buffer, length, dll)) return load64(entry + 0x30);
            link = load64(link);
        }
        return 0;
    }

    auto find_export(unsigned long long image, const char* name) noexcept -> unsigned long long
    {
        if (!image || load16(image) != 0x5a4d) return 0;
        unsigned pe = load32(image + 60);
        unsigned exp = load32(image + pe + 136);
        if (!exp) return 0;
        unsigned names = load32(image + exp + 24);
        unsigned funcs = load32(image + exp + 28);
        unsigned nameRva = load32(image + exp + 32);
        unsigned ordRva = load32(image + exp + 36);
        for (unsigned i = 0; i < names; ++i)
        {
            unsigned str = load32(image + nameRva + i * 4);
            unsigned j = 0;
            while (name[j] && *reinterpret_cast<char*>(image + str + j) == name[j]) ++j;
            if (name[j] || *reinterpret_cast<char*>(image + str + j)) continue;
            unsigned ordinal = load16(image + ordRva + i * 2);
            return image + load32(image + funcs + ordinal * 4);
        }
        return 0;
    }

    auto ready() noexcept -> bool
    {
        if (k32) return true;
        k32 = find_module("kernel32.dll");
        if (!k32) return false;
        pGetStdHandle = find_export(k32, "GetStdHandle");
        pReadFile = find_export(k32, "ReadFile");
        pWriteFile = find_export(k32, "WriteFile");
        pFlushFileBuffers = find_export(k32, "FlushFileBuffers");
        pCreateFileA = find_export(k32, "CreateFileA");
        pCloseHandle = find_export(k32, "CloseHandle");
        pDeleteFileA = find_export(k32, "DeleteFileA");
        pMoveFileA = find_export(k32, "MoveFileA");
        pMoveFileExA = find_export(k32, "MoveFileExA");
        pGetFileAttributesExA = find_export(k32, "GetFileAttributesExA");
        pExitProcess = find_export(k32, "ExitProcess");
        if (pGetStdHandle)
        {
            stdio[0] = static_cast<unsigned long long>(__luna_call(pGetStdHandle, static_cast<unsigned long long>(-10)));
            stdio[1] = static_cast<unsigned long long>(__luna_call(pGetStdHandle, static_cast<unsigned long long>(-11)));
            stdio[2] = static_cast<unsigned long long>(__luna_call(pGetStdHandle, static_cast<unsigned long long>(-12)));
        }
        files[0] = stdio[0];
        files[1] = stdio[1];
        files[2] = stdio[2];
        return pReadFile && pWriteFile && pCreateFileA && pCloseHandle;
    }

    auto parse_args() noexcept -> void
    {
        argcValue = 1;
        argvValue[0] = argText;
        argText[0] = 'l';
        argText[1] = 'u';
        argText[2] = 'n';
        argText[3] = 'a';
        argText[4] = 0;
        unsigned long long peb = __luna_load_gs64(0x60);
        if (!peb) return;
        unsigned long long params = load64(peb + 0x20);
        if (!params) return;
        unsigned length = load16(params + 0x70);
        unsigned long long buffer = load64(params + 0x78);
        if (!buffer || !length) return;
        unsigned n = length / 2;
        if (n > 2000) n = 2000;
        unsigned out = 0;
        bool space = true;
        argcValue = 0;
        for (unsigned i = 0; i < n && argcValue < 63; ++i)
        {
            unsigned ch = load16(buffer + i * 2);
            if (ch == ' ' || ch == '\t')
            {
                if (!space && out < 2046)
                {
                    argText[out++] = 0;
                    space = true;
                }
                continue;
            }
            if (space)
            {
                argvValue[argcValue++] = argText + out;
                space = false;
            }
            if (out < 2046) argText[out++] = ch < 128 ? static_cast<char>(ch) : '?';
        }
        if (out < 2047) argText[out] = 0;
        if (!argcValue)
        {
            argcValue = 1;
            argvValue[0] = argText;
        }
        argvValue[argcValue] = 0;
    }

    auto handle_of(long fd) noexcept -> unsigned long long
    {
        if (fd < 0 || fd >= 64) return 0;
        return files[fd];
    }
}

export extern "C" long luna_host_init()
{
    luna::host::ready();
    luna::host::parse_args();
    return 0;
}

export extern "C" long luna_host_argc()
{
    return luna::host::argcValue;
}

export extern "C" char** luna_host_argv()
{
    return luna::host::argvValue;
}

export extern "C" long luna_host_exit(long code)
{
    if (luna::host::pExitProcess) __luna_call(luna::host::pExitProcess, static_cast<unsigned long long>(code));
    return code;
}

export extern "C" long luna_fsync(long fd)
{
    if (!luna::host::ready() || !luna::host::pFlushFileBuffers) return -1;
    unsigned long long handle = luna::host::handle_of(fd);
    if (!handle) return -1;
    return __luna_call(luna::host::pFlushFileBuffers, handle) ? 0 : -1;
}

export extern "C" long luna_write(long fd, const void* data, unsigned long bytes)
{
    if (!luna::host::ready()) return -1;
    unsigned long long handle = luna::host::handle_of(fd);
    if (!handle) return -1;
    luna::host::wrote = 0;
    long ok = __luna_call(luna::host::pWriteFile, handle, reinterpret_cast<unsigned long long>(data),
        bytes, reinterpret_cast<unsigned long long>(&luna::host::wrote), 0);
    return ok ? static_cast<long>(luna::host::wrote) : -1;
}

export extern "C" long luna_read(long fd, void* data, unsigned long bytes)
{
    if (!luna::host::ready()) return -1;
    unsigned long long handle = luna::host::handle_of(fd);
    if (!handle) return -1;
    luna::host::wrote = 0;
    long ok = __luna_call(luna::host::pReadFile, handle, reinterpret_cast<unsigned long long>(data),
        bytes, reinterpret_cast<unsigned long long>(&luna::host::wrote), 0);
    return ok ? static_cast<long>(luna::host::wrote) : -1;
}

export extern "C" long luna_open(const char* path, long flags, long)
{
    if (!luna::host::ready() || !path) return -1;
    unsigned access = 0x80000000u;
    unsigned create = 3;
    if (flags & 1) access = 0x40000000u;
    if ((flags & 3) == 2) access = 0xc0000000u;
    if (flags & 128) create = 1;
    else if (flags & 64) create = (flags & 512) ? 2 : 4;
    else if (flags & 512) create = 5;
    unsigned long long handle = static_cast<unsigned long long>(__luna_call(
        luna::host::pCreateFileA, reinterpret_cast<unsigned long long>(path), access, 3, 0, create, 0x80));
    if (handle == ~0ull) return (flags & 128) ? -17 : -2;
    for (long fd = 3; fd < 64; ++fd)
    {
        if (!luna::host::files[fd])
        {
            luna::host::files[fd] = handle;
            return fd;
        }
    }
    __luna_call(luna::host::pCloseHandle, handle);
    return -24;
}

export extern "C" long luna_close(long fd)
{
    if (fd < 3) return 0;
    unsigned long long handle = luna::host::handle_of(fd);
    if (!handle) return -1;
    luna::host::files[fd] = 0;
    return __luna_call(luna::host::pCloseHandle, handle) ? 0 : -1;
}

export extern "C" long luna_unlink(const char* path)
{
    if (!luna::host::ready() || !luna::host::pDeleteFileA) return -1;
    return __luna_call(luna::host::pDeleteFileA, reinterpret_cast<unsigned long long>(path)) ? 0 : -1;
}

export extern "C" long luna_rename(const char* from, const char* to)
{
    if (!luna::host::ready()) return -1;
    if (luna::host::pMoveFileExA)
        return __luna_call(luna::host::pMoveFileExA, reinterpret_cast<unsigned long long>(from),
            reinterpret_cast<unsigned long long>(to), 1) ? 0 : -1;
    if (!luna::host::pMoveFileA) return -1;
    return __luna_call(luna::host::pMoveFileA, reinterpret_cast<unsigned long long>(from),
        reinterpret_cast<unsigned long long>(to)) ? 0 : -1;
}

export extern "C" long luna_stat(const char* path, void* metadata)
{
    if (!luna::host::ready() || !path || !metadata || !luna::host::pGetFileAttributesExA) return -1;
    unsigned info[16];
    for (unsigned i = 0; i < 16; ++i) info[i] = 0;
    long ok = __luna_call(luna::host::pGetFileAttributesExA, reinterpret_cast<unsigned long long>(path),
        0, reinterpret_cast<unsigned long long>(info));
    if (!ok) return -2;
    auto* words = static_cast<unsigned long long*>(metadata);
    words[0] = info[0];
    words[1] = (static_cast<unsigned long long>(info[5]) << 32) | info[4];
    return 0;
}

export extern "C" long luna_exit(long code)
{
    return luna_host_exit(code);
}
