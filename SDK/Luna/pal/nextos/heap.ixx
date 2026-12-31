/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.config;
import pal.nextos;

export namespace luna::pal
{
    [[nodiscard]] inline auto heap_alloc(usize bytes, usize align = 16u) noexcept -> void*
    {
        return nextos::heap_alloc(bytes, align);
    }

    [[nodiscard]] inline auto heap_realloc(void* ptr, usize bytes, usize align = 16u) noexcept -> void*
    {
        return nextos::heap_realloc(ptr, bytes, align);
    }

    inline void heap_free(void* ptr, usize align = 16u) noexcept
    {
        nextos::heap_free(ptr, align);
    }
}
