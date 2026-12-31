/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.config;
import pal.winnt.core;

export namespace luna::pal
{
    [[nodiscard]] inline auto heap_alloc(
        usize bytes,
        usize align = 16u
    ) noexcept -> void*
    {
        return winnt::heap_alloc(bytes, align);
    }

    [[nodiscard]] inline auto heap_realloc(
        void* ptr,
        usize new_bytes,
        usize align = 16u
    ) noexcept -> void*
    {
        return winnt::heap_realloc(ptr, new_bytes, align);
    }

    inline void heap_free(void* ptr, usize align = 16u) noexcept
    {
        winnt::heap_free(ptr, align);
    }
}
