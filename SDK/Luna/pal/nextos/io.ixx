/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.config;
import pal.nextos;

export namespace luna::pal
{
    inline auto console_write_stdout(void const* data, unsigned long long len) noexcept -> unsigned long long
    {
        return nextos::console_write_stdout(data, len);
    }

    inline auto console_write_stderr(void const* data, unsigned long long len) noexcept -> unsigned long long
    {
        return nextos::console_write_stderr(data, len);
    }

    inline auto console_read_stdin(void* dst, unsigned long long cap) noexcept -> unsigned long long
    {
        return nextos::console_read_stdin(dst, cap);
    }

    [[nodiscard]] inline auto open_file(char const* path, open_flags flags, file_handle& out) noexcept -> pal_status
    {
        return nextos::open_file(path, flags, out);
    }

    [[nodiscard]] inline auto read_file(file_handle fh, void* dst, u64 len, u64& bytes_read) noexcept -> pal_status
    {
        return nextos::read_file(fh, dst, len, bytes_read);
    }

    [[nodiscard]] inline auto write_file(file_handle fh, void const* src, u64 len, u64& bytes_written) noexcept -> pal_status
    {
        return nextos::write_file(fh, src, len, bytes_written);
    }

    [[nodiscard]] inline auto read_file_at(file_handle fh, u64 offset, void* dst, u64 len, u64& bytes_read) noexcept -> pal_status
    {
        return nextos::read_file_at(fh, offset, dst, len, bytes_read);
    }

    [[nodiscard]] inline auto write_file_at(file_handle fh, u64 offset, void const* src, u64 len, u64& bytes_written) noexcept -> pal_status
    {
        return nextos::write_file_at(fh, offset, src, len, bytes_written);
    }

    [[nodiscard]] inline auto seek_file(file_handle fh, i64 offset, seek_origin origin, u64& new_pos) noexcept -> pal_status
    {
        return nextos::seek_file(fh, offset, origin, new_pos);
    }

    [[nodiscard]] inline auto flush_file(file_handle fh) noexcept -> pal_status
    {
        return nextos::flush_file(fh);
    }

    [[nodiscard]] inline auto close_file(file_handle& fh) noexcept -> pal_status
    {
        return nextos::close_file(fh);
    }

    [[nodiscard]] inline auto file_size(file_handle fh, u64& out_size) noexcept -> pal_status
    {
        return nextos::file_size(fh, out_size);
    }

    [[nodiscard]] inline auto stat_path(char const* path, file_stat& out) noexcept -> pal_status
    {
        return nextos::stat_path(path, out);
    }

    [[nodiscard]] inline auto exists(char const* path) noexcept -> bool
    {
        return nextos::exists(path);
    }

    [[nodiscard]] inline auto is_dir(char const* path) noexcept -> bool
    {
        return nextos::is_dir(path);
    }

    [[nodiscard]] inline auto is_file(char const* path) noexcept -> bool
    {
        return nextos::is_file(path);
    }

    [[nodiscard]] inline auto create_dir(char const* path) noexcept -> pal_status
    {
        return nextos::create_dir(path);
    }

    [[nodiscard]] inline auto remove_path(char const* path) noexcept -> pal_status
    {
        return nextos::remove_path(path);
    }

    [[nodiscard]] inline auto rename_path(char const* old_path, char const* new_path) noexcept -> pal_status
    {
        return nextos::rename_path(old_path, new_path);
    }

    [[nodiscard]] inline auto list_dir(char const* path, dir_visitor_fn visitor, void* ctx) noexcept -> pal_status
    {
        return nextos::list_dir(path, visitor, ctx);
    }

    [[nodiscard]] inline auto current_path(char* dst, u64 cap, u64& out_len) noexcept -> pal_status
    {
        return nextos::current_path(dst, cap, out_len);
    }

    [[nodiscard]] inline auto temp_path(char* dst, u64 cap, u64& out_len) noexcept -> pal_status
    {
        return nextos::temp_path(dst, cap, out_len);
    }

    [[nodiscard]] inline auto env_get(char const* name, char* dst, u64 cap, u64& out_len) noexcept -> pal_status
    {
        return nextos::env_get(name, dst, cap, out_len);
    }

    [[nodiscard]] inline auto process_id() noexcept -> u32
    {
        return nextos::process_id();
    }

    inline void process_exit(i32 code) noexcept
    {
        nextos::process_exit(code);
    }

    inline void process_abort() noexcept
    {
        nextos::process_abort();
    }

    [[nodiscard]] inline auto is_debugger_present() noexcept -> bool
    {
        return nextos::is_debugger_present();
    }

    inline void debug_break() noexcept
    {
        nextos::debug_break();
    }
}
