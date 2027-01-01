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
import std.exception;
import std.memory;
import std.vocab;
import std.functional;
import std.iterator;
import std.vectorize;
import std.ranges;
import std.execution;

namespace luna::algo::detail
{
    [[nodiscard]] constexpr auto integer_key(auto value) noexcept -> luna::pal::u64
    {
        using val_t = decltype(value);
        luna::pal::u64 bits = static_cast<luna::pal::u64>(value);
        if constexpr (std::is_signed_v<val_t>)
        {
            bits ^= (1ull << ((sizeof(val_t) * 8u) - 1u));
        }
        return bits;
    }

    inline void network32(std::int32_t* data) noexcept
    {
        __asm__ volatile(
            "vmovdqu 0(%[data]), %%ymm0\n"
            "vmovdqu 32(%[data]), %%ymm1\n"
            "vmovdqu 64(%[data]), %%ymm2\n"
            "vmovdqu 96(%[data]), %%ymm3\n"
            "vpshufd $177, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $102, %%ymm6, %%ymm5, %%ymm0\n"
            "vpshufd $177, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $102, %%ymm6, %%ymm5, %%ymm1\n"
            "vpshufd $177, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $102, %%ymm6, %%ymm5, %%ymm2\n"
            "vpshufd $177, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $102, %%ymm6, %%ymm5, %%ymm3\n"
            "vpshufd $78, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $60, %%ymm6, %%ymm5, %%ymm0\n"
            "vpshufd $78, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $60, %%ymm6, %%ymm5, %%ymm1\n"
            "vpshufd $78, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $60, %%ymm6, %%ymm5, %%ymm2\n"
            "vpshufd $78, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $60, %%ymm6, %%ymm5, %%ymm3\n"
            "vpshufd $177, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $90, %%ymm6, %%ymm5, %%ymm0\n"
            "vpshufd $177, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $90, %%ymm6, %%ymm5, %%ymm1\n"
            "vpshufd $177, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $90, %%ymm6, %%ymm5, %%ymm2\n"
            "vpshufd $177, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $90, %%ymm6, %%ymm5, %%ymm3\n"
            "vperm2i128 $1, %%ymm0, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $240, %%ymm6, %%ymm5, %%ymm0\n"
            "vperm2i128 $1, %%ymm1, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $15, %%ymm6, %%ymm5, %%ymm1\n"
            "vperm2i128 $1, %%ymm2, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $240, %%ymm6, %%ymm5, %%ymm2\n"
            "vperm2i128 $1, %%ymm3, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $15, %%ymm6, %%ymm5, %%ymm3\n"
            "vpshufd $78, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $204, %%ymm6, %%ymm5, %%ymm0\n"
            "vpshufd $78, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $51, %%ymm6, %%ymm5, %%ymm1\n"
            "vpshufd $78, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $204, %%ymm6, %%ymm5, %%ymm2\n"
            "vpshufd $78, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $51, %%ymm6, %%ymm5, %%ymm3\n"
            "vpshufd $177, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $170, %%ymm6, %%ymm5, %%ymm0\n"
            "vpshufd $177, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $85, %%ymm6, %%ymm5, %%ymm1\n"
            "vpshufd $177, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $170, %%ymm6, %%ymm5, %%ymm2\n"
            "vpshufd $177, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $85, %%ymm6, %%ymm5, %%ymm3\n"
            "vpminsd %%ymm1, %%ymm0, %%ymm4\n"
            "vpmaxsd %%ymm1, %%ymm0, %%ymm5\n"
            "vmovdqa %%ymm4, %%ymm0\n"
            "vmovdqa %%ymm5, %%ymm1\n"
            "vpminsd %%ymm3, %%ymm2, %%ymm4\n"
            "vpmaxsd %%ymm3, %%ymm2, %%ymm5\n"
            "vmovdqa %%ymm5, %%ymm2\n"
            "vmovdqa %%ymm4, %%ymm3\n"
            "vperm2i128 $1, %%ymm0, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $240, %%ymm6, %%ymm5, %%ymm0\n"
            "vperm2i128 $1, %%ymm1, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $240, %%ymm6, %%ymm5, %%ymm1\n"
            "vperm2i128 $1, %%ymm2, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $15, %%ymm6, %%ymm5, %%ymm2\n"
            "vperm2i128 $1, %%ymm3, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $15, %%ymm6, %%ymm5, %%ymm3\n"
            "vpshufd $78, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $204, %%ymm6, %%ymm5, %%ymm0\n"
            "vpshufd $78, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $204, %%ymm6, %%ymm5, %%ymm1\n"
            "vpshufd $78, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $51, %%ymm6, %%ymm5, %%ymm2\n"
            "vpshufd $78, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $51, %%ymm6, %%ymm5, %%ymm3\n"
            "vpshufd $177, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $170, %%ymm6, %%ymm5, %%ymm0\n"
            "vpshufd $177, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $170, %%ymm6, %%ymm5, %%ymm1\n"
            "vpshufd $177, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $85, %%ymm6, %%ymm5, %%ymm2\n"
            "vpshufd $177, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $85, %%ymm6, %%ymm5, %%ymm3\n"
            "vpminsd %%ymm2, %%ymm0, %%ymm4\n"
            "vpmaxsd %%ymm2, %%ymm0, %%ymm5\n"
            "vmovdqa %%ymm4, %%ymm0\n"
            "vmovdqa %%ymm5, %%ymm2\n"
            "vpminsd %%ymm3, %%ymm1, %%ymm4\n"
            "vpmaxsd %%ymm3, %%ymm1, %%ymm5\n"
            "vmovdqa %%ymm4, %%ymm1\n"
            "vmovdqa %%ymm5, %%ymm3\n"
            "vpminsd %%ymm1, %%ymm0, %%ymm4\n"
            "vpmaxsd %%ymm1, %%ymm0, %%ymm5\n"
            "vmovdqa %%ymm4, %%ymm0\n"
            "vmovdqa %%ymm5, %%ymm1\n"
            "vpminsd %%ymm3, %%ymm2, %%ymm4\n"
            "vpmaxsd %%ymm3, %%ymm2, %%ymm5\n"
            "vmovdqa %%ymm4, %%ymm2\n"
            "vmovdqa %%ymm5, %%ymm3\n"
            "vperm2i128 $1, %%ymm0, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $240, %%ymm6, %%ymm5, %%ymm0\n"
            "vperm2i128 $1, %%ymm1, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $240, %%ymm6, %%ymm5, %%ymm1\n"
            "vperm2i128 $1, %%ymm2, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $240, %%ymm6, %%ymm5, %%ymm2\n"
            "vperm2i128 $1, %%ymm3, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $240, %%ymm6, %%ymm5, %%ymm3\n"
            "vpshufd $78, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $204, %%ymm6, %%ymm5, %%ymm0\n"
            "vpshufd $78, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $204, %%ymm6, %%ymm5, %%ymm1\n"
            "vpshufd $78, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $204, %%ymm6, %%ymm5, %%ymm2\n"
            "vpshufd $78, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $204, %%ymm6, %%ymm5, %%ymm3\n"
            "vpshufd $177, %%ymm0, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm0, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm0, %%ymm6\n"
            "vpblendd $170, %%ymm6, %%ymm5, %%ymm0\n"
            "vpshufd $177, %%ymm1, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm1, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm1, %%ymm6\n"
            "vpblendd $170, %%ymm6, %%ymm5, %%ymm1\n"
            "vpshufd $177, %%ymm2, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm2, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm2, %%ymm6\n"
            "vpblendd $170, %%ymm6, %%ymm5, %%ymm2\n"
            "vpshufd $177, %%ymm3, %%ymm4\n"
            "vpminsd %%ymm4, %%ymm3, %%ymm5\n"
            "vpmaxsd %%ymm4, %%ymm3, %%ymm6\n"
            "vpblendd $170, %%ymm6, %%ymm5, %%ymm3\n"
            "vmovdqu %%ymm0, 0(%[data])\n"
            "vmovdqu %%ymm1, 32(%[data])\n"
            "vmovdqu %%ymm2, 64(%[data])\n"
            "vmovdqu %%ymm3, 96(%[data])\n"
            :
            : [data] "r"(data)
            : "ymm0", "ymm1", "ymm2", "ymm3", "ymm4", "ymm5", "ymm6", "memory"
        );
    }

    template <typename t>
    [[nodiscard]] inline auto integer_sort(t* data, std::size_t count) noexcept -> bool
    {
        if (count < 2u)
        {
            return true;
        }
        if constexpr (luna::pal::config::has_inline_asm && luna::pal::config::has_avx2
                      && std::is_same_v<t, std::int32_t>)
        {
            if (count == 32u)
            {
                network32(data);
                return true;
            }
        }
        if (count < 64u)
        {
            for (std::size_t i = 1u; i < count; ++i)
            {
                t value = data[i];
                std::size_t j = i;
                while (j > 0u && value < data[j - 1u])
                {
                    data[j] = data[j - 1u];
                    --j;
                }
                data[j] = value;
            }
            return true;
        }
        void* raw = luna::pal::heap_alloc(count * sizeof(t), alignof(t));
        if (raw == nullptr)
        {
            return false;
        }
        t* scratch = static_cast<t*>(raw);
        luna::pal::u64 varying = 0ull;
        luna::pal::u64 const first_k = integer_key(data[0u]);
        for (std::size_t i = 1u; i < count; ++i)
        {
            varying |= (first_k ^ integer_key(data[i]));
        }
        t* source = data;
        t* target = scratch;
        for (std::size_t pass = 0u; pass < sizeof(t); ++pass)
        {
            std::size_t const shift = pass * 8u;
            if (((varying >> shift) & 255ull) == 0ull)
            {
                continue;
            }
            std::size_t buckets[256u];
            for (std::size_t b = 0u; b < 256u; ++b)
            {
                buckets[b] = 0u;
            }
            for (std::size_t i = 0u; i < count; ++i)
            {
                ++buckets[(integer_key(source[i]) >> shift) & 255ull];
            }
            std::size_t total = 0u;
            for (std::size_t b = 0u; b < 256u; ++b)
            {
                std::size_t const sz = buckets[b];
                buckets[b] = total;
                total += sz;
            }
            for (std::size_t i = 0u; i < count; ++i)
            {
                t const val = source[i];
                target[buckets[(integer_key(val) >> shift) & 255ull]++] = val;
            }
            t* prev_ptr = source;
            source = target;
            target = prev_ptr;
        }
        if (source != data)
        {
            luna::pal::copy_bytes(data, source, count * sizeof(t));
        }
        luna::pal::heap_free(raw, alignof(t));
        return true;
    }

    template <typename iter, typename comp_t>
    constexpr void insertion_sort(iter first, iter last, comp_t& comp)
    {
        if (first == last)
        {
            return;
        }
        for (iter it = first + 1; it != last; ++it)
        {
            iter cur = it;
            while (cur != first && comp(*cur, *(cur - 1)))
            {
                std::ranges::iter_swap(cur, cur - 1);
                --cur;
            }
        }
    }

    template <typename iter, typename comp_t>
    constexpr void sift_down(iter first, std::size_t root, std::size_t count, comp_t& comp)
    {
        while (root < count / 2u)
        {
            std::size_t child = (root * 2u) + 1u;
            if (child + 1u < count
                && comp(
                    first[static_cast<std::ptrdiff_t>(child)],
                    first[static_cast<std::ptrdiff_t>(child + 1u)]
                ))
            {
                ++child;
            }
            if (!comp(
                first[static_cast<std::ptrdiff_t>(root)],
                first[static_cast<std::ptrdiff_t>(child)]
            ))
            {
                break;
            }
            std::ranges::iter_swap(
                first + static_cast<std::ptrdiff_t>(root),
                first + static_cast<std::ptrdiff_t>(child)
            );
            root = child;
        }
    }

    template <typename iter, typename comp_t>
    constexpr void heap_sort_impl(iter first, std::size_t count, comp_t& comp)
    {
        for (std::size_t i = count / 2u; i > 0u; --i)
        {
            sift_down(first, i - 1u, count, comp);
        }
        for (std::size_t end_i = count; end_i > 1u; --end_i)
        {
            std::ranges::iter_swap(first, first + static_cast<std::ptrdiff_t>(end_i - 1u));
            sift_down(first, 0u, end_i - 1u, comp);
        }
    }

    template <typename iter, typename comp_t>
    constexpr void inplace_merge_impl(iter first, iter middle, iter last, comp_t& comp)
    {
        if (first == middle || middle == last)
        {
            return;
        }
        auto const len1 = middle - first;
        auto const len2 = last - middle;
        if (len1 == 1 && len2 == 1)
        {
            if (comp(*middle, *first))
            {
                std::ranges::iter_swap(first, middle);
            }
            return;
        }
        iter first_cut = first;
        iter second_cut = middle;
        decltype(len1) len11 = 0;
        decltype(len1) len22 = 0;
        if (len1 > len2)
        {
            len11 = len1 / 2;
            first_cut = first + len11;
            second_cut = middle;
            auto cnt = len2;
            while (cnt > 0)
            {
                auto step = cnt / 2;
                iter m = second_cut + step;
                if (comp(*m, *first_cut))
                {
                    second_cut = m + 1;
                    cnt -= step + 1;
                }
                else
                {
                    cnt = step;
                }
            }
            len22 = second_cut - middle;
        }
        else
        {
            len22 = len2 / 2;
            second_cut = middle + len22;
            first_cut = first;
            auto cnt = len1;
            while (cnt > 0)
            {
                auto step = cnt / 2;
                iter m = first_cut + step;
                if (!comp(*second_cut, *m))
                {
                    first_cut = m + 1;
                    cnt -= step + 1;
                }
                else
                {
                    cnt = step;
                }
            }
            len11 = first_cut - first;
        }
        iter new_mid = first_cut;
        if (first_cut != middle && middle != second_cut)
        {
            iter p1 = first_cut;
            iter p2 = middle;
            while (p1 != p2 && p1 != --p2)
            {
                std::ranges::iter_swap(p1, p2);
                ++p1;
            }
            p1 = middle;
            p2 = second_cut;
            while (p1 != p2 && p1 != --p2)
            {
                std::ranges::iter_swap(p1, p2);
                ++p1;
            }
            p1 = first_cut;
            p2 = second_cut;
            while (p1 != p2 && p1 != --p2)
            {
                std::ranges::iter_swap(p1, p2);
                ++p1;
            }
            new_mid = first_cut + len22;
        }
        else if (first_cut == middle)
        {
            new_mid = second_cut;
        }
        inplace_merge_impl(first, first_cut, new_mid, comp);
        inplace_merge_impl(new_mid, second_cut, last, comp);
    }

