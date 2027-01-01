/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.config;
import pal.memory;
import std.types;
import std.traits;
import std.utility;
import std.limits;
import std.functional;

export namespace luna::vectorize
{
    enum class backend : luna::pal::u8
    {
        scalar = 0u,
        avx2 = 1u,
        avx512 = 2u
    };

    struct options
    {
        backend max_backend = backend::avx512;
        luna::pal::usize min_bytes = 64u;
    };

    inline constexpr backend build_backend =
        !luna::pal::config::has_inline_asm ? backend::scalar :
        (luna::pal::config::has_avx512f && luna::pal::config::has_avx512bw)
        ? backend::avx512
        : (luna::pal::config::has_avx2 ? backend::avx2 : backend::scalar);

    inline constexpr bool build_vnni = luna::pal::config::has_avx512vnni;

    static_assert(
        build_backend == backend::scalar
            || (luna::pal::config::has_avx2 && luna::pal::config::has_fma),
        "AVX2 + FMA is the minimum build target"
    );

    template <typename t>
    concept equality_scalar =
        std::is_integral_v<t>
        && !std::is_same_v<std::remove_cv_t<t>, bool>
        && !std::is_volatile_v<t>
        && (sizeof(t) == 1u || sizeof(t) == 2u || sizeof(t) == 4u || sizeof(t) == 8u);

    template <typename t>
    struct equal_to
    {
        t value;

        template <typename candidate_t>
        [[nodiscard]] constexpr auto operator()(
            candidate_t const& candidate
        ) const noexcept(noexcept(candidate == value)) -> bool
        {
            return candidate == value;
        }
    };

    template <typename pred_t>
    inline constexpr bool is_equal_to = false;

    template <typename t>
    inline constexpr bool is_equal_to<equal_to<t>> = true;
}

namespace luna::vectorize::detail
{
    [[nodiscard]] constexpr auto pattern_bits(
        equality_scalar auto value
    ) noexcept -> luna::pal::u64
    {
        if constexpr (sizeof(value) == 1u)
        {
            return (static_cast<luna::pal::u64>(value) & 0xffull)
                * 0x0101010101010101ull;
        }
        else if constexpr (sizeof(value) == 2u)
        {
            return (static_cast<luna::pal::u64>(value) & 0xffffull)
                * 0x0001000100010001ull;
        }
        else if constexpr (sizeof(value) == 4u)
        {
            return (static_cast<luna::pal::u64>(value) & 0xffffffffull)
                * 0x0000000100000001ull;
        }
        else
        {
            return static_cast<luna::pal::u64>(value);
        }
    }

    template <luna::pal::usize elem_bytes>
    [[nodiscard]] inline auto mask32(
        void const* data,
        luna::pal::u64 pattern
    ) noexcept -> luna::pal::u64
    {
        luna::pal::u32 mask = 0u;
        if constexpr (elem_bytes == 1u)
        {
            __asm__ volatile(
                "vmovq %[pattern], %%xmm1\n"
                "vpbroadcastq %%xmm1, %%ymm1\n"
                "vmovdqu (%[data]), %%ymm0\n"
                "vpcmpeqb %%ymm1, %%ymm0, %%ymm0\n"
                "vpmovmskb %%ymm0, %[mask]\n"
                : [mask] "=r"(mask)
                : [data] "r"(data), [pattern] "r"(pattern)
                : "ymm0", "ymm1", "memory"
            );
        }
        else if constexpr (elem_bytes == 2u)
        {
            __asm__ volatile(
                "vmovq %[pattern], %%xmm1\n"
                "vpbroadcastq %%xmm1, %%ymm1\n"
                "vmovdqu (%[data]), %%ymm0\n"
                "vpcmpeqw %%ymm1, %%ymm0, %%ymm0\n"
                "vpmovmskb %%ymm0, %[mask]\n"
                : [mask] "=r"(mask)
                : [data] "r"(data), [pattern] "r"(pattern)
                : "ymm0", "ymm1", "memory"
            );
        }
        else if constexpr (elem_bytes == 4u)
        {
            __asm__ volatile(
                "vmovq %[pattern], %%xmm1\n"
                "vpbroadcastq %%xmm1, %%ymm1\n"
                "vmovdqu (%[data]), %%ymm0\n"
                "vpcmpeqd %%ymm1, %%ymm0, %%ymm0\n"
                "vpmovmskb %%ymm0, %[mask]\n"
                : [mask] "=r"(mask)
                : [data] "r"(data), [pattern] "r"(pattern)
                : "ymm0", "ymm1", "memory"
            );
        }
        else if constexpr (elem_bytes == 8u)
        {
            __asm__ volatile(
                "vmovq %[pattern], %%xmm1\n"
                "vpbroadcastq %%xmm1, %%ymm1\n"
                "vmovdqu (%[data]), %%ymm0\n"
                "vpcmpeqq %%ymm1, %%ymm0, %%ymm0\n"
                "vpmovmskb %%ymm0, %[mask]\n"
                : [mask] "=r"(mask)
                : [data] "r"(data), [pattern] "r"(pattern)
                : "ymm0", "ymm1", "memory"
            );
        }
        return static_cast<luna::pal::u64>(mask);
    }

    template <luna::pal::usize elem_bytes>
    [[nodiscard]] inline auto mask64(
        void const* data,
        luna::pal::u64 pattern
    ) noexcept -> luna::pal::u64
    {
        luna::pal::u64 mask = 0ull;
        if constexpr (elem_bytes == 1u)
        {
            __asm__ volatile(
                "vmovq %[pattern], %%xmm1\n"
                "vpbroadcastq %%xmm1, %%zmm1\n"
                "vmovdqu64 (%[data]), %%zmm0\n"
                "vpcmpeqb %%zmm1, %%zmm0, %%k1\n"
                "kmovq %%k1, %[mask]\n"
                : [mask] "=r"(mask)
                : [data] "r"(data), [pattern] "r"(pattern)
                : "zmm0", "zmm1", "k1", "memory"
            );
        }
        else if constexpr (elem_bytes == 2u)
        {
            __asm__ volatile(
                "vmovq %[pattern], %%xmm1\n"
                "vpbroadcastq %%xmm1, %%zmm1\n"
                "vmovdqu64 (%[data]), %%zmm0\n"
                "vpcmpeqw %%zmm1, %%zmm0, %%k1\n"
                "kmovq %%k1, %[mask]\n"
                : [mask] "=r"(mask)
                : [data] "r"(data), [pattern] "r"(pattern)
                : "zmm0", "zmm1", "k1", "memory"
            );
        }
        else if constexpr (elem_bytes == 4u)
        {
            __asm__ volatile(
                "vmovq %[pattern], %%xmm1\n"
                "vpbroadcastq %%xmm1, %%zmm1\n"
                "vmovdqu64 (%[data]), %%zmm0\n"
                "vpcmpeqd %%zmm1, %%zmm0, %%k1\n"
                "kmovq %%k1, %[mask]\n"
                : [mask] "=r"(mask)
                : [data] "r"(data), [pattern] "r"(pattern)
                : "zmm0", "zmm1", "k1", "memory"
            );
        }
        else if constexpr (elem_bytes == 8u)
        {
            __asm__ volatile(
                "vmovq %[pattern], %%xmm1\n"
                "vpbroadcastq %%xmm1, %%zmm1\n"
                "vmovdqu64 (%[data]), %%zmm0\n"
                "vpcmpeqq %%zmm1, %%zmm0, %%k1\n"
                "kmovq %%k1, %[mask]\n"
                : [mask] "=r"(mask)
                : [data] "r"(data), [pattern] "r"(pattern)
                : "zmm0", "zmm1", "k1", "memory"
            );
        }
        return mask;
    }

