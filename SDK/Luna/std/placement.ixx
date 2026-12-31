/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.scalar;

export namespace std
{
    enum class align_val_t : size_t
    {
    };

    struct nothrow_t
    {
        explicit constexpr nothrow_t() noexcept = default;
    };

    inline constexpr nothrow_t nothrow = nothrow_t();

}

export
{
    inline auto operator new(std::size_t size, void* ptr) noexcept -> void*
    {
        return ptr;
    }

    inline auto operator new[](std::size_t size, void* ptr) noexcept -> void*
    {
        return ptr;
    }

    inline auto operator delete(void*, void*) noexcept -> void
    {
    }

    inline auto operator delete[](void*, void*) noexcept -> void
    {
    }

}
