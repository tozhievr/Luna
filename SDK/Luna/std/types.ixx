/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.types;
export import std.scalar;

namespace luna::types_detail
{
    template <typename T>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw
    {
        static constexpr bool value = false;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<bool>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<char>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<signed char>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<unsigned char>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<char8_t>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<char16_t>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<char32_t>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<wchar_t>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<short>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<unsigned short>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<int>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<unsigned int>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<long>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<unsigned long>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<long long>
    {
        static constexpr bool value = true;
    };

    template <>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_int_raw<unsigned long long>
    {
        static constexpr bool value = true;
    };

    template <typename T>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct uncv
    {
        using type = T;
    };

    template <typename T>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct uncv<T const>
    {
        using type = T;
    };

    template <typename T>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct uncv<T volatile>
    {
        using type = T;
    };

    template <typename T>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct uncv<T const volatile>
    {
        using type = T;
    };

    template <typename T>
    concept byte_int_arg = is_int_raw<typename uncv<T>::type>::value;
}

export namespace luna
{
    using u8 = luna::pal::u8;
    using u16 = luna::pal::u16;
    using u32 = luna::pal::u32;
    using u64 = luna::pal::u64;
    using i8 = luna::pal::i8;
    using i16 = luna::pal::i16;
    using i32 = luna::pal::i32;
    using i64 = luna::pal::i64;
    using usize = luna::pal::usize;
    using isize = luna::pal::isize;
    using uptr = luna::pal::uptr;
    using iptr = luna::pal::iptr;
    using f32 = float;
    using f64 = double;

    using int_fast8_t = signed char;
    using int_fast16_t = int;
    using int_fast32_t = int;
    using int_fast64_t = long long;
    using uint_fast8_t = unsigned char;
    using uint_fast16_t = unsigned int;
    using uint_fast32_t = unsigned int;
    using uint_fast64_t = unsigned long long;

    using int_least8_t = signed char;
    using int_least16_t = short;
    using int_least32_t = int;
    using int_least64_t = long long;
    using uint_least8_t = unsigned char;
    using uint_least16_t = unsigned short;
    using uint_least32_t = unsigned int;
    using uint_least64_t = unsigned long long;

    using intmax_t = long long;
    using uintmax_t = unsigned long long;
    using intptr_t = long long;
    using uintptr_t = unsigned long long;

    struct max_align_t
    {
        alignas(16) long long ll = 0;
        long double ld = 0.0;
    };

    struct imaxdiv_t
    {
        intmax_t quot = 0;
        intmax_t rem = 0;
    };
}

export namespace std
{
    using luna::imaxdiv_t;
    using luna::int_fast16_t;
    using luna::int_fast32_t;
    using luna::int_fast64_t;
    using luna::int_fast8_t;
    using luna::int_least16_t;
    using luna::int_least32_t;
    using luna::int_least64_t;
    using luna::int_least8_t;
    using luna::intmax_t;
    using luna::intptr_t;
    using luna::max_align_t;
    using luna::uint_fast16_t;
    using luna::uint_fast32_t;
    using luna::uint_fast64_t;
    using luna::uint_fast8_t;
    using luna::uint_least16_t;
    using luna::uint_least32_t;
    using luna::uint_least64_t;
    using luna::uint_least8_t;
    using luna::uintmax_t;
    using luna::uintptr_t;

    template <luna::types_detail::byte_int_arg int_type>
    [[nodiscard]] constexpr auto to_integer(byte b) noexcept -> int_type
    {
        return static_cast<int_type>(b);
    }

    [[nodiscard]] constexpr auto imaxabs(intmax_t j) noexcept -> intmax_t
    {
        return j < 0 ? -j : j;
    }

    [[nodiscard]] constexpr auto imaxdiv(intmax_t numer, intmax_t denom) noexcept -> imaxdiv_t
    {
        imaxdiv_t res;
        res.quot = numer / denom;
        res.rem = numer % denom;
        return res;
    }
}

static_assert(sizeof(std::byte) == 1 && alignof(std::byte) == 1);
static_assert(sizeof(std::size_t) == 8 && alignof(std::size_t) == 8);
static_assert(sizeof(std::ptrdiff_t) == 8 && alignof(std::ptrdiff_t) == 8);
static_assert(sizeof(std::nullptr_t) == 8 && alignof(std::nullptr_t) == 8);
static_assert(alignof(std::max_align_t) == 16);
static_assert(sizeof(long) == alignof(long));
static_assert(sizeof(long double) == alignof(long double));
static_assert((sizeof(long) == 4 && sizeof(long double) == 8 && sizeof(std::max_align_t) == 16)
           || (sizeof(long) == 8 && sizeof(long double) == 8 && sizeof(std::max_align_t) == 16)
           || (sizeof(long) == 8 && sizeof(long double) == 16 && sizeof(std::max_align_t) == 32));
static_assert(sizeof(wchar_t) == 4 || sizeof(wchar_t) == 2);