    template <luna::pal::usize elem_bytes>
    [[nodiscard]] inline auto scan32(
        void const* data,
        luna::pal::usize bytes,
        luna::pal::u64 pattern
    ) noexcept -> luna::pal::usize
    {
        luna::pal::usize offset = 0u;
        auto const* ptr = static_cast<luna::pal::u8 const*>(data);
        while (offset + 32u <= bytes)
        {
            luna::pal::u64 const m = mask32<elem_bytes>(ptr + offset, pattern);
            if (m != 0ull)
            {
                luna::pal::usize bit = static_cast<luna::pal::usize>(__builtin_ctzll(m));
                return (offset + bit) / elem_bytes;
            }
            offset += 32u;
        }
        return bytes / elem_bytes;
    }

    [[nodiscard]] inline auto count_dwords(
        void const* data,
        luna::pal::usize bytes,
        luna::pal::u64 pattern
    ) noexcept -> luna::pal::usize
    {
        luna::pal::usize groups = bytes / 128u;
        luna::pal::usize offset = 0u;
        luna::pal::usize result = 0u;
        __asm__ volatile(
            "vmovq %[pattern], %%xmm4\n"
            "vpbroadcastq %%xmm4, %%ymm4\n"
            "vpxor %%ymm0, %%ymm0, %%ymm0\n"
            "vpxor %%ymm1, %%ymm1, %%ymm1\n"
            "vpxor %%ymm2, %%ymm2, %%ymm2\n"
            "vpxor %%ymm3, %%ymm3, %%ymm3\n"
            "xorq %[offset], %[offset]\n"
            "testq %[groups], %[groups]\n"
            "jz 2f\n"
            "1:\n"
            "vpcmpeqd 0(%[data],%[offset]), %%ymm4, %%ymm5\n"
            "vpsubd %%ymm5, %%ymm0, %%ymm0\n"
            "vpcmpeqd 32(%[data],%[offset]), %%ymm4, %%ymm5\n"
            "vpsubd %%ymm5, %%ymm1, %%ymm1\n"
            "vpcmpeqd 64(%[data],%[offset]), %%ymm4, %%ymm5\n"
            "vpsubd %%ymm5, %%ymm2, %%ymm2\n"
            "vpcmpeqd 96(%[data],%[offset]), %%ymm4, %%ymm5\n"
            "vpsubd %%ymm5, %%ymm3, %%ymm3\n"
            "addq $128, %[offset]\n"
            "decq %[groups]\n"
            "jnz 1b\n"
            "2:\n"
            "cmpq %[bytes], %[offset]\n"
            "jae 3f\n"
            "vpcmpeqd (%[data],%[offset]), %%ymm4, %%ymm5\n"
            "vpsubd %%ymm5, %%ymm0, %%ymm0\n"
            "addq $32, %[offset]\n"
            "jmp 2b\n"
            "3:\n"
            "vpaddd %%ymm1, %%ymm0, %%ymm0\n"
            "vpaddd %%ymm2, %%ymm3, %%ymm3\n"
            "vpaddd %%ymm3, %%ymm0, %%ymm0\n"
            "vextracti128 $1, %%ymm0, %%xmm1\n"
            "vpaddd %%xmm1, %%xmm0, %%xmm0\n"
            "vpshufd $0x4e, %%xmm0, %%xmm1\n"
            "vpaddd %%xmm1, %%xmm0, %%xmm0\n"
            "vpshufd $0xb1, %%xmm0, %%xmm1\n"
            "vpaddd %%xmm1, %%xmm0, %%xmm0\n"
            "vmovd %%xmm0, %k[result]\n"
            : [offset] "=&r"(offset),
              [groups] "+&r"(groups),
              [result] "=r"(result)
            : [data] "r"(data), [pattern] "r"(pattern), [bytes] "r"(bytes)
            : "ymm0", "ymm1", "ymm2", "ymm3", "ymm4", "ymm5", "cc", "memory"
        );
        return result;
    }

    [[nodiscard]] constexpr auto first_bit(luna::pal::u64 mask) noexcept -> luna::pal::usize
    {
        if !consteval
        {
            return static_cast<luna::pal::usize>(__builtin_ctzll(mask));
        }
        luna::pal::usize bit = 0u;
        while ((mask & 1ull) == 0ull)
        {
            mask >>= 1u;
            ++bit;
        }
        return bit;
    }

    [[nodiscard]] constexpr auto bit_count(luna::pal::u64 mask) noexcept -> luna::pal::usize
    {
        if !consteval
        {
            return static_cast<luna::pal::usize>(__builtin_popcountll(mask));
        }
        luna::pal::usize result = 0u;
        while (mask != 0ull)
        {
            mask &= mask - 1ull;
            ++result;
        }
        return result;
    }

    template <equality_scalar t>
    [[nodiscard]] constexpr auto scalar_find(
        t const* data,
        luna::pal::usize count,
        t value
    ) noexcept -> luna::pal::usize
    {
        for (luna::pal::usize i = 0u; i < count; ++i)
        {
            if (data[i] == value)
            {
                return i;
            }
        }
        return count;
    }

    template <equality_scalar t>
    [[nodiscard]] constexpr auto scalar_count(
        t const* data,
        luna::pal::usize count,
        t value
    ) noexcept -> luna::pal::usize
    {
        luna::pal::usize result = 0u;
        for (luna::pal::usize i = 0u; i < count; ++i)
        {
            if (data[i] == value)
            {
                ++result;
            }
        }
        return result;
    }
}

export namespace luna::vectorize
{
    [[nodiscard]] constexpr auto select_backend(
        luna::pal::usize bytes,
        options opts = options()
    ) noexcept -> backend
    {
        if (opts.max_backend == backend::scalar || bytes < opts.min_bytes)
        {
            return backend::scalar;
        }
        if constexpr (build_backend == backend::avx512)
        {
            if (opts.max_backend == backend::avx512 && bytes >= 64u)
            {
                return backend::avx512;
            }
        }
        if constexpr (build_backend != backend::scalar)
        {
            return backend::avx2;
        }
        return backend::scalar;
    }

