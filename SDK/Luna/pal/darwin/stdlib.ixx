/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import std.types;

// The host already defines these symbols. Defining a second malloc in std
// can bind the PAL allocation call back to its own wrapper during lowering.
export namespace std
{
    extern "C"
    {
        void* malloc(size_t bytes) noexcept;
        void* calloc(size_t count, size_t size) noexcept;
        void* realloc(void* address, size_t bytes) noexcept;
        void free(void* address) noexcept;
        void* aligned_alloc(size_t alignment, size_t size) noexcept;
    }
}
