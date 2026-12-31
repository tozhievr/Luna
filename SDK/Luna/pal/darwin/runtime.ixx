/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.darwin.config;
import pal.darwin.posix;

export namespace luna::pal
{
    inline auto set_terminate_handler(terminate_fn fn) noexcept -> terminate_fn
    {
        return posix::set_terminate_handler(fn);
    }

    [[nodiscard]] inline auto get_terminate_handler() noexcept -> terminate_fn
    {
        return posix::get_terminate_handler();
    }

    inline void terminate_now() noexcept
    {
        posix::terminate_now();
    }

    [[nodiscard]] inline auto capture_stacktrace(
        void** frames,
        u32 max_frames,
        u32 skip = 0u
    ) noexcept -> u32
    {
        return posix::capture_stacktrace(frames, max_frames, skip);
    }

    using native_library = posix::native_library;
}