    template <equality_scalar t>
    [[nodiscard]] constexpr auto find_equal(
        t const* data,
        luna::pal::usize count,
        t value,
        options opts = options()
    ) noexcept -> luna::pal::usize
    {
        if (count == 0u)
        {
            return 0u;
        }
        if consteval
        {
            return detail::scalar_find(data, count, value);
        }
        else
        {
            backend const b = select_backend(count * sizeof(t), opts);
            if (b == backend::scalar)
            {
                return detail::scalar_find(data, count, value);
            }
            luna::pal::usize index = 0u;
            luna::pal::u64 const pattern = detail::pattern_bits(value);
            if constexpr (build_backend == backend::avx512)
            {
                if (b == backend::avx512)
                {
                    constexpr luna::pal::usize lanes = 64u / sizeof(t);
                    for (; count - index >= lanes; index += lanes)
                    {
                        luna::pal::u64 const m = detail::mask64<sizeof(t)>(data + index, pattern);
                        if (m != 0ull)
                        {
                            return index + detail::first_bit(m);
                        }
                    }
                }
            }
            if (b == backend::avx2)
            {
                constexpr luna::pal::usize lanes = 32u / sizeof(t);
                luna::pal::usize const bulk = count - (count % lanes);
                if (bulk > 0u)
                {
                    index = detail::scan32<sizeof(t)>(data, bulk * sizeof(t), pattern);
                    if (index != bulk)
                    {
                        return index;
                    }
                }
            }
            return index + detail::scalar_find(data + index, count - index, value);
        }
    }

    template <equality_scalar t>
    [[nodiscard]] constexpr auto count_equal(
        t const* data,
        luna::pal::usize count,
        t value,
        options opts = options()
    ) noexcept -> luna::pal::usize
    {
        if (count == 0u)
        {
            return 0u;
        }
        if consteval
        {
            return detail::scalar_count(data, count, value);
        }
        else
        {
            backend const b = select_backend(count * sizeof(t), opts);
            if (b == backend::scalar)
            {
                return detail::scalar_count(data, count, value);
            }
            luna::pal::usize index = 0u;
            luna::pal::usize result = 0u;
            luna::pal::u64 const pattern = detail::pattern_bits(value);
            if constexpr (build_backend == backend::avx512)
            {
                if (b == backend::avx512)
                {
                    constexpr luna::pal::usize lanes = 64u / sizeof(t);
                    for (; count - index >= lanes; index += lanes)
                    {
                        result += detail::bit_count(
                            detail::mask64<sizeof(t)>(data + index, pattern)
                        );
                    }
                }
            }
            if (b == backend::avx2)
            {
                constexpr luna::pal::usize lanes = 32u / sizeof(t);
                if constexpr (sizeof(t) == 4u)
                {
                    luna::pal::usize const bulk = count - (count % lanes);
                    while (index < bulk)
                    {
                        luna::pal::usize remaining = bulk - index;
                        if (remaining > 262144u)
                        {
                            remaining = 262144u;
                        }
                        result += detail::count_dwords(
                            data + index,
                            remaining * sizeof(t),
                            pattern
                        );
                        index += remaining;
                    }
                }
                else
                {
                    for (; count - index >= lanes; index += lanes)
                    {
                        result += detail::bit_count(
                            detail::mask32<sizeof(t)>(data + index, pattern)
                        ) / sizeof(t);
                    }
                }
            }
            return result + detail::scalar_count(data + index, count - index, value);
        }
    }
}

export namespace std::simd
{
    using simd_size_type = std::ptrdiff_t;

    namespace simd_abi
    {
        struct scalar
        {
        };

        template <int n>
        struct fixed_size
        {
        };

        template <typename t>
        using compatible = fixed_size<static_cast<int>(16u / sizeof(t) > 0u ? 16u / sizeof(t) : 1u)>;

        template <typename t>
        using native = fixed_size<static_cast<int>(
            (luna::pal::config::has_avx2 ? 32u : 16u) / sizeof(t) > 0u
            ? (luna::pal::config::has_avx2 ? 32u : 16u) / sizeof(t)
            : 1u
        )>;

        template <typename t, int n>
        struct deduce
        {
            using type = fixed_size<n>;
        };

        template <typename t, int n>
        using deduce_t = typename deduce<t, n>::type;

        template <typename t>
        inline constexpr int max_fixed_size = 64;
    }

    template <typename t, typename abi>
    struct simd_size
    {
        static constexpr simd_size_type value = 1;
    };

    template <typename t>
    struct simd_size<t, simd_abi::scalar>
    {
        static constexpr simd_size_type value = 1;
    };

    template <typename t, int n>
    struct simd_size<t, simd_abi::fixed_size<n>>
    {
        static constexpr simd_size_type value = n;
    };

    template <typename t, typename abi = simd_abi::compatible<t>>
    inline constexpr simd_size_type simd_size_v = simd_size<t, abi>::value;

    template <typename t, typename abi>
    class basic_vec;

    template <std::size_t bytes, typename abi>
    class basic_mask;

    template <typename t, int n = static_cast<int>(simd_size_v<t, simd_abi::compatible<t>>)>
    using vec = basic_vec<t, simd_abi::deduce_t<t, n>>;

    template <typename t, int n = static_cast<int>(simd_size_v<t, simd_abi::compatible<t>>)>
    using mask = basic_mask<sizeof(t), simd_abi::deduce_t<t, n>>;

    template <typename t, typename abi = simd_abi::compatible<t>>
    using basic_simd = basic_vec<t, abi>;

    template <typename t, int n = static_cast<int>(simd_size_v<t, simd_abi::compatible<t>>)>
    using simd = vec<t, n>;

    template <typename t, typename abi = simd_abi::compatible<t>>
    using basic_simd_mask = basic_mask<sizeof(t), abi>;

    template <typename t, int n = static_cast<int>(simd_size_v<t, simd_abi::compatible<t>>)>
    using simd_mask = mask<t, n>;

    template <typename t>
    struct is_abi_tag : std::false_type
    {
    };

    template <>
    struct is_abi_tag<simd_abi::scalar> : std::true_type
    {
    };

    template <int n>
    struct is_abi_tag<simd_abi::fixed_size<n>> : std::true_type
    {
    };

    template <typename t>
    inline constexpr bool is_abi_tag_v = is_abi_tag<t>::value;

    template <typename t>
    struct is_simd : std::false_type
    {
    };

    template <typename t, typename abi>
    struct is_simd<basic_vec<t, abi>> : std::true_type
    {
    };

    template <typename t>
    inline constexpr bool is_simd_v = is_simd<t>::value;

    template <typename t>
    struct is_simd_mask : std::false_type
    {
    };

    template <std::size_t bytes, typename abi>
    struct is_simd_mask<basic_mask<bytes, abi>> : std::true_type
    {
    };

    template <typename t>
    inline constexpr bool is_simd_mask_v = is_simd_mask<t>::value;

    template <typename t, typename v>
    struct rebind;

    template <typename t, typename u, typename abi>
    struct rebind<t, basic_vec<u, abi>>
    {
        using type = basic_vec<t, simd_abi::deduce_t<t, static_cast<int>(simd_size_v<u, abi>)>>;
    };

    template <typename t, typename v>
    using rebind_t = typename rebind<t, v>::type;

    template <int n, typename v>
    struct resize;

    template <int n, typename t, typename abi>
    struct resize<n, basic_vec<t, abi>>
    {
        using type = basic_vec<t, simd_abi::deduce_t<t, n>>;
    };

