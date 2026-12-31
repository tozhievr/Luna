/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.darwin.config;
import pal.darwin.posix;

export namespace luna::pal
{
    [[nodiscard]] inline auto thread_spawn(
        thread_entry_fn fn,
        void* arg,
        usize stack_bytes = 0u
    ) noexcept -> thread_handle
    {
        return posix::thread_spawn(fn, arg, stack_bytes);
    }

    [[nodiscard]] inline auto thread_join(thread_handle& th) noexcept -> pal_status
    {
        return posix::thread_join(th);
    }

    [[nodiscard]] inline auto thread_detach(thread_handle& th) noexcept -> pal_status
    {
        return posix::thread_detach(th);
    }

    [[nodiscard]] inline auto hardware_concurrency() noexcept -> u32
    {
        return posix::hardware_concurrency();
    }

    [[nodiscard]] inline auto tls_alloc(tls_slot& out) noexcept -> pal_status
    {
        return posix::tls_alloc(out);
    }

    [[nodiscard]] inline auto tls_free(tls_slot slot) noexcept -> pal_status
    {
        return posix::tls_free(slot);
    }

    [[nodiscard]] inline auto tls_get(tls_slot slot) noexcept -> void*
    {
        return posix::tls_get(slot);
    }

    [[nodiscard]] inline auto tls_set(tls_slot slot, void* value) noexcept -> pal_status
    {
        return posix::tls_set(slot, value);
    }

    using io_queue = posix::io_queue;
}
