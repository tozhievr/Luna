/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

extern "C"
{
    auto memset(
        void* dst,
        int val,
        decltype(sizeof(0)) len
    ) noexcept -> void*
    {
        auto* out = static_cast<unsigned char*>(dst);
        unsigned char byte_val = static_cast<unsigned char>(val);
        for (decltype(len) i = 0; i < len; ++i)
        {
            out[i] = byte_val;
        }
        return dst;
    }

    auto memcpy(
        void* dst,
        void const* src,
        decltype(sizeof(0)) len
    ) noexcept -> void*
    {
        auto* out = static_cast<unsigned char*>(dst);
        auto const* in = static_cast<unsigned char const*>(src);
        for (decltype(len) i = 0; i < len; ++i)
        {
            out[i] = in[i];
        }
        return dst;
    }

    auto memmove(
        void* dst,
        void const* src,
        decltype(sizeof(0)) len
    ) noexcept -> void*
    {
        if (len == 0u || dst == src)
        {
            return dst;
        }
        auto const out_addr = reinterpret_cast<decltype(len)>(dst);
        auto const in_addr = reinterpret_cast<decltype(len)>(src);
        auto* out = static_cast<unsigned char*>(dst);
        auto const* in = static_cast<unsigned char const*>(src);
        if (out_addr > in_addr && out_addr - in_addr < len)
        {
            for (decltype(len) i = len; i > 0u; --i)
            {
                out[i - 1u] = in[i - 1u];
            }
        }
        else
        {
            for (decltype(len) i = 0; i < len; ++i)
            {
                out[i] = in[i];
            }
        }
        return dst;
    }

    auto memcmp(
        void const* lhs,
        void const* rhs,
        decltype(sizeof(0)) len
    ) noexcept -> int
    {
        auto const* a = static_cast<unsigned char const*>(lhs);
        auto const* b = static_cast<unsigned char const*>(rhs);
        for (decltype(len) i = 0; i < len; ++i)
        {
            if (a[i] != b[i])
            {
                return a[i] < b[i] ? -1 : 1;
            }
        }
        return 0;
    }

    void __chkstk() noexcept
    {
    }

    int _fltused = 0;

    auto _purecall() noexcept -> int
    {
        __builtin_debugtrap();
        return 0;
    }
}