    template <int n, std::size_t bytes, typename abi>
    struct resize<n, basic_mask<bytes, abi>>
    {
        using type = basic_mask<bytes, simd_abi::fixed_size<n>>;
    };

    template <int n, typename v>
    using resize_t = typename resize<n, v>::type;

    template <typename v, typename u = typename v::value_type>
    struct alignment
    {
        static constexpr std::size_t value = alignof(v);
    };

    template <typename v, typename u = typename v::value_type>
    inline constexpr std::size_t alignment_v = alignment<v, u>::value;

    struct vector_aligned_tag
    {
    };

    struct element_aligned_tag
    {
    };

    inline constexpr vector_aligned_tag vector_aligned = vector_aligned_tag();
    inline constexpr element_aligned_tag element_aligned = element_aligned_tag();

    template <typename t>
    struct simd_iterator
    {
        using value_type = std::remove_cv_t<t>;
        using difference_type = std::ptrdiff_t;
        using pointer = t*;
        using reference = t&;

        pointer ptr_ = nullptr;

        constexpr simd_iterator() noexcept = default;

        constexpr explicit simd_iterator(pointer p) noexcept
            : ptr_(p)
        {
        }

        [[nodiscard]] constexpr auto operator*() const noexcept -> reference
        {
            return *ptr_;
        }

        [[nodiscard]] constexpr auto operator->() const noexcept -> pointer
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto operator[](difference_type n) const noexcept -> reference
        {
            return ptr_[n];
        }

        constexpr auto operator++() noexcept -> simd_iterator&
        {
            ++ptr_;
            return *this;
        }

        constexpr auto operator++(int) noexcept -> simd_iterator
        {
            simd_iterator tmp = *this;
            ++ptr_;
            return tmp;
        }

        constexpr auto operator--() noexcept -> simd_iterator&
        {
            --ptr_;
            return *this;
        }

        constexpr auto operator--(int) noexcept -> simd_iterator
        {
            simd_iterator tmp = *this;
            --ptr_;
            return tmp;
        }

        constexpr auto operator+=(difference_type n) noexcept -> simd_iterator&
        {
            ptr_ += n;
            return *this;
        }

        constexpr auto operator-=(difference_type n) noexcept -> simd_iterator&
        {
            ptr_ -= n;
            return *this;
        }

        [[nodiscard]] friend constexpr auto operator+(
            simd_iterator it,
            difference_type n
        ) noexcept -> simd_iterator
        {
            return simd_iterator(it.ptr_ + n);
        }

        [[nodiscard]] friend constexpr auto operator+(
            difference_type n,
            simd_iterator it
        ) noexcept -> simd_iterator
        {
            return simd_iterator(it.ptr_ + n);
        }

        [[nodiscard]] friend constexpr auto operator-(
            simd_iterator it,
            difference_type n
        ) noexcept -> simd_iterator
        {
            return simd_iterator(it.ptr_ - n);
        }

        [[nodiscard]] friend constexpr auto operator-(
            simd_iterator a,
            simd_iterator b
        ) noexcept -> difference_type
        {
            return a.ptr_ - b.ptr_;
        }

        [[nodiscard]] friend constexpr auto operator==(
            simd_iterator a,
            simd_iterator b
        ) noexcept -> bool
        {
            return a.ptr_ == b.ptr_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(
            simd_iterator a,
            simd_iterator b
        ) noexcept
        {
            return a.ptr_ <=> b.ptr_;
        }
    };

    template <std::size_t bytes, typename abi = simd_abi::fixed_size<1>>
    class basic_mask
    {
      public:

        using value_type = bool;
        using abi_type = abi;
        using iterator = simd_iterator<bool const>;
        using const_iterator = simd_iterator<bool const>;

        static constexpr simd_size_type width = simd_size_v<char, abi>;

        static constexpr auto size() noexcept -> simd_size_type
        {
            return width;
        }

        constexpr basic_mask() noexcept
            : bits_()
        {
        }

        constexpr explicit basic_mask(bool val) noexcept
            : bits_()
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                bits_[i] = val;
            }
        }

