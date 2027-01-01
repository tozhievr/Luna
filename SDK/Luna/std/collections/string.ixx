/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal;
import std.types;
import std.traits;
import std.utility;
import std.limits;
import std.exception;
import std.memory;
import std.vocab;
import std.functional;
import std.iterator;
import std.ranges;
import std.algorithm;

namespace luna::str_detail
{
    template <class char_t>
    [[nodiscard]] constexpr auto ordinal(char_t c) noexcept -> unsigned int
    {
        if constexpr (sizeof(char_t) == 1u)
        {
            return static_cast<unsigned int>(static_cast<unsigned char>(c));
        }
        else if constexpr (sizeof(char_t) == 2u)
        {
            return static_cast<unsigned int>(static_cast<unsigned short>(c));
        }
        else
        {
            return static_cast<unsigned int>(c);
        }
    }

    template <class char_t>
    [[nodiscard]] constexpr auto cstr_len(const char_t* s) noexcept -> std::size_t
    {
        std::size_t n = 0u;
        if (!s)
        {
            return 0u;
        }
        while (s[n] != char_t())
        {
            ++n;
        }
        return n;
    }

    template <class char_t>
    [[nodiscard]] constexpr auto raw_compare(
        const char_t* lhs,
        const char_t* rhs,
        std::size_t count
    ) noexcept -> int
    {
        for (std::size_t i = 0u; i < count; ++i)
        {
            unsigned int a = ordinal(lhs[i]);
            unsigned int b = ordinal(rhs[i]);
            if (a != b)
            {
                return a < b ? -1 : 1;
            }
        }
        return 0;
    }

    template <class char_t>
    [[nodiscard]] constexpr auto raw_find(
        const char_t* s,
        std::size_t count,
        char_t ch
    ) noexcept -> const char_t*
    {
        if constexpr (std::is_same_v<char_t, char> || std::is_same_v<char_t, char8_t>)
        {
            if !consteval
            {
                return static_cast<const char_t*>(__builtin_memchr(s, ch, count));
            }
        }
        for (std::size_t i = 0u; i < count; ++i)
        {
            if (s[i] == ch)
            {
                return s + i;
            }
        }
        return nullptr;
    }

    template <class char_t>
    constexpr auto raw_move(char_t* dst, const char_t* src, std::size_t count) noexcept -> char_t*
    {
        if (count == 0u || dst == src)
        {
            return dst;
        }
        if consteval
        {
            if (dst < src)
            {
                for (std::size_t i = 0u; i < count; ++i)
                {
                    dst[i] = src[i];
                }
            }
            else
            {
                for (std::size_t i = count; i > 0u; --i)
                {
                    dst[i - 1u] = src[i - 1u];
                }
            }
        }
        else
        {
            luna::pal::move_bytes(dst, src, count * sizeof(char_t));
        }
        return dst;
    }

    template <class char_t>
    constexpr auto raw_copy(char_t* dst, const char_t* src, std::size_t count) noexcept -> char_t*
    {
        if (count == 0u)
        {
            return dst;
        }
        if consteval
        {
            for (std::size_t i = 0u; i < count; ++i)
            {
                dst[i] = src[i];
            }
        }
        else
        {
            luna::pal::copy_bytes(dst, src, count * sizeof(char_t));
        }
        return dst;
    }

    template <class char_t>
    constexpr auto raw_assign_n(char_t* dst, std::size_t count, char_t ch) noexcept -> char_t*
    {
        if constexpr (sizeof(char_t) == 1u)
        {
            if !consteval
            {
                if (count != 0u)
                {
                    luna::pal::fill_bytes(dst, static_cast<luna::pal::u8>(ch), count);
                }
                return dst;
            }
        }
        for (std::size_t i = 0u; i < count; ++i)
        {
            dst[i] = ch;
        }
        return dst;
    }

    template <class traits, class = void>
    struct traits_cmp_cat
    {
        using type = std::weak_ordering;
    };

    template <class traits>
    struct traits_cmp_cat<traits, std::void_t<typename traits::comparison_category>>
    {
        using type = typename traits::comparison_category;
    };

    template <class traits>
    [[nodiscard]] constexpr auto make_order(int cmp_res) noexcept
        -> typename traits_cmp_cat<traits>::type
    {
        using cat = typename traits_cmp_cat<traits>::type;
        if (cmp_res < 0)
        {
            return cat::less;
        }
        if (cmp_res > 0)
        {
            return cat::greater;
        }
        return cat::equivalent;
    }

    template <class char_t>
    [[nodiscard]] constexpr auto fnv1a_hash(const char_t* data, std::size_t n) noexcept -> std::size_t
    {
        std::size_t h = 14695981039346656037ull;
        for (std::size_t i = 0u; i < n; ++i)
        {
            unsigned int v = ordinal(data[i]);
            if constexpr (sizeof(char_t) == 1u)
            {
                h ^= static_cast<std::size_t>(v);
                h *= 1099511628211ull;
            }
            else
            {
                for (std::size_t b = 0u; b < sizeof(char_t); ++b)
                {
                    h ^= static_cast<std::size_t>((v >> (b * 8u)) & 0xFFu);
                    h *= 1099511628211ull;
                }
            }
        }
        return h;
    }

    template <class ptr_t>
    [[nodiscard]] inline auto ptr_in_range(
        const void* p,
        const ptr_t* first,
        const ptr_t* last
    ) noexcept -> bool
    {
        auto addr = reinterpret_cast<std::uintptr_t>(p);
        auto lo = reinterpret_cast<std::uintptr_t>(first);
        auto hi = reinterpret_cast<std::uintptr_t>(last);
        return addr >= lo && addr < hi;
    }

    template <class t>
    inline constexpr bool is_char_like_v =
        std::is_same_v<t, char> || std::is_same_v<t, wchar_t> || std::is_same_v<t, char8_t>
        || std::is_same_v<t, char16_t> || std::is_same_v<t, char32_t>;
}

export namespace std
{
    struct mbstate_t
    {
        unsigned int value = 0u;
        unsigned int remaining = 0u;
    };

    using streamoff = long long;

    template <class state_t>
    class fpos
    {
        streamoff off_ = 0;
        state_t st_ = state_t();

    public:
        constexpr fpos(streamoff off = 0) noexcept
            : off_(off)
        {
        }

        [[nodiscard]] constexpr state_t state() const noexcept
        {
            return st_;
        }

        constexpr void state(state_t st) noexcept
        {
            st_ = st;
        }

        constexpr operator streamoff() const noexcept
        {
            return off_;
        }

        constexpr fpos& operator+=(streamoff d) noexcept
        {
            off_ += d;
            return *this;
        }

        constexpr fpos& operator-=(streamoff d) noexcept
        {
            off_ -= d;
            return *this;
        }

        [[nodiscard]] constexpr fpos operator+(streamoff d) const noexcept
        {
            return fpos(off_ + d);
        }

        [[nodiscard]] constexpr fpos operator-(streamoff d) const noexcept
        {
            return fpos(off_ - d);
        }

        [[nodiscard]] constexpr streamoff operator-(const fpos& o) const noexcept
        {
            return off_ - o.off_;
        }

        [[nodiscard]] constexpr bool operator==(const fpos& o) const noexcept
        {
            return off_ == o.off_;
        }
    };

    using streampos = fpos<mbstate_t>;
    using wstreampos = fpos<mbstate_t>;
    using u8streampos = fpos<mbstate_t>;
    using u16streampos = fpos<mbstate_t>;
    using u32streampos = fpos<mbstate_t>;

    template <class char_t>
    struct char_traits
    {
        using char_type = char_t;
        using int_type = unsigned long long;
        using off_type = streamoff;
        using pos_type = fpos<mbstate_t>;
        using state_type = mbstate_t;
        using comparison_category = strong_ordering;

        static constexpr void assign(char_type& r, const char_type& a) noexcept
        {
            r = a;
        }

        static constexpr bool eq(char_type a, char_type b) noexcept
        {
            return a == b;
        }

        static constexpr bool lt(char_type a, char_type b) noexcept
        {
            return luna::str_detail::ordinal(a) < luna::str_detail::ordinal(b);
        }

        static constexpr int compare(const char_type* s1, const char_type* s2, size_t n)
        {
            return luna::str_detail::raw_compare(s1, s2, n);
        }

        static constexpr size_t length(const char_type* s)
        {
            return luna::str_detail::cstr_len(s);
        }

        static constexpr const char_type* find(const char_type* s, size_t n, const char_type& a)
        {
            return luna::str_detail::raw_find(s, n, a);
        }

        static constexpr char_type* move(char_type* s1, const char_type* s2, size_t n)
        {
            return luna::str_detail::raw_move(s1, s2, n);
        }

        static constexpr char_type* copy(char_type* s1, const char_type* s2, size_t n)
        {
            return luna::str_detail::raw_copy(s1, s2, n);
        }

        static constexpr char_type* assign(char_type* s, size_t n, char_type a)
        {
            return luna::str_detail::raw_assign_n(s, n, a);
        }

        static constexpr int_type not_eof(int_type c) noexcept
        {
            return eq_int_type(c, eof()) ? 0u : c;
        }

        static constexpr char_type to_char_type(int_type c) noexcept
        {
            return static_cast<char_type>(c);
        }

        static constexpr int_type to_int_type(char_type c) noexcept
        {
            return static_cast<int_type>(c);
        }

        static constexpr bool eq_int_type(int_type c1, int_type c2) noexcept
        {
            return c1 == c2;
        }

        static constexpr int_type eof() noexcept
        {
            return ~static_cast<int_type>(0u);
        }
    };

    template <>
    struct char_traits<char>
    {
        using char_type = char;
        using int_type = int;
        using off_type = streamoff;
        using pos_type = streampos;
        using state_type = mbstate_t;
        using comparison_category = strong_ordering;

        static constexpr void assign(char_type& r, const char_type& a) noexcept
        {
            r = a;
        }

        static constexpr bool eq(char_type a, char_type b) noexcept
        {
            return a == b;
        }

        static constexpr bool lt(char_type a, char_type b) noexcept
        {
            return static_cast<unsigned char>(a) < static_cast<unsigned char>(b);
        }

        static constexpr int compare(const char_type* s1, const char_type* s2, size_t n) noexcept
        {
            if !consteval
            {
                if (n != 0u)
                {
                    return luna::pal::compare_bytes(s1, s2, n);
                }
                return 0;
            }
            return luna::str_detail::raw_compare(s1, s2, n);
        }

        static constexpr size_t length(const char_type* s) noexcept
        {
            return luna::str_detail::cstr_len(s);
        }

        static constexpr const char_type* find(const char_type* s, size_t n, const char_type& a) noexcept
        {
            return luna::str_detail::raw_find(s, n, a);
        }

        static constexpr char_type* move(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_move(s1, s2, n);
        }

        static constexpr char_type* copy(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_copy(s1, s2, n);
        }

        static constexpr char_type* assign(char_type* s, size_t n, char_type a) noexcept
        {
            return luna::str_detail::raw_assign_n(s, n, a);
        }

        static constexpr int_type not_eof(int_type c) noexcept
        {
            return eq_int_type(c, eof()) ? 0 : c;
        }

        static constexpr char_type to_char_type(int_type c) noexcept
        {
            return static_cast<char_type>(static_cast<unsigned char>(c));
        }

        static constexpr int_type to_int_type(char_type c) noexcept
        {
            return static_cast<int_type>(static_cast<unsigned char>(c));
        }

        static constexpr bool eq_int_type(int_type c1, int_type c2) noexcept
        {
            return c1 == c2;
        }

        static constexpr int_type eof() noexcept
        {
            return -1;
        }
    };

    template <>
    struct char_traits<char8_t>
    {
        using char_type = char8_t;
        using int_type = unsigned int;
        using off_type = streamoff;
        using pos_type = u8streampos;
        using state_type = mbstate_t;
        using comparison_category = strong_ordering;

        static constexpr void assign(char_type& r, const char_type& a) noexcept
        {
            r = a;
        }

        static constexpr bool eq(char_type a, char_type b) noexcept
        {
            return a == b;
        }

        static constexpr bool lt(char_type a, char_type b) noexcept
        {
            return a < b;
        }

