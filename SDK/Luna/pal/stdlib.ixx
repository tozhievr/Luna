/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.memory;
import std.types;

export namespace std
{
    [[nodiscard]] inline auto malloc(size_t size) noexcept -> void*
    {
        return luna::pal::heap_alloc(size == 0u ? 1u : size, 16u);
    }

    [[nodiscard]] inline auto calloc(size_t num, size_t size) noexcept -> void*
    {
        if (size && num > ~size_t(0) / size)
        {
            return nullptr;
        }
        size_t const total = num * size;
        void* p = luna::pal::heap_alloc(total == 0u ? 1u : total, 16u);
        if (p && total > 0u)
        {
            (void)luna::pal::fill_bytes(p, 0u, total);
        }
        return p;
    }

    [[nodiscard]] inline auto realloc(void* ptr, size_t new_size) noexcept -> void*
    {
        return luna::pal::heap_realloc(ptr, new_size == 0u ? 1u : new_size, 16u);
    }

    inline void free(void* ptr) noexcept
    {
        luna::pal::heap_free(ptr, 16u);
    }

    [[nodiscard]] inline auto aligned_alloc(size_t alignment, size_t size) noexcept -> void*
    {
        return luna::pal::heap_alloc(size == 0u ? 1u : size, alignment < 16u ? 16u : alignment);
    }
}