        template <typename gen_t>
            requires std::is_invocable_r_v<bool, gen_t, simd_size_type>
        constexpr explicit basic_mask(gen_t&& gen)
            : bits_()
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                bits_[i] = static_cast<bool>(gen(i));
            }
        }

        [[nodiscard]] constexpr auto operator[](simd_size_type i) const noexcept -> bool
        {
            return bits_[i];
        }

        constexpr void set(simd_size_type i, bool val) noexcept
        {
            bits_[i] = val;
        }

        [[nodiscard]] constexpr auto begin() const noexcept -> const_iterator
        {
            return const_iterator(bits_);
        }

        [[nodiscard]] constexpr auto end() const noexcept -> const_iterator
        {
            return const_iterator(bits_ + width);
        }

        [[nodiscard]] constexpr auto operator!() const noexcept -> basic_mask
        {
            basic_mask out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.bits_[i] = !bits_[i];
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator&&(
            basic_mask const& a,
            basic_mask const& b
        ) noexcept -> basic_mask
        {
            basic_mask out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.bits_[i] = a.bits_[i] && b.bits_[i];
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator||(
            basic_mask const& a,
            basic_mask const& b
        ) noexcept -> basic_mask
        {
            basic_mask out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.bits_[i] = a.bits_[i] || b.bits_[i];
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator&(
            basic_mask const& a,
            basic_mask const& b
        ) noexcept -> basic_mask
        {
            return a && b;
        }

        [[nodiscard]] friend constexpr auto operator|(
            basic_mask const& a,
            basic_mask const& b
        ) noexcept -> basic_mask
        {
            return a || b;
        }

        [[nodiscard]] friend constexpr auto operator^(
            basic_mask const& a,
            basic_mask const& b
        ) noexcept -> basic_mask
        {
            basic_mask out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.bits_[i] = a.bits_[i] != b.bits_[i];
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator==(
            basic_mask const& a,
            basic_mask const& b
        ) noexcept -> basic_mask
        {
            basic_mask out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.bits_[i] = a.bits_[i] == b.bits_[i];
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator!=(
            basic_mask const& a,
            basic_mask const& b
        ) noexcept -> basic_mask
        {
            return !(a == b);
        }

      private:

        bool bits_[width > 0 ? width : 1];
    };

    template <typename t, typename abi = simd_abi::compatible<t>>
    class basic_vec
    {
      public:

        using value_type = t;
        using abi_type = abi;
        using mask_type = basic_mask<sizeof(t), abi>;
        using iterator = simd_iterator<t const>;
        using const_iterator = simd_iterator<t const>;

        static constexpr simd_size_type width = simd_size_v<t, abi>;

        static constexpr auto size() noexcept -> simd_size_type
        {
            return width;
        }

        constexpr basic_vec() noexcept
            : elems_()
        {
        }

        constexpr basic_vec(t val) noexcept
            : elems_()
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = val;
            }
        }

        template <typename gen_t>
            requires (!std::is_convertible_v<gen_t, t>)
            && std::is_invocable_v<gen_t, simd_size_type>
        constexpr explicit basic_vec(gen_t&& gen)
            : elems_()
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(gen(i));
            }
        }

        template <typename u, typename u_abi>
            requires (simd_size_v<u, u_abi> == width) && std::is_convertible_v<u, t>
        constexpr basic_vec(basic_vec<u, u_abi> const& other) noexcept
            : elems_()
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(other[i]);
            }
        }

        template <typename u, typename flag_t = element_aligned_tag>
        constexpr basic_vec(u const* ptr, flag_t = element_aligned_tag()) noexcept
            : elems_()
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(ptr[i]);
            }
        }

        template <typename u, typename flag_t = element_aligned_tag>
        constexpr void copy_from(u const* ptr, flag_t = element_aligned_tag()) noexcept
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(ptr[i]);
            }
        }

        template <typename u, typename flag_t = element_aligned_tag>
        constexpr void copy_to(u* ptr, flag_t = element_aligned_tag()) const noexcept
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                ptr[i] = static_cast<u>(elems_[i]);
            }
        }

        [[nodiscard]] constexpr auto operator[](simd_size_type i) const noexcept -> value_type
        {
            return elems_[i];
        }

        constexpr void set(simd_size_type i, value_type v) noexcept
        {
            elems_[i] = v;
        }

        [[nodiscard]] constexpr auto begin() const noexcept -> const_iterator
        {
            return const_iterator(elems_);
        }

        [[nodiscard]] constexpr auto end() const noexcept -> const_iterator
        {
            return const_iterator(elems_ + width);
        }

        [[nodiscard]] constexpr auto cbegin() const noexcept -> const_iterator
        {
            return const_iterator(elems_);
        }

        [[nodiscard]] constexpr auto cend() const noexcept -> const_iterator
        {
            return const_iterator(elems_ + width);
        }

        [[nodiscard]] constexpr auto operator+() const noexcept -> basic_vec
        {
            return *this;
        }

        [[nodiscard]] constexpr auto operator-() const noexcept -> basic_vec
        {
            basic_vec out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.elems_[i] = static_cast<t>(-elems_[i]);
            }
            return out;
        }

        [[nodiscard]] constexpr auto operator~() const noexcept -> basic_vec
            requires std::is_integral_v<t>
        {
            basic_vec out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.elems_[i] = static_cast<t>(~elems_[i]);
            }
            return out;
        }

        [[nodiscard]] constexpr auto operator!() const noexcept -> mask_type
        {
            mask_type out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.set(i, !elems_[i]);
            }
            return out;
        }

        constexpr auto operator++() noexcept -> basic_vec&
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                ++elems_[i];
            }
            return *this;
        }

        constexpr auto operator++(int) noexcept -> basic_vec
        {
            basic_vec tmp = *this;
            ++(*this);
            return tmp;
        }

        constexpr auto operator--() noexcept -> basic_vec&
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                --elems_[i];
            }
            return *this;
        }

        constexpr auto operator--(int) noexcept -> basic_vec
        {
            basic_vec tmp = *this;
            --(*this);
            return tmp;
        }

        constexpr auto operator+=(basic_vec const& rhs) noexcept -> basic_vec&
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] + rhs.elems_[i]);
            }
            return *this;
        }

        constexpr auto operator-=(basic_vec const& rhs) noexcept -> basic_vec&
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] - rhs.elems_[i]);
            }
            return *this;
        }

        constexpr auto operator*=(basic_vec const& rhs) noexcept -> basic_vec&
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] * rhs.elems_[i]);
            }
            return *this;
        }

        constexpr auto operator/=(basic_vec const& rhs) noexcept -> basic_vec&
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] / rhs.elems_[i]);
            }
            return *this;
        }

        constexpr auto operator%=(basic_vec const& rhs) noexcept -> basic_vec&
            requires std::is_integral_v<t>
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] % rhs.elems_[i]);
            }
            return *this;
        }

        constexpr auto operator&=(basic_vec const& rhs) noexcept -> basic_vec&
            requires std::is_integral_v<t>
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] & rhs.elems_[i]);
            }
            return *this;
        }

        constexpr auto operator|=(basic_vec const& rhs) noexcept -> basic_vec&
            requires std::is_integral_v<t>
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] | rhs.elems_[i]);
            }
            return *this;
        }

        constexpr auto operator^=(basic_vec const& rhs) noexcept -> basic_vec&
            requires std::is_integral_v<t>
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] ^ rhs.elems_[i]);
            }
            return *this;
        }

        constexpr auto operator<<=(basic_vec const& rhs) noexcept -> basic_vec&
            requires std::is_integral_v<t>
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] << rhs.elems_[i]);
            }
            return *this;
        }

        constexpr auto operator>>=(basic_vec const& rhs) noexcept -> basic_vec&
            requires std::is_integral_v<t>
        {
            for (simd_size_type i = 0; i < width; ++i)
            {
                elems_[i] = static_cast<t>(elems_[i] >> rhs.elems_[i]);
            }
            return *this;
        }

        [[nodiscard]] friend constexpr auto operator+(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
        {
            return a += b;
        }

        [[nodiscard]] friend constexpr auto operator-(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
        {
            return a -= b;
        }

        [[nodiscard]] friend constexpr auto operator*(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
        {
            return a *= b;
        }

        [[nodiscard]] friend constexpr auto operator/(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
        {
            return a /= b;
        }

        [[nodiscard]] friend constexpr auto operator%(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
            requires std::is_integral_v<t>
        {
            return a %= b;
        }

        [[nodiscard]] friend constexpr auto operator&(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
            requires std::is_integral_v<t>
        {
            return a &= b;
        }

        [[nodiscard]] friend constexpr auto operator|(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
            requires std::is_integral_v<t>
        {
            return a |= b;
        }

        [[nodiscard]] friend constexpr auto operator^(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
            requires std::is_integral_v<t>
        {
            return a ^= b;
        }

        [[nodiscard]] friend constexpr auto operator<<(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
            requires std::is_integral_v<t>
        {
            return a <<= b;
        }

        [[nodiscard]] friend constexpr auto operator>>(
            basic_vec a,
            basic_vec const& b
        ) noexcept -> basic_vec
            requires std::is_integral_v<t>
        {
            return a >>= b;
        }

        [[nodiscard]] friend constexpr auto operator==(
            basic_vec const& a,
            basic_vec const& b
        ) noexcept -> mask_type
        {
            mask_type out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.set(i, a.elems_[i] == b.elems_[i]);
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator!=(
            basic_vec const& a,
            basic_vec const& b
        ) noexcept -> mask_type
        {
            mask_type out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.set(i, a.elems_[i] != b.elems_[i]);
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator<(
            basic_vec const& a,
            basic_vec const& b
        ) noexcept -> mask_type
        {
            mask_type out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.set(i, a.elems_[i] < b.elems_[i]);
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator<=(
            basic_vec const& a,
            basic_vec const& b
        ) noexcept -> mask_type
        {
            mask_type out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.set(i, a.elems_[i] <= b.elems_[i]);
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator>(
            basic_vec const& a,
            basic_vec const& b
        ) noexcept -> mask_type
        {
            mask_type out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.set(i, a.elems_[i] > b.elems_[i]);
            }
            return out;
        }

        [[nodiscard]] friend constexpr auto operator>=(
            basic_vec const& a,
            basic_vec const& b
        ) noexcept -> mask_type
        {
            mask_type out;
            for (simd_size_type i = 0; i < width; ++i)
            {
                out.set(i, a.elems_[i] >= b.elems_[i]);
            }
            return out;
        }

      private:

        t elems_[width > 0 ? width : 1];
    };

    template <typename t, typename abi, typename binary_op = std::plus<>>
    [[nodiscard]] constexpr auto reduce(
        basic_vec<t, abi> const& v,
        binary_op op = binary_op()
    ) noexcept -> t
    {
        t acc = v[0];
        for (simd_size_type i = 1; i < basic_vec<t, abi>::size(); ++i)
        {
            acc = op(acc, v[i]);
        }
        return acc;
    }

    template <typename t, typename abi, typename binary_op = std::plus<>>
    [[nodiscard]] constexpr auto reduce(
        basic_vec<t, abi> const& v,
        basic_mask<sizeof(t), abi> const& m,
        t identity = t(0),
        binary_op op = binary_op()
    ) noexcept -> t
    {
        t acc = identity;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            if (m[i])
            {
                acc = op(acc, v[i]);
            }
        }
        return acc;
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto reduce_min(basic_vec<t, abi> const& v) noexcept -> t
    {
        t acc = v[0];
        for (simd_size_type i = 1; i < basic_vec<t, abi>::size(); ++i)
        {
            if (v[i] < acc)
            {
                acc = v[i];
            }
        }
        return acc;
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto reduce_max(basic_vec<t, abi> const& v) noexcept -> t
    {
        t acc = v[0];
        for (simd_size_type i = 1; i < basic_vec<t, abi>::size(); ++i)
        {
            if (acc < v[i])
            {
                acc = v[i];
            }
        }
        return acc;
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto hmin(basic_vec<t, abi> const& v) noexcept -> t
    {
        return reduce_min(v);
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto hmax(basic_vec<t, abi> const& v) noexcept -> t
    {
        return reduce_max(v);
    }

    template <std::size_t bytes, typename abi>
    [[nodiscard]] constexpr auto all_of(basic_mask<bytes, abi> const& m) noexcept -> bool
    {
        for (simd_size_type i = 0; i < basic_mask<bytes, abi>::size(); ++i)
        {
            if (!m[i])
            {
                return false;
            }
        }
        return true;
    }

    template <std::size_t bytes, typename abi>
    [[nodiscard]] constexpr auto any_of(basic_mask<bytes, abi> const& m) noexcept -> bool
    {
        for (simd_size_type i = 0; i < basic_mask<bytes, abi>::size(); ++i)
        {
            if (m[i])
            {
                return true;
            }
        }
        return false;
    }

    template <std::size_t bytes, typename abi>
    [[nodiscard]] constexpr auto none_of(basic_mask<bytes, abi> const& m) noexcept -> bool
    {
        return !any_of(m);
    }

    template <std::size_t bytes, typename abi>
    [[nodiscard]] constexpr auto reduce_count(
        basic_mask<bytes, abi> const& m
    ) noexcept -> simd_size_type
    {
        simd_size_type cnt = 0;
        for (simd_size_type i = 0; i < basic_mask<bytes, abi>::size(); ++i)
        {
            if (m[i])
            {
                ++cnt;
            }
        }
        return cnt;
    }

    template <std::size_t bytes, typename abi>
    [[nodiscard]] constexpr auto reduce_min_index(
        basic_mask<bytes, abi> const& m
    ) noexcept -> simd_size_type
    {
        for (simd_size_type i = 0; i < basic_mask<bytes, abi>::size(); ++i)
        {
            if (m[i])
            {
                return i;
            }
        }
        return -1;
    }

    template <std::size_t bytes, typename abi>
    [[nodiscard]] constexpr auto reduce_max_index(
        basic_mask<bytes, abi> const& m
    ) noexcept -> simd_size_type
    {
        for (simd_size_type i = basic_mask<bytes, abi>::size() - 1; i >= 0; --i)
        {
            if (m[i])
            {
                return i;
            }
        }
        return -1;
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto select(
        basic_mask<sizeof(t), abi> const& m,
        basic_vec<t, abi> const& a,
        basic_vec<t, abi> const& b
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, m[i] ? a[i] : b[i]);
        }
        return out;
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto simd_select(
        basic_mask<sizeof(t), abi> const& m,
        basic_vec<t, abi> const& a,
        basic_vec<t, abi> const& b
    ) noexcept -> basic_vec<t, abi>
    {
        return select(m, a, b);
    }

    template <typename to_t, typename from_t, typename abi>
    [[nodiscard]] constexpr auto simd_cast(
        basic_vec<from_t, abi> const& v
    ) noexcept -> rebind_t<to_t, basic_vec<from_t, abi>>
    {
        return rebind_t<to_t, basic_vec<from_t, abi>>(v);
    }

    template <typename v>
    constexpr auto make_iota() noexcept -> v
    {
        if constexpr (is_simd_v<v>)
        {
            using elem_t = typename v::value_type;
            v out;
            for (simd_size_type i = 0; i < v::size(); ++i)
            {
                out.set(i, static_cast<elem_t>(i));
            }
            return out;
        }
        else
        {
            return v(0);
        }
    }

    template <typename v>
    inline constexpr v iota = make_iota<v>();

    template <typename t, typename abi>
        requires std::is_unsigned_v<t>
    [[nodiscard]] constexpr auto bit_compress(
        basic_vec<t, abi> const& v,
        basic_vec<t, abi> const& mask_v
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        constexpr int bits = static_cast<int>(sizeof(t) * 8u);
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            t val = v[i];
            t m = mask_v[i];
            t acc = t(0);
            int dst_bit = 0;
            for (int b = 0; b < bits; ++b)
            {
                if ((m & (t(1) << b)) != t(0))
                {
                    if ((val & (t(1) << b)) != t(0))
                    {
                        acc |= (t(1) << dst_bit);
                    }
                    ++dst_bit;
                }
            }
            out.set(i, acc);
        }
        return out;
    }

    template <typename t, typename abi>
        requires std::is_unsigned_v<t>
    [[nodiscard]] constexpr auto bit_expand(
        basic_vec<t, abi> const& v,
        basic_vec<t, abi> const& mask_v
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        constexpr int bits = static_cast<int>(sizeof(t) * 8u);
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            t val = v[i];
            t m = mask_v[i];
            t acc = t(0);
            int src_bit = 0;
            for (int b = 0; b < bits; ++b)
            {
                if ((m & (t(1) << b)) != t(0))
                {
                    if ((val & (t(1) << src_bit)) != t(0))
                    {
                        acc |= (t(1) << b);
                    }
                    ++src_bit;
                }
            }
            out.set(i, acc);
        }
        return out;
    }

    template <typename t, typename abi>
        requires std::is_integral_v<t>
    [[nodiscard]] constexpr auto shr(
        basic_vec<t, abi> const& v,
        int shift
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, static_cast<t>(v[i] >> shift));
        }
        return out;
    }

    template <typename t, typename abi>
        requires std::is_integral_v<t>
    [[nodiscard]] constexpr auto shl(
        basic_vec<t, abi> const& v,
        int shift
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, static_cast<t>(v[i] << shift));
        }
        return out;
    }

    template <typename t, typename abi>
        requires std::is_unsigned_v<t>
    [[nodiscard]] constexpr auto rotl(
        basic_vec<t, abi> const& v,
        int shift
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, std::rotl(v[i], shift));
        }
        return out;
    }

    template <typename t, typename abi>
        requires std::is_unsigned_v<t>
    [[nodiscard]] constexpr auto rotr(
        basic_vec<t, abi> const& v,
        int shift
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, std::rotr(v[i], shift));
        }
        return out;
    }

    template <typename t, typename abi>
        requires std::is_unsigned_v<t>
    [[nodiscard]] constexpr auto popcount(
        basic_vec<t, abi> const& v
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, static_cast<t>(std::popcount(v[i])));
        }
        return out;
    }

    template <typename t, typename abi>
        requires std::is_unsigned_v<t>
    [[nodiscard]] constexpr auto countl_zero(
        basic_vec<t, abi> const& v
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, static_cast<t>(std::countl_zero(v[i])));
        }
        return out;
    }

    template <typename t, typename abi>
        requires std::is_unsigned_v<t>
    [[nodiscard]] constexpr auto countr_zero(
        basic_vec<t, abi> const& v
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, static_cast<t>(std::countr_zero(v[i])));
        }
        return out;
    }

    template <typename t, typename abi>
        requires std::is_integral_v<t>
    [[nodiscard]] constexpr auto byteswap(
        basic_vec<t, abi> const& v
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, std::byteswap(v[i]));
        }
        return out;
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto abs(basic_vec<t, abi> const& v) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            t const val = v[i];
            if constexpr (std::is_signed_v<t> || std::is_floating_point_v<t>)
            {
                out.set(i, val < t(0) ? static_cast<t>(-val) : val);
            }
            else
            {
                out.set(i, val);
            }
        }
        return out;
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto min(
        basic_vec<t, abi> const& a,
        basic_vec<t, abi> const& b
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, b[i] < a[i] ? b[i] : a[i]);
        }
        return out;
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto max(
        basic_vec<t, abi> const& a,
        basic_vec<t, abi> const& b
    ) noexcept -> basic_vec<t, abi>
    {
        basic_vec<t, abi> out;
        for (simd_size_type i = 0; i < basic_vec<t, abi>::size(); ++i)
        {
            out.set(i, a[i] < b[i] ? b[i] : a[i]);
        }
        return out;
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto clamp(
        basic_vec<t, abi> const& v,
        basic_vec<t, abi> const& lo,
        basic_vec<t, abi> const& hi
    ) noexcept -> basic_vec<t, abi>
    {
        return min(max(v, lo), hi);
    }

    template <typename t, typename abi>
    [[nodiscard]] constexpr auto fma(
        basic_vec<t, abi> const& a,
        basic_vec<t, abi> const& b,
        basic_vec<t, abi> const& c
    ) noexcept -> basic_vec<t, abi>
    {
        return (a * b) + c;
    }
}