        static constexpr int compare(const char_type* s1, const char_type* s2, size_t n) noexcept
        {
            if !consteval
            {
                if (n != 0u)
                {
                    return luna::pal::compare_bytes(s1, s2, n);
                }
                return 0;
            }
            return luna::str_detail::raw_compare(s1, s2, n);
        }

        static constexpr size_t length(const char_type* s) noexcept
        {
            return luna::str_detail::cstr_len(s);
        }

        static constexpr const char_type* find(const char_type* s, size_t n, const char_type& a) noexcept
        {
            return luna::str_detail::raw_find(s, n, a);
        }

        static constexpr char_type* move(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_move(s1, s2, n);
        }

        static constexpr char_type* copy(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_copy(s1, s2, n);
        }

        static constexpr char_type* assign(char_type* s, size_t n, char_type a) noexcept
        {
            return luna::str_detail::raw_assign_n(s, n, a);
        }

        static constexpr int_type not_eof(int_type c) noexcept
        {
            return eq_int_type(c, eof()) ? 0u : c;
        }

        static constexpr char_type to_char_type(int_type c) noexcept
        {
            return static_cast<char_type>(c);
        }

        static constexpr int_type to_int_type(char_type c) noexcept
        {
            return static_cast<int_type>(c);
        }

        static constexpr bool eq_int_type(int_type c1, int_type c2) noexcept
        {
            return c1 == c2;
        }

        static constexpr int_type eof() noexcept
        {
            return ~0u;
        }
    };

    template <>
    struct char_traits<char16_t>
    {
        using char_type = char16_t;
        using int_type = uint_least16_t;
        using off_type = streamoff;
        using pos_type = u16streampos;
        using state_type = mbstate_t;
        using comparison_category = strong_ordering;

        static constexpr void assign(char_type& r, const char_type& a) noexcept
        {
            r = a;
        }

        static constexpr bool eq(char_type a, char_type b) noexcept
        {
            return a == b;
        }

        static constexpr bool lt(char_type a, char_type b) noexcept
        {
            return a < b;
        }

        static constexpr int compare(const char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_compare(s1, s2, n);
        }

        static constexpr size_t length(const char_type* s) noexcept
        {
            return luna::str_detail::cstr_len(s);
        }

        static constexpr const char_type* find(const char_type* s, size_t n, const char_type& a) noexcept
        {
            return luna::str_detail::raw_find(s, n, a);
        }

        static constexpr char_type* move(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_move(s1, s2, n);
        }

        static constexpr char_type* copy(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_copy(s1, s2, n);
        }

        static constexpr char_type* assign(char_type* s, size_t n, char_type a) noexcept
        {
            return luna::str_detail::raw_assign_n(s, n, a);
        }

        static constexpr int_type not_eof(int_type c) noexcept
        {
            return eq_int_type(c, eof()) ? static_cast<int_type>(0u) : c;
        }

        static constexpr char_type to_char_type(int_type c) noexcept
        {
            return static_cast<char_type>(c);
        }

        static constexpr int_type to_int_type(char_type c) noexcept
        {
            return static_cast<int_type>(c);
        }

        static constexpr bool eq_int_type(int_type c1, int_type c2) noexcept
        {
            return c1 == c2;
        }

        static constexpr int_type eof() noexcept
        {
            return static_cast<int_type>(0xFFFFu);
        }
    };

    template <>
    struct char_traits<char32_t>
    {
        using char_type = char32_t;
        using int_type = uint_least32_t;
        using off_type = streamoff;
        using pos_type = u32streampos;
        using state_type = mbstate_t;
        using comparison_category = strong_ordering;

        static constexpr void assign(char_type& r, const char_type& a) noexcept
        {
            r = a;
        }

        static constexpr bool eq(char_type a, char_type b) noexcept
        {
            return a == b;
        }

        static constexpr bool lt(char_type a, char_type b) noexcept
        {
            return a < b;
        }

        static constexpr int compare(const char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_compare(s1, s2, n);
        }

        static constexpr size_t length(const char_type* s) noexcept
        {
            return luna::str_detail::cstr_len(s);
        }

        static constexpr const char_type* find(const char_type* s, size_t n, const char_type& a) noexcept
        {
            return luna::str_detail::raw_find(s, n, a);
        }

        static constexpr char_type* move(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_move(s1, s2, n);
        }

        static constexpr char_type* copy(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_copy(s1, s2, n);
        }

        static constexpr char_type* assign(char_type* s, size_t n, char_type a) noexcept
        {
            return luna::str_detail::raw_assign_n(s, n, a);
        }

        static constexpr int_type not_eof(int_type c) noexcept
        {
            return eq_int_type(c, eof()) ? 0u : c;
        }

        static constexpr char_type to_char_type(int_type c) noexcept
        {
            return static_cast<char_type>(c);
        }

        static constexpr int_type to_int_type(char_type c) noexcept
        {
            return static_cast<int_type>(c);
        }

        static constexpr bool eq_int_type(int_type c1, int_type c2) noexcept
        {
            return c1 == c2;
        }

        static constexpr int_type eof() noexcept
        {
            return 0xFFFFFFFFu;
        }
    };

    template <>
    struct char_traits<wchar_t>
    {
        using char_type = wchar_t;
        using int_type = unsigned int;
        using off_type = streamoff;
        using pos_type = wstreampos;
        using state_type = mbstate_t;
        using comparison_category = strong_ordering;

        static constexpr void assign(char_type& r, const char_type& a) noexcept
        {
            r = a;
        }

        static constexpr bool eq(char_type a, char_type b) noexcept
        {
            return a == b;
        }

        static constexpr bool lt(char_type a, char_type b) noexcept
        {
            return static_cast<unsigned int>(a) < static_cast<unsigned int>(b);
        }

        static constexpr int compare(const char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_compare(s1, s2, n);
        }

        static constexpr size_t length(const char_type* s) noexcept
        {
            return luna::str_detail::cstr_len(s);
        }

        static constexpr const char_type* find(const char_type* s, size_t n, const char_type& a) noexcept
        {
            return luna::str_detail::raw_find(s, n, a);
        }

        static constexpr char_type* move(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_move(s1, s2, n);
        }

        static constexpr char_type* copy(char_type* s1, const char_type* s2, size_t n) noexcept
        {
            return luna::str_detail::raw_copy(s1, s2, n);
        }

        static constexpr char_type* assign(char_type* s, size_t n, char_type a) noexcept
        {
            return luna::str_detail::raw_assign_n(s, n, a);
        }

        static constexpr int_type not_eof(int_type c) noexcept
        {
            return eq_int_type(c, eof()) ? 0u : c;
        }

        static constexpr char_type to_char_type(int_type c) noexcept
        {
            return static_cast<char_type>(c);
        }

        static constexpr int_type to_int_type(char_type c) noexcept
        {
            return static_cast<int_type>(c);
        }

        static constexpr bool eq_int_type(int_type c1, int_type c2) noexcept
        {
            return c1 == c2;
        }

        static constexpr int_type eof() noexcept
        {
            return 0xFFFFFFFFu;
        }
    };

    template <class char_t, class traits = char_traits<char_t>>
    class basic_string_view
    {
    public:
        using traits_type = traits;
        using value_type = char_t;
        using pointer = value_type*;
        using const_pointer = const value_type*;
        using reference = value_type&;
        using const_reference = const value_type&;
        using const_iterator = const value_type*;
        using iterator = const_iterator;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;
        using reverse_iterator = const_reverse_iterator;
        using size_type = size_t;
        using difference_type = ptrdiff_t;

        static constexpr size_type npos = static_cast<size_type>(-1);

    private:
        const_pointer data_ = nullptr;
        size_type size_ = 0u;

        static constexpr bool contains_in_set(
            const_pointer set_p,
            size_type set_n,
            char_t c
        ) noexcept
        {
            return traits::find(set_p, set_n, c) != nullptr;
        }

    public:
        constexpr basic_string_view() noexcept = default;
        constexpr basic_string_view(const basic_string_view&) noexcept = default;
        constexpr basic_string_view& operator=(const basic_string_view&) noexcept = default;

        constexpr basic_string_view(const char_t* s, size_type count) noexcept
            : data_(s)
            , size_(count)
        {
        }

        constexpr basic_string_view(const char_t* s) noexcept
            : data_(s)
            , size_(s ? traits::length(s) : 0u)
        {
        }

        basic_string_view(nullptr_t) = delete;

        template <class it, class end_it>
            requires contiguous_iterator<it> && sized_sentinel_for<end_it, it>
                     && is_same_v<iter_value_t<it>, char_t>
                     && (!is_convertible_v<end_it, size_type>)
        constexpr basic_string_view(it first, end_it last) noexcept
            : data_(to_address(first))
            , size_(static_cast<size_type>(last - first))
        {
        }

        template <class r>
            requires ranges::contiguous_range<r> && ranges::sized_range<r>
                     && (!is_same_v<remove_cvref_t<r>, basic_string_view>)
                     && (!is_convertible_v<r, const char_t*>)
                     && is_same_v<remove_cvref_t<ranges::range_reference_t<r>>, char_t>
                     && (!requires(remove_cvref_t<r>& x)
                     {
                         x.operator basic_string_view();
                     })
        constexpr explicit(false) basic_string_view(r&& rg) noexcept
            : data_(ranges::data(rg))
            , size_(static_cast<size_type>(ranges::size(rg)))
        {
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return data_;
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return data_ + size_;
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return data_;
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return data_ + size_;
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept
        {
            return rbegin();
        }

        [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept
        {
            return rend();
        }

        [[nodiscard]] constexpr const_reference operator[](size_type pos) const noexcept
        {
            return data_[pos];
        }

        [[nodiscard]] constexpr const_reference at(size_type pos) const
        {
            if (pos >= size_)
            {
                throw out_of_range("basic_string_view::at");
            }
            return data_[pos];
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return data_[0u];
        }

        [[nodiscard]] constexpr const_reference back() const noexcept
        {
            return data_[size_ - 1u];
        }

        [[nodiscard]] constexpr const_pointer data() const noexcept
        {
            return data_;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return size_;
        }

        [[nodiscard]] constexpr size_type length() const noexcept
        {
            return size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return (static_cast<size_type>(-1) / sizeof(char_t)) / 2u;
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return size_ == 0u;
        }

        constexpr void remove_prefix(size_type n) noexcept
        {
            data_ += n;
            size_ -= n;
        }

        constexpr void remove_suffix(size_type n) noexcept
        {
            size_ -= n;
        }

        constexpr void swap(basic_string_view& v) noexcept
        {
            const_pointer tmp_d = data_;
            size_type tmp_s = size_;
            data_ = v.data_;
            size_ = v.size_;
            v.data_ = tmp_d;
            v.size_ = tmp_s;
        }

        constexpr size_type copy(char_t* dest, size_type count, size_type pos = 0u) const
        {
            if (pos > size_)
            {
                throw out_of_range("basic_string_view::copy");
            }
            size_type rlen = size_ - pos;
            if (count < rlen)
            {
                rlen = count;
            }
            if (rlen != 0u)
            {
                traits::copy(dest, data_ + pos, rlen);
            }
            return rlen;
        }

        [[nodiscard]] constexpr basic_string_view substr(
            size_type pos = 0u,
            size_type count = npos
        ) const
        {
            if (pos > size_)
            {
                throw out_of_range("basic_string_view::substr");
            }
            size_type rlen = size_ - pos;
            if (count < rlen)
            {
                rlen = count;
            }
            return basic_string_view(data_ + pos, rlen);
        }

        [[nodiscard]] constexpr int compare(basic_string_view v) const noexcept
        {
            size_type rlen = size_ < v.size_ ? size_ : v.size_;
            int r = rlen != 0u ? traits::compare(data_, v.data_, rlen) : 0;
            if (r != 0)
            {
                return r;
            }
            if (size_ == v.size_)
            {
                return 0;
            }
            return size_ < v.size_ ? -1 : 1;
        }

        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            basic_string_view v
        ) const
        {
            return substr(pos1, count1).compare(v);
        }

        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            basic_string_view v,
            size_type pos2,
            size_type count2
        ) const
        {
            return substr(pos1, count1).compare(v.substr(pos2, count2));
        }

