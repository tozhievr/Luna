/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.placement;

namespace luna::lifetime_detail
{
    template <class T>
    struct BoundedArray
    {
        static constexpr bool value = false;
    };

    template <class T, std::size_t N>
    struct BoundedArray<T[N]>
    {
        static constexpr bool value = true;
    };
}

export namespace std
{
    template <class t>
    [[nodiscard]] constexpr auto addressof(t& arg) noexcept -> t*
    {
        return __builtin_addressof(arg);
    }

    template <class t>
    auto addressof(t const&&) -> t const* = delete;

    template <class t>
    constexpr auto destroy_at(t* p) noexcept -> void
    {
        if constexpr (luna::lifetime_detail::BoundedArray<t>::value)
        {
            for (auto& elem : *p)
            {
                std::destroy_at(std::addressof(elem));
            }
        }
        else if constexpr (!__is_trivially_destructible(t))
        {
            p->~t();
        }
    }

}
