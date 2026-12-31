/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.darwin.config;
import pal.darwin.posix;

export namespace luna::pal
{
    [[nodiscard]] inline auto steady_now_ns() noexcept -> i64
    {
        return posix::steady_now_ns();
    }

    [[nodiscard]] inline auto system_now_ns() noexcept -> i64
    {
        return posix::system_now_ns();
    }

    [[nodiscard]] inline auto high_res_now_ns() noexcept -> i64
    {
        return posix::high_res_now_ns();
    }

    [[nodiscard]] inline auto entropy_bytes(
        void* dst,
        unsigned long long len
    ) noexcept -> pal_status
    {
        return posix::entropy_bytes(dst, len);
    }

    [[nodiscard]] inline auto local_utc_offset_sec() noexcept -> i32
    {
        return posix::local_utc_offset_sec();
    }
}