    template <typename iter, typename comp_t>
    constexpr void merge_sort_impl(iter first, iter last, comp_t& comp)
    {
        auto const n = last - first;
        if (n <= 16)
        {
            insertion_sort(first, last, comp);
            return;
        }
        iter mid = first + (n / 2);
        merge_sort_impl(first, mid, comp);
        merge_sort_impl(mid, last, comp);
        inplace_merge_impl(first, mid, last, comp);
    }
}

export namespace std
{
    namespace ranges
    {
        template <typename i, typename f>
        struct in_fun_result
        {
            [[no_unique_address]] i in;
            [[no_unique_address]] f fun;

            template <typename i2, typename f2>
                requires convertible_to<i const&, i2> && convertible_to<f const&, f2>
            constexpr operator in_fun_result<i2, f2>() const&
            {
                return in_fun_result<i2, f2>(in, fun);
            }

            template <typename i2, typename f2>
                requires convertible_to<i, i2> && convertible_to<f, f2>
            constexpr operator in_fun_result<i2, f2>() &&
            {
                return in_fun_result<i2, f2>(std::move(in), std::move(fun));
            }
        };

        template <typename i1, typename i2>
        struct in_in_result
        {
            [[no_unique_address]] i1 in1;
            [[no_unique_address]] i2 in2;

            template <typename ii1, typename ii2>
                requires convertible_to<i1 const&, ii1> && convertible_to<i2 const&, ii2>
            constexpr operator in_in_result<ii1, ii2>() const&
            {
                return in_in_result<ii1, ii2>(in1, in2);
            }

            template <typename ii1, typename ii2>
                requires convertible_to<i1, ii1> && convertible_to<i2, ii2>
            constexpr operator in_in_result<ii1, ii2>() &&
            {
                return in_in_result<ii1, ii2>(std::move(in1), std::move(in2));
            }
        };

        template <typename i, typename o>
        struct in_out_result
        {
            [[no_unique_address]] i in;
            [[no_unique_address]] o out;

            template <typename i2, typename o2>
                requires convertible_to<i const&, i2> && convertible_to<o const&, o2>
            constexpr operator in_out_result<i2, o2>() const&
            {
                return in_out_result<i2, o2>(in, out);
            }

            template <typename i2, typename o2>
                requires convertible_to<i, i2> && convertible_to<o, o2>
            constexpr operator in_out_result<i2, o2>() &&
            {
                return in_out_result<i2, o2>(std::move(in), std::move(out));
            }
        };

        template <typename i1, typename i2, typename o>
        struct in_in_out_result
        {
            [[no_unique_address]] i1 in1;
            [[no_unique_address]] i2 in2;
            [[no_unique_address]] o out;
        };

        template <typename i, typename o1, typename o2>
        struct in_out_out_result
        {
            [[no_unique_address]] i in;
            [[no_unique_address]] o1 out1;
            [[no_unique_address]] o2 out2;
        };

        template <typename t>
        struct min_max_result
        {
            [[no_unique_address]] t min;
            [[no_unique_address]] t max;
        };

        template <typename i>
        struct in_found_result
        {
            [[no_unique_address]] i in;
            bool found = false;
        };

        template <typename i, typename t>
        struct in_value_result
        {
            [[no_unique_address]] i in;
            [[no_unique_address]] t value;
        };

        template <typename o, typename t>
        struct out_value_result
        {
            [[no_unique_address]] o out;
            [[no_unique_address]] t value;
        };
    }

    template <typename t>
    [[nodiscard]] constexpr auto min(t const& a, t const& b) -> t const&
    {
        return (b < a) ? b : a;
    }

    template <typename t, typename comp_t>
    [[nodiscard]] constexpr auto min(t const& a, t const& b, comp_t comp) -> t const&
    {
        return comp(b, a) ? b : a;
    }

    template <typename t>
    [[nodiscard]] constexpr auto min(initializer_list<t> il) -> t
    {
        t const* best = il.begin();
        for (t const* it = il.begin() + 1; it != il.end(); ++it)
        {
            if (*it < *best)
            {
                best = it;
            }
        }
        return *best;
    }

    template <typename t, typename comp_t>
    [[nodiscard]] constexpr auto min(initializer_list<t> il, comp_t comp) -> t
    {
        t const* best = il.begin();
        for (t const* it = il.begin() + 1; it != il.end(); ++it)
        {
            if (comp(*it, *best))
            {
                best = it;
            }
        }
        return *best;
    }

    template <typename t>
    [[nodiscard]] constexpr auto max(t const& a, t const& b) -> t const&
    {
        return (a < b) ? b : a;
    }

    template <typename t, typename comp_t>
    [[nodiscard]] constexpr auto max(t const& a, t const& b, comp_t comp) -> t const&
    {
        return comp(a, b) ? b : a;
    }

    template <typename t>
    [[nodiscard]] constexpr auto max(initializer_list<t> il) -> t
    {
        t const* best = il.begin();
        for (t const* it = il.begin() + 1; it != il.end(); ++it)
        {
            if (*best < *it)
            {
                best = it;
            }
        }
        return *best;
    }

    template <typename t, typename comp_t>
    [[nodiscard]] constexpr auto max(initializer_list<t> il, comp_t comp) -> t
    {
        t const* best = il.begin();
        for (t const* it = il.begin() + 1; it != il.end(); ++it)
        {
            if (comp(*best, *it))
            {
                best = it;
            }
        }
        return *best;
    }

    template <typename t>
    [[nodiscard]] constexpr auto minmax(t const& a, t const& b) -> pair<t const&, t const&>
    {
        return (b < a) ? pair<t const&, t const&>(b, a) : pair<t const&, t const&>(a, b);
    }

    template <typename t, typename comp_t>
    [[nodiscard]] constexpr auto minmax(
        t const& a,
        t const& b,
        comp_t comp
    ) -> pair<t const&, t const&>
    {
        return comp(b, a) ? pair<t const&, t const&>(b, a) : pair<t const&, t const&>(a, b);
    }

    template <typename t>
    [[nodiscard]] constexpr auto minmax(initializer_list<t> il) -> pair<t, t>
    {
        t lo = *il.begin();
        t hi = lo;
        for (t const* it = il.begin() + 1; it != il.end(); ++it)
        {
            if (*it < lo)
            {
                lo = *it;
            }
            if (hi < *it)
            {
                hi = *it;
            }
        }
        return pair<t, t>(lo, hi);
    }

    template <typename t, typename comp_t>
    [[nodiscard]] constexpr auto minmax(initializer_list<t> il, comp_t comp) -> pair<t, t>
    {
        t lo = *il.begin();
        t hi = lo;
        for (t const* it = il.begin() + 1; it != il.end(); ++it)
        {
            if (comp(*it, lo))
            {
                lo = *it;
            }
            if (comp(hi, *it))
            {
                hi = *it;
            }
        }
        return pair<t, t>(lo, hi);
    }

    template <typename t>
    [[nodiscard]] constexpr auto clamp(t const& v, t const& lo, t const& hi) -> t const&
    {
        return (v < lo) ? lo : (hi < v) ? hi : v;
    }

