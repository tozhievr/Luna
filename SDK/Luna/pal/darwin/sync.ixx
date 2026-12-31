/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.darwin.config;
import pal.darwin.posix;

export namespace luna::pal
{
    [[nodiscard]] inline auto futex_wait(
        unsigned int* addr,
        unsigned int expected,
        unsigned long long timeout_ns = config::infinite_timeout
    ) noexcept -> pal_status
    {
        return posix::futex_wait(addr, expected, timeout_ns);
    }

    inline void futex_wake_one(unsigned int* addr) noexcept
    {
        posix::futex_wake_one(addr);
    }

    inline void futex_wake_all(unsigned int* addr) noexcept
    {
        posix::futex_wake_all(addr);
    }

    inline void cpu_pause() noexcept
    {
        posix::cpu_pause();
    }

    [[nodiscard]] inline auto thread_id() noexcept -> u64
    {
        return posix::thread_id();
    }

    inline void thread_yield() noexcept
    {
        posix::thread_yield();
    }

    inline void sleep_ns(unsigned long long ns) noexcept
    {
        posix::sleep_ns(ns);
    }
}