export namespace std::datapar
{
    namespace simd_abi = std::simd::simd_abi;
    using std::simd::simd_size;
    using std::simd::simd_size_v;
    using std::simd::basic_vec;
    using std::simd::basic_mask;
    using std::simd::vec;
    using std::simd::mask;
    using std::simd::basic_simd;
    using std::simd::basic_simd_mask;
    using std::simd::simd;
    using std::simd::simd_mask;
    using std::simd::is_abi_tag;
    using std::simd::is_abi_tag_v;
    using std::simd::is_simd;
    using std::simd::is_simd_v;
    using std::simd::is_simd_mask;
    using std::simd::is_simd_mask_v;
    using std::simd::rebind;
    using std::simd::rebind_t;
    using std::simd::resize;
    using std::simd::resize_t;
    using std::simd::alignment;
    using std::simd::alignment_v;
    using std::simd::vector_aligned_tag;
    using std::simd::element_aligned_tag;
    using std::simd::vector_aligned;
    using std::simd::element_aligned;
    using std::simd::reduce;
    using std::simd::reduce_min;
    using std::simd::reduce_max;
    using std::simd::hmin;
    using std::simd::hmax;
    using std::simd::all_of;
    using std::simd::any_of;
    using std::simd::none_of;
    using std::simd::reduce_count;
    using std::simd::reduce_min_index;
    using std::simd::reduce_max_index;
    using std::simd::select;
    using std::simd::simd_select;
    using std::simd::simd_cast;
    using std::simd::iota;
    using std::simd::abs;
    using std::simd::min;
    using std::simd::max;
    using std::simd::clamp;
    using std::simd::fma;
}

