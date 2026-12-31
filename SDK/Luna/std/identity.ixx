/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export namespace std
{
    template <typename T, typename U>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_same
    {
        static constexpr bool value = false;
    };

    template <typename T>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_same<T, T>
    {
        static constexpr bool value = true;
    };

    template <typename T, typename U>
    inline constexpr bool is_same_v = is_same<T, U>::value;

    template <class t, class u>
    concept same_as = is_same_v<t, u> && is_same_v<u, t>;

}
