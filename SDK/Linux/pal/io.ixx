/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import pal.config;
import Luna.IO;

export namespace luna::pal
{
    extern "C" long luna_open(const char* path, long flags, long mode);
    extern "C" long luna_close(long fd);
    extern "C" long luna_fsync(long fd);
    extern "C" long luna_fstat(long fd, void* metadata);
    extern "C" long luna_pread(long fd, void* data, u64 size, u64 offset);
    extern "C" long luna_pwrite(long fd, const void* data, u64 size, u64 offset);
    extern "C" long luna_rename(const char* from, const char* to);
    extern "C" long luna_unlink(const char* path);

    auto Read(long fd, void* data, u64 size) noexcept -> long
    {
        long n = -4;
        while (n == -4) n = io::luna_read(fd, data, size);
        return n;
    }

    auto Write(long fd, const void* data, u64 size) noexcept -> long
    {
        long n = -4;
        while (n == -4) n = io::luna_write(fd, data, size);
        return n;
    }

    auto stdout_is_regular_file() noexcept -> bool
    {
        // Linux x86-64 stat holds st_mode at byte 24. Keep terminals,
        // pipes, sockets and unknown handles interactive.
        u64 metadata[18];
        long result = -4;
        while (result == -4) result = luna_fstat(1, metadata);
        return result == 0 && (metadata[3] & 0xf000u) == 0x8000u;
    }

    extern "C" long luna_exit_group(long status);
    extern "C" long luna_getpid();
    extern "C" long luna_kill(long pid, long signal);

    [[noreturn]] void process_exit(i32 status) noexcept
    {
        (void)luna_exit_group(status);
        __builtin_trap();
    }

    [[noreturn]] void process_abort() noexcept
    {
        long const self = luna_getpid();
        if (self > 0) (void)luna_kill(self, 6);
        process_exit(134);
    }

    auto console_read_stdin(void* data, u64 size) noexcept -> u64
    {
        long n = Read(0, data, size);
        return n > 0 ? static_cast<u64>(n) : 0;
    }

    auto console_write_stdout(const void* data, u64 size) noexcept -> u64
    {
        long n = Write(1, data, size);
        return n > 0 ? static_cast<u64>(n) : 0;
    }

    auto console_write_stderr(const void* data, u64 size) noexcept -> u64
    {
        long n = Write(2, data, size);
        return n > 0 ? static_cast<u64>(n) : 0;
    }

    auto open_file(const char* path, open_flags flags, file_handle& file) noexcept -> pal_status
    {
        if (!path || (!flags.read && !flags.write)) return pal_status::invalid_arg;
        long mode = flags.write ? (flags.read ? 2 : 1) : 0;
        if (flags.create_new) mode |= 192;
        else if (flags.create) mode |= 64;
        if (flags.truncate) mode |= 512;
        if (flags.append) mode |= 1024;
        if (flags.directory) mode |= 65536;
        long fd = luna_open(path, mode, 438);
        if (fd == -2) return pal_status::not_found;
        if (fd == -17) return pal_status::already_exists;
        if (fd < 0) return pal_status::io_error;
        file.handle = reinterpret_cast<void*>(fd + 1);
        return pal_status::ok;
    }

    auto read_file(file_handle file, void* data, u64 size, u64& used) noexcept -> pal_status
    {
        long n = Read(reinterpret_cast<long>(file.handle) - 1, data, size);
        if (n < 0) return pal_status::io_error;
        used = static_cast<u64>(n);
        return pal_status::ok;
    }

    auto write_file(file_handle file, const void* data, u64 size, u64& used) noexcept -> pal_status
    {
        long n = Write(reinterpret_cast<long>(file.handle) - 1, data, size);
        if (n < 0) return pal_status::io_error;
        used = static_cast<u64>(n);
        return pal_status::ok;
    }

    auto file_size(file_handle file, u64& size) noexcept -> pal_status
    {
        // The x86-64 Linux stat structure holds st_size at byte 48.
        u64 metadata[18]{};
        long fd = reinterpret_cast<long>(file.handle) - 1;
        long result = -4;
        while (result == -4) result = luna_fstat(fd, metadata);
        if (result < 0) return pal_status::io_error;
        size = metadata[6];
        return pal_status::ok;
    }

    auto read_file_at(file_handle file, u64 offset, void* data, u64 size, u64& used) noexcept -> pal_status
    {
        long fd = reinterpret_cast<long>(file.handle) - 1;
        long result = -4;
        while (result == -4) result = luna_pread(fd, data, size, offset);
        if (result < 0) return pal_status::io_error;
        used = static_cast<u64>(result);
        return pal_status::ok;
    }

    auto write_file_at(file_handle file, u64 offset, const void* data, u64 size, u64& used) noexcept -> pal_status
    {
        long fd = reinterpret_cast<long>(file.handle) - 1;
        long result = -4;
        while (result == -4) result = luna_pwrite(fd, data, size, offset);
        if (result < 0) return pal_status::io_error;
        used = static_cast<u64>(result);
        return pal_status::ok;
    }

    auto flush_file(file_handle file) noexcept -> pal_status
    {
        if (!file.valid()) return pal_status::bad_handle;
        long fd = reinterpret_cast<long>(file.handle) - 1;
        long result = -4;
        while (result == -4) result = luna_fsync(fd);
        return result == 0 ? pal_status::ok : pal_status::io_error;
    }

    auto close_file(file_handle& file) noexcept -> pal_status
    {
        long result = luna_close(reinterpret_cast<long>(file.handle) - 1);
        file.handle = nullptr;
        return result ? pal_status::io_error : pal_status::ok;
    }

    auto rename_path(const char* from, const char* to) noexcept -> pal_status
    {
        return luna_rename(from, to) ? pal_status::io_error : pal_status::ok;
    }

    auto remove_path(const char* path) noexcept -> pal_status
    {
        return luna_unlink(path) ? pal_status::io_error : pal_status::ok;
    }
}