        [[nodiscard]] constexpr int compare(const char_t* s) const noexcept
        {
            return compare(basic_string_view(s));
        }

        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            const char_t* s
        ) const
        {
            return substr(pos1, count1).compare(basic_string_view(s));
        }

        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            const char_t* s,
            size_type count2
        ) const
        {
            return substr(pos1, count1).compare(basic_string_view(s, count2));
        }

        [[nodiscard]] constexpr bool starts_with(basic_string_view sv) const noexcept
        {
            return size_ >= sv.size_ && traits::compare(data_, sv.data_, sv.size_) == 0;
        }

        [[nodiscard]] constexpr bool starts_with(char_t c) const noexcept
        {
            return size_ != 0u && traits::eq(data_[0u], c);
        }

        [[nodiscard]] constexpr bool starts_with(const char_t* s) const noexcept
        {
            return starts_with(basic_string_view(s));
        }

        [[nodiscard]] constexpr bool ends_with(basic_string_view sv) const noexcept
        {
            return size_ >= sv.size_
                   && traits::compare(data_ + (size_ - sv.size_), sv.data_, sv.size_) == 0;
        }

        [[nodiscard]] constexpr bool ends_with(char_t c) const noexcept
        {
            return size_ != 0u && traits::eq(data_[size_ - 1u], c);
        }

        [[nodiscard]] constexpr bool ends_with(const char_t* s) const noexcept
        {
            return ends_with(basic_string_view(s));
        }

        [[nodiscard]] constexpr bool contains(basic_string_view sv) const noexcept
        {
            return find(sv) != npos;
        }

        [[nodiscard]] constexpr bool contains(char_t c) const noexcept
        {
            return find(c) != npos;
        }

        [[nodiscard]] constexpr bool contains(const char_t* s) const noexcept
        {
            return find(s) != npos;
        }

        [[nodiscard]] constexpr size_type find(
            basic_string_view v,
            size_type pos = 0u
        ) const noexcept
        {
            if (pos > size_ || v.size_ > size_ - pos)
            {
                return npos;
            }
            if (v.size_ == 0u)
            {
                return pos;
            }
            size_type last = size_ - v.size_;
            for (size_type i = pos; i <= last; ++i)
            {
                if (traits::eq(data_[i], v.data_[0u])
                    && traits::compare(data_ + i, v.data_, v.size_) == 0)
                {
                    return i;
                }
            }
            return npos;
        }

        [[nodiscard]] constexpr size_type find(char_t c, size_type pos = 0u) const noexcept
        {
            if (pos >= size_)
            {
                return npos;
            }
            const_pointer p = traits::find(data_ + pos, size_ - pos, c);
            return p ? static_cast<size_type>(p - data_) : npos;
        }

        [[nodiscard]] constexpr size_type find(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return find(basic_string_view(s, count), pos);
        }

        [[nodiscard]] constexpr size_type find(
            const char_t* s,
            size_type pos = 0u
        ) const noexcept
        {
            return find(basic_string_view(s), pos);
        }

        [[nodiscard]] constexpr size_type rfind(
            basic_string_view v,
            size_type pos = npos
        ) const noexcept
        {
            if (v.size_ > size_)
            {
                return npos;
            }
            if (v.size_ == 0u)
            {
                return pos < size_ ? pos : size_;
            }
            size_type start = size_ - v.size_;
            if (pos < start)
            {
                start = pos;
            }
            for (size_type i = start + 1u; i > 0u; --i)
            {
                size_type idx = i - 1u;
                if (traits::eq(data_[idx], v.data_[0u])
                    && traits::compare(data_ + idx, v.data_, v.size_) == 0)
                {
                    return idx;
                }
            }
            return npos;
        }

        [[nodiscard]] constexpr size_type rfind(char_t c, size_type pos = npos) const noexcept
        {
            if (size_ == 0u)
            {
                return npos;
            }
            size_type start = pos < size_ ? pos : (size_ - 1u);
            for (size_type i = start + 1u; i > 0u; --i)
            {
                if (traits::eq(data_[i - 1u], c))
                {
                    return i - 1u;
                }
            }
            return npos;
        }

        [[nodiscard]] constexpr size_type rfind(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return rfind(basic_string_view(s, count), pos);
        }

        [[nodiscard]] constexpr size_type rfind(
            const char_t* s,
            size_type pos = npos
        ) const noexcept
        {
            return rfind(basic_string_view(s), pos);
        }

        [[nodiscard]] constexpr size_type find_first_of(
            basic_string_view v,
            size_type pos = 0u
        ) const noexcept
        {
            for (size_type i = pos; i < size_; ++i)
            {
                if (contains_in_set(v.data_, v.size_, data_[i]))
                {
                    return i;
                }
            }
            return npos;
        }

        [[nodiscard]] constexpr size_type find_first_of(
            char_t c,
            size_type pos = 0u
        ) const noexcept
        {
            return find(c, pos);
        }

        [[nodiscard]] constexpr size_type find_first_of(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return find_first_of(basic_string_view(s, count), pos);
        }

        [[nodiscard]] constexpr size_type find_first_of(
            const char_t* s,
            size_type pos = 0u
        ) const noexcept
        {
            return find_first_of(basic_string_view(s), pos);
        }

        [[nodiscard]] constexpr size_type find_last_of(
            basic_string_view v,
            size_type pos = npos
        ) const noexcept
        {
            if (size_ == 0u)
            {
                return npos;
            }
            size_type last = pos < size_ ? pos : (size_ - 1u);
            for (size_type i = last + 1u; i > 0u; --i)
            {
                if (contains_in_set(v.data_, v.size_, data_[i - 1u]))
                {
                    return i - 1u;
                }
            }
            return npos;
        }

        [[nodiscard]] constexpr size_type find_last_of(
            char_t c,
            size_type pos = npos
        ) const noexcept
        {
            return rfind(c, pos);
        }

        [[nodiscard]] constexpr size_type find_last_of(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return find_last_of(basic_string_view(s, count), pos);
        }

        [[nodiscard]] constexpr size_type find_last_of(
            const char_t* s,
            size_type pos = npos
        ) const noexcept
        {
            return find_last_of(basic_string_view(s), pos);
        }

        [[nodiscard]] constexpr size_type find_first_not_of(
            basic_string_view v,
            size_type pos = 0u
        ) const noexcept
        {
            for (size_type i = pos; i < size_; ++i)
            {
                if (!contains_in_set(v.data_, v.size_, data_[i]))
                {
                    return i;
                }
            }
            return npos;
        }

        [[nodiscard]] constexpr size_type find_first_not_of(
            char_t c,
            size_type pos = 0u
        ) const noexcept
        {
            for (size_type i = pos; i < size_; ++i)
            {
                if (!traits::eq(data_[i], c))
                {
                    return i;
                }
            }
            return npos;
        }

        [[nodiscard]] constexpr size_type find_first_not_of(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return find_first_not_of(basic_string_view(s, count), pos);
        }

        [[nodiscard]] constexpr size_type find_first_not_of(
            const char_t* s,
            size_type pos = 0u
        ) const noexcept
        {
            return find_first_not_of(basic_string_view(s), pos);
        }

        [[nodiscard]] constexpr size_type find_last_not_of(
            basic_string_view v,
            size_type pos = npos
        ) const noexcept
        {
            if (size_ == 0u)
            {
                return npos;
            }
            size_type last = pos < size_ ? pos : (size_ - 1u);
            for (size_type i = last + 1u; i > 0u; --i)
            {
                if (!contains_in_set(v.data_, v.size_, data_[i - 1u]))
                {
                    return i - 1u;
                }
            }
            return npos;
        }

        [[nodiscard]] constexpr size_type find_last_not_of(
            char_t c,
            size_type pos = npos
        ) const noexcept
        {
            if (size_ == 0u)
            {
                return npos;
            }
            size_type last = pos < size_ ? pos : (size_ - 1u);
            for (size_type i = last + 1u; i > 0u; --i)
            {
                if (!traits::eq(data_[i - 1u], c))
                {
                    return i - 1u;
                }
            }
            return npos;
        }

        [[nodiscard]] constexpr size_type find_last_not_of(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return find_last_not_of(basic_string_view(s, count), pos);
        }

        [[nodiscard]] constexpr size_type find_last_not_of(
            const char_t* s,
            size_type pos = npos
        ) const noexcept
        {
            return find_last_not_of(basic_string_view(s), pos);
        }
    };

    template <class it, class end_it>
    basic_string_view(it, end_it) -> basic_string_view<iter_value_t<it>>;

    template <class r>
    basic_string_view(r&&) -> basic_string_view<ranges::range_value_t<r>>;

    template <class char_t, class traits>
    [[nodiscard]] constexpr bool operator==(
        basic_string_view<char_t, traits> lhs,
        type_identity_t<basic_string_view<char_t, traits>> rhs
    ) noexcept
    {
        return lhs.size() == rhs.size() && lhs.compare(rhs) == 0;
    }

    template <class char_t, class traits>
    [[nodiscard]] constexpr auto operator<=>(
        basic_string_view<char_t, traits> lhs,
        type_identity_t<basic_string_view<char_t, traits>> rhs
    ) noexcept -> typename luna::str_detail::traits_cmp_cat<traits>::type
    {
        return luna::str_detail::make_order<traits>(lhs.compare(rhs));
    }

    using string_view = basic_string_view<char>;
    using u8string_view = basic_string_view<char8_t>;
    using u16string_view = basic_string_view<char16_t>;
    using u32string_view = basic_string_view<char32_t>;
    using wstring_view = basic_string_view<wchar_t>;

    static_assert(sizeof(string_view) == 16u);
    static_assert(alignof(string_view) == 8u);

    namespace ranges
    {
        template <class char_t, class traits>
        inline constexpr bool enable_borrowed_range<basic_string_view<char_t, traits>> = true;

        template <class char_t, class traits>
        inline constexpr bool enable_view<basic_string_view<char_t, traits>> = true;
    }

    template <class char_t, class traits, class alloc>
    class basic_string;

    template <
        class char_t,
        class traits = char_traits<char_t>,
        class alloc = allocator<char_t>>
    class basic_string
    {
    public:
        using traits_type = traits;
        using value_type = char_t;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;
        using iterator = pointer;
        using const_iterator = const_pointer;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

        static_assert(
            is_same_v<value_type, typename alloc_traits::value_type>,
            "basic_string allocator value_type mismatch"
        );

        static constexpr size_type npos = static_cast<size_type>(-1);

    private:
        static constexpr size_type k_sso_cap = 31u / sizeof(char_t);
        static constexpr unsigned long long k_heap_marker = 0xFF00000000000000ull;

        struct heap_rep
        {
            pointer data;
            size_type size;
            size_type cap;
            unsigned long long marker;

            constexpr heap_rep() noexcept
                : data(nullptr)
                , size(0u)
                , cap(0u)
                , marker(k_heap_marker)
            {
            }

            constexpr heap_rep(pointer p, size_type n, size_type c, unsigned long long m) noexcept
                : data(p)
                , size(n)
                , cap(c)
                , marker(m)
            {
            }
        };

        struct sso_rep
        {
            char_t buf[k_sso_cap];
            unsigned char tail[32u - k_sso_cap * sizeof(char_t)];
        };

        union rep_union
        {
            sso_rep sso;
            heap_rep heap;
            unsigned char bytes[32u];

            constexpr rep_union() noexcept
                : bytes()
            {
            }
        };

        rep_union u_;
        [[no_unique_address]] alloc alloc_;

        static constexpr char_t k_empty_char = char_t();

        [[nodiscard]] constexpr bool is_heap() const noexcept
        {
            if consteval
            {
                return true;
            }
            return u_.bytes[31u] > static_cast<unsigned char>(k_sso_cap);
        }

        constexpr void init_empty_rep() noexcept
        {
            if consteval
            {
                u_.heap = heap_rep(nullptr, 0u, 0u, k_heap_marker);
            }
            else
            {
                set_sso_size(0u);
            }
        }

        constexpr void set_sso_size(size_type n) noexcept
        {
            if (n < k_sso_cap)
            {
                traits::assign(u_.sso.buf[n], char_t());
            }
            else
            {
                for (size_type i = 0u; i < sizeof(u_.sso.tail); ++i)
                {
                    u_.sso.tail[i] = 0u;
                }
            }
            u_.bytes[31u] = static_cast<unsigned char>(k_sso_cap - n);
        }

        constexpr void set_heap_rep(pointer p, size_type n, size_type cap) noexcept
        {
            u_.heap.data = p;
            u_.heap.size = n;
            u_.heap.cap = cap;
            u_.heap.marker = k_heap_marker;
        }

        [[nodiscard]] constexpr pointer raw_ptr() noexcept
        {
            if consteval
            {
                if (!u_.heap.data)
                {
                    u_.heap.data = alloc_traits::allocate(alloc_, 1u);
                    traits::assign(u_.heap.data[0u], char_t());
                    u_.heap.cap = 0u;
                }
                return u_.heap.data;
            }
            return is_heap() ? u_.heap.data : u_.sso.buf;
        }

        [[nodiscard]] constexpr const_pointer raw_cptr() const noexcept
        {
            if consteval
            {
                return u_.heap.data ? u_.heap.data : &k_empty_char;
            }
            return is_heap() ? u_.heap.data : u_.sso.buf;
        }

        constexpr void deallocate_heap() noexcept
        {
            if (is_heap() && u_.heap.data != nullptr)
            {
                alloc_traits::deallocate(alloc_, u_.heap.data, u_.heap.cap + 1u);
                u_.heap.data = nullptr;
            }
        }

        constexpr void check_len(size_type n) const
        {
            if (n > max_size())
            {
                throw length_error("basic_string: length exceeds max_size");
            }
        }

        [[nodiscard]] constexpr size_type grow_cap(size_type min_cap) const
        {
            check_len(min_cap);
            size_type cur = capacity();
            size_type ms = max_size();
            if (cur >= ms / 2u)
            {
                return ms;
            }
            size_type doubled = cur * 2u;
            size_type base = doubled < 63u ? 63u : doubled;
            if (base < min_cap)
            {
                return min_cap;
            }
            return base > ms ? ms : base;
        }

        constexpr void set_size_and_nul(size_type n) noexcept
        {
            if (is_heap())
            {
                u_.heap.size = n;
                if (u_.heap.data != nullptr)
                {
                    traits::assign(u_.heap.data[n], char_t());
                }
            }
            else
            {
                set_sso_size(n);
            }
        }

        constexpr void assign_from_ptr(const char_t* s, size_type count)
        {
            check_len(count);
            if (!is_heap() && count <= k_sso_cap)
            {
                if (count != 0u)
                {
                    traits::move(u_.sso.buf, s, count);
                }
                set_sso_size(count);
                return;
            }
            if (is_heap() && u_.heap.data != nullptr && count <= u_.heap.cap)
            {
                if (count != 0u)
                {
                    traits::move(u_.heap.data, s, count);
                }
                set_size_and_nul(count);
                return;
            }
            size_type new_cap = count;
            if consteval
            {
                if (new_cap < 15u)
                {
                    new_cap = 15u;
                }
            }
            else
            {
                if (new_cap < k_sso_cap + 1u)
                {
                    new_cap = k_sso_cap + 1u;
                }
            }
            if (new_cap > max_size())
            {
                new_cap = count;
            }
            pointer buf = alloc_traits::allocate(alloc_, new_cap + 1u);
            if (count != 0u)
            {
                traits::copy(buf, s, count);
            }
            traits::assign(buf[count], char_t());
            deallocate_heap();
            set_heap_rep(buf, count, new_cap);
        }

        constexpr void assign_fill(size_type count, char_t ch)
        {
            check_len(count);
            if (!is_heap() && count <= k_sso_cap)
            {
                if (count != 0u)
                {
                    traits::assign(u_.sso.buf, count, ch);
                }
                set_sso_size(count);
                return;
            }
            if (is_heap() && u_.heap.data != nullptr && count <= u_.heap.cap)
            {
                if (count != 0u)
                {
                    traits::assign(u_.heap.data, count, ch);
                }
                set_size_and_nul(count);
                return;
            }
            size_type new_cap = count;
            pointer buf = alloc_traits::allocate(alloc_, new_cap + 1u);
            if (count != 0u)
            {
                traits::assign(buf, count, ch);
            }
            traits::assign(buf[count], char_t());
            deallocate_heap();
            set_heap_rep(buf, count, new_cap);
        }

        constexpr void copy_rep_from(const basic_string& o)
        {
            if consteval
            {
                u_.heap = heap_rep(nullptr, 0u, 0u, k_heap_marker);
                if (o.size() != 0u)
                {
                    assign_from_ptr(o.data(), o.size());
                }
                return;
            }
            if (!o.is_heap())
            {
                for (size_type i = 0u; i < 32u; ++i)
                {
                    u_.bytes[i] = o.u_.bytes[i];
                }
            }
            else
            {
                u_.heap = o.u_.heap;
            }
        }

        constexpr void move_assign_impl(basic_string& o, true_type) noexcept
        {
            deallocate_heap();
            alloc_ = std::move(o.alloc_);
            copy_rep_from(o);
            o.init_empty_rep();
        }

        constexpr void move_assign_impl(basic_string& o, false_type)
        {
            if (alloc_ == o.alloc_)
            {
                deallocate_heap();
                copy_rep_from(o);
                o.init_empty_rep();
            }
            else
            {
                assign_from_ptr(o.data(), o.size());
            }
        }

        constexpr void copy_assign_impl(const basic_string& o, true_type)
        {
            if (alloc_ != o.alloc_)
            {
                size_type n = o.size();
                if !consteval
                {
                    if (n <= k_sso_cap)
                    {
                        deallocate_heap();
                        alloc_ = o.alloc_;
                        if (n != 0u)
                        {
                            traits::copy(u_.sso.buf, o.data(), n);
                        }
                        set_sso_size(n);
                        return;
                    }
                }
                alloc next_alloc = o.alloc_;
                pointer buf = nullptr;
                size_type cap = 0u;
                bool need_alloc = n != 0u;
                if consteval
                {
                    need_alloc = true;
                }
                if (need_alloc)
                {
                    cap = n;
                    buf = alloc_traits::allocate(next_alloc, cap + 1u);
                    if (n != 0u)
                    {
                        traits::copy(buf, o.data(), n);
                    }
                    traits::assign(buf[n], char_t());
                }
                deallocate_heap();
                alloc_ = std::move(next_alloc);
                set_heap_rep(buf, n, cap);
                return;
            }
            assign_from_ptr(o.data(), o.size());
        }

        constexpr void copy_assign_impl(const basic_string& o, false_type)
        {
            assign_from_ptr(o.data(), o.size());
        }

        [[nodiscard]] constexpr bool overlaps_self(const char_t* p, size_type len) const noexcept
        {
            if (len == 0u || p == nullptr)
            {
                return false;
            }
            const_pointer cur = raw_cptr();
            size_type n = size();
            if consteval
            {
                for (size_type i = 0u; i < n; ++i)
                {
                    if (p == cur + i)
                    {
                        return true;
                    }
                }
                return false;
            }
            else
            {
                return luna::str_detail::ptr_in_range(p, cur, cur + n + 1u);
            }
        }

    public:
        constexpr basic_string() noexcept(noexcept(alloc()))
        {
            init_empty_rep();
        }

        constexpr explicit basic_string(const alloc& a) noexcept
            : alloc_(a)
        {
            init_empty_rep();
        }

        constexpr basic_string(size_type count, char_t ch, const alloc& a = alloc())
            : alloc_(a)
        {
            init_empty_rep();
            assign_fill(count, ch);
        }

        constexpr basic_string(
            const basic_string& str,
            size_type pos,
            const alloc& a = alloc()
        )
            : alloc_(a)
        {
            init_empty_rep();
            if (pos > str.size())
            {
                throw out_of_range("basic_string::basic_string");
            }
            assign_from_ptr(str.data() + pos, str.size() - pos);
        }

        constexpr basic_string(
            const basic_string& str,
            size_type pos,
            size_type count,
            const alloc& a = alloc()
        )
            : alloc_(a)
        {
            init_empty_rep();
            if (pos > str.size())
            {
                throw out_of_range("basic_string::basic_string");
            }
            size_type take = str.size() - pos;
            if (count < take)
            {
                take = count;
            }
            assign_from_ptr(str.data() + pos, take);
        }

        constexpr basic_string(
            basic_string&& str,
            size_type pos,
            const alloc& a = alloc()
        )
            : alloc_(a)
        {
            init_empty_rep();
            if (pos > str.size())
            {
                throw out_of_range("basic_string::basic_string");
            }
            assign_from_ptr(str.data() + pos, str.size() - pos);
        }

        constexpr basic_string(
            basic_string&& str,
            size_type pos,
            size_type count,
            const alloc& a = alloc()
        )
            : alloc_(a)
        {
            init_empty_rep();
            if (pos > str.size())
            {
                throw out_of_range("basic_string::basic_string");
            }
            size_type take = str.size() - pos;
            if (count < take)
            {
                take = count;
            }
            assign_from_ptr(str.data() + pos, take);
        }

        constexpr basic_string(const char_t* s, size_type count, const alloc& a = alloc())
            : alloc_(a)
        {
            init_empty_rep();
            assign_from_ptr(s, count);
        }

        constexpr basic_string(const char_t* s, const alloc& a = alloc())
            : alloc_(a)
        {
            init_empty_rep();
            assign_from_ptr(s, traits::length(s));
        }

        basic_string(nullptr_t) = delete;

        template <class input_it>
            requires input_iterator<input_it>
        constexpr basic_string(input_it first, input_it last, const alloc& a = alloc())
            : alloc_(a)
        {
            init_empty_rep();
            assign(first, last);
        }

        constexpr basic_string(initializer_list<char_t> il, const alloc& a = alloc())
            : alloc_(a)
        {
            init_empty_rep();
            assign_from_ptr(il.begin(), static_cast<size_type>(il.size()));
        }

        constexpr basic_string(const basic_string& other)
            : alloc_(alloc_traits::select_on_container_copy_construction(other.alloc_))
        {
            init_empty_rep();
            assign_from_ptr(other.data(), other.size());
        }

        constexpr basic_string(const basic_string& other, const alloc& a)
            : alloc_(a)
        {
            init_empty_rep();
            assign_from_ptr(other.data(), other.size());
        }

        constexpr basic_string(basic_string&& other) noexcept
            : alloc_(std::move(other.alloc_))
        {
            copy_rep_from(other);
            other.init_empty_rep();
        }

        constexpr basic_string(basic_string&& other, const alloc& a)
            : alloc_(a)
        {
            if (alloc_ == other.alloc_)
            {
                copy_rep_from(other);
                other.init_empty_rep();
            }
            else
            {
                init_empty_rep();
                assign_from_ptr(other.data(), other.size());
            }
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr explicit basic_string(const sv_like& sv_arg, const alloc& a = alloc())
            : alloc_(a)
        {
            init_empty_rep();
            basic_string_view<char_t, traits> sv = sv_arg;
            assign_from_ptr(sv.data(), sv.size());
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
        constexpr basic_string(
            const sv_like& sv_arg,
            size_type pos,
            size_type count,
            const alloc& a = alloc()
        )
            : alloc_(a)
        {
            init_empty_rep();
            basic_string_view<char_t, traits> sv = sv_arg;
            basic_string_view<char_t, traits> sub = sv.substr(pos, count);
            assign_from_ptr(sub.data(), sub.size());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, char_t>
        constexpr basic_string(from_range_t, r&& rg, const alloc& a = alloc())
            : alloc_(a)
        {
            init_empty_rep();
            assign_range(std::forward<r>(rg));
        }

        constexpr ~basic_string()
        {
            deallocate_heap();
        }

        constexpr basic_string& operator=(const basic_string& str)
        {
            if (this != &str)
            {
                using pocca = typename alloc_traits::propagate_on_container_copy_assignment;
                copy_assign_impl(str, pocca());
            }
            return *this;
        }

        constexpr basic_string& operator=(basic_string&& str) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            if (this != &str)
            {
                using pocma = typename alloc_traits::propagate_on_container_move_assignment;
                move_assign_impl(str, pocma());
            }
            return *this;
        }

        constexpr basic_string& operator=(const char_t* s)
        {
            return assign(s);
        }

        constexpr basic_string& operator=(char_t ch)
        {
            return assign(1u, ch);
        }

        constexpr basic_string& operator=(initializer_list<char_t> il)
        {
            return assign(il.begin(), il.size());
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& operator=(const sv_like& sv_arg)
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return assign(sv.data(), sv.size());
        }

        basic_string& operator=(nullptr_t) = delete;

        constexpr basic_string& assign(size_type count, char_t ch)
        {
            assign_fill(count, ch);
            return *this;
        }

        constexpr basic_string& assign(const basic_string& str)
        {
            if (this != &str)
            {
                assign_from_ptr(str.data(), str.size());
            }
            return *this;
        }

        constexpr basic_string& assign(
            const basic_string& str,
            size_type pos,
            size_type count = npos
        )
        {
            if (pos > str.size())
            {
                throw out_of_range("basic_string::assign");
            }
            size_type take = str.size() - pos;
            if (count < take)
            {
                take = count;
            }
            assign_from_ptr(str.data() + pos, take);
            return *this;
        }

        constexpr basic_string& assign(basic_string&& str) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            *this = std::move(str);
            return *this;
        }

        constexpr basic_string& assign(const char_t* s, size_type count)
        {
            assign_from_ptr(s, count);
            return *this;
        }

        constexpr basic_string& assign(const char_t* s)
        {
            assign_from_ptr(s, traits::length(s));
            return *this;
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr basic_string& assign(input_it first, input_it last)
        {
            if constexpr (contiguous_iterator<input_it>
                          && is_same_v<iter_value_t<input_it>, char_t>)
            {
                auto n = static_cast<size_type>(last - first);
                assign_from_ptr(to_address(first), n);
            }
            else
            {
                basic_string tmp(alloc_);
                for (; first != last; ++first)
                {
                    tmp.push_back(static_cast<char_t>(*first));
                }
                *this = std::move(tmp);
            }
            return *this;
        }

        constexpr basic_string& assign(initializer_list<char_t> il)
        {
            assign_from_ptr(il.begin(), static_cast<size_type>(il.size()));
            return *this;
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& assign(const sv_like& sv_arg)
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            assign_from_ptr(sv.data(), sv.size());
            return *this;
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& assign(
            const sv_like& sv_arg,
            size_type pos,
            size_type count = npos
        )
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            basic_string_view<char_t, traits> sub = sv.substr(pos, count);
            assign_from_ptr(sub.data(), sub.size());
            return *this;
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, char_t>
        constexpr basic_string& assign_range(r&& rg)
        {
            if constexpr (ranges::contiguous_range<r> && ranges::sized_range<r>
                          && is_same_v<ranges::range_value_t<r>, char_t>)
            {
                assign_from_ptr(ranges::data(rg), static_cast<size_type>(ranges::size(rg)));
            }
            else
            {
                basic_string tmp(alloc_);
                if constexpr (ranges::sized_range<r>)
                {
                    tmp.reserve(static_cast<size_type>(ranges::size(rg)));
                }
                for (auto&& ch : rg)
                {
                    tmp.push_back(static_cast<char_t>(ch));
                }
                *this = std::move(tmp);
            }
            return *this;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return alloc_;
        }

        [[nodiscard]] constexpr reference at(size_type pos)
        {
            if (pos >= size())
            {
                throw out_of_range("basic_string::at");
            }
            return raw_ptr()[pos];
        }

        [[nodiscard]] constexpr const_reference at(size_type pos) const
        {
            if (pos >= size())
            {
                throw out_of_range("basic_string::at");
            }
            return raw_cptr()[pos];
        }

        [[nodiscard]] constexpr reference operator[](size_type pos) noexcept
        {
            return raw_ptr()[pos];
        }

        [[nodiscard]] constexpr const_reference operator[](size_type pos) const noexcept
        {
            return raw_cptr()[pos];
        }

        [[nodiscard]] constexpr reference front() noexcept
        {
            return raw_ptr()[0u];
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return raw_cptr()[0u];
        }

        [[nodiscard]] constexpr reference back() noexcept
        {
            return raw_ptr()[size() - 1u];
        }

        [[nodiscard]] constexpr const_reference back() const noexcept
        {
            return raw_cptr()[size() - 1u];
        }

        [[nodiscard]] constexpr pointer data() noexcept
        {
            return raw_ptr();
        }

        [[nodiscard]] constexpr const_pointer data() const noexcept
        {
            return raw_cptr();
        }

        [[nodiscard]] constexpr const_pointer c_str() const noexcept
        {
            return raw_cptr();
        }

        [[nodiscard]] constexpr operator basic_string_view<char_t, traits>() const noexcept
        {
            return basic_string_view<char_t, traits>(raw_cptr(), size());
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return raw_ptr();
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return raw_cptr();
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return raw_cptr();
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return raw_ptr() + size();
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return raw_cptr() + size();
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return raw_cptr() + size();
        }

        [[nodiscard]] constexpr reverse_iterator rbegin() noexcept
        {
            return reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept
        {
            return rbegin();
        }

        [[nodiscard]] constexpr reverse_iterator rend() noexcept
        {
            return reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept
        {
            return rend();
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return size() == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            if consteval
            {
                return u_.heap.size;
            }
            return is_heap()
                       ? u_.heap.size
                       : (k_sso_cap - static_cast<size_type>(u_.bytes[31u]));
        }

        [[nodiscard]] constexpr size_type length() const noexcept
        {
            return size();
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            size_type amax = alloc_traits::max_size(alloc_);
            size_type dmax =
                static_cast<size_type>(numeric_limits<difference_type>::max()) / sizeof(char_t);
            size_type m = amax < dmax ? amax : dmax;
            if (m <= 1u)
            {
                return 0u;
            }
            return (m - 1u) / 2u;
        }

        constexpr void reserve(size_type new_cap)
        {
            check_len(new_cap);
            size_type cur_cap = capacity();
            if (new_cap <= cur_cap)
            {
                return;
            }
            size_type cur_size = size();
            pointer buf = alloc_traits::allocate(alloc_, new_cap + 1u);
            const_pointer old = raw_cptr();
            if (cur_size != 0u)
            {
                traits::copy(buf, old, cur_size);
            }
            traits::assign(buf[cur_size], char_t());
            deallocate_heap();
            set_heap_rep(buf, cur_size, new_cap);
        }

        [[nodiscard]] constexpr size_type capacity() const noexcept
        {
            if consteval
            {
                return u_.heap.cap;
            }
            return is_heap() ? u_.heap.cap : k_sso_cap;
        }

        constexpr void shrink_to_fit()
        {
            if consteval
            {
                if (u_.heap.data != nullptr && u_.heap.size < u_.heap.cap)
                {
                    size_type n = u_.heap.size;
                    pointer buf = nullptr;
                    if (n > 0u)
                    {
                        buf = alloc_traits::allocate(alloc_, n + 1u);
                        traits::copy(buf, u_.heap.data, n);
                        traits::assign(buf[n], char_t());
                    }
                    deallocate_heap();
                    set_heap_rep(buf, n, n);
                }
                return;
            }
            if (!is_heap())
            {
                return;
            }
            size_type n = u_.heap.size;
            if (n <= k_sso_cap)
            {
                pointer old = u_.heap.data;
                size_type old_cap = u_.heap.cap;
                if (n != 0u)
                {
                    traits::copy(u_.sso.buf, old, n);
                }
                set_sso_size(n);
                if (old != nullptr)
                {
                    alloc_traits::deallocate(alloc_, old, old_cap + 1u);
                }
                return;
            }
            if (n < u_.heap.cap)
            {
                pointer buf = alloc_traits::allocate(alloc_, n + 1u);
                traits::copy(buf, u_.heap.data, n);
                traits::assign(buf[n], char_t());
                deallocate_heap();
                set_heap_rep(buf, n, n);
            }
        }

        constexpr void clear() noexcept
        {
            set_size_and_nul(0u);
        }

        constexpr basic_string& insert(size_type index, size_type count, char_t ch)
        {
            size_type cur = size();
            if (index > cur)
            {
                throw out_of_range("basic_string::insert");
            }
            if (count == 0u)
            {
                return *this;
            }
            check_len(cur + count);
            size_type next = cur + count;
            if (next <= capacity())
            {
                pointer p = raw_ptr();
                if (cur > index)
                {
                    traits::move(p + index + count, p + index, cur - index);
                }
                traits::assign(p + index, count, ch);
                set_size_and_nul(next);
                return *this;
            }
            size_type new_cap = grow_cap(next);
            pointer buf = alloc_traits::allocate(alloc_, new_cap + 1u);
            const_pointer old = raw_cptr();
            if (index != 0u)
            {
                traits::copy(buf, old, index);
            }
            traits::assign(buf + index, count, ch);
            if (cur > index)
            {
                traits::copy(buf + index + count, old + index, cur - index);
            }
            traits::assign(buf[next], char_t());
            deallocate_heap();
            set_heap_rep(buf, next, new_cap);
            return *this;
        }

        constexpr basic_string& insert(size_type index, const char_t* s, size_type count)
        {
            size_type cur = size();
            if (index > cur)
            {
                throw out_of_range("basic_string::insert");
            }
            if (count == 0u)
            {
                return *this;
            }
            if (count > max_size() - cur)
            {
                throw length_error("basic_string::insert");
            }
            size_type next = cur + count;
            if (next <= capacity())
            {
                if (overlaps_self(s, count))
                {
                    size_type src_off = static_cast<size_type>(s - raw_cptr());
                    pointer p = raw_ptr();
                    if (cur > index)
                    {
                        traits::move(p + index + count, p + index, cur - index);
                    }
                    if (src_off + count <= index)
                    {
                        traits::copy(p + index, p + src_off, count);
                    }
                    else if (src_off >= index)
                    {
                        traits::copy(p + index, p + src_off + count, count);
                    }
                    else
                    {
                        size_type left_n = index - src_off;
                        traits::copy(p + index, p + src_off, left_n);
                        traits::copy(p + index + left_n, p + index + count, count - left_n);
                    }
                    set_size_and_nul(next);
                    return *this;
                }
                pointer p = raw_ptr();
                if (cur > index)
                {
                    traits::move(p + index + count, p + index, cur - index);
                }
                traits::copy(p + index, s, count);
                set_size_and_nul(next);
                return *this;
            }
            size_type new_cap = grow_cap(next);
            pointer buf = alloc_traits::allocate(alloc_, new_cap + 1u);
            const_pointer old = raw_cptr();
            if (index != 0u)
            {
                traits::copy(buf, old, index);
            }
            traits::copy(buf + index, s, count);
            if (cur > index)
            {
                traits::copy(buf + index + count, old + index, cur - index);
            }
            traits::assign(buf[next], char_t());
            deallocate_heap();
            set_heap_rep(buf, next, new_cap);
            return *this;
        }

        constexpr basic_string& insert(size_type index, const char_t* s)
        {
            return insert(index, s, traits::length(s));
        }

        constexpr basic_string& insert(size_type index, const basic_string& str)
        {
            return insert(index, str.data(), str.size());
        }

        constexpr basic_string& insert(
            size_type index,
            const basic_string& str,
            size_type s_index,
            size_type count = npos
        )
        {
            if (s_index > str.size())
            {
                throw out_of_range("basic_string::insert");
            }
            size_type take = str.size() - s_index;
            if (count < take)
            {
                take = count;
            }
            return insert(index, str.data() + s_index, take);
        }

        constexpr iterator insert(const_iterator pos, char_t ch)
        {
            size_type off = static_cast<size_type>(pos - cbegin());
            insert(off, 1u, ch);
            return begin() + off;
        }

        constexpr iterator insert(const_iterator pos, size_type count, char_t ch)
        {
            size_type off = static_cast<size_type>(pos - cbegin());
            insert(off, count, ch);
            return begin() + off;
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr iterator insert(const_iterator pos, input_it first, input_it last)
        {
            size_type off = static_cast<size_type>(pos - cbegin());
            if constexpr (contiguous_iterator<input_it>
                          && is_same_v<iter_value_t<input_it>, char_t>)
            {
                insert(off, to_address(first), static_cast<size_type>(last - first));
            }
            else
            {
                basic_string tmp(first, last, alloc_);
                insert(off, tmp.data(), tmp.size());
            }
            return begin() + off;
        }

        constexpr iterator insert(const_iterator pos, initializer_list<char_t> il)
        {
            size_type off = static_cast<size_type>(pos - cbegin());
            insert(off, il.begin(), static_cast<size_type>(il.size()));
            return begin() + off;
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& insert(size_type index, const sv_like& sv_arg)
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return insert(index, sv.data(), sv.size());
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& insert(
            size_type index,
            const sv_like& sv_arg,
            size_type s_index,
            size_type count = npos
        )
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            basic_string_view<char_t, traits> sub = sv.substr(s_index, count);
            return insert(index, sub.data(), sub.size());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, char_t>
        constexpr iterator insert_range(const_iterator pos, r&& rg)
        {
            size_type off = static_cast<size_type>(pos - cbegin());
            basic_string tmp(from_range, std::forward<r>(rg), alloc_);
            insert(off, tmp.data(), tmp.size());
            return begin() + off;
        }

        constexpr basic_string& erase(size_type index = 0u, size_type count = npos)
        {
            size_type cur = size();
            if (index > cur)
            {
                throw out_of_range("basic_string::erase");
            }
            size_type rem = cur - index;
            size_type del = count < rem ? count : rem;
            if (del != 0u)
            {
                pointer p = raw_ptr();
                size_type tail = rem - del;
                if (tail != 0u)
                {
                    traits::move(p + index, p + index + del, tail);
                }
                set_size_and_nul(cur - del);
            }
            return *this;
        }

        constexpr iterator erase(const_iterator pos)
        {
            size_type off = static_cast<size_type>(pos - cbegin());
            erase(off, 1u);
            return begin() + off;
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            size_type off = static_cast<size_type>(first - cbegin());
            size_type cnt = static_cast<size_type>(last - first);
            erase(off, cnt);
            return begin() + off;
        }

        constexpr void push_back(char_t ch)
        {
            size_type cur = size();
            if (cur == capacity())
            {
                reserve(grow_cap(cur + 1u));
            }
            pointer p = raw_ptr();
            traits::assign(p[cur], ch);
            set_size_and_nul(cur + 1u);
        }

        constexpr void pop_back() noexcept
        {
            size_type cur = size();
            if (cur != 0u)
            {
                set_size_and_nul(cur - 1u);
            }
        }

        constexpr basic_string& append(size_type count, char_t ch)
        {
            if (count == 0u)
            {
                return *this;
            }
            size_type cur = size();
            if (count > max_size() - cur)
            {
                throw length_error("basic_string::append");
            }
            size_type next = cur + count;
            if (next > capacity())
            {
                reserve(grow_cap(next));
            }
            pointer p = raw_ptr();
            traits::assign(p + cur, count, ch);
            set_size_and_nul(next);
            return *this;
        }

        constexpr basic_string& append(const char_t* s, size_type count)
        {
            if (count == 0u)
            {
                return *this;
            }
            size_type cur = size();
            if (count > max_size() - cur)
            {
                throw length_error("basic_string::append");
            }
            size_type next = cur + count;
            if (next <= capacity())
            {
                pointer p = raw_ptr();
                traits::copy(p + cur, s, count);
                set_size_and_nul(next);
                return *this;
            }
            size_type new_cap = grow_cap(next);
            pointer buf = alloc_traits::allocate(alloc_, new_cap + 1u);
            const_pointer old = raw_cptr();
            if (cur != 0u)
            {
                traits::copy(buf, old, cur);
            }
            traits::copy(buf + cur, s, count);
            traits::assign(buf[next], char_t());
            deallocate_heap();
            set_heap_rep(buf, next, new_cap);
            return *this;
        }

        constexpr basic_string& append(const char_t* s)
        {
            return append(s, traits::length(s));
        }

        constexpr basic_string& append(const basic_string& str)
        {
            return append(str.data(), str.size());
        }

        constexpr basic_string& append(
            const basic_string& str,
            size_type pos,
            size_type count = npos
        )
        {
            if (pos > str.size())
            {
                throw out_of_range("basic_string::append");
            }
            size_type take = str.size() - pos;
            if (count < take)
            {
                take = count;
            }
            return append(str.data() + pos, take);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr basic_string& append(input_it first, input_it last)
        {
            if constexpr (contiguous_iterator<input_it>
                          && is_same_v<iter_value_t<input_it>, char_t>)
            {
                return append(to_address(first), static_cast<size_type>(last - first));
            }
            else
            {
                basic_string tmp(first, last, alloc_);
                return append(tmp.data(), tmp.size());
            }
        }

        constexpr basic_string& append(initializer_list<char_t> il)
        {
            return append(il.begin(), static_cast<size_type>(il.size()));
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& append(const sv_like& sv_arg)
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return append(sv.data(), sv.size());
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& append(
            const sv_like& sv_arg,
            size_type pos,
            size_type count = npos
        )
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            basic_string_view<char_t, traits> sub = sv.substr(pos, count);
            return append(sub.data(), sub.size());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, char_t>
        constexpr basic_string& append_range(r&& rg)
        {
            if constexpr (ranges::contiguous_range<r> && ranges::sized_range<r>
                          && is_same_v<ranges::range_value_t<r>, char_t>)
            {
                return append(ranges::data(rg), static_cast<size_type>(ranges::size(rg)));
            }
            else
            {
                basic_string tmp(from_range, std::forward<r>(rg), alloc_);
                return append(tmp.data(), tmp.size());
            }
        }

        constexpr basic_string& operator+=(const basic_string& str)
        {
            return append(str);
        }

        constexpr basic_string& operator+=(char_t ch)
        {
            push_back(ch);
            return *this;
        }

        constexpr basic_string& operator+=(const char_t* s)
        {
            return append(s);
        }

        constexpr basic_string& operator+=(initializer_list<char_t> il)
        {
            return append(il);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& operator+=(const sv_like& sv_arg)
        {
            return append(sv_arg);
        }

        constexpr basic_string& replace(
            size_type pos,
            size_type count,
            const char_t* s,
            size_type count2
        )
        {
            size_type cur = size();
            if (pos > cur)
            {
                throw out_of_range("basic_string::replace");
            }
            size_type rlen = cur - pos;
            if (count < rlen)
            {
                rlen = count;
            }
            size_type rem_tail = cur - pos - rlen;
            if (count2 > max_size() - (cur - rlen))
            {
                throw length_error("basic_string::replace");
            }
            size_type next = cur - rlen + count2;
            if (next <= capacity())
            {
                if (overlaps_self(s, count2))
                {
                    if (count2 <= 64u)
                    {
                        char_t tmp[64u];
                        traits::copy(tmp, s, count2);
                        pointer p = raw_ptr();
                        if (rem_tail != 0u && count2 != rlen)
                        {
                            traits::move(p + pos + count2, p + pos + rlen, rem_tail);
                        }
                        if (count2 != 0u)
                        {
                            traits::copy(p + pos, tmp, count2);
                        }
                        set_size_and_nul(next);
                        return *this;
                    }
                    pointer tmp = alloc_traits::allocate(alloc_, count2);
                    traits::copy(tmp, s, count2);
                    pointer p = raw_ptr();
                    if (rem_tail != 0u && count2 != rlen)
                    {
                        traits::move(p + pos + count2, p + pos + rlen, rem_tail);
                    }
                    if (count2 != 0u)
                    {
                        traits::copy(p + pos, tmp, count2);
                    }
                    alloc_traits::deallocate(alloc_, tmp, count2);
                    set_size_and_nul(next);
                    return *this;
                }
                pointer p = raw_ptr();
                if (rem_tail != 0u && count2 != rlen)
                {
                    traits::move(p + pos + count2, p + pos + rlen, rem_tail);
                }
                if (count2 != 0u)
                {
                    traits::copy(p + pos, s, count2);
                }
                set_size_and_nul(next);
                return *this;
            }
            size_type new_cap = grow_cap(next);
            pointer buf = alloc_traits::allocate(alloc_, new_cap + 1u);
            const_pointer old = raw_cptr();
            if (pos != 0u)
            {
                traits::copy(buf, old, pos);
            }
            if (count2 != 0u)
            {
                traits::copy(buf + pos, s, count2);
            }
            if (rem_tail != 0u)
            {
                traits::copy(buf + pos + count2, old + pos + rlen, rem_tail);
            }
            traits::assign(buf[next], char_t());
            deallocate_heap();
            set_heap_rep(buf, next, new_cap);
            return *this;
        }

        constexpr basic_string& replace(
            size_type pos,
            size_type count,
            size_type count2,
            char_t ch
        )
        {
            size_type cur = size();
            if (pos > cur)
            {
                throw out_of_range("basic_string::replace");
            }
            size_type rlen = cur - pos;
            if (count < rlen)
            {
                rlen = count;
            }
            size_type rem_tail = cur - pos - rlen;
            if (count2 > max_size() - (cur - rlen))
            {
                throw length_error("basic_string::replace");
            }
            size_type next = cur - rlen + count2;
            if (next <= capacity())
            {
                pointer p = raw_ptr();
                if (rem_tail != 0u && count2 != rlen)
                {
                    traits::move(p + pos + count2, p + pos + rlen, rem_tail);
                }
                if (count2 != 0u)
                {
                    traits::assign(p + pos, count2, ch);
                }
                set_size_and_nul(next);
                return *this;
            }
            size_type new_cap = grow_cap(next);
            pointer buf = alloc_traits::allocate(alloc_, new_cap + 1u);
            const_pointer old = raw_cptr();
            if (pos != 0u)
            {
                traits::copy(buf, old, pos);
            }
            if (count2 != 0u)
            {
                traits::assign(buf + pos, count2, ch);
            }
            if (rem_tail != 0u)
            {
                traits::copy(buf + pos + count2, old + pos + rlen, rem_tail);
            }
            traits::assign(buf[next], char_t());
            deallocate_heap();
            set_heap_rep(buf, next, new_cap);
            return *this;
        }

        constexpr basic_string& replace(
            size_type pos,
            size_type count,
            const basic_string& str
        )
        {
            return replace(pos, count, str.data(), str.size());
        }

        constexpr basic_string& replace(
            size_type pos,
            size_type count,
            const basic_string& str,
            size_type pos2,
            size_type count2 = npos
        )
        {
            if (pos2 > str.size())
            {
                throw out_of_range("basic_string::replace");
            }
            size_type take = str.size() - pos2;
            if (count2 < take)
            {
                take = count2;
            }
            return replace(pos, count, str.data() + pos2, take);
        }

        constexpr basic_string& replace(size_type pos, size_type count, const char_t* s)
        {
            return replace(pos, count, s, traits::length(s));
        }

        constexpr basic_string& replace(
            const_iterator first,
            const_iterator last,
            const basic_string& str
        )
        {
            return replace(
                static_cast<size_type>(first - cbegin()),
                static_cast<size_type>(last - first),
                str.data(),
                str.size()
            );
        }

        constexpr basic_string& replace(
            const_iterator first,
            const_iterator last,
            const char_t* s,
            size_type count2
        )
        {
            return replace(
                static_cast<size_type>(first - cbegin()),
                static_cast<size_type>(last - first),
                s,
                count2
            );
        }

        constexpr basic_string& replace(
            const_iterator first,
            const_iterator last,
            const char_t* s
        )
        {
            return replace(
                static_cast<size_type>(first - cbegin()),
                static_cast<size_type>(last - first),
                s,
                traits::length(s)
            );
        }

        constexpr basic_string& replace(
            const_iterator first,
            const_iterator last,
            size_type count2,
            char_t ch
        )
        {
            return replace(
                static_cast<size_type>(first - cbegin()),
                static_cast<size_type>(last - first),
                count2,
                ch
            );
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr basic_string& replace(
            const_iterator first,
            const_iterator last,
            input_it first2,
            input_it last2
        )
        {
            size_type pos = static_cast<size_type>(first - cbegin());
            size_type cnt = static_cast<size_type>(last - first);
            if constexpr (contiguous_iterator<input_it>
                          && is_same_v<iter_value_t<input_it>, char_t>)
            {
                return replace(pos, cnt, to_address(first2), static_cast<size_type>(last2 - first2));
            }
            basic_string tmp(first2, last2, alloc_);
            return replace(pos, cnt, tmp.data(), tmp.size());
        }

        constexpr basic_string& replace(
            const_iterator first,
            const_iterator last,
            initializer_list<char_t> il
        )
        {
            return replace(
                static_cast<size_type>(first - cbegin()),
                static_cast<size_type>(last - first),
                il.begin(),
                static_cast<size_type>(il.size())
            );
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& replace(
            size_type pos,
            size_type count,
            const sv_like& sv_arg
        )
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return replace(pos, count, sv.data(), sv.size());
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        constexpr basic_string& replace(
            const_iterator first,
            const_iterator last,
            const sv_like& sv_arg
        )
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return replace(
                static_cast<size_type>(first - cbegin()),
                static_cast<size_type>(last - first),
                sv.data(),
                sv.size()
            );
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, char_t>
        constexpr basic_string& replace_with_range(
            const_iterator first,
            const_iterator last,
            r&& rg
        )
        {
            basic_string tmp(from_range, std::forward<r>(rg), alloc_);
            return replace(
                static_cast<size_type>(first - cbegin()),
                static_cast<size_type>(last - first),
                tmp.data(),
                tmp.size()
            );
        }

        constexpr size_type copy(char_t* dest, size_type count, size_type pos = 0u) const
        {
            return basic_string_view<char_t, traits>(*this).copy(dest, count, pos);
        }

        constexpr void resize(size_type count, char_t ch = char_t())
        {
            size_type cur = size();
            if (count < cur)
            {
                set_size_and_nul(count);
            }
            else if (count > cur)
            {
                append(count - cur, ch);
            }
        }

        template <class op>
        constexpr void resize_and_overwrite(size_type count, op&& fn)
        {
            check_len(count);
            if (count > capacity())
            {
                reserve(count);
            }
            pointer p = raw_ptr();
            size_type new_len = static_cast<size_type>(std::forward<op>(fn)(p, count));
            set_size_and_nul(new_len);
        }

        constexpr void swap(basic_string& other) noexcept(
            alloc_traits::propagate_on_container_swap::value
            || alloc_traits::is_always_equal::value
        )
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (alloc_traits::propagate_on_container_swap::value)
            {
                std::swap(alloc_, other.alloc_);
            }
            if consteval
            {
                heap_rep tmp = u_.heap;
                u_.heap = other.u_.heap;
                other.u_.heap = tmp;
            }
            else
            {
                for (size_type i = 0u; i < 32u; ++i)
                {
                    unsigned char t = u_.bytes[i];
                    u_.bytes[i] = other.u_.bytes[i];
                    other.u_.bytes[i] = t;
                }
            }
        }

        [[nodiscard]] constexpr basic_string substr(
            size_type pos = 0u,
            size_type count = npos
        ) const&
        {
            return basic_string(*this, pos, count, alloc_);
        }

        [[nodiscard]] constexpr basic_string substr(
            size_type pos = 0u,
            size_type count = npos
        ) &&
        {
            return basic_string(std::move(*this), pos, count, alloc_);
        }

        [[nodiscard]] constexpr basic_string_view<char_t, traits> subview(
            size_type pos = 0u,
            size_type count = npos
        ) const
        {
            return basic_string_view<char_t, traits>(*this).substr(pos, count);
        }

        [[nodiscard]] constexpr size_type find(
            const basic_string& str,
            size_type pos = 0u
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find(str, pos);
        }

        [[nodiscard]] constexpr size_type find(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find(s, pos, count);
        }

        [[nodiscard]] constexpr size_type find(
            const char_t* s,
            size_type pos = 0u
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find(s, pos);
        }

        [[nodiscard]] constexpr size_type find(char_t ch, size_type pos = 0u) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find(ch, pos);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        [[nodiscard]] constexpr size_type find(
            const sv_like& sv_arg,
            size_type pos = 0u
        ) const noexcept
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return basic_string_view<char_t, traits>(*this).find(sv, pos);
        }

        [[nodiscard]] constexpr size_type rfind(
            const basic_string& str,
            size_type pos = npos
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).rfind(str, pos);
        }

        [[nodiscard]] constexpr size_type rfind(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).rfind(s, pos, count);
        }

        [[nodiscard]] constexpr size_type rfind(
            const char_t* s,
            size_type pos = npos
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).rfind(s, pos);
        }

        [[nodiscard]] constexpr size_type rfind(char_t ch, size_type pos = npos) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).rfind(ch, pos);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        [[nodiscard]] constexpr size_type rfind(
            const sv_like& sv_arg,
            size_type pos = npos
        ) const noexcept
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return basic_string_view<char_t, traits>(*this).rfind(sv, pos);
        }

        [[nodiscard]] constexpr size_type find_first_of(
            const basic_string& str,
            size_type pos = 0u
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_first_of(str, pos);
        }

        [[nodiscard]] constexpr size_type find_first_of(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_first_of(s, pos, count);
        }

        [[nodiscard]] constexpr size_type find_first_of(
            const char_t* s,
            size_type pos = 0u
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_first_of(s, pos);
        }

        [[nodiscard]] constexpr size_type find_first_of(
            char_t ch,
            size_type pos = 0u
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_first_of(ch, pos);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        [[nodiscard]] constexpr size_type find_first_of(
            const sv_like& sv_arg,
            size_type pos = 0u
        ) const noexcept
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return basic_string_view<char_t, traits>(*this).find_first_of(sv, pos);
        }

        [[nodiscard]] constexpr size_type find_first_not_of(
            const basic_string& str,
            size_type pos = 0u
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_first_not_of(str, pos);
        }

        [[nodiscard]] constexpr size_type find_first_not_of(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_first_not_of(s, pos, count);
        }

        [[nodiscard]] constexpr size_type find_first_not_of(
            const char_t* s,
            size_type pos = 0u
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_first_not_of(s, pos);
        }

        [[nodiscard]] constexpr size_type find_first_not_of(
            char_t ch,
            size_type pos = 0u
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_first_not_of(ch, pos);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        [[nodiscard]] constexpr size_type find_first_not_of(
            const sv_like& sv_arg,
            size_type pos = 0u
        ) const noexcept
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return basic_string_view<char_t, traits>(*this).find_first_not_of(sv, pos);
        }

        [[nodiscard]] constexpr size_type find_last_of(
            const basic_string& str,
            size_type pos = npos
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_last_of(str, pos);
        }

        [[nodiscard]] constexpr size_type find_last_of(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_last_of(s, pos, count);
        }

        [[nodiscard]] constexpr size_type find_last_of(
            const char_t* s,
            size_type pos = npos
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_last_of(s, pos);
        }

        [[nodiscard]] constexpr size_type find_last_of(
            char_t ch,
            size_type pos = npos
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_last_of(ch, pos);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        [[nodiscard]] constexpr size_type find_last_of(
            const sv_like& sv_arg,
            size_type pos = npos
        ) const noexcept
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return basic_string_view<char_t, traits>(*this).find_last_of(sv, pos);
        }

        [[nodiscard]] constexpr size_type find_last_not_of(
            const basic_string& str,
            size_type pos = npos
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_last_not_of(str, pos);
        }

        [[nodiscard]] constexpr size_type find_last_not_of(
            const char_t* s,
            size_type pos,
            size_type count
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_last_not_of(s, pos, count);
        }

        [[nodiscard]] constexpr size_type find_last_not_of(
            const char_t* s,
            size_type pos = npos
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_last_not_of(s, pos);
        }

        [[nodiscard]] constexpr size_type find_last_not_of(
            char_t ch,
            size_type pos = npos
        ) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).find_last_not_of(ch, pos);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        [[nodiscard]] constexpr size_type find_last_not_of(
            const sv_like& sv_arg,
            size_type pos = npos
        ) const noexcept
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return basic_string_view<char_t, traits>(*this).find_last_not_of(sv, pos);
        }

        [[nodiscard]] constexpr int compare(const basic_string& str) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).compare(str);
        }

        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            const basic_string& str
        ) const
        {
            return basic_string_view<char_t, traits>(*this).compare(pos1, count1, str);
        }

        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            const basic_string& str,
            size_type pos2,
            size_type count2 = npos
        ) const
        {
            return basic_string_view<char_t, traits>(*this).compare(pos1, count1, str, pos2, count2);
        }

        [[nodiscard]] constexpr int compare(const char_t* s) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).compare(s);
        }

        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            const char_t* s
        ) const
        {
            return basic_string_view<char_t, traits>(*this).compare(pos1, count1, s);
        }

        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            const char_t* s,
            size_type count2
        ) const
        {
            return basic_string_view<char_t, traits>(*this).compare(pos1, count1, s, count2);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        [[nodiscard]] constexpr int compare(const sv_like& sv_arg) const noexcept
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return basic_string_view<char_t, traits>(*this).compare(sv);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            const sv_like& sv_arg
        ) const
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return basic_string_view<char_t, traits>(*this).compare(pos1, count1, sv);
        }

        template <class sv_like>
            requires is_convertible_v<const sv_like&, basic_string_view<char_t, traits>>
                     && (!is_convertible_v<const sv_like&, const char_t*>)
        [[nodiscard]] constexpr int compare(
            size_type pos1,
            size_type count1,
            const sv_like& sv_arg,
            size_type pos2,
            size_type count2 = npos
        ) const
        {
            basic_string_view<char_t, traits> sv = sv_arg;
            return basic_string_view<char_t, traits>(*this).compare(pos1, count1, sv, pos2, count2);
        }

        [[nodiscard]] constexpr bool starts_with(basic_string_view<char_t, traits> sv) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).starts_with(sv);
        }

        [[nodiscard]] constexpr bool starts_with(char_t c) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).starts_with(c);
        }

        [[nodiscard]] constexpr bool starts_with(const char_t* s) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).starts_with(s);
        }

        [[nodiscard]] constexpr bool ends_with(basic_string_view<char_t, traits> sv) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).ends_with(sv);
        }

        [[nodiscard]] constexpr bool ends_with(char_t c) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).ends_with(c);
        }

        [[nodiscard]] constexpr bool ends_with(const char_t* s) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).ends_with(s);
        }

        [[nodiscard]] constexpr bool contains(basic_string_view<char_t, traits> sv) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).contains(sv);
        }

        [[nodiscard]] constexpr bool contains(char_t c) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).contains(c);
        }

        [[nodiscard]] constexpr bool contains(const char_t* s) const noexcept
        {
            return basic_string_view<char_t, traits>(*this).contains(s);
        }
    };

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        const basic_string<char_t, traits, alloc>& lhs,
        const basic_string<char_t, traits, alloc>& rhs
    )
    {
        basic_string<char_t, traits, alloc> r(
            allocator_traits<alloc>::select_on_container_copy_construction(lhs.get_allocator())
        );
        r.reserve(lhs.size() + rhs.size());
        r.append(lhs);
        r.append(rhs);
        return r;
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        const basic_string<char_t, traits, alloc>& lhs,
        const char_t* rhs
    )
    {
        basic_string<char_t, traits, alloc> r(
            allocator_traits<alloc>::select_on_container_copy_construction(lhs.get_allocator())
        );
        size_t rn = traits::length(rhs);
        r.reserve(lhs.size() + rn);
        r.append(lhs);
        r.append(rhs, rn);
        return r;
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        const basic_string<char_t, traits, alloc>& lhs,
        char_t rhs
    )
    {
        basic_string<char_t, traits, alloc> r(
            allocator_traits<alloc>::select_on_container_copy_construction(lhs.get_allocator())
        );
        r.reserve(lhs.size() + 1u);
        r.append(lhs);
        r.push_back(rhs);
        return r;
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        const char_t* lhs,
        const basic_string<char_t, traits, alloc>& rhs
    )
    {
        basic_string<char_t, traits, alloc> r(
            allocator_traits<alloc>::select_on_container_copy_construction(rhs.get_allocator())
        );
        size_t ln = traits::length(lhs);
        r.reserve(ln + rhs.size());
        r.append(lhs, ln);
        r.append(rhs);
        return r;
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        char_t lhs,
        const basic_string<char_t, traits, alloc>& rhs
    )
    {
        basic_string<char_t, traits, alloc> r(
            allocator_traits<alloc>::select_on_container_copy_construction(rhs.get_allocator())
        );
        r.reserve(1u + rhs.size());
        r.push_back(lhs);
        r.append(rhs);
        return r;
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        basic_string<char_t, traits, alloc>&& lhs,
        const basic_string<char_t, traits, alloc>& rhs
    )
    {
        lhs.append(rhs);
        return std::move(lhs);
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        const basic_string<char_t, traits, alloc>& lhs,
        basic_string<char_t, traits, alloc>&& rhs
    )
    {
        rhs.insert(static_cast<size_t>(0), lhs);
        return std::move(rhs);
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        basic_string<char_t, traits, alloc>&& lhs,
        basic_string<char_t, traits, alloc>&& rhs
    )
    {
        lhs.append(rhs);
        return std::move(lhs);
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        basic_string<char_t, traits, alloc>&& lhs,
        const char_t* rhs
    )
    {
        lhs.append(rhs);
        return std::move(lhs);
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        basic_string<char_t, traits, alloc>&& lhs,
        char_t rhs
    )
    {
        lhs.push_back(rhs);
        return std::move(lhs);
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        const char_t* lhs,
        basic_string<char_t, traits, alloc>&& rhs
    )
    {
        rhs.insert(static_cast<size_t>(0), lhs);
        return std::move(rhs);
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        char_t lhs,
        basic_string<char_t, traits, alloc>&& rhs
    )
    {
        rhs.insert(static_cast<size_t>(0), static_cast<size_t>(1), lhs);
        return std::move(rhs);
    }

    // C++26 P2591R5: concatenation of string and string_view.
    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        const basic_string<char_t, traits, alloc>& lhs,
        type_identity_t<basic_string_view<char_t, traits>> rhs
    )
    {
        basic_string<char_t, traits, alloc> r(
            allocator_traits<alloc>::select_on_container_copy_construction(lhs.get_allocator())
        );
        r.reserve(lhs.size() + rhs.size());
        r.append(lhs);
        r.append(rhs.data(), rhs.size());
        return r;
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        basic_string<char_t, traits, alloc>&& lhs,
        type_identity_t<basic_string_view<char_t, traits>> rhs
    )
    {
        lhs.append(rhs.data(), rhs.size());
        return std::move(lhs);
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        type_identity_t<basic_string_view<char_t, traits>> lhs,
        const basic_string<char_t, traits, alloc>& rhs
    )
    {
        basic_string<char_t, traits, alloc> r(
            allocator_traits<alloc>::select_on_container_copy_construction(rhs.get_allocator())
        );
        r.reserve(lhs.size() + rhs.size());
        r.append(lhs.data(), lhs.size());
        r.append(rhs);
        return r;
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr basic_string<char_t, traits, alloc> operator+(
        type_identity_t<basic_string_view<char_t, traits>> lhs,
        basic_string<char_t, traits, alloc>&& rhs
    )
    {
        rhs.insert(static_cast<size_t>(0), lhs.data(), lhs.size());
        return std::move(rhs);
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const basic_string<char_t, traits, alloc>& lhs,
        const basic_string<char_t, traits, alloc>& rhs
    ) noexcept
    {
        return lhs.size() == rhs.size() && lhs.compare(rhs) == 0;
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const basic_string<char_t, traits, alloc>& lhs,
        const char_t* rhs
    ) noexcept
    {
        return lhs.compare(rhs) == 0;
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr auto operator<=>(
        const basic_string<char_t, traits, alloc>& lhs,
        const basic_string<char_t, traits, alloc>& rhs
    ) noexcept -> typename luna::str_detail::traits_cmp_cat<traits>::type
    {
        return luna::str_detail::make_order<traits>(lhs.compare(rhs));
    }

    template <class char_t, class traits, class alloc>
    [[nodiscard]] constexpr auto operator<=>(
        const basic_string<char_t, traits, alloc>& lhs,
        const char_t* rhs
    ) noexcept -> typename luna::str_detail::traits_cmp_cat<traits>::type
    {
        return luna::str_detail::make_order<traits>(lhs.compare(rhs));
    }

    template <class char_t, class traits, class alloc>
    constexpr void swap(
        basic_string<char_t, traits, alloc>& lhs,
        basic_string<char_t, traits, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class char_t, class traits, class alloc, class u>
    constexpr typename basic_string<char_t, traits, alloc>::size_type erase(
        basic_string<char_t, traits, alloc>& c,
        const u& value
    )
    {
        auto it = remove(c.begin(), c.end(), value);
        auto r = static_cast<typename basic_string<char_t, traits, alloc>::size_type>(c.end() - it);
        c.erase(it, c.end());
        return r;
    }

    template <class char_t, class traits, class alloc, class pred>
    constexpr typename basic_string<char_t, traits, alloc>::size_type erase_if(
        basic_string<char_t, traits, alloc>& c,
        pred p
    )
    {
        auto it = remove_if(c.begin(), c.end(), p);
        auto r = static_cast<typename basic_string<char_t, traits, alloc>::size_type>(c.end() - it);
        c.erase(it, c.end());
        return r;
    }

    using string = basic_string<char>;
    using u8string = basic_string<char8_t>;
    using u16string = basic_string<char16_t>;
    using u32string = basic_string<char32_t>;
    using wstring = basic_string<wchar_t>;

    static_assert(sizeof(string) == 32u);
    static_assert(alignof(string) == 8u);

    namespace pmr
    {
        template <class char_t, class traits = char_traits<char_t>>
        using basic_string = std::basic_string<char_t, traits, polymorphic_allocator<char_t>>;

        using string = basic_string<char>;
        using u8string = basic_string<char8_t>;
        using u16string = basic_string<char16_t>;
        using u32string = basic_string<char32_t>;
        using wstring = basic_string<wchar_t>;
    }

    template <class char_t, class traits>
    struct hash<basic_string_view<char_t, traits>>
    {
        [[nodiscard]] constexpr size_t operator()(
            basic_string_view<char_t, traits> sv
        ) const noexcept
        {
            return luna::str_detail::fnv1a_hash(sv.data(), sv.size());
        }
    };

    template <class char_t, class traits, class alloc>
    struct hash<basic_string<char_t, traits, alloc>>
    {
        [[nodiscard]] constexpr size_t operator()(
            const basic_string<char_t, traits, alloc>& s
        ) const noexcept
        {
            return luna::str_detail::fnv1a_hash(s.data(), s.size());
        }
    };

    [[nodiscard]] constexpr string to_string(unsigned long long value)
    {
        if (value == 0ull)
        {
            return string("0");
        }
        unsigned long long mag = value;
        char buf[32u];
        size_t pos = 32u;
        while (mag > 0ull)
        {
            --pos;
            buf[pos] = static_cast<char>('0' + static_cast<int>(mag % 10ull));
            mag /= 10ull;
        }
        return string(buf + pos, 32u - pos);
    }

    [[nodiscard]] constexpr string to_string(long long value)
    {
        if (value >= 0)
        {
            return to_string(static_cast<unsigned long long>(value));
        }
        unsigned long long mag = static_cast<unsigned long long>(-(value + 1)) + 1ull;
        string s = to_string(mag);
        s.insert(static_cast<size_t>(0), static_cast<size_t>(1), '-');
        return s;
    }

    [[nodiscard]] constexpr string to_string(int value)
    {
        return to_string(static_cast<long long>(value));
    }

    [[nodiscard]] constexpr string to_string(unsigned value)
    {
        return to_string(static_cast<unsigned long long>(value));
    }

    [[nodiscard]] constexpr string to_string(long value)
    {
        return to_string(static_cast<long long>(value));
    }

    [[nodiscard]] constexpr string to_string(unsigned long value)
    {
        return to_string(static_cast<unsigned long long>(value));
    }

    [[nodiscard]] inline int stoi(const string& str, size_t* pos = nullptr, int base = 10)
    {
        const char* p = str.c_str();
        size_t i = 0u;
        size_t n = str.size();
        while (i < n && (p[i] == ' ' || p[i] == '\t' || p[i] == '\n' || p[i] == '\r'))
        {
            ++i;
        }
        bool neg = false;
        if (i < n && (p[i] == '-' || p[i] == '+'))
        {
            neg = (p[i] == '-');
            ++i;
        }
        if (base == 0)
        {
            if (i + 1u < n && p[i] == '0' && (p[i + 1u] == 'x' || p[i + 1u] == 'X'))
            {
                base = 16;
                i += 2u;
            }
            else if (i < n && p[i] == '0')
            {
                base = 8;
            }
            else
            {
                base = 10;
            }
        }
        else if (base == 16 && i + 1u < n && p[i] == '0' && (p[i + 1u] == 'x' || p[i + 1u] == 'X'))
        {
            i += 2u;
        }
        long long acc = 0;
        size_t digits = 0u;
        while (i < n)
        {
            int d = -1;
            char c = p[i];
            if (c >= '0' && c <= '9')
            {
                d = c - '0';
            }
            else if (c >= 'a' && c <= 'z')
            {
                d = 10 + (c - 'a');
            }
            else if (c >= 'A' && c <= 'Z')
            {
                d = 10 + (c - 'A');
            }
            if (d < 0 || d >= base)
            {
                break;
            }
            acc = acc * base + d;
            ++digits;
            ++i;
        }
        if (digits == 0u)
        {
            throw invalid_argument("stoi");
        }
        if (pos)
        {
            *pos = i;
        }
        long long res = neg ? -acc : acc;
        if (res < numeric_limits<int>::min() || res > numeric_limits<int>::max())
        {
            throw out_of_range("stoi");
        }
        return static_cast<int>(res);
    }

    [[nodiscard]] inline long long stoll(const string& str, size_t* pos = nullptr, int base = 10)
    {
        const char* p = str.c_str();
        size_t i = 0u;
        size_t n = str.size();
        while (i < n && (p[i] == ' ' || p[i] == '\t' || p[i] == '\n' || p[i] == '\r'))
        {
            ++i;
        }
        bool neg = false;
        if (i < n && (p[i] == '-' || p[i] == '+'))
        {
            neg = (p[i] == '-');
            ++i;
        }
        if (base == 0)
        {
            if (i + 1u < n && p[i] == '0' && (p[i + 1u] == 'x' || p[i + 1u] == 'X'))
            {
                base = 16;
                i += 2u;
            }
            else if (i < n && p[i] == '0')
            {
                base = 8;
            }
            else
            {
                base = 10;
            }
        }
        else if (base == 16 && i + 1u < n && p[i] == '0' && (p[i + 1u] == 'x' || p[i + 1u] == 'X'))
        {
            i += 2u;
        }
        unsigned long long acc = 0ull;
        size_t digits = 0u;
        while (i < n)
        {
            int d = -1;
            char c = p[i];
            if (c >= '0' && c <= '9')
            {
                d = c - '0';
            }
            else if (c >= 'a' && c <= 'z')
            {
                d = 10 + (c - 'a');
            }
            else if (c >= 'A' && c <= 'Z')
            {
                d = 10 + (c - 'A');
            }
            if (d < 0 || d >= base)
            {
                break;
            }
            acc = acc * static_cast<unsigned long long>(base) + static_cast<unsigned long long>(d);
            ++digits;
            ++i;
        }
        if (digits == 0u)
        {
            throw invalid_argument("stoll");
        }
        if (pos)
        {
            *pos = i;
        }
        return neg ? -static_cast<long long>(acc) : static_cast<long long>(acc);
    }

    inline namespace literals
    {
        inline namespace string_view_literals
        {
            [[nodiscard]] constexpr string_view operator""sv(const char* str, size_t len) noexcept
            {
                return string_view(str, len);
            }

            [[nodiscard]] constexpr u8string_view operator""sv(
                const char8_t* str,
                size_t len
            ) noexcept
            {
                return u8string_view(str, len);
            }

            [[nodiscard]] constexpr u16string_view operator""sv(
                const char16_t* str,
                size_t len
            ) noexcept
            {
                return u16string_view(str, len);
            }

            [[nodiscard]] constexpr u32string_view operator""sv(
                const char32_t* str,
                size_t len
            ) noexcept
            {
                return u32string_view(str, len);
            }

            [[nodiscard]] constexpr wstring_view operator""sv(
                const wchar_t* str,
                size_t len
            ) noexcept
            {
                return wstring_view(str, len);
            }
        }

        inline namespace string_literals
        {
            [[nodiscard]] constexpr string operator""s(const char* str, size_t len)
            {
                return string(str, len);
            }

            [[nodiscard]] constexpr u8string operator""s(const char8_t* str, size_t len)
            {
                return u8string(str, len);
            }

            [[nodiscard]] constexpr u16string operator""s(const char16_t* str, size_t len)
            {
                return u16string(str, len);
            }

            [[nodiscard]] constexpr u32string operator""s(const char32_t* str, size_t len)
            {
                return u32string(str, len);
            }

            [[nodiscard]] constexpr wstring operator""s(const wchar_t* str, size_t len)
            {
                return wstring(str, len);
            }
        }
    }
}