export namespace std::linalg
{
    template <typename scalar_t, typename mat_t>
    class scaled_view
    {
      public:

        using value_type = decltype(std::declval<scalar_t>() * std::declval<typename mat_t::value_type>());
        using index_type = typename mat_t::index_type;
        using size_type = typename mat_t::size_type;

        constexpr scaled_view(scalar_t alpha, mat_t m) noexcept
            : alpha_(alpha)
            , mat_(m)
        {
        }

        static constexpr auto rank() noexcept -> std::size_t
        {
            return mat_t::rank();
        }

        [[nodiscard]] constexpr auto extent(std::size_t r) const noexcept -> index_type
        {
            return mat_.extent(r);
        }

        template <typename... idx_t>
        [[nodiscard]] constexpr auto operator[](idx_t... idx) const noexcept -> value_type
        {
            return alpha_ * mat_[idx...];
        }

      private:

        scalar_t alpha_;
        mat_t mat_;
    };

    template <typename mat_t>
    class transposed_view
    {
      public:

        using element_type = typename mat_t::element_type;
        using value_type = typename mat_t::value_type;
        using index_type = typename mat_t::index_type;
        using size_type = typename mat_t::size_type;
        using reference = typename mat_t::reference;

        constexpr explicit transposed_view(mat_t m) noexcept
            : mat_(m)
        {
        }

        static constexpr auto rank() noexcept -> std::size_t
        {
            return 2u;
        }

        [[nodiscard]] constexpr auto extent(std::size_t r) const noexcept -> index_type
        {
            return r == 0u ? mat_.extent(1u) : mat_.extent(0u);
        }

        [[nodiscard]] constexpr auto operator[](index_type i, index_type j) const noexcept -> reference
        {
            return mat_[j, i];
        }

      private:

        mat_t mat_;
    };

    template <typename scalar_t, typename obj_t>
    [[nodiscard]] constexpr auto scaled(scalar_t alpha, obj_t x) noexcept -> scaled_view<scalar_t, obj_t>
    {
        return scaled_view<scalar_t, obj_t>(alpha, x);
    }

