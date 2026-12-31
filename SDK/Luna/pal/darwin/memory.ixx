/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.darwin.config;
export import pal.heap;
import pal.darwin.posix;

export namespace luna::pal
{
    [[nodiscard]] inline auto alloc_pages(
        usize bytes,
        page_prot prot = page_prot::read_write
    ) noexcept -> mem_region
    {
        return posix::alloc_pages(bytes, prot);
    }

    [[nodiscard]] inline auto protect_pages(
        void* addr,
        usize bytes,
        page_prot prot
    ) noexcept -> pal_status
    {
        return posix::protect_pages(addr, bytes, prot);
    }

    [[nodiscard]] inline auto free_pages(
        void* addr,
        usize bytes = 0u
    ) noexcept -> pal_status
    {
        return posix::free_pages(addr, bytes);
    }

    constexpr auto fill_bytes_n(u8* dst, u8 val, usize len) noexcept -> u8*
    {
        if consteval
        {
            for (usize i = 0; i < len; ++i)
            {
                dst[i] = val;
            }
            return dst;
        }
        return posix::fill_bytes_n(dst, val, len);
    }

    constexpr auto copy_bytes_n(u8* dst, u8 const* src, usize len) noexcept -> u8*
    {
        if consteval
        {
            for (usize i = 0; i < len; ++i)
            {
                dst[i] = src[i];
            }
            return dst;
        }
        return posix::copy_bytes_n(dst, src, len);
    }

    constexpr auto move_bytes_n(u8* dst, u8 const* src, usize len) noexcept -> u8*
    {
        if consteval
        {
            if (dst == src || len == 0u)
            {
                return dst;
            }
            if (dst < src)
            {
                for (usize i = 0; i < len; ++i)
                {
                    dst[i] = src[i];
                }
            }
            else
            {
                for (usize i = len; i > 0u; --i)
                {
                    dst[i - 1u] = src[i - 1u];
                }
            }
            return dst;
        }
        return posix::move_bytes_n(dst, src, len);
    }

    [[nodiscard]] constexpr auto compare_bytes_n(
        u8 const* lhs,
        u8 const* rhs,
        usize len
    ) noexcept -> i32
    {
        if consteval
        {
            for (usize i = 0; i < len; ++i)
            {
                if (lhs[i] != rhs[i])
                {
                    return lhs[i] < rhs[i] ? -1 : 1;
                }
            }
            return 0;
        }
        return posix::compare_bytes_n(lhs, rhs, len);
    }

    constexpr auto fill_bytes(void* dst, u8 val, usize len) noexcept -> void*
    {
        if consteval
        {
            auto* p = static_cast<u8*>(dst);
            for (usize i = 0; i < len; ++i)
            {
                p[i] = val;
            }
            return dst;
        }
        return posix::fill_bytes(dst, val, len);
    }

    constexpr auto copy_bytes(void* dst, void const* src, usize len) noexcept -> void*
    {
        if consteval
        {
            auto* d = static_cast<u8*>(dst);
            auto const* s = static_cast<u8 const*>(src);
            for (usize i = 0; i < len; ++i)
            {
                d[i] = s[i];
            }
            return dst;
        }
        return posix::copy_bytes(dst, src, len);
    }

    constexpr auto move_bytes(void* dst, void const* src, usize len) noexcept -> void*
    {
        if consteval
        {
            return move_bytes_n(static_cast<u8*>(dst), static_cast<u8 const*>(src), len);
        }
        return posix::move_bytes(dst, src, len);
    }

    [[nodiscard]] constexpr auto compare_bytes(
        void const* lhs,
        void const* rhs,
        usize len
    ) noexcept -> i32
    {
        if consteval
        {
            return compare_bytes_n(static_cast<u8 const*>(lhs), static_cast<u8 const*>(rhs), len);
        }
        return posix::compare_bytes(lhs, rhs, len);
    }
}