    template <typename t, typename comp_t>
    [[nodiscard]] constexpr auto clamp(
        t const& v,
        t const& lo,
        t const& hi,
        comp_t comp
    ) -> t const&
    {
        return comp(v, lo) ? lo : comp(hi, v) ? hi : v;
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto all_of(it first, it last, pred_t pred) -> bool
    {
        for (; first != last; ++first)
        {
            if (!pred(*first))
            {
                return false;
            }
        }
        return true;
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto any_of(it first, it last, pred_t pred) -> bool
    {
        for (; first != last; ++first)
        {
            if (pred(*first))
            {
                return true;
            }
        }
        return false;
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto none_of(it first, it last, pred_t pred) -> bool
    {
        return !std::any_of(first, last, pred);
    }

    template <typename it, typename fn_t>
    constexpr auto for_each(it first, it last, fn_t fn) -> fn_t
    {
        for (; first != last; ++first)
        {
            fn(*first);
        }
        return fn;
    }

    template <typename it, typename size_t_v, typename fn_t>
    constexpr auto for_each_n(it first, size_t_v n, fn_t fn) -> it
    {
        for (size_t_v i = 0; i < n; ++i, ++first)
        {
            fn(*first);
        }
        return first;
    }

    template <typename it, typename t = typename iterator_traits<it>::value_type>
    [[nodiscard]] constexpr auto find(it first, it last, t const& value) -> it
    {
        if !consteval
        {
            if constexpr (is_pointer_v<it>
                && luna::vectorize::equality_scalar<remove_cv_t<remove_pointer_t<it>>>
                && is_same_v<remove_cv_t<t>, remove_cv_t<remove_pointer_t<it>>>)
            {
                if (first != last)
                {
                    size_t const n = static_cast<size_t>(last - first);
                    return first + static_cast<ptrdiff_t>(
                        luna::vectorize::find_equal(first, n, static_cast<remove_cv_t<t>>(value))
                    );
                }
                return last;
            }
        }
        for (; first != last; ++first)
        {
            if (*first == value)
            {
                return first;
            }
        }
        return last;
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto find_if(it first, it last, pred_t pred) -> it
    {
        for (; first != last; ++first)
        {
            if (pred(*first))
            {
                return first;
            }
        }
        return last;
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto find_if_not(it first, it last, pred_t pred) -> it
    {
        for (; first != last; ++first)
        {
            if (!pred(*first))
            {
                return first;
            }
        }
        return last;
    }

    template <typename it, typename t = typename iterator_traits<it>::value_type>
    [[nodiscard]] constexpr auto count(it first, it last, t const& value)
        -> typename iterator_traits<it>::difference_type
    {
        if !consteval
        {
            if constexpr (is_pointer_v<it>
                && luna::vectorize::equality_scalar<remove_cv_t<remove_pointer_t<it>>>
                && is_same_v<remove_cv_t<t>, remove_cv_t<remove_pointer_t<it>>>)
            {
                if (first == last)
                {
                    return 0;
                }
                return static_cast<typename iterator_traits<it>::difference_type>(
                    luna::vectorize::count_equal(
                        first,
                        static_cast<size_t>(last - first),
                        static_cast<remove_cv_t<t>>(value)
                    )
                );
            }
        }
        typename iterator_traits<it>::difference_type n = 0;
        for (; first != last; ++first)
        {
            if (*first == value)
            {
                ++n;
            }
        }
        return n;
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto count_if(it first, it last, pred_t pred)
        -> typename iterator_traits<it>::difference_type
    {
        typename iterator_traits<it>::difference_type n = 0;
        for (; first != last; ++first)
        {
            if (pred(*first))
            {
                ++n;
            }
        }
        return n;
    }

    template <typename it1, typename it2>
    [[nodiscard]] constexpr auto mismatch(it1 first1, it1 last1, it2 first2) -> pair<it1, it2>
    {
        while (first1 != last1 && *first1 == *first2)
        {
            ++first1;
            ++first2;
        }
        return pair<it1, it2>(first1, first2);
    }

    template <typename it1, typename it2, typename pred_t>
    [[nodiscard]] constexpr auto mismatch(
        it1 first1,
        it1 last1,
        it2 first2,
        pred_t pred
    ) -> pair<it1, it2>
    {
        while (first1 != last1 && pred(*first1, *first2))
        {
            ++first1;
            ++first2;
        }
        return pair<it1, it2>(first1, first2);
    }

    template <typename it1, typename it2>
    [[nodiscard]] constexpr auto mismatch(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2
    ) -> pair<it1, it2>
    {
        while (first1 != last1 && first2 != last2 && *first1 == *first2)
        {
            ++first1;
            ++first2;
        }
        return pair<it1, it2>(first1, first2);
    }

    template <typename it1, typename it2, typename pred_t>
    [[nodiscard]] constexpr auto mismatch(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2,
        pred_t pred
    ) -> pair<it1, it2>
    {
        while (first1 != last1 && first2 != last2 && pred(*first1, *first2))
        {
            ++first1;
            ++first2;
        }
        return pair<it1, it2>(first1, first2);
    }

    template <typename it1, typename it2>
    [[nodiscard]] constexpr auto equal(it1 first1, it1 last1, it2 first2) -> bool
    {
        for (; first1 != last1; ++first1, ++first2)
        {
            if (!(*first1 == *first2))
            {
                return false;
            }
        }
        return true;
    }

    template <typename it1, typename it2, typename pred_t>
    [[nodiscard]] constexpr auto equal(it1 first1, it1 last1, it2 first2, pred_t pred) -> bool
    {
        for (; first1 != last1; ++first1, ++first2)
        {
            if (!pred(*first1, *first2))
            {
                return false;
            }
        }
        return true;
    }

    template <typename it1, typename it2>
    [[nodiscard]] constexpr auto equal(it1 first1, it1 last1, it2 first2, it2 last2) -> bool
    {
        for (; first1 != last1 && first2 != last2; ++first1, ++first2)
        {
            if (!(*first1 == *first2))
            {
                return false;
            }
        }
        return first1 == last1 && first2 == last2;
    }

    template <typename it1, typename it2, typename pred_t>
    [[nodiscard]] constexpr auto equal(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2,
        pred_t pred
    ) -> bool
    {
        for (; first1 != last1 && first2 != last2; ++first1, ++first2)
        {
            if (!pred(*first1, *first2))
            {
                return false;
            }
        }
        return first1 == last1 && first2 == last2;
    }

    template <typename it1, typename it2>
    [[nodiscard]] constexpr auto find_first_of(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2
    ) -> it1
    {
        for (; first1 != last1; ++first1)
        {
            for (it2 i = first2; i != last2; ++i)
            {
                if (*first1 == *i)
                {
                    return first1;
                }
            }
        }
        return last1;
    }

    template <typename it1, typename it2, typename pred_t>
    [[nodiscard]] constexpr auto find_first_of(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2,
        pred_t pred
    ) -> it1
    {
        for (; first1 != last1; ++first1)
        {
            for (it2 i = first2; i != last2; ++i)
            {
                if (pred(*first1, *i))
                {
                    return first1;
                }
            }
        }
        return last1;
    }

    template <typename it>
    [[nodiscard]] constexpr auto adjacent_find(it first, it last) -> it
    {
        if (first == last)
        {
            return last;
        }
        it next_it = first;
        ++next_it;
        for (; next_it != last; ++next_it, ++first)
        {
            if (*first == *next_it)
            {
                return first;
            }
        }
        return last;
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto adjacent_find(it first, it last, pred_t pred) -> it
    {
        if (first == last)
        {
            return last;
        }
        it next_it = first;
        ++next_it;
        for (; next_it != last; ++next_it, ++first)
        {
            if (pred(*first, *next_it))
            {
                return first;
            }
        }
        return last;
    }

    template <typename it1, typename it2>
    [[nodiscard]] constexpr auto search(it1 first1, it1 last1, it2 first2, it2 last2) -> it1
    {
        if (first2 == last2)
        {
            return first1;
        }
        for (; first1 != last1; ++first1)
        {
            it1 i1 = first1;
            it2 i2 = first2;
            while (i1 != last1 && i2 != last2 && *i1 == *i2)
            {
                ++i1;
                ++i2;
            }
            if (i2 == last2)
            {
                return first1;
            }
            if (i1 == last1)
            {
                return last1;
            }
        }
        return last1;
    }

    template <typename it1, typename it2, typename pred_t>
    [[nodiscard]] constexpr auto search(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2,
        pred_t pred
    ) -> it1
    {
        if (first2 == last2)
        {
            return first1;
        }
        for (; first1 != last1; ++first1)
        {
            it1 i1 = first1;
            it2 i2 = first2;
            while (i1 != last1 && i2 != last2 && pred(*i1, *i2))
            {
                ++i1;
                ++i2;
            }
            if (i2 == last2)
            {
                return first1;
            }
            if (i1 == last1)
            {
                return last1;
            }
        }
        return last1;
    }

    template <typename it, typename size_t_v, typename t = typename iterator_traits<it>::value_type>
    [[nodiscard]] constexpr auto search_n(
        it first,
        it last,
        size_t_v count_v,
        t const& value
    ) -> it
    {
        if (count_v <= 0)
        {
            return first;
        }
        for (; first != last; ++first)
        {
            if (*first == value)
            {
                it cur = first;
                size_t_v matched = 1;
                while (matched < count_v && ++cur != last && *cur == value)
                {
                    ++matched;
                }
                if (matched == count_v)
                {
                    return first;
                }
                if (cur == last)
                {
                    return last;
                }
                first = cur;
            }
        }
        return last;
    }

    template <typename it1, typename it2>
    [[nodiscard]] constexpr auto find_end(it1 first1, it1 last1, it2 first2, it2 last2) -> it1
    {
        if (first2 == last2)
        {
            return last1;
        }
        it1 result = last1;
        while (true)
        {
            it1 found = std::search(first1, last1, first2, last2);
            if (found == last1)
            {
                return result;
            }
            result = found;
            first1 = found;
            ++first1;
        }
    }

    template <typename it1, typename it2, typename pred_t>
    [[nodiscard]] constexpr auto find_end(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2,
        pred_t pred
    ) -> it1
    {
        if (first2 == last2)
        {
            return last1;
        }
        it1 result = last1;
        while (true)
        {
            it1 found = std::search(first1, last1, first2, last2, pred);
            if (found == last1)
            {
                return result;
            }
            result = found;
            first1 = found;
            ++first1;
        }
    }

    template <typename in_it, typename out_it>
    constexpr auto copy(in_it first, in_it last, out_it out) -> out_it
    {
        for (; first != last; ++first, ++out)
        {
            *out = *first;
        }
        return out;
    }

    template <typename in_it, typename size_t_v, typename out_it>
    constexpr auto copy_n(in_it first, size_t_v count_v, out_it out) -> out_it
    {
        for (size_t_v i = 0; i < count_v; ++i, ++first, ++out)
        {
            *out = *first;
        }
        return out;
    }

    template <typename in_it, typename out_it, typename pred_t>
    constexpr auto copy_if(in_it first, in_it last, out_it out, pred_t pred) -> out_it
    {
        for (; first != last; ++first)
        {
            if (pred(*first))
            {
                *out = *first;
                ++out;
            }
        }
        return out;
    }

    template <typename bidir_it1, typename bidir_it2>
    constexpr auto copy_backward(bidir_it1 first, bidir_it1 last, bidir_it2 d_last) -> bidir_it2
    {
        while (first != last)
        {
            *--d_last = *--last;
        }
        return d_last;
    }

    template <typename in_it, typename out_it>
    constexpr auto move(in_it first, in_it last, out_it out) -> out_it
    {
        for (; first != last; ++first, ++out)
        {
            *out = std::move(*first);
        }
        return out;
    }

    template <typename bidir_it1, typename bidir_it2>
    constexpr auto move_backward(bidir_it1 first, bidir_it1 last, bidir_it2 d_last) -> bidir_it2
    {
        while (first != last)
        {
            *--d_last = std::move(*--last);
        }
        return d_last;
    }

    template <typename it, typename t = typename iterator_traits<it>::value_type>
    constexpr void fill(it first, it last, t const& value)
    {
        for (; first != last; ++first)
        {
            *first = value;
        }
    }

    template <typename out_it, typename size_t_v, typename t = typename iterator_traits<out_it>::value_type>
    constexpr auto fill_n(out_it first, size_t_v count_v, t const& value) -> out_it
    {
        for (size_t_v i = 0; i < count_v; ++i, ++first)
        {
            *first = value;
        }
        return first;
    }

    template <typename in_it, typename out_it, typename unary_op>
    constexpr auto transform(in_it first, in_it last, out_it out, unary_op op) -> out_it
    {
        for (; first != last; ++first, ++out)
        {
            *out = op(*first);
        }
        return out;
    }

    template <typename in_it1, typename in_it2, typename out_it, typename binary_op>
    constexpr auto transform(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        out_it out,
        binary_op op
    ) -> out_it
    {
        for (; first1 != last1; ++first1, ++first2, ++out)
        {
            *out = op(*first1, *first2);
        }
        return out;
    }

    template <typename it, typename gen_t>
    constexpr void generate(it first, it last, gen_t gen)
    {
        for (; first != last; ++first)
        {
            *first = gen();
        }
    }

    template <typename out_it, typename size_t_v, typename gen_t>
    constexpr auto generate_n(out_it first, size_t_v count_v, gen_t gen) -> out_it
    {
        for (size_t_v i = 0; i < count_v; ++i, ++first)
        {
            *first = gen();
        }
        return first;
    }

    template <typename it, typename t = typename iterator_traits<it>::value_type>
    constexpr void replace(it first, it last, t const& old_val, t const& new_val)
    {
        for (; first != last; ++first)
        {
            if (*first == old_val)
            {
                *first = new_val;
            }
        }
    }

    template <typename it, typename pred_t, typename t = typename iterator_traits<it>::value_type>
    constexpr void replace_if(it first, it last, pred_t pred, t const& new_val)
    {
        for (; first != last; ++first)
        {
            if (pred(*first))
            {
                *first = new_val;
            }
        }
    }

    template <typename in_it, typename out_it, typename t = typename iterator_traits<in_it>::value_type>
    constexpr auto replace_copy(
        in_it first,
        in_it last,
        out_it out,
        t const& old_val,
        t const& new_val
    ) -> out_it
    {
        for (; first != last; ++first, ++out)
        {
            *out = (*first == old_val) ? new_val : *first;
        }
        return out;
    }

    template <
        typename in_it,
        typename out_it,
        typename pred_t,
        typename t = typename iterator_traits<in_it>::value_type
    >
    constexpr auto replace_copy_if(
        in_it first,
        in_it last,
        out_it out,
        pred_t pred,
        t const& new_val
    ) -> out_it
    {
        for (; first != last; ++first, ++out)
        {
            *out = pred(*first) ? new_val : *first;
        }
        return out;
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto remove_if(it first, it last, pred_t pred) -> it
    {
        it dst = first;
        for (; first != last; ++first)
        {
            if (!pred(*first))
            {
                if (dst != first)
                {
                    *dst = std::move(*first);
                }
                ++dst;
            }
        }
        return dst;
    }

    template <typename it, typename t = typename iterator_traits<it>::value_type>
    [[nodiscard]] constexpr auto remove(it first, it last, t const& val) -> it
    {
        it dst = first;
        for (; first != last; ++first)
        {
            if (!(*first == val))
            {
                if (dst != first)
                {
                    *dst = std::move(*first);
                }
                ++dst;
            }
        }
        return dst;
    }

    template <typename in_it, typename out_it, typename t = typename iterator_traits<in_it>::value_type>
    constexpr auto remove_copy(in_it first, in_it last, out_it out, t const& val) -> out_it
    {
        for (; first != last; ++first)
        {
            if (!(*first == val))
            {
                *out = *first;
                ++out;
            }
        }
        return out;
    }

    template <typename in_it, typename out_it, typename pred_t>
    constexpr auto remove_copy_if(in_it first, in_it last, out_it out, pred_t pred) -> out_it
    {
        for (; first != last; ++first)
        {
            if (!pred(*first))
            {
                *out = *first;
                ++out;
            }
        }
        return out;
    }

    template <typename it>
    [[nodiscard]] constexpr auto unique(it first, it last) -> it
    {
        if (first == last)
        {
            return last;
        }
        it dst = first;
        while (++first != last)
        {
            if (!(*dst == *first) && ++dst != first)
            {
                *dst = std::move(*first);
            }
        }
        return ++dst;
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto unique(it first, it last, pred_t pred) -> it
    {
        if (first == last)
        {
            return last;
        }
        it dst = first;
        while (++first != last)
        {
            if (!pred(*dst, *first) && ++dst != first)
            {
                *dst = std::move(*first);
            }
        }
        return ++dst;
    }

    template <typename in_it, typename out_it>
    constexpr auto unique_copy(in_it first, in_it last, out_it out) -> out_it
    {
        if (first == last)
        {
            return out;
        }
        auto val = *first;
        *out = val;
        ++out;
        while (++first != last)
        {
            if (!(val == *first))
            {
                val = *first;
                *out = val;
                ++out;
            }
        }
        return out;
    }

    template <typename it1, typename it2>
    constexpr void iter_swap(it1 a, it2 b)
    {
        ranges::iter_swap(a, b);
    }

    template <typename it1, typename it2>
    constexpr auto swap_ranges(it1 first1, it1 last1, it2 first2) -> it2
    {
        for (; first1 != last1; ++first1, ++first2)
        {
            ranges::iter_swap(first1, first2);
        }
        return first2;
    }

    template <typename bidir_it>
    constexpr void reverse(bidir_it first, bidir_it last)
    {
        while (first != last && first != --last)
        {
            ranges::iter_swap(first, last);
            ++first;
        }
    }

    template <typename bidir_it, typename out_it>
    constexpr auto reverse_copy(bidir_it first, bidir_it last, out_it out) -> out_it
    {
        while (first != last)
        {
            --last;
            *out = *last;
            ++out;
        }
        return out;
    }

    template <typename fwd_it>
    constexpr auto rotate(fwd_it first, fwd_it middle, fwd_it last) -> fwd_it
    {
        if (first == middle)
        {
            return last;
        }
        if (middle == last)
        {
            return first;
        }
        fwd_it write = first;
        fwd_it next_read = first;
        for (fwd_it read = middle; read != last; ++write, ++read)
        {
            if (write == next_read)
            {
                next_read = read;
            }
            ranges::iter_swap(write, read);
        }
        (void)std::rotate(write, next_read, last);
        return write;
    }

    template <typename fwd_it, typename out_it>
    constexpr auto rotate_copy(fwd_it first, fwd_it middle, fwd_it last, out_it out) -> out_it
    {
        out = std::copy(middle, last, out);
        return std::copy(first, middle, out);
    }

    template <typename fwd_it>
    constexpr auto shift_left(
        fwd_it first,
        fwd_it last,
        typename iterator_traits<fwd_it>::difference_type n
    ) -> fwd_it
    {
        if (n <= 0)
        {
            return last;
        }
        fwd_it mid = first;
        auto const rem = ranges::advance(mid, n, last);
        if (rem != 0 || mid == last)
        {
            return first;
        }
        return std::move(mid, last, first);
    }

    template <typename fwd_it>
    constexpr auto shift_right(
        fwd_it first,
        fwd_it last,
        typename iterator_traits<fwd_it>::difference_type n
    ) -> fwd_it
    {
        if (n <= 0)
        {
            return first;
        }
        auto const dist = std::distance(first, last);
        if (n >= dist)
        {
            return last;
        }
        fwd_it mid = first;
        std::advance(mid, dist - n);
        if constexpr (bidirectional_iterator<fwd_it> || is_pointer_v<fwd_it>)
        {
            return std::move_backward(first, mid, last);
        }
        else
        {
            fwd_it dst = first;
            std::advance(dst, n);
            return std::move(first, mid, dst);
        }
    }

    template <typename it, typename pred_t>
    [[nodiscard]] constexpr auto is_partitioned(it first, it last, pred_t pred) -> bool
    {
        while (first != last && pred(*first))
        {
            ++first;
        }
        while (first != last)
        {
            if (pred(*first))
            {
                return false;
            }
            ++first;
        }
        return true;
    }

    template <typename fwd_it, typename pred_t>
    constexpr auto partition(fwd_it first, fwd_it last, pred_t pred) -> fwd_it
    {
        while (first != last && pred(*first))
        {
            ++first;
        }
        if (first == last)
        {
            return first;
        }
        for (fwd_it i = next(first); i != last; ++i)
        {
            if (pred(*i))
            {
                ranges::iter_swap(i, first);
                ++first;
            }
        }
        return first;
    }

    template <typename in_it, typename out_it1, typename out_it2, typename pred_t>
    constexpr auto partition_copy(
        in_it first,
        in_it last,
        out_it1 out_true,
        out_it2 out_false,
        pred_t pred
    ) -> pair<out_it1, out_it2>
    {
        for (; first != last; ++first)
        {
            if (pred(*first))
            {
                *out_true = *first;
                ++out_true;
            }
            else
            {
                *out_false = *first;
                ++out_false;
            }
        }
        return pair<out_it1, out_it2>(out_true, out_false);
    }

    template <typename bidir_it, typename pred_t>
    constexpr auto stable_partition(bidir_it first, bidir_it last, pred_t pred) -> bidir_it
    {
        auto const n = std::distance(first, last);
        if (n == 0)
        {
            return first;
        }
        if (n == 1)
        {
            return pred(*first) ? last : first;
        }
        bidir_it mid = first;
        std::advance(mid, n / 2);
        bidir_it left = std::stable_partition(first, mid, pred);
        bidir_it right = std::stable_partition(mid, last, pred);
        return std::rotate(left, mid, right);
    }

    template <typename fwd_it, typename pred_t>
    [[nodiscard]] constexpr auto partition_point(fwd_it first, fwd_it last, pred_t pred) -> fwd_it
    {
        auto n = std::distance(first, last);
        while (n > 0)
        {
            auto half = n / 2;
            fwd_it mid = first;
            std::advance(mid, half);
            if (pred(*mid))
            {
                first = ++mid;
                n -= half + 1;
            }
            else
            {
                n = half;
            }
        }
        return first;
    }

    template <typename fwd_it, typename comp_t>
    [[nodiscard]] constexpr auto is_sorted_until(fwd_it first, fwd_it last, comp_t comp) -> fwd_it
    {
        if (first == last)
        {
            return last;
        }
        fwd_it next_it = first;
        while (++next_it != last)
        {
            if (comp(*next_it, *first))
            {
                return next_it;
            }
            first = next_it;
        }
        return last;
    }

    template <typename fwd_it>
    [[nodiscard]] constexpr auto is_sorted_until(fwd_it first, fwd_it last) -> fwd_it
    {
        return std::is_sorted_until(first, last, less<>());
    }

    template <typename fwd_it, typename comp_t>
    [[nodiscard]] constexpr auto is_sorted(fwd_it first, fwd_it last, comp_t comp) -> bool
    {
        return std::is_sorted_until(first, last, comp) == last;
    }

    template <typename fwd_it>
    [[nodiscard]] constexpr auto is_sorted(fwd_it first, fwd_it last) -> bool
    {
        return std::is_sorted_until(first, last) == last;
    }

    template <typename rand_it, typename comp_t>
    constexpr void sort(rand_it first, rand_it last, comp_t comp)
    {
        if (first == last)
        {
            return;
        }
        if !consteval
        {
            using val_t = remove_cv_t<typename iterator_traits<rand_it>::value_type>;
            if constexpr (is_pointer_v<rand_it>
                && is_integral_v<val_t>
                && !is_same_v<val_t, bool>
                && (is_same_v<comp_t, less<>> || is_same_v<comp_t, less<val_t>>))
            {
                if (luna::algo::detail::integer_sort(first, static_cast<size_t>(last - first)))
                {
                    return;
                }
            }
        }
        // Keep template instantiation finite even when the compiler evaluates
        // the comparator at compile time.
        const size_t count = static_cast<size_t>(last - first);
        if (count <= 16u)
        {
            luna::algo::detail::insertion_sort(first, last, comp);
        }
        else
        {
            luna::algo::detail::heap_sort_impl(first, count, comp);
        }

    }

    template <typename rand_it>
    constexpr void sort(rand_it first, rand_it last)
    {
        std::sort(first, last, less<>());
    }

    template <typename exec_policy, typename rand_it, typename comp_t = less<>>
        requires execution::is_execution_policy_v<remove_cvref_t<exec_policy>>
    void sort(exec_policy&&, rand_it first, rand_it last, comp_t comp = comp_t())
    {
        std::sort(first, last, comp);
    }

    template <typename rand_it, typename comp_t>
    constexpr void stable_sort(rand_it first, rand_it last, comp_t comp)
    {
        luna::algo::detail::merge_sort_impl(first, last, comp);
    }

    template <typename rand_it>
    constexpr void stable_sort(rand_it first, rand_it last)
    {
        std::stable_sort(first, last, less<>());
    }

    template <typename exec_policy, typename rand_it, typename comp_t = less<>>
        requires execution::is_execution_policy_v<remove_cvref_t<exec_policy>>
    void stable_sort(exec_policy&&, rand_it first, rand_it last, comp_t comp = comp_t())
    {
        std::stable_sort(first, last, comp);
    }

    template <typename rand_it, typename comp_t>
    constexpr void partial_sort(rand_it first, rand_it middle, rand_it last, comp_t comp)
    {
        if (first == middle)
        {
            return;
        }
        std::sort(first, last, comp);
    }

    template <typename rand_it>
    constexpr void partial_sort(rand_it first, rand_it middle, rand_it last)
    {
        std::partial_sort(first, middle, last, less<>());
    }

    template <typename in_it, typename rand_it, typename comp_t>
    constexpr auto partial_sort_copy(
        in_it first,
        in_it last,
        rand_it d_first,
        rand_it d_last,
        comp_t comp
    ) -> rand_it
    {
        if (d_first == d_last || first == last)
        {
            return d_first;
        }
        rand_it d_end = d_first;
        for (; first != last && d_end != d_last; ++first, ++d_end)
        {
            *d_end = *first;
        }
        std::sort(d_first, d_end, comp);
        for (; first != last; ++first)
        {
            rand_it max_it = d_end - 1;
            if (comp(*first, *max_it))
            {
                *max_it = *first;
                rand_it cur = max_it;
                while (cur != d_first && comp(*cur, *(cur - 1)))
                {
                    ranges::iter_swap(cur, cur - 1);
                    --cur;
                }
            }
        }
        return d_end;
    }

    template <typename in_it, typename rand_it>
    constexpr auto partial_sort_copy(
        in_it first,
        in_it last,
        rand_it d_first,
        rand_it d_last
    ) -> rand_it
    {
        return std::partial_sort_copy(first, last, d_first, d_last, less<>());
    }

    template <typename rand_it, typename comp_t>
    constexpr void nth_element(rand_it first, rand_it nth, rand_it last, comp_t comp)
    {
        if (first == last || nth == last)
        {
            return;
        }
        std::sort(first, last, comp);
    }

    template <typename rand_it>
    constexpr void nth_element(rand_it first, rand_it nth, rand_it last)
    {
        std::nth_element(first, nth, last, less<>());
    }

    template <
        typename fwd_it,
        typename t = typename iterator_traits<fwd_it>::value_type,
        typename comp_t
    >
    [[nodiscard]] constexpr auto lower_bound(
        fwd_it first,
        fwd_it last,
        t const& value,
        comp_t comp
    ) -> fwd_it
    {
        auto count_v = std::distance(first, last);
        while (count_v > 0)
        {
            auto step = count_v / 2;
            fwd_it mid = first;
            std::advance(mid, step);
            if (comp(*mid, value))
            {
                first = ++mid;
                count_v -= step + 1;
            }
            else
            {
                count_v = step;
            }
        }
        return first;
    }

    template <typename fwd_it, typename t = typename iterator_traits<fwd_it>::value_type>
    [[nodiscard]] constexpr auto lower_bound(fwd_it first, fwd_it last, t const& value) -> fwd_it
    {
        return std::lower_bound(first, last, value, less<>());
    }

    template <
        typename fwd_it,
        typename t = typename iterator_traits<fwd_it>::value_type,
        typename comp_t
    >
    [[nodiscard]] constexpr auto upper_bound(
        fwd_it first,
        fwd_it last,
        t const& value,
        comp_t comp
    ) -> fwd_it
    {
        auto count_v = std::distance(first, last);
        while (count_v > 0)
        {
            auto step = count_v / 2;
            fwd_it mid = first;
            std::advance(mid, step);
            if (!comp(value, *mid))
            {
                first = ++mid;
                count_v -= step + 1;
            }
            else
            {
                count_v = step;
            }
        }
        return first;
    }

    template <typename fwd_it, typename t = typename iterator_traits<fwd_it>::value_type>
    [[nodiscard]] constexpr auto upper_bound(fwd_it first, fwd_it last, t const& value) -> fwd_it
    {
        return std::upper_bound(first, last, value, less<>());
    }

    template <
        typename fwd_it,
        typename t = typename iterator_traits<fwd_it>::value_type,
        typename comp_t
    >
    [[nodiscard]] constexpr auto equal_range(
        fwd_it first,
        fwd_it last,
        t const& value,
        comp_t comp
    ) -> pair<fwd_it, fwd_it>
    {
        fwd_it lo = std::lower_bound(first, last, value, comp);
        fwd_it hi = std::upper_bound(lo, last, value, comp);
        return pair<fwd_it, fwd_it>(lo, hi);
    }

    template <typename fwd_it, typename t = typename iterator_traits<fwd_it>::value_type>
    [[nodiscard]] constexpr auto equal_range(
        fwd_it first,
        fwd_it last,
        t const& value
    ) -> pair<fwd_it, fwd_it>
    {
        return std::equal_range(first, last, value, less<>());
    }

    template <
        typename fwd_it,
        typename t = typename iterator_traits<fwd_it>::value_type,
        typename comp_t
    >
    [[nodiscard]] constexpr auto binary_search(
        fwd_it first,
        fwd_it last,
        t const& value,
        comp_t comp
    ) -> bool
    {
        fwd_it it = std::lower_bound(first, last, value, comp);
        return it != last && !comp(value, *it);
    }

    template <typename fwd_it, typename t = typename iterator_traits<fwd_it>::value_type>
    [[nodiscard]] constexpr auto binary_search(
        fwd_it first,
        fwd_it last,
        t const& value
    ) -> bool
    {
        return std::binary_search(first, last, value, less<>());
    }

    template <typename in_it1, typename in_it2, typename out_it, typename comp_t>
    constexpr auto merge(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out,
        comp_t comp
    ) -> out_it
    {
        while (first1 != last1 && first2 != last2)
        {
            if (comp(*first2, *first1))
            {
                *out = *first2;
                ++first2;
            }
            else
            {
                *out = *first1;
                ++first1;
            }
            ++out;
        }
        out = std::copy(first1, last1, out);
        return std::copy(first2, last2, out);
    }

    template <typename in_it1, typename in_it2, typename out_it>
    constexpr auto merge(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out
    ) -> out_it
    {
        return std::merge(first1, last1, first2, last2, out, less<>());
    }

    template <typename bidir_it, typename comp_t>
    constexpr void inplace_merge(bidir_it first, bidir_it middle, bidir_it last, comp_t comp)
    {
        luna::algo::detail::inplace_merge_impl(first, middle, last, comp);
    }

    template <typename bidir_it>
    constexpr void inplace_merge(bidir_it first, bidir_it middle, bidir_it last)
    {
        std::inplace_merge(first, middle, last, less<>());
    }

    template <typename in_it1, typename in_it2, typename comp_t>
    [[nodiscard]] constexpr auto includes(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        comp_t comp
    ) -> bool
    {
        for (; first2 != last2; ++first1)
        {
            if (first1 == last1 || comp(*first2, *first1))
            {
                return false;
            }
            if (!comp(*first1, *first2))
            {
                ++first2;
            }
        }
        return true;
    }

    template <typename in_it1, typename in_it2>
    [[nodiscard]] constexpr auto includes(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2
    ) -> bool
    {
        return std::includes(first1, last1, first2, last2, less<>());
    }

    template <typename in_it1, typename in_it2, typename out_it, typename comp_t>
    constexpr auto set_union(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out,
        comp_t comp
    ) -> out_it
    {
        for (; first1 != last1; ++out)
        {
            if (first2 == last2)
            {
                return std::copy(first1, last1, out);
            }
            if (comp(*first2, *first1))
            {
                *out = *first2;
                ++first2;
            }
            else
            {
                *out = *first1;
                if (!comp(*first1, *first2))
                {
                    ++first2;
                }
                ++first1;
            }
        }
        return std::copy(first2, last2, out);
    }

    template <typename in_it1, typename in_it2, typename out_it>
    constexpr auto set_union(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out
    ) -> out_it
    {
        return std::set_union(first1, last1, first2, last2, out, less<>());
    }

    template <typename in_it1, typename in_it2, typename out_it, typename comp_t>
    constexpr auto set_intersection(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out,
        comp_t comp
    ) -> out_it
    {
        while (first1 != last1 && first2 != last2)
        {
            if (comp(*first1, *first2))
            {
                ++first1;
            }
            else
            {
                if (!comp(*first2, *first1))
                {
                    *out = *first1;
                    ++out;
                    ++first1;
                }
                ++first2;
            }
        }
        return out;
    }

    template <typename in_it1, typename in_it2, typename out_it>
    constexpr auto set_intersection(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out
    ) -> out_it
    {
        return std::set_intersection(first1, last1, first2, last2, out, less<>());
    }

    template <typename in_it1, typename in_it2, typename out_it, typename comp_t>
    constexpr auto set_difference(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out,
        comp_t comp
    ) -> out_it
    {
        while (first1 != last1)
        {
            if (first2 == last2)
            {
                return std::copy(first1, last1, out);
            }
            if (comp(*first1, *first2))
            {
                *out = *first1;
                ++out;
                ++first1;
            }
            else
            {
                if (!comp(*first2, *first1))
                {
                    ++first1;
                }
                ++first2;
            }
        }
        return out;
    }

    template <typename in_it1, typename in_it2, typename out_it>
    constexpr auto set_difference(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out
    ) -> out_it
    {
        return std::set_difference(first1, last1, first2, last2, out, less<>());
    }

    template <typename in_it1, typename in_it2, typename out_it, typename comp_t>
    constexpr auto set_symmetric_difference(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out,
        comp_t comp
    ) -> out_it
    {
        while (first1 != last1)
        {
            if (first2 == last2)
            {
                return std::copy(first1, last1, out);
            }
            if (comp(*first1, *first2))
            {
                *out = *first1;
                ++out;
                ++first1;
            }
            else
            {
                if (comp(*first2, *first1))
                {
                    *out = *first2;
                    ++out;
                }
                else
                {
                    ++first1;
                }
                ++first2;
            }
        }
        return std::copy(first2, last2, out);
    }

    template <typename in_it1, typename in_it2, typename out_it>
    constexpr auto set_symmetric_difference(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        out_it out
    ) -> out_it
    {
        return std::set_symmetric_difference(first1, last1, first2, last2, out, less<>());
    }

    template <typename rand_it, typename comp_t>
    [[nodiscard]] constexpr auto is_heap_until(rand_it first, rand_it last, comp_t comp) -> rand_it
    {
        auto const n = last - first;
        for (decltype(last - first) child = 1; child < n; ++child)
        {
            auto const parent = (child - 1) / 2;
            if (comp(first[parent], first[child]))
            {
                return first + child;
            }
        }
        return last;
    }

    template <typename rand_it>
    [[nodiscard]] constexpr auto is_heap_until(rand_it first, rand_it last) -> rand_it
    {
        return std::is_heap_until(first, last, less<>());
    }

    template <typename rand_it, typename comp_t>
    [[nodiscard]] constexpr auto is_heap(rand_it first, rand_it last, comp_t comp) -> bool
    {
        return std::is_heap_until(first, last, comp) == last;
    }

    template <typename rand_it>
    [[nodiscard]] constexpr auto is_heap(rand_it first, rand_it last) -> bool
    {
        return std::is_heap_until(first, last) == last;
    }

    template <typename rand_it, typename comp_t>
    constexpr void make_heap(rand_it first, rand_it last, comp_t comp)
    {
        size_t const n = static_cast<size_t>(last - first);
        for (size_t i = n / 2u; i > 0u; --i)
        {
            luna::algo::detail::sift_down(first, i - 1u, n, comp);
        }
    }

    template <typename rand_it>
    constexpr void make_heap(rand_it first, rand_it last)
    {
        std::make_heap(first, last, less<>());
    }

    template <typename rand_it, typename comp_t>
    constexpr void push_heap(rand_it first, rand_it last, comp_t comp)
    {
        auto child = last - first - 1;
        while (child > 0)
        {
            auto parent = (child - 1) / 2;
            if (!comp(first[parent], first[child]))
            {
                break;
            }
            ranges::iter_swap(first + parent, first + child);
            child = parent;
        }
    }

    template <typename rand_it>
    constexpr void push_heap(rand_it first, rand_it last)
    {
        std::push_heap(first, last, less<>());
    }

    template <typename rand_it, typename comp_t>
    constexpr void pop_heap(rand_it first, rand_it last, comp_t comp)
    {
        auto const n = last - first;
        if (n <= 1)
        {
            return;
        }
        ranges::iter_swap(first, last - 1);
        luna::algo::detail::sift_down(first, 0u, static_cast<size_t>(n - 1), comp);
    }

    template <typename rand_it>
    constexpr void pop_heap(rand_it first, rand_it last)
    {
        std::pop_heap(first, last, less<>());
    }

    template <typename rand_it, typename comp_t>
    constexpr void sort_heap(rand_it first, rand_it last, comp_t comp)
    {
        while (last - first > 1)
        {
            std::pop_heap(first, last, comp);
            --last;
        }
    }

    template <typename rand_it>
    constexpr void sort_heap(rand_it first, rand_it last)
    {
        std::sort_heap(first, last, less<>());
    }

    template <typename fwd_it, typename comp_t>
    [[nodiscard]] constexpr auto min_element(fwd_it first, fwd_it last, comp_t comp) -> fwd_it
    {
        if (first == last)
        {
            return last;
        }
        fwd_it best = first;
        while (++first != last)
        {
            if (comp(*first, *best))
            {
                best = first;
            }
        }
        return best;
    }

    template <typename fwd_it>
    [[nodiscard]] constexpr auto min_element(fwd_it first, fwd_it last) -> fwd_it
    {
        return std::min_element(first, last, less<>());
    }

    template <typename fwd_it, typename comp_t>
    [[nodiscard]] constexpr auto max_element(fwd_it first, fwd_it last, comp_t comp) -> fwd_it
    {
        if (first == last)
        {
            return last;
        }
        fwd_it best = first;
        while (++first != last)
        {
            if (comp(*best, *first))
            {
                best = first;
            }
        }
        return best;
    }

    template <typename fwd_it>
    [[nodiscard]] constexpr auto max_element(fwd_it first, fwd_it last) -> fwd_it
    {
        return std::max_element(first, last, less<>());
    }

    template <typename fwd_it, typename comp_t>
    [[nodiscard]] constexpr auto minmax_element(
        fwd_it first,
        fwd_it last,
        comp_t comp
    ) -> pair<fwd_it, fwd_it>
    {
        fwd_it min_it = first;
        fwd_it max_it = first;
        if (first == last || ++first == last)
        {
            return pair<fwd_it, fwd_it>(min_it, max_it);
        }
        if (comp(*first, *min_it))
        {
            min_it = first;
        }
        else
        {
            max_it = first;
        }
        while (++first != last)
        {
            fwd_it i = first;
            if (++first == last)
            {
                if (comp(*i, *min_it))
                {
                    min_it = i;
                }
                else if (!comp(*i, *max_it))
                {
                    max_it = i;
                }
                break;
            }
            if (comp(*first, *i))
            {
                if (comp(*first, *min_it))
                {
                    min_it = first;
                }
                if (!comp(*i, *max_it))
                {
                    max_it = i;
                }
            }
            else
            {
                if (comp(*i, *min_it))
                {
                    min_it = i;
                }
                if (!comp(*first, *max_it))
                {
                    max_it = first;
                }
            }
        }
        return pair<fwd_it, fwd_it>(min_it, max_it);
    }

    template <typename fwd_it>
    [[nodiscard]] constexpr auto minmax_element(
        fwd_it first,
        fwd_it last
    ) -> pair<fwd_it, fwd_it>
    {
        return std::minmax_element(first, last, less<>());
    }

    template <typename in_it1, typename in_it2, typename comp_t>
    [[nodiscard]] constexpr auto lexicographical_compare(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        comp_t comp
    ) -> bool
    {
        for (; first1 != last1 && first2 != last2; ++first1, ++first2)
        {
            if (comp(*first1, *first2))
            {
                return true;
            }
            if (comp(*first2, *first1))
            {
                return false;
            }
        }
        return (first1 == last1) && (first2 != last2);
    }

    template <typename in_it1, typename in_it2>
    [[nodiscard]] constexpr auto lexicographical_compare(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2
    ) -> bool
    {
        return std::lexicographical_compare(first1, last1, first2, last2, less<>());
    }

    template <typename in_it1, typename in_it2, typename cmp_t = compare_three_way>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    [[nodiscard]] constexpr auto lexicographical_compare_three_way(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        in_it2 last2,
        cmp_t comp = cmp_t()
    )
    {
        for (; first1 != last1 && first2 != last2; ++first1, ++first2)
        {
            auto c = comp(*first1, *first2);
            if (c != 0)
            {
                return c;
            }
        }
        return (first1 != last1) ? strong_ordering::greater
            : (first2 != last2) ? strong_ordering::less
            : strong_ordering::equal;
    }

    template <typename bidir_it, typename comp_t>
    constexpr auto next_permutation(bidir_it first, bidir_it last, comp_t comp) -> bool
    {
        if (first == last)
        {
            return false;
        }
        bidir_it i = last;
        if (first == --i)
        {
            return false;
        }
        while (true)
        {
            bidir_it i1 = i;
            if (comp(*--i, *i1))
            {
                bidir_it i2 = last;
                while (!comp(*i, *--i2))
                {
                }
                ranges::iter_swap(i, i2);
                std::reverse(i1, last);
                return true;
            }
            if (i == first)
            {
                std::reverse(first, last);
                return false;
            }
        }
    }

    template <typename bidir_it>
    constexpr auto next_permutation(bidir_it first, bidir_it last) -> bool
    {
        return std::next_permutation(first, last, less<>());
    }

    template <typename bidir_it, typename comp_t>
    constexpr auto prev_permutation(bidir_it first, bidir_it last, comp_t comp) -> bool
    {
        if (first == last)
        {
            return false;
        }
        bidir_it i = last;
        if (first == --i)
        {
            return false;
        }
        while (true)
        {
            bidir_it i1 = i;
            if (comp(*i1, *--i))
            {
                bidir_it i2 = last;
                while (!comp(*--i2, *i))
                {
                }
                ranges::iter_swap(i, i2);
                std::reverse(i1, last);
                return true;
            }
            if (i == first)
            {
                std::reverse(first, last);
                return false;
            }
        }
    }

    template <typename bidir_it>
    constexpr auto prev_permutation(bidir_it first, bidir_it last) -> bool
    {
        return std::prev_permutation(first, last, less<>());
    }

    template <typename fwd_it1, typename fwd_it2, typename pred_t>
    [[nodiscard]] constexpr auto is_permutation(
        fwd_it1 first1,
        fwd_it1 last1,
        fwd_it2 first2,
        pred_t pred
    ) -> bool
    {
        pair<fwd_it1, fwd_it2> mis = std::mismatch(first1, last1, first2, pred);
        first1 = mis.first;
        first2 = mis.second;
        if (first1 == last1)
        {
            return true;
        }
        fwd_it2 last2 = first2;
        std::advance(last2, std::distance(first1, last1));
        for (fwd_it1 i = first1; i != last1; ++i)
        {
            bool seen = false;
            for (fwd_it1 k = first1; k != i; ++k)
            {
                if (pred(*k, *i))
                {
                    seen = true;
                    break;
                }
            }
            if (seen)
            {
                continue;
            }
            auto cnt2 = std::count_if(
                first2,
                last2,
                [&](auto const& x)
                {
                    return pred(*i, x);
                }
            );
            if (cnt2 == 0)
            {
                return false;
            }
            auto cnt1 = std::count_if(
                i,
                last1,
                [&](auto const& x)
                {
                    return pred(*i, x);
                }
            );
            if (cnt1 != cnt2)
            {
                return false;
            }
        }
        return true;
    }

    template <typename fwd_it1, typename fwd_it2>
    [[nodiscard]] constexpr auto is_permutation(
        fwd_it1 first1,
        fwd_it1 last1,
        fwd_it2 first2
    ) -> bool
    {
        return std::is_permutation(first1, last1, first2, equal_to<>());
    }

    template <typename fwd_it, typename t = typename iterator_traits<fwd_it>::value_type>
    constexpr void iota(fwd_it first, fwd_it last, t value)
    {
        for (; first != last; ++first, ++value)
        {
            *first = value;
        }
    }

    template <typename in_it, typename t>
    [[nodiscard]] constexpr auto accumulate(in_it first, in_it last, t init) -> t
    {
        for (; first != last; ++first)
        {
            init = std::move(init) + *first;
        }
        return init;
    }

    template <typename in_it, typename t, typename binary_op>
    [[nodiscard]] constexpr auto accumulate(in_it first, in_it last, t init, binary_op op) -> t
    {
        for (; first != last; ++first)
        {
            init = op(std::move(init), *first);
        }
        return init;
    }

    template <typename in_it, typename t, typename binary_op>
    [[nodiscard]] constexpr auto reduce(in_it first, in_it last, t init, binary_op op) -> t
    {
        return std::accumulate(first, last, std::move(init), op);
    }

    template <typename in_it, typename t>
    [[nodiscard]] constexpr auto reduce(in_it first, in_it last, t init) -> t
    {
        return std::accumulate(first, last, std::move(init));
    }

    template <typename in_it>
    [[nodiscard]] constexpr auto reduce(in_it first, in_it last)
        -> typename iterator_traits<in_it>::value_type
    {
        using val_t = typename iterator_traits<in_it>::value_type;
        return std::reduce(first, last, val_t());
    }

    template <typename exec_policy, typename in_it, typename t, typename binary_op>
        requires execution::is_execution_policy_v<remove_cvref_t<exec_policy>>
    [[nodiscard]] auto reduce(exec_policy&&, in_it first, in_it last, t init, binary_op op) -> t
    {
        return std::reduce(first, last, std::move(init), op);
    }

    template <typename exec_policy, typename in_it, typename t>
        requires execution::is_execution_policy_v<remove_cvref_t<exec_policy>>
    [[nodiscard]] auto reduce(exec_policy&&, in_it first, in_it last, t init) -> t
    {
        return std::reduce(first, last, std::move(init));
    }

    template <typename in_it1, typename in_it2, typename t>
    [[nodiscard]] constexpr auto inner_product(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        t init
    ) -> t
    {
        for (; first1 != last1; ++first1, ++first2)
        {
            init = std::move(init) + ((*first1) * (*first2));
        }
        return init;
    }

    template <typename in_it1, typename in_it2, typename t, typename op1, typename op2>
    [[nodiscard]] constexpr auto inner_product(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        t init,
        op1 bin_op1,
        op2 bin_op2
    ) -> t
    {
        for (; first1 != last1; ++first1, ++first2)
        {
            init = bin_op1(std::move(init), bin_op2(*first1, *first2));
        }
        return init;
    }

    template <typename in_it1, typename in_it2, typename t, typename reduce_op, typename trans_op>
    [[nodiscard]] constexpr auto transform_reduce(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        t init,
        reduce_op red_op,
        trans_op tr_op
    ) -> t
    {
        for (; first1 != last1; ++first1, ++first2)
        {
            init = red_op(std::move(init), tr_op(*first1, *first2));
        }
        return init;
    }

    template <typename in_it1, typename in_it2, typename t>
    [[nodiscard]] constexpr auto transform_reduce(
        in_it1 first1,
        in_it1 last1,
        in_it2 first2,
        t init
    ) -> t
    {
        return std::inner_product(first1, last1, first2, std::move(init));
    }

    template <typename in_it, typename t, typename reduce_op, typename trans_op>
    [[nodiscard]] constexpr auto transform_reduce(
        in_it first,
        in_it last,
        t init,
        reduce_op red_op,
        trans_op tr_op
    ) -> t
    {
        for (; first != last; ++first)
        {
            init = red_op(std::move(init), tr_op(*first));
        }
        return init;
    }

    template <typename in_it, typename out_it>
    constexpr auto partial_sum(in_it first, in_it last, out_it out) -> out_it
    {
        if (first == last)
        {
            return out;
        }
        auto acc = *first;
        *out = acc;
        while (++first != last)
        {
            acc = std::move(acc) + *first;
            *++out = acc;
        }
        return ++out;
    }

    template <typename in_it, typename out_it, typename binary_op>
    constexpr auto partial_sum(in_it first, in_it last, out_it out, binary_op op) -> out_it
    {
        if (first == last)
        {
            return out;
        }
        auto acc = *first;
        *out = acc;
        while (++first != last)
        {
            acc = op(std::move(acc), *first);
            *++out = acc;
        }
        return ++out;
    }

    template <typename in_it, typename out_it, typename binary_op, typename t>
    constexpr auto inclusive_scan(
        in_it first,
        in_it last,
        out_it out,
        binary_op op,
        t init
    ) -> out_it
    {
        for (; first != last; ++first, ++out)
        {
            init = op(std::move(init), *first);
            *out = init;
        }
        return out;
    }

    template <typename in_it, typename out_it, typename binary_op>
    constexpr auto inclusive_scan(in_it first, in_it last, out_it out, binary_op op) -> out_it
    {
        return std::partial_sum(first, last, out, op);
    }

    template <typename in_it, typename out_it>
    constexpr auto inclusive_scan(in_it first, in_it last, out_it out) -> out_it
    {
        return std::partial_sum(first, last, out);
    }

    template <typename in_it, typename out_it, typename t, typename binary_op = plus<>>
    constexpr auto exclusive_scan(
        in_it first,
        in_it last,
        out_it out,
        t init,
        binary_op op = binary_op()
    ) -> out_it
    {
        for (; first != last; ++first, ++out)
        {
            t next_val = op(init, *first);
            *out = std::move(init);
            init = std::move(next_val);
        }
        return out;
    }

    template <typename in_it, typename out_it, typename binary_op, typename unary_op, typename t>
    constexpr auto transform_inclusive_scan(
        in_it first,
        in_it last,
        out_it out,
        binary_op bop,
        unary_op uop,
        t init
    ) -> out_it
    {
        for (; first != last; ++first, ++out)
        {
            init = bop(std::move(init), uop(*first));
            *out = init;
        }
        return out;
    }

    template <typename in_it, typename out_it, typename binary_op, typename unary_op>
    constexpr auto transform_inclusive_scan(
        in_it first,
        in_it last,
        out_it out,
        binary_op bop,
        unary_op uop
    ) -> out_it
    {
        if (first == last)
        {
            return out;
        }
        auto acc = uop(*first);
        *out = acc;
        while (++first != last)
        {
            acc = bop(std::move(acc), uop(*first));
            *++out = acc;
        }
        return ++out;
    }

    template <typename in_it, typename out_it, typename t, typename binary_op, typename unary_op>
    constexpr auto transform_exclusive_scan(
        in_it first,
        in_it last,
        out_it out,
        t init,
        binary_op bop,
        unary_op uop
    ) -> out_it
    {
        for (; first != last; ++first, ++out)
        {
            t next_val = bop(init, uop(*first));
            *out = std::move(init);
            init = std::move(next_val);
        }
        return out;
    }

    template <typename in_it, typename out_it, typename binary_op>
    constexpr auto adjacent_difference(
        in_it first,
        in_it last,
        out_it out,
        binary_op op
    ) -> out_it
    {
        if (first == last)
        {
            return out;
        }
        auto acc = *first;
        *out = acc;
        while (++first != last)
        {
            auto val = *first;
            *++out = op(val, acc);
            acc = std::move(val);
        }
        return ++out;
    }

    template <typename in_it, typename out_it>
    constexpr auto adjacent_difference(in_it first, in_it last, out_it out) -> out_it
    {
        return std::adjacent_difference(first, last, out, minus<>());
    }

    template <integral m, integral n>
    [[nodiscard]] constexpr auto gcd(m a_in, n b_in) noexcept -> common_type_t<m, n>
    {
        using r_t = common_type_t<m, n>;
        using u_t = make_unsigned_t<r_t>;
        u_t a = a_in < 0
            ? static_cast<u_t>(0) - static_cast<u_t>(a_in)
            : static_cast<u_t>(a_in);
        u_t b = b_in < 0
            ? static_cast<u_t>(0) - static_cast<u_t>(b_in)
            : static_cast<u_t>(b_in);
        while (b != 0u)
        {
            u_t t = a % b;
            a = b;
            b = t;
        }
        return static_cast<r_t>(a);
    }

    template <integral m, integral n>
    [[nodiscard]] constexpr auto lcm(m a_in, n b_in) noexcept -> common_type_t<m, n>
    {
        using r_t = common_type_t<m, n>;
        if (a_in == 0 || b_in == 0)
        {
            return r_t(0);
        }
        using u_t = make_unsigned_t<r_t>;
        u_t a = a_in < 0
            ? static_cast<u_t>(0) - static_cast<u_t>(a_in)
            : static_cast<u_t>(a_in);
        u_t b = b_in < 0
            ? static_cast<u_t>(0) - static_cast<u_t>(b_in)
            : static_cast<u_t>(b_in);
        u_t g = static_cast<u_t>(std::gcd(a, b));
        return static_cast<r_t>((a / g) * b);
    }

    template <integral t>
    [[nodiscard]] constexpr auto midpoint(t a, t b) noexcept -> t
    {
        using u_t = make_unsigned_t<t>;
        int sign = 1;
        u_t m = static_cast<u_t>(a);
        u_t n = static_cast<u_t>(b);
        if (a > b)
        {
            sign = -1;
            m = static_cast<u_t>(b);
            n = static_cast<u_t>(a);
        }
        u_t const diff = n - m;
        return static_cast<t>(
            a + static_cast<t>(sign * static_cast<make_signed_t<u_t>>(diff / 2u))
        );
    }

    template <typename t>
        requires is_floating_point_v<t>
    [[nodiscard]] constexpr auto midpoint(t a, t b) noexcept -> t
    {
        t const lo = numeric_limits<t>::min() * t(2);
        t const hi = numeric_limits<t>::max() / t(2);
        t const abs_a = a < t(0) ? -a : a;
        t const abs_b = b < t(0) ? -b : b;
        if (abs_a <= hi && abs_b <= hi)
        {
            return (a + b) / t(2);
        }
        if (abs_a < lo)
        {
            return a + b / t(2);
        }
        if (abs_b < lo)
        {
            return a / t(2) + b;
        }
        return a / t(2) + b / t(2);
    }

    template <typename t>
    [[nodiscard]] constexpr auto midpoint(t* a, t* b) noexcept -> t*
    {
        return a + ((b - a) / 2);
    }

    template <integral t>
        requires (!is_same_v<remove_cv_t<t>, bool>)
    [[nodiscard]] constexpr auto add_sat(t x, t y) noexcept -> t
    {
        t out = 0;
        if (__builtin_add_overflow(x, y, &out))
        {
            if constexpr (is_signed_v<t>)
            {
                return y < 0 ? numeric_limits<t>::min() : numeric_limits<t>::max();
            }
            else
            {
                return numeric_limits<t>::max();
            }
        }
        return out;
    }

    template <integral t>
        requires (!is_same_v<remove_cv_t<t>, bool>)
    [[nodiscard]] constexpr auto sub_sat(t x, t y) noexcept -> t
    {
        t out = 0;
        if (__builtin_sub_overflow(x, y, &out))
        {
            if constexpr (is_signed_v<t>)
            {
                return y > 0 ? numeric_limits<t>::min() : numeric_limits<t>::max();
            }
            else
            {
                return numeric_limits<t>::min();
            }
        }
        return out;
    }

    template <integral t>
        requires (!is_same_v<remove_cv_t<t>, bool>)
    [[nodiscard]] constexpr auto mul_sat(t x, t y) noexcept -> t
    {
        t out = 0;
        if (__builtin_mul_overflow(x, y, &out))
        {
            if constexpr (is_signed_v<t>)
            {
                bool const neg = (x < 0) != (y < 0);
                return neg ? numeric_limits<t>::min() : numeric_limits<t>::max();
            }
            else
            {
                return numeric_limits<t>::max();
            }
        }
        return out;
    }

    template <integral t>
        requires (!is_same_v<remove_cv_t<t>, bool>)
    [[nodiscard]] constexpr auto div_sat(t x, t y) noexcept -> t
    {
        if constexpr (is_signed_v<t>)
        {
            if (x == numeric_limits<t>::min() && y == t(-1))
            {
                return numeric_limits<t>::max();
            }
        }
        return static_cast<t>(x / y);
    }

    template <integral to_t, integral from_t>
        requires (!is_same_v<remove_cv_t<to_t>, bool>)
        && (!is_same_v<remove_cv_t<from_t>, bool>)
    [[nodiscard]] constexpr auto saturate_cast(from_t x) noexcept -> to_t
    {
        if constexpr (is_signed_v<from_t> && is_signed_v<to_t>)
        {
            if (x < static_cast<from_t>(numeric_limits<to_t>::min())
                && sizeof(from_t) >= sizeof(to_t))
            {
                return numeric_limits<to_t>::min();
            }
            if (x > static_cast<from_t>(numeric_limits<to_t>::max())
                && sizeof(from_t) >= sizeof(to_t))
            {
                return numeric_limits<to_t>::max();
            }
            return static_cast<to_t>(x);
        }
        else if constexpr (is_signed_v<from_t> && is_unsigned_v<to_t>)
        {
            if (x < 0)
            {
                return to_t(0);
            }
            using u_from = make_unsigned_t<from_t>;
            u_from const ux = static_cast<u_from>(x);
            if constexpr (sizeof(u_from) > sizeof(to_t))
            {
                if (ux > static_cast<u_from>(numeric_limits<to_t>::max()))
                {
                    return numeric_limits<to_t>::max();
                }
            }
            return static_cast<to_t>(ux);
        }
        else if constexpr (is_unsigned_v<from_t> && is_signed_v<to_t>)
        {
            using u_to = make_unsigned_t<to_t>;
            if (x > static_cast<from_t>(numeric_limits<to_t>::max())
                && sizeof(from_t) >= sizeof(u_to))
            {
                return numeric_limits<to_t>::max();
            }
            if constexpr (sizeof(from_t) < sizeof(to_t))
            {
                return static_cast<to_t>(x);
            }
            if (x > static_cast<u_to>(numeric_limits<to_t>::max()))
            {
                return numeric_limits<to_t>::max();
            }
            return static_cast<to_t>(x);
        }
        else
        {
            if constexpr (sizeof(from_t) > sizeof(to_t))
            {
                if (x > static_cast<from_t>(numeric_limits<to_t>::max()))
                {
                    return numeric_limits<to_t>::max();
                }
            }
            return static_cast<to_t>(x);
        }
    }

    template <integral t>
    [[nodiscard]] constexpr auto saturating_add(t x, t y) noexcept -> t
    {
        return std::add_sat(x, y);
    }

    template <integral t>
    [[nodiscard]] constexpr auto saturating_sub(t x, t y) noexcept -> t
    {
        return std::sub_sat(x, y);
    }

    template <integral t>
    [[nodiscard]] constexpr auto saturating_mul(t x, t y) noexcept -> t
    {
        return std::mul_sat(x, y);
    }

    template <integral t>
    [[nodiscard]] constexpr auto saturating_div(t x, t y) noexcept -> t
    {
        return std::div_sat(x, y);
    }

    template <integral to_t, integral from_t>
    [[nodiscard]] constexpr auto saturating_cast(from_t x) noexcept -> to_t
    {
        return std::saturate_cast<to_t>(x);
    }

    namespace ranges
    {
        namespace detail_alg
        {
            struct all_of_fn
            {
                template <input_range r, typename proj_t = identity,
                    indirect_unary_predicate<projected<iterator_t<r>, proj_t>> pred_t>
                constexpr auto operator()(r&& rng, pred_t pred, proj_t proj = proj_t()) const -> bool
                {
                    auto it = ranges::begin(rng);
                    auto last = ranges::end(rng);
                    for (; it != last; ++it)
                    {
                        if (!invoke(pred, invoke(proj, *it)))
                        {
                            return false;
                        }
                    }
                    return true;
                }
            };

            struct any_of_fn
            {
                template <input_range r, typename proj_t = identity,
                    indirect_unary_predicate<projected<iterator_t<r>, proj_t>> pred_t>
                constexpr auto operator()(r&& rng, pred_t pred, proj_t proj = proj_t()) const -> bool
                {
                    auto it = ranges::begin(rng);
                    auto last = ranges::end(rng);
                    for (; it != last; ++it)
                    {
                        if (invoke(pred, invoke(proj, *it)))
                        {
                            return true;
                        }
                    }
                    return false;
                }
            };

            struct none_of_fn
            {
                template <input_range r, typename proj_t = identity,
                    indirect_unary_predicate<projected<iterator_t<r>, proj_t>> pred_t>
                constexpr auto operator()(r&& rng, pred_t pred, proj_t proj = proj_t()) const -> bool
                {
                    return !any_of_fn()(rng, pred, proj);
                }
            };

            struct for_each_fn
            {
                template <input_range r, typename proj_t = identity, typename fn_t>
                constexpr auto operator()(r&& rng, fn_t fn, proj_t proj = proj_t()) const
                    -> in_fun_result<borrowed_iterator_t<r>, fn_t>
                {
                    auto it = ranges::begin(rng);
                    auto last = ranges::end(rng);
                    for (; it != last; ++it)
                    {
                        invoke(fn, invoke(proj, *it));
                    }
                    if constexpr (borrowed_range<r>)
                    {
                        return in_fun_result<iterator_t<r>, fn_t>(std::move(it), std::move(fn));
                    }
                    else
                    {
                        return in_fun_result<dangling, fn_t>(dangling(), std::move(fn));
                    }
                }
            };

            struct find_fn
            {
                template <
                    input_iterator it_t,
                    sentinel_for<it_t> sent_t,
                    typename proj_t = identity,
                    typename t = iter_value_t<it_t>
                >
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    t const& value,
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    for (; first != last; ++first)
                    {
                        if (invoke(proj, *first) == value)
                        {
                            return first;
                        }
                    }
                    return first;
                }

                template <
                    input_range r,
                    typename proj_t = identity,
                    typename t = range_value_t<r>
                >
                constexpr auto operator()(r&& rng, t const& value, proj_t proj = proj_t()) const
                    -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), value, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct find_if_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename pred_t>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    pred_t pred,
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    for (; first != last; ++first)
                    {
                        if (invoke(pred, invoke(proj, *first)))
                        {
                            return first;
                        }
                    }
                    return first;
                }

                template <input_range r, typename proj_t = identity, typename pred_t>
                constexpr auto operator()(r&& rng, pred_t pred, proj_t proj = proj_t()) const
                    -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), pred, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct find_if_not_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename pred_t>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    pred_t pred,
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    for (; first != last; ++first)
                    {
                        if (!invoke(pred, invoke(proj, *first)))
                        {
                            return first;
                        }
                    }
                    return first;
                }

                template <input_range r, typename proj_t = identity, typename pred_t>
                constexpr auto operator()(r&& rng, pred_t pred, proj_t proj = proj_t()) const
                    -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), pred, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct find_last_fn
            {
                template <forward_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename t = iter_value_t<it_t>>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    t const& value,
                    proj_t proj = proj_t()
                ) const -> subrange<it_t>
                {
                    bool found = false;
                    it_t best = first;
                    for (; first != last; ++first)
                    {
                        if (invoke(proj, *first) == value)
                        {
                            best = first;
                            found = true;
                        }
                    }
                    if (!found)
                    {
                        return subrange<it_t>(first, first);
                    }
                    return subrange<it_t>(best, first);
                }

                template <forward_range r, typename proj_t = identity,
                    typename t = range_value_t<r>>
                constexpr auto operator()(r&& rng, t const& value, proj_t proj = proj_t()) const
                    -> borrowed_subrange_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), value, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct find_last_if_fn
            {
                template <forward_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename pred_t>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    pred_t pred,
                    proj_t proj = proj_t()
                ) const -> subrange<it_t>
                {
                    bool found = false;
                    it_t best = first;
                    for (; first != last; ++first)
                    {
                        if (invoke(pred, invoke(proj, *first)))
                        {
                            best = first;
                            found = true;
                        }
                    }
                    if (!found)
                    {
                        return subrange<it_t>(first, first);
                    }
                    return subrange<it_t>(best, first);
                }

                template <forward_range r, typename proj_t = identity, typename pred_t>
                constexpr auto operator()(r&& rng, pred_t pred, proj_t proj = proj_t()) const
                    -> borrowed_subrange_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), pred, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct find_last_if_not_fn
            {
                template <forward_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename pred_t>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    pred_t pred,
                    proj_t proj = proj_t()
                ) const -> subrange<it_t>
                {
                    return find_last_if_fn()(
                        first,
                        last,
                        [&](auto&& x)
                        {
                            return !invoke(pred, forward<decltype(x)>(x));
                        },
                        proj
                    );
                }

                template <forward_range r, typename proj_t = identity, typename pred_t>
                constexpr auto operator()(r&& rng, pred_t pred, proj_t proj = proj_t()) const
                    -> borrowed_subrange_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), pred, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct count_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename t = iter_value_t<it_t>>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    t const& value,
                    proj_t proj = proj_t()
                ) const -> iter_difference_t<it_t>
                {
                    iter_difference_t<it_t> n = 0;
                    for (; first != last; ++first)
                    {
                        if (invoke(proj, *first) == value)
                        {
                            ++n;
                        }
                    }
                    return n;
                }

                template <input_range r, typename proj_t = identity, typename t = range_value_t<r>>
                constexpr auto operator()(r&& rng, t const& value, proj_t proj = proj_t()) const
                    -> range_difference_t<r>
                {
                    return (*this)(ranges::begin(rng), ranges::end(rng), value, proj);
                }
            };

            struct count_if_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename pred_t>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    pred_t pred,
                    proj_t proj = proj_t()
                ) const -> iter_difference_t<it_t>
                {
                    iter_difference_t<it_t> n = 0;
                    for (; first != last; ++first)
                    {
                        if (invoke(pred, invoke(proj, *first)))
                        {
                            ++n;
                        }
                    }
                    return n;
                }

