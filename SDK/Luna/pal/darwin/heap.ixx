/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.darwin.config;

extern "C" {
    void* malloc(luna::pal::usize bytes) noexcept;
    void* realloc(void* ptr, luna::pal::usize bytes) noexcept;
    void free(void* ptr) noexcept;
    int posix_memalign(void** ptr, luna::pal::usize align, luna::pal::usize size) noexcept;
    luna::pal::usize malloc_usable_size(void* ptr) noexcept;
    void* memcpy(void* dst, void const* src, luna::pal::usize len) noexcept;
}

export namespace luna::pal
{
    [[nodiscard]] inline auto heap_alloc(usize bytes, usize align = 16u) noexcept -> void*
    {
        if (align == 0 || (align & (align - 1)) != 0)
            return nullptr;
        if (align <= 16)
            return malloc(bytes);
        void* result = nullptr;
        if (posix_memalign(&result, align, bytes) != 0)
            return nullptr;
        return result;
    }

    [[nodiscard]] inline auto heap_realloc(void* ptr, usize bytes, usize align = 16u) noexcept -> void*
    {
        if (align == 0 || (align & (align - 1)) != 0)
            return nullptr;
        if (align <= 16)
            return realloc(ptr, bytes);
        if (!ptr)
            return heap_alloc(bytes, align);
        if (!bytes)
        {
            free(ptr);
            return nullptr;
        }
        void* next = heap_alloc(bytes, align);
        if (!next)
            return nullptr;
        usize old_size = malloc_usable_size(ptr);
        memcpy(next, ptr, old_size < bytes ? old_size : bytes);
        free(ptr);
        return next;
    }

    inline void heap_free(void* ptr, usize align = 16u) noexcept
    {
        free(ptr);
    }
}
