/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.config;
import pal.native;
import pal.winnt.core;

export namespace luna::pal
{
    [[nodiscard]] inline auto heap_alloc(
        usize bytes,
        usize align = 16u
    ) noexcept -> void*
    {
        if constexpr (__luna_platform_type() == 1)
            return winnt::heap_alloc(bytes, align);
        else
            return native::heap_alloc(bytes, align);
    }

    [[nodiscard]] inline auto heap_realloc(
        void* ptr,
        usize new_bytes,
        usize align = 16u
    ) noexcept -> void*
    {
        if constexpr (__luna_platform_type() == 1)
            return winnt::heap_realloc(ptr, new_bytes, align);
        else
            return native::heap_realloc(ptr, new_bytes, align);
    }

    inline void heap_free(void* ptr, usize align = 16u) noexcept
    {
        if constexpr (__luna_platform_type() == 1)
            winnt::heap_free(ptr, align);
        else
            native::heap_free(ptr);
    }
}
