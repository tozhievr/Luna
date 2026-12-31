/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.config;
import pal.nextos;

export namespace luna::pal
{
    inline auto set_terminate_handler(terminate_fn fn) noexcept -> terminate_fn
    {
        return nextos::set_terminate_handler(fn);
    }

    [[nodiscard]] inline auto get_terminate_handler() noexcept -> terminate_fn
    {
        return nextos::get_terminate_handler();
    }

    inline void terminate_now() noexcept
    {
        nextos::terminate_now();
    }

    [[nodiscard]] inline auto capture_stacktrace(
        void** frames,
        u32 max_frames,
        u32 skip = 0u
    ) noexcept -> u32
    {
        return nextos::capture_stacktrace(frames, max_frames, skip);
    }

    using native_library = nextos::native_library;
}