    template <typename mat_t>
    [[nodiscard]] constexpr auto transposed(mat_t m) noexcept -> transposed_view<mat_t>
    {
        return transposed_view<mat_t>(m);
    }

    template <typename scalar_t, typename obj_t>
    constexpr void scale(scalar_t alpha, obj_t x) noexcept
    {
        if constexpr (obj_t::rank() == 1u)
        {
            auto const n = x.extent(0u);
            for (decltype(x.extent(0u)) i = 0; i < n; ++i)
            {
                x[i] = static_cast<typename obj_t::value_type>(alpha * x[i]);
            }
        }
        else if constexpr (obj_t::rank() == 2u)
        {
            auto const rows = x.extent(0u);
            auto const cols = x.extent(1u);
            for (decltype(x.extent(0u)) i = 0; i < rows; ++i)
            {
                for (decltype(x.extent(1u)) j = 0; j < cols; ++j)
                {
                    x[i, j] = static_cast<typename obj_t::value_type>(alpha * x[i, j]);
                }
            }
        }
    }

    template <typename in_t, typename out_t>
    constexpr void copy(in_t x, out_t y) noexcept
    {
        if constexpr (in_t::rank() == 1u)
        {
            auto const n = x.extent(0u);
            for (decltype(x.extent(0u)) i = 0; i < n; ++i)
            {
                y[i] = x[i];
            }
        }
        else if constexpr (in_t::rank() == 2u)
        {
            auto const rows = x.extent(0u);
            auto const cols = x.extent(1u);
            for (decltype(x.extent(0u)) i = 0; i < rows; ++i)
            {
                for (decltype(x.extent(1u)) j = 0; j < cols; ++j)
                {
                    y[i, j] = x[i, j];
                }
            }
        }
    }

    template <typename obj1_t, typename obj2_t>
    constexpr void swap_elements(obj1_t x, obj2_t y) noexcept
    {
        if constexpr (obj1_t::rank() == 1u)
        {
            auto const n = x.extent(0u);
            for (decltype(x.extent(0u)) i = 0; i < n; ++i)
            {
                std::swap(x[i], y[i]);
            }
        }
        else if constexpr (obj1_t::rank() == 2u)
        {
            auto const rows = x.extent(0u);
            auto const cols = x.extent(1u);
            for (decltype(x.extent(0u)) i = 0; i < rows; ++i)
            {
                for (decltype(x.extent(1u)) j = 0; j < cols; ++j)
                {
                    std::swap(x[i, j], y[i, j]);
                }
            }
        }
    }

    template <typename in1_t, typename in2_t, typename out_t>
    constexpr void add(in1_t x, in2_t y, out_t z) noexcept
    {
        if constexpr (in1_t::rank() == 1u)
        {
            auto const n = x.extent(0u);
            for (decltype(x.extent(0u)) i = 0; i < n; ++i)
            {
                z[i] = x[i] + y[i];
            }
        }
        else if constexpr (in1_t::rank() == 2u)
        {
            auto const rows = x.extent(0u);
            auto const cols = x.extent(1u);
            for (decltype(x.extent(0u)) i = 0; i < rows; ++i)
            {
                for (decltype(x.extent(1u)) j = 0; j < cols; ++j)
                {
                    z[i, j] = x[i, j] + y[i, j];
                }
            }
        }
    }

    template <typename in1_t, typename in2_t, typename scalar_t>
    [[nodiscard]] constexpr auto dot(in1_t x, in2_t y, scalar_t init) noexcept -> scalar_t
    {
        scalar_t acc = init;
        auto const n = x.extent(0u);
        for (decltype(x.extent(0u)) i = 0; i < n; ++i)
        {
            acc = static_cast<scalar_t>(acc + (x[i] * y[i]));
        }
        return acc;
    }

    template <typename in1_t, typename in2_t>
    [[nodiscard]] constexpr auto dot(in1_t x, in2_t y) noexcept
    {
        using res_t = decltype(x[0] * y[0]);
        return dot(x, y, res_t(0));
    }

    template <typename mat_t, typename vec_in_t, typename vec_out_t>
    constexpr void matrix_vector_product(mat_t a, vec_in_t x, vec_out_t y) noexcept
    {
        auto const rows = a.extent(0u);
        auto const cols = a.extent(1u);
        for (decltype(a.extent(0u)) i = 0; i < rows; ++i)
        {
            using sum_t = typename vec_out_t::value_type;
            sum_t acc = sum_t(0);
            for (decltype(a.extent(1u)) j = 0; j < cols; ++j)
            {
                acc = static_cast<sum_t>(acc + (a[i, j] * x[j]));
            }
            y[i] = acc;
        }
    }

    template <typename mat_t, typename vec_in_t, typename vec_out_t, typename vec_e_t>
    constexpr void matrix_vector_product(
        mat_t a,
        vec_in_t x,
        vec_e_t e,
        vec_out_t y
    ) noexcept
    {
        auto const rows = a.extent(0u);
        auto const cols = a.extent(1u);
        for (decltype(a.extent(0u)) i = 0; i < rows; ++i)
        {
            using sum_t = typename vec_out_t::value_type;
            sum_t acc = static_cast<sum_t>(e[i]);
            for (decltype(a.extent(1u)) j = 0; j < cols; ++j)
            {
                acc = static_cast<sum_t>(acc + (a[i, j] * x[j]));
            }
            y[i] = acc;
        }
    }

    template <typename mat_a_t, typename mat_b_t, typename mat_c_t>
    constexpr void matrix_product(mat_a_t a, mat_b_t b, mat_c_t c) noexcept
    {
        auto const m = a.extent(0u);
        auto const k = a.extent(1u);
        auto const n = b.extent(1u);
        for (decltype(a.extent(0u)) i = 0; i < m; ++i)
        {
            for (decltype(b.extent(1u)) j = 0; j < n; ++j)
            {
                using sum_t = typename mat_c_t::value_type;
                sum_t acc = sum_t(0);
                for (decltype(a.extent(1u)) p = 0; p < k; ++p)
                {
                    acc = static_cast<sum_t>(acc + (a[i, p] * b[p, j]));
                }
                c[i, j] = acc;
            }
        }
    }

    template <typename mat_a_t, typename mat_b_t, typename mat_e_t, typename mat_c_t>
    constexpr void matrix_product(mat_a_t a, mat_b_t b, mat_e_t e, mat_c_t c) noexcept
    {
        auto const m = a.extent(0u);
        auto const k = a.extent(1u);
        auto const n = b.extent(1u);
        for (decltype(a.extent(0u)) i = 0; i < m; ++i)
        {
            for (decltype(b.extent(1u)) j = 0; j < n; ++j)
            {
                using sum_t = typename mat_c_t::value_type;
                sum_t acc = static_cast<sum_t>(e[i, j]);
                for (decltype(a.extent(1u)) p = 0; p < k; ++p)
                {
                    acc = static_cast<sum_t>(acc + (a[i, p] * b[p, j]));
                }
                c[i, j] = acc;
            }
        }
    }
}
