/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.darwin.config;
import pal.darwin.posix;

export namespace luna::pal
{
    inline auto console_write_stdout(void const* data, unsigned long long len) noexcept -> unsigned long long
    {
        return posix::console_write_stdout(data, len);
    }

    inline auto console_write_stderr(void const* data, unsigned long long len) noexcept -> unsigned long long
    {
        return posix::console_write_stderr(data, len);
    }

    inline auto console_read_stdin(void* dst, unsigned long long cap) noexcept -> unsigned long long
    {
        return posix::console_read_stdin(dst, cap);
    }

    [[nodiscard]] inline auto open_file(char const* path, open_flags flags, file_handle& out) noexcept -> pal_status
    {
        return posix::open_file(path, flags, out);
    }

    [[nodiscard]] inline auto read_file(file_handle fh, void* dst, u64 len, u64& bytes_read) noexcept -> pal_status
    {
        return posix::read_file(fh, dst, len, bytes_read);
    }

    [[nodiscard]] inline auto write_file(file_handle fh, void const* src, u64 len, u64& bytes_written) noexcept -> pal_status
    {
        return posix::write_file(fh, src, len, bytes_written);
    }

    [[nodiscard]] inline auto read_file_at(file_handle fh, u64 offset, void* dst, u64 len, u64& bytes_read) noexcept -> pal_status
    {
        return posix::read_file_at(fh, offset, dst, len, bytes_read);
    }

    [[nodiscard]] inline auto write_file_at(file_handle fh, u64 offset, void const* src, u64 len, u64& bytes_written) noexcept -> pal_status
    {
        return posix::write_file_at(fh, offset, src, len, bytes_written);
    }

    [[nodiscard]] inline auto seek_file(file_handle fh, i64 offset, seek_origin origin, u64& new_pos) noexcept -> pal_status
    {
        return posix::seek_file(fh, offset, origin, new_pos);
    }

    [[nodiscard]] inline auto flush_file(file_handle fh) noexcept -> pal_status
    {
        return posix::flush_file(fh);
    }

    [[nodiscard]] inline auto close_file(file_handle& fh) noexcept -> pal_status
    {
        return posix::close_file(fh);
    }

    [[nodiscard]] inline auto file_size(file_handle fh, u64& out_size) noexcept -> pal_status
    {
        return posix::file_size(fh, out_size);
    }

    [[nodiscard]] inline auto stat_path(char const* path, file_stat& out) noexcept -> pal_status
    {
        return posix::stat_path(path, out);
    }

    [[nodiscard]] inline auto exists(char const* path) noexcept -> bool
    {
        return posix::exists(path);
    }

    [[nodiscard]] inline auto is_dir(char const* path) noexcept -> bool
    {
        return posix::is_dir(path);
    }

    [[nodiscard]] inline auto is_file(char const* path) noexcept -> bool
    {
        return posix::is_file(path);
    }

    [[nodiscard]] inline auto create_dir(char const* path) noexcept -> pal_status
    {
        return posix::create_dir(path);
    }

    [[nodiscard]] inline auto remove_path(char const* path) noexcept -> pal_status
    {
        return posix::remove_path(path);
    }

    [[nodiscard]] inline auto rename_path(char const* old_path, char const* new_path) noexcept -> pal_status
    {
        return posix::rename_path(old_path, new_path);
    }

    [[nodiscard]] inline auto list_dir(char const* path, dir_visitor_fn visitor, void* ctx) noexcept -> pal_status
    {
        return posix::list_dir(path, visitor, ctx);
    }

    [[nodiscard]] inline auto current_path(char* dst, u64 cap, u64& out_len) noexcept -> pal_status
    {
        return posix::current_path(dst, cap, out_len);
    }

    [[nodiscard]] inline auto temp_path(char* dst, u64 cap, u64& out_len) noexcept -> pal_status
    {
        return posix::temp_path(dst, cap, out_len);
    }

    [[nodiscard]] inline auto env_get(char const* name, char* dst, u64 cap, u64& out_len) noexcept -> pal_status
    {
        return posix::env_get(name, dst, cap, out_len);
    }

    [[nodiscard]] inline auto process_id() noexcept -> u32
    {
        return posix::process_id();
    }

    inline void process_exit(i32 code) noexcept
    {
        posix::process_exit(code);
    }

    inline void process_abort() noexcept
    {
        posix::process_abort();
    }

    [[nodiscard]] inline auto is_debugger_present() noexcept -> bool
    {
        return posix::is_debugger_present();
    }

    inline void debug_break() noexcept
    {
        posix::debug_break();
    }
}