                template <input_range r, typename proj_t = identity, typename pred_t>
                constexpr auto operator()(r&& rng, pred_t pred, proj_t proj = proj_t()) const
                    -> range_difference_t<r>
                {
                    return (*this)(ranges::begin(rng), ranges::end(rng), pred, proj);
                }
            };

            struct equal_fn
            {
                template <
                    input_iterator it1,
                    sentinel_for<it1> s1,
                    input_iterator it2,
                    sentinel_for<it2> s2,
                    typename pred_t = equal_to<>,
                    typename p1 = identity,
                    typename p2 = identity
                >
                constexpr auto operator()(
                    it1 first1,
                    s1 last1,
                    it2 first2,
                    s2 last2,
                    pred_t pred = pred_t(),
                    p1 proj1 = p1(),
                    p2 proj2 = p2()
                ) const -> bool
                {
                    for (; first1 != last1 && first2 != last2; ++first1, ++first2)
                    {
                        if (!invoke(pred, invoke(proj1, *first1), invoke(proj2, *first2)))
                        {
                            return false;
                        }
                    }
                    return first1 == last1 && first2 == last2;
                }

                template <
                    input_range r1,
                    input_range r2,
                    typename pred_t = equal_to<>,
                    typename p1 = identity,
                    typename p2 = identity
                >
                constexpr auto operator()(
                    r1&& rng1,
                    r2&& rng2,
                    pred_t pred = pred_t(),
                    p1 proj1 = p1(),
                    p2 proj2 = p2()
                ) const -> bool
                {
                    return (*this)(
                        ranges::begin(rng1),
                        ranges::end(rng1),
                        ranges::begin(rng2),
                        ranges::end(rng2),
                        pred,
                        proj1,
                        proj2
                    );
                }
            };

            struct contains_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename t = iter_value_t<it_t>>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    t const& value,
                    proj_t proj = proj_t()
                ) const -> bool
                {
                    return find_fn()(first, last, value, proj) != last;
                }

                template <input_range r, typename proj_t = identity, typename t = range_value_t<r>>
                constexpr auto operator()(r&& rng, t const& value, proj_t proj = proj_t()) const
                    -> bool
                {
                    return (*this)(ranges::begin(rng), ranges::end(rng), value, proj);
                }
            };

            struct contains_subrange_fn
            {
                template <
                    forward_iterator it1,
                    sentinel_for<it1> s1,
                    forward_iterator it2,
                    sentinel_for<it2> s2,
                    typename pred_t = equal_to<>,
                    typename p1 = identity,
                    typename p2 = identity
                >
                constexpr auto operator()(
                    it1 first1,
                    s1 last1,
                    it2 first2,
                    s2 last2,
                    pred_t pred = pred_t(),
                    p1 proj1 = p1(),
                    p2 proj2 = p2()
                ) const -> bool
                {
                    if (first2 == last2)
                    {
                        return true;
                    }
                    for (; first1 != last1; ++first1)
                    {
                        it1 i1 = first1;
                        it2 i2 = first2;
                        while (i1 != last1 && i2 != last2
                            && invoke(pred, invoke(proj1, *i1), invoke(proj2, *i2)))
                        {
                            ++i1;
                            ++i2;
                        }
                        if (i2 == last2)
                        {
                            return true;
                        }
                        if (i1 == last1)
                        {
                            return false;
                        }
                    }
                    return false;
                }

                template <
                    forward_range r1,
                    forward_range r2,
                    typename pred_t = equal_to<>,
                    typename p1 = identity,
                    typename p2 = identity
                >
                constexpr auto operator()(
                    r1&& rng1,
                    r2&& rng2,
                    pred_t pred = pred_t(),
                    p1 proj1 = p1(),
                    p2 proj2 = p2()
                ) const -> bool
                {
                    return (*this)(
                        ranges::begin(rng1),
                        ranges::end(rng1),
                        ranges::begin(rng2),
                        ranges::end(rng2),
                        pred,
                        proj1,
                        proj2
                    );
                }
            };

            struct starts_with_fn
            {
                template <
                    input_iterator it1,
                    sentinel_for<it1> s1,
                    input_iterator it2,
                    sentinel_for<it2> s2,
                    typename pred_t = equal_to<>,
                    typename p1 = identity,
                    typename p2 = identity
                >
                constexpr auto operator()(
                    it1 first1,
                    s1 last1,
                    it2 first2,
                    s2 last2,
                    pred_t pred = pred_t(),
                    p1 proj1 = p1(),
                    p2 proj2 = p2()
                ) const -> bool
                {
                    for (; first2 != last2; ++first1, ++first2)
                    {
                        if (first1 == last1
                            || !invoke(pred, invoke(proj1, *first1), invoke(proj2, *first2)))
                        {
                            return false;
                        }
                    }
                    return true;
                }

                template <
                    input_range r1,
                    input_range r2,
                    typename pred_t = equal_to<>,
                    typename p1 = identity,
                    typename p2 = identity
                >
                constexpr auto operator()(
                    r1&& rng1,
                    r2&& rng2,
                    pred_t pred = pred_t(),
                    p1 proj1 = p1(),
                    p2 proj2 = p2()
                ) const -> bool
                {
                    return (*this)(
                        ranges::begin(rng1),
                        ranges::end(rng1),
                        ranges::begin(rng2),
                        ranges::end(rng2),
                        pred,
                        proj1,
                        proj2
                    );
                }
            };

            struct ends_with_fn
            {
                template <
                    input_iterator it1,
                    sentinel_for<it1> s1,
                    input_iterator it2,
                    sentinel_for<it2> s2,
                    typename pred_t = equal_to<>,
                    typename p1 = identity,
                    typename p2 = identity
                >
                constexpr auto operator()(
                    it1 first1,
                    s1 last1,
                    it2 first2,
                    s2 last2,
                    pred_t pred = pred_t(),
                    p1 proj1 = p1(),
                    p2 proj2 = p2()
                ) const -> bool
                {
                    auto const n1 = ranges::distance(first1, last1);
                    auto const n2 = ranges::distance(first2, last2);
                    if (n2 > n1)
                    {
                        return false;
                    }
                    ranges::advance(first1, n1 - n2);
                    return equal_fn()(first1, last1, first2, last2, pred, proj1, proj2);
                }

                template <
                    input_range r1,
                    input_range r2,
                    typename pred_t = equal_to<>,
                    typename p1 = identity,
                    typename p2 = identity
                >
                constexpr auto operator()(
                    r1&& rng1,
                    r2&& rng2,
                    pred_t pred = pred_t(),
                    p1 proj1 = p1(),
                    p2 proj2 = p2()
                ) const -> bool
                {
                    return (*this)(
                        ranges::begin(rng1),
                        ranges::end(rng1),
                        ranges::begin(rng2),
                        ranges::end(rng2),
                        pred,
                        proj1,
                        proj2
                    );
                }
            };

            struct copy_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t, weakly_incrementable out_t>
                constexpr auto operator()(it_t first, sent_t last, out_t out) const
                    -> in_out_result<it_t, out_t>
                {
                    for (; first != last; ++first, ++out)
                    {
                        *out = *first;
                    }
                    return in_out_result<it_t, out_t>(std::move(first), std::move(out));
                }

                template <input_range r, weakly_incrementable out_t>
                constexpr auto operator()(r&& rng, out_t out) const
                    -> in_out_result<borrowed_iterator_t<r>, out_t>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), std::move(out));
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return in_out_result<dangling, out_t>(dangling(), std::move(res.out));
                    }
                }
            };

            struct fill_fn
            {
                template <typename out_t, sentinel_for<out_t> sent_t,
                    typename t = iter_value_t<out_t>>
                constexpr auto operator()(out_t first, sent_t last, t const& val) const -> out_t
                {
                    for (; first != last; ++first)
                    {
                        *first = val;
                    }
                    return first;
                }

                template <typename r, typename t = range_value_t<r>>
                constexpr auto operator()(r&& rng, t const& val) const -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), val);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct transform_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t,
                    weakly_incrementable out_t, typename fn_t, typename proj_t = identity>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    out_t out,
                    fn_t op,
                    proj_t proj = proj_t()
                ) const -> in_out_result<it_t, out_t>
                {
                    for (; first != last; ++first, ++out)
                    {
                        *out = invoke(op, invoke(proj, *first));
                    }
                    return in_out_result<it_t, out_t>(std::move(first), std::move(out));
                }

                template <input_range r, weakly_incrementable out_t, typename fn_t,
                    typename proj_t = identity>
                constexpr auto operator()(
                    r&& rng,
                    out_t out,
                    fn_t op,
                    proj_t proj = proj_t()
                ) const -> in_out_result<borrowed_iterator_t<r>, out_t>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), std::move(out), op, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return in_out_result<dangling, out_t>(dangling(), std::move(res.out));
                    }
                }
            };

            struct reverse_fn
            {
                template <bidirectional_iterator it_t, sentinel_for<it_t> sent_t>
                constexpr auto operator()(it_t first, sent_t last) const -> it_t
                {
                    it_t last_it = ranges::next(first, last);
                    std::reverse(first, last_it);
                    return last_it;
                }

                template <bidirectional_range r>
                constexpr auto operator()(r&& rng) const -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng));
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct sort_fn
            {
                template <random_access_iterator it_t, sentinel_for<it_t> sent_t,
                    typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    it_t last_it = ranges::next(first, last);
                    if constexpr (is_same_v<proj_t, identity>)
                    {
                        std::sort(first, last_it, comp);
                    }
                    else
                    {
                        std::sort(
                            first,
                            last_it,
                            [&](auto const& a, auto const& b)
                            {
                                return invoke(comp, invoke(proj, a), invoke(proj, b));
                            }
                        );
                    }
                    return last_it;
                }

                template <random_access_range r, typename comp_t = less<>,
                    typename proj_t = identity>
                constexpr auto operator()(
                    r&& rng,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), comp, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }

                template <typename exec_policy, random_access_range r,
                    typename comp_t = less<>, typename proj_t = identity>
                    requires execution::is_execution_policy_v<remove_cvref_t<exec_policy>>
                auto operator()(
                    exec_policy&&,
                    r&& rng,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> borrowed_iterator_t<r>
                {
                    return (*this)(forward<r>(rng), comp, proj);
                }

                template <typename exec_policy, random_access_iterator it_t,
                    sentinel_for<it_t> sent_t, typename comp_t = less<>,
                    typename proj_t = identity>
                    requires execution::is_execution_policy_v<remove_cvref_t<exec_policy>>
                auto operator()(
                    exec_policy&&,
                    it_t first,
                    sent_t last,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    return (*this)(first, last, comp, proj);
                }
            };

            struct stable_sort_fn
            {
                template <random_access_iterator it_t, sentinel_for<it_t> sent_t,
                    typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    it_t last_it = ranges::next(first, last);
                    std::stable_sort(
                        first,
                        last_it,
                        [&](auto const& a, auto const& b)
                        {
                            return invoke(comp, invoke(proj, a), invoke(proj, b));
                        }
                    );
                    return last_it;
                }

                template <random_access_range r, typename comp_t = less<>,
                    typename proj_t = identity>
                constexpr auto operator()(
                    r&& rng,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), comp, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct lower_bound_fn
            {
                template <forward_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename comp_t = less<>,
                    typename t = iter_value_t<it_t>>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    t const& value,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    auto count_v = ranges::distance(first, last);
                    while (count_v > 0)
                    {
                        auto step = count_v / 2;
                        it_t mid = ranges::next(first, step);
                        if (invoke(comp, invoke(proj, *mid), value))
                        {
                            first = ++mid;
                            count_v -= step + 1;
                        }
                        else
                        {
                            count_v = step;
                        }
                    }
                    return first;
                }

                template <forward_range r, typename proj_t = identity,
                    typename comp_t = less<>, typename t = range_value_t<r>>
                constexpr auto operator()(
                    r&& rng,
                    t const& value,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), value, comp, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct upper_bound_fn
            {
                template <forward_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename comp_t = less<>,
                    typename t = iter_value_t<it_t>>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    t const& value,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    auto count_v = ranges::distance(first, last);
                    while (count_v > 0)
                    {
                        auto step = count_v / 2;
                        it_t mid = ranges::next(first, step);
                        if (!invoke(comp, value, invoke(proj, *mid)))
                        {
                            first = ++mid;
                            count_v -= step + 1;
                        }
                        else
                        {
                            count_v = step;
                        }
                    }
                    return first;
                }

                template <forward_range r, typename proj_t = identity,
                    typename comp_t = less<>, typename t = range_value_t<r>>
                constexpr auto operator()(
                    r&& rng,
                    t const& value,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), value, comp, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct binary_search_fn
            {
                template <forward_iterator it_t, sentinel_for<it_t> sent_t,
                    typename proj_t = identity, typename comp_t = less<>,
                    typename t = iter_value_t<it_t>>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    t const& value,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> bool
                {
                    it_t it = lower_bound_fn()(first, last, value, comp, proj);
                    return it != last && !invoke(comp, value, invoke(proj, *it));
                }

                template <forward_range r, typename proj_t = identity,
                    typename comp_t = less<>, typename t = range_value_t<r>>
                constexpr auto operator()(
                    r&& rng,
                    t const& value,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> bool
                {
                    return (*this)(ranges::begin(rng), ranges::end(rng), value, comp, proj);
                }
            };

            struct min_fn
            {
                template <typename t, typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    t const& a,
                    t const& b,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> t const&
                {
                    return invoke(comp, invoke(proj, b), invoke(proj, a)) ? b : a;
                }

                template <input_range r, typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    r&& rng,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> range_value_t<r>
                {
                    auto it = ranges::begin(rng);
                    auto last = ranges::end(rng);
                    range_value_t<r> best = *it;
                    while (++it != last)
                    {
                        if (invoke(comp, invoke(proj, *it), invoke(proj, best)))
                        {
                            best = *it;
                        }
                    }
                    return best;
                }
            };

            struct max_fn
            {
                template <typename t, typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    t const& a,
                    t const& b,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> t const&
                {
                    return invoke(comp, invoke(proj, a), invoke(proj, b)) ? b : a;
                }

                template <input_range r, typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    r&& rng,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> range_value_t<r>
                {
                    auto it = ranges::begin(rng);
                    auto last = ranges::end(rng);
                    range_value_t<r> best = *it;
                    while (++it != last)
                    {
                        if (invoke(comp, invoke(proj, best), invoke(proj, *it)))
                        {
                            best = *it;
                        }
                    }
                    return best;
                }
            };

            struct clamp_fn
            {
                template <typename t, typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    t const& v,
                    t const& lo,
                    t const& hi,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> t const&
                {
                    if (invoke(comp, invoke(proj, v), invoke(proj, lo)))
                    {
                        return lo;
                    }
                    if (invoke(comp, invoke(proj, hi), invoke(proj, v)))
                    {
                        return hi;
                    }
                    return v;
                }
            };

            struct min_element_fn
            {
                template <forward_iterator it_t, sentinel_for<it_t> sent_t,
                    typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    if (first == last)
                    {
                        return first;
                    }
                    it_t best = first;
                    while (++first != last)
                    {
                        if (invoke(comp, invoke(proj, *first), invoke(proj, *best)))
                        {
                            best = first;
                        }
                    }
                    return best;
                }

                template <forward_range r, typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    r&& rng,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), comp, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct max_element_fn
            {
                template <forward_iterator it_t, sentinel_for<it_t> sent_t,
                    typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> it_t
                {
                    if (first == last)
                    {
                        return first;
                    }
                    it_t best = first;
                    while (++first != last)
                    {
                        if (invoke(comp, invoke(proj, *best), invoke(proj, *first)))
                        {
                            best = first;
                        }
                    }
                    return best;
                }

                template <forward_range r, typename comp_t = less<>, typename proj_t = identity>
                constexpr auto operator()(
                    r&& rng,
                    comp_t comp = comp_t(),
                    proj_t proj = proj_t()
                ) const -> borrowed_iterator_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), comp, proj);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct fold_left_with_iter_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t, typename t, typename fn_t>
                constexpr auto operator()(it_t first, sent_t last, t init, fn_t f) const
                {
                    using u_t = decay_t<invoke_result_t<fn_t&, t, iter_reference_t<it_t>>>;
                    u_t acc = std::move(init);
                    for (; first != last; ++first)
                    {
                        acc = invoke(f, std::move(acc), *first);
                    }
                    return in_value_result<it_t, u_t>(std::move(first), std::move(acc));
                }

                template <input_range r, typename t, typename fn_t>
                constexpr auto operator()(r&& rng, t init, fn_t f) const
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), std::move(init), f);
                    using u_t = decltype(res.value);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return in_value_result<dangling, u_t>(dangling(), std::move(res.value));
                    }
                }
            };

            struct fold_left_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t, typename t, typename fn_t>
                constexpr auto operator()(it_t first, sent_t last, t init, fn_t f) const
                {
                    return fold_left_with_iter_fn()(first, last, std::move(init), f).value;
                }

                template <input_range r, typename t, typename fn_t>
                constexpr auto operator()(r&& rng, t init, fn_t f) const
                {
                    return fold_left_with_iter_fn()(
                        ranges::begin(rng),
                        ranges::end(rng),
                        std::move(init),
                        f
                    ).value;
                }
            };

            struct fold_left_first_with_iter_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t, typename fn_t>
                constexpr auto operator()(it_t first, sent_t last, fn_t f) const
                {
                    using u_t = decay_t<
                        invoke_result_t<fn_t&, iter_value_t<it_t>, iter_reference_t<it_t>>
                    >;
                    optional<u_t> acc;
                    if (first != last)
                    {
                        acc.emplace(*first);
                        for (++first; first != last; ++first)
                        {
                            *acc = invoke(f, std::move(*acc), *first);
                        }
                    }
                    return in_value_result<it_t, optional<u_t>>(std::move(first), std::move(acc));
                }

                template <input_range r, typename fn_t>
                constexpr auto operator()(r&& rng, fn_t f) const
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), f);
                    using u_t = decltype(res.value);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return in_value_result<dangling, u_t>(dangling(), std::move(res.value));
                    }
                }
            };

            struct fold_left_first_fn
            {
                template <input_iterator it_t, sentinel_for<it_t> sent_t, typename fn_t>
                constexpr auto operator()(it_t first, sent_t last, fn_t f) const
                {
                    return fold_left_first_with_iter_fn()(first, last, f).value;
                }

                template <input_range r, typename fn_t>
                constexpr auto operator()(r&& rng, fn_t f) const
                {
                    return fold_left_first_with_iter_fn()(
                        ranges::begin(rng),
                        ranges::end(rng),
                        f
                    ).value;
                }
            };

            struct fold_right_fn
            {
                template <bidirectional_iterator it_t, sentinel_for<it_t> sent_t,
                    typename t, typename fn_t>
                constexpr auto operator()(it_t first, sent_t last, t init, fn_t f) const
                {
                    using u_t = decay_t<invoke_result_t<fn_t&, iter_reference_t<it_t>, t>>;
                    u_t acc = std::move(init);
                    it_t tail = ranges::next(first, last);
                    while (tail != first)
                    {
                        --tail;
                        acc = invoke(f, *tail, std::move(acc));
                    }
                    return acc;
                }

                template <bidirectional_range r, typename t, typename fn_t>
                constexpr auto operator()(r&& rng, t init, fn_t f) const
                {
                    return (*this)(ranges::begin(rng), ranges::end(rng), std::move(init), f);
                }
            };

            struct fold_right_last_fn
            {
                template <bidirectional_iterator it_t, sentinel_for<it_t> sent_t, typename fn_t>
                constexpr auto operator()(it_t first, sent_t last, fn_t f) const
                {
                    using u_t = decay_t<
                        invoke_result_t<fn_t&, iter_reference_t<it_t>, iter_value_t<it_t>>
                    >;
                    optional<u_t> acc;
                    it_t tail = ranges::next(first, last);
                    if (tail != first)
                    {
                        --tail;
                        acc.emplace(*tail);
                        while (tail != first)
                        {
                            --tail;
                            *acc = invoke(f, *tail, std::move(*acc));
                        }
                    }
                    return acc;
                }

                template <bidirectional_range r, typename fn_t>
                constexpr auto operator()(r&& rng, fn_t f) const
                {
                    return (*this)(ranges::begin(rng), ranges::end(rng), f);
                }
            };

            struct shift_left_fn
            {
                template <permutable it_t, sentinel_for<it_t> sent_t>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    iter_difference_t<it_t> n
                ) const -> subrange<it_t>
                {
                    it_t last_it = ranges::next(first, last);
                    it_t new_end = std::shift_left(first, last_it, n);
                    return subrange<it_t>(new_end, last_it);
                }

                template <forward_range r>
                constexpr auto operator()(r&& rng, range_difference_t<r> n) const
                    -> borrowed_subrange_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), n);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct shift_right_fn
            {
                template <permutable it_t, sentinel_for<it_t> sent_t>
                constexpr auto operator()(
                    it_t first,
                    sent_t last,
                    iter_difference_t<it_t> n
                ) const -> subrange<it_t>
                {
                    it_t last_it = ranges::next(first, last);
                    it_t new_begin = std::shift_right(first, last_it, n);
                    return subrange<it_t>(new_begin, last_it);
                }

                template <forward_range r>
                constexpr auto operator()(r&& rng, range_difference_t<r> n) const
                    -> borrowed_subrange_t<r>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), n);
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return dangling();
                    }
                }
            };

            struct iota_fn
            {
                template <typename out_t, sentinel_for<out_t> sent_t,
                    typename t = iter_value_t<out_t>>
                constexpr auto operator()(out_t first, sent_t last, t value) const
                    -> out_value_result<out_t, t>
                {
                    for (; first != last; ++first, ++value)
                    {
                        *first = value;
                    }
                    return out_value_result<out_t, t>(std::move(first), std::move(value));
                }

                template <typename r, typename t = range_value_t<r>>
                constexpr auto operator()(r&& rng, t value) const
                    -> out_value_result<borrowed_iterator_t<r>, t>
                {
                    auto res = (*this)(ranges::begin(rng), ranges::end(rng), std::move(value));
                    if constexpr (borrowed_range<r>)
                    {
                        return res;
                    }
                    else
                    {
                        return out_value_result<dangling, t>(dangling(), std::move(res.value));
                    }
                }
            };
        }

        inline constexpr detail_alg::all_of_fn all_of = detail_alg::all_of_fn();
        inline constexpr detail_alg::any_of_fn any_of = detail_alg::any_of_fn();
        inline constexpr detail_alg::none_of_fn none_of = detail_alg::none_of_fn();
        inline constexpr detail_alg::for_each_fn for_each = detail_alg::for_each_fn();
        inline constexpr detail_alg::find_fn find = detail_alg::find_fn();
        inline constexpr detail_alg::find_if_fn find_if = detail_alg::find_if_fn();
        inline constexpr detail_alg::find_if_not_fn find_if_not = detail_alg::find_if_not_fn();
        inline constexpr detail_alg::find_last_fn find_last = detail_alg::find_last_fn();
        inline constexpr detail_alg::find_last_if_fn find_last_if = detail_alg::find_last_if_fn();
        inline constexpr detail_alg::find_last_if_not_fn find_last_if_not =
            detail_alg::find_last_if_not_fn();
        inline constexpr detail_alg::count_fn count = detail_alg::count_fn();
        inline constexpr detail_alg::count_if_fn count_if = detail_alg::count_if_fn();
        inline constexpr detail_alg::equal_fn equal = detail_alg::equal_fn();
        inline constexpr detail_alg::contains_fn contains = detail_alg::contains_fn();
        inline constexpr detail_alg::contains_subrange_fn contains_subrange =
            detail_alg::contains_subrange_fn();
        inline constexpr detail_alg::starts_with_fn starts_with = detail_alg::starts_with_fn();
        inline constexpr detail_alg::ends_with_fn ends_with = detail_alg::ends_with_fn();
        inline constexpr detail_alg::copy_fn copy = detail_alg::copy_fn();
        inline constexpr detail_alg::fill_fn fill = detail_alg::fill_fn();
        inline constexpr detail_alg::transform_fn transform = detail_alg::transform_fn();
        inline constexpr detail_alg::reverse_fn reverse = detail_alg::reverse_fn();
        inline constexpr detail_alg::sort_fn sort = detail_alg::sort_fn();
        inline constexpr detail_alg::stable_sort_fn stable_sort = detail_alg::stable_sort_fn();
        inline constexpr detail_alg::lower_bound_fn lower_bound = detail_alg::lower_bound_fn();
        inline constexpr detail_alg::upper_bound_fn upper_bound = detail_alg::upper_bound_fn();
        inline constexpr detail_alg::binary_search_fn binary_search =
            detail_alg::binary_search_fn();
        inline constexpr detail_alg::min_fn min = detail_alg::min_fn();
        inline constexpr detail_alg::max_fn max = detail_alg::max_fn();
        inline constexpr detail_alg::clamp_fn clamp = detail_alg::clamp_fn();
        inline constexpr detail_alg::min_element_fn min_element = detail_alg::min_element_fn();
        inline constexpr detail_alg::max_element_fn max_element = detail_alg::max_element_fn();
        inline constexpr detail_alg::fold_left_fn fold_left = detail_alg::fold_left_fn();
        inline constexpr detail_alg::fold_left_with_iter_fn fold_left_with_iter =
            detail_alg::fold_left_with_iter_fn();
        inline constexpr detail_alg::fold_left_first_fn fold_left_first =
            detail_alg::fold_left_first_fn();
        inline constexpr detail_alg::fold_left_first_with_iter_fn fold_left_first_with_iter =
            detail_alg::fold_left_first_with_iter_fn();
        inline constexpr detail_alg::fold_right_fn fold_right = detail_alg::fold_right_fn();
        inline constexpr detail_alg::fold_right_last_fn fold_right_last =
            detail_alg::fold_right_last_fn();
        inline constexpr detail_alg::shift_left_fn shift_left = detail_alg::shift_left_fn();
        inline constexpr detail_alg::shift_right_fn shift_right = detail_alg::shift_right_fn();
        inline constexpr detail_alg::iota_fn iota = detail_alg::iota_fn();
    }
}
