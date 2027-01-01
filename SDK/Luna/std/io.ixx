/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal;
export import pal.stdlib;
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
import std.collections.string;
import std.collections.sequence;
import std.chrono;
import std.concurrency;
import std.text;

namespace luna::io_detail
{
    inline int g_errno = 0;
    inline int g_fenv_excepts = 0;
    inline int g_fenv_round = 0;
    inline unsigned long long g_rand_state = 1ull;

    inline constexpr std::size_t max_atexit = 32u;

    struct exit_registry
    {
        luna::conc_detail::static_mutex gate;
        std::size_t count;
        void (*callbacks[max_atexit])();
    };

    extern "C" inline exit_registry luna_exit_handlers{};

    inline void (*g_sig_handlers[32])(int) =
    {
        nullptr
    };

    inline void run_atexit_handlers() noexcept
    {
        auto& registry = luna_exit_handlers;
        for (;;)
        {
            void (*callback)() = nullptr;
            {
                std::lock_guard<luna::conc_detail::static_mutex> hold(registry.gate);
                if (registry.count == 0u) return;
                callback = registry.callbacks[--registry.count];
            }
            callback();
        }
    }

    struct exit_scope
    {
        ~exit_scope() { run_atexit_handlers(); }
    };

    template <typename char_t>
    [[nodiscard]] constexpr auto cstr_len_t(char_t const* s) noexcept -> std::size_t
    {
        std::size_t n = 0u;
        if (!s)
        {
            return 0u;
        }
        while (s[n] != char_t(0))
        {
            ++n;
        }
        return n;
    }

    [[nodiscard]] constexpr auto digit_val(char c) noexcept -> int
    {
        if (c >= '0' && c <= '9')
        {
            return c - '0';
        }
        if (c >= 'a' && c <= 'z')
        {
            return 10 + (c - 'a');
        }
        if (c >= 'A' && c <= 'Z')
        {
            return 10 + (c - 'A');
        }
        return -1;
    }

    inline void qsort_swap(unsigned char* a, unsigned char* b, std::size_t size) noexcept
    {
        for (std::size_t i = 0u; i < size; ++i)
        {
            unsigned char const t = a[i];
            a[i] = b[i];
            b[i] = t;
        }
    }

    inline void qsort_impl(
        unsigned char* base,
        std::size_t lo,
        std::size_t hi,
        std::size_t size,
        int (*cmp)(void const*, void const*)
    )
    {
        if (lo >= hi)
        {
            return;
        }
        std::size_t const mid = lo + (hi - lo) / 2u;
        qsort_swap(base + mid * size, base + hi * size, size);
        unsigned char* pivot = base + hi * size;
        std::size_t store = lo;
        for (std::size_t i = lo; i < hi; ++i)
        {
            if (cmp(base + i * size, pivot) < 0)
            {
                qsort_swap(base + i * size, base + store * size, size);
                ++store;
            }
        }
        qsort_swap(base + store * size, base + hi * size, size);
        if (store > lo)
        {
            qsort_impl(base, lo, store - 1u, size, cmp);
        }
        qsort_impl(base, store + 1u, hi, size, cmp);
    }
}

export namespace std
{
    // === <cstdarg> ===

    using va_list = __builtin_va_list;

    // === <cerrno> ===

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int EDOM = 33;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int ERANGE = 34;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int EILSEQ = 42;

    [[nodiscard]] inline auto errno_location() noexcept -> int*
    {
        return &luna::io_detail::g_errno;
    }

    // === <cfenv> ===

    struct fexcept_t
    {
        unsigned int state = 0u;
    };

    struct fenv_t
    {
        unsigned int excepts = 0u;
        unsigned int round = 0u;
    };

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_INVALID = 0x01;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_DIVBYZERO = 0x04;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_OVERFLOW = 0x08;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_UNDERFLOW = 0x10;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_INEXACT = 0x20;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_ALL_EXCEPT = FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW | FE_INEXACT;

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_TONEAREST = 0;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_DOWNWARD = 1;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_UPWARD = 2;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int FE_TOWARDZERO = 3;

    inline int feclearexcept(int excepts) noexcept
    {
        luna::io_detail::g_fenv_excepts &= ~excepts;
        return 0;
    }

    inline int feraiseexcept(int excepts) noexcept
    {
        luna::io_detail::g_fenv_excepts |= (excepts & FE_ALL_EXCEPT);
        return 0;
    }

    [[nodiscard]] inline int fetestexcept(int excepts) noexcept
    {
        return luna::io_detail::g_fenv_excepts & excepts;
    }

    [[nodiscard]] inline int fegetround() noexcept
    {
        return luna::io_detail::g_fenv_round;
    }

    inline int fesetround(int round) noexcept
    {
        if (round < 0 || round > 3)
        {
            return 1;
        }
        luna::io_detail::g_fenv_round = round;
        return 0;
    }

    inline int fegetenv(fenv_t* envp) noexcept
    {
        if (!envp)
        {
            return 1;
        }
        envp->excepts = static_cast<unsigned int>(luna::io_detail::g_fenv_excepts);
        envp->round = static_cast<unsigned int>(luna::io_detail::g_fenv_round);
        return 0;
    }

    inline int fesetenv(fenv_t const* envp) noexcept
    {
        if (!envp)
        {
            return 1;
        }
        luna::io_detail::g_fenv_excepts = static_cast<int>(envp->excepts);
        luna::io_detail::g_fenv_round = static_cast<int>(envp->round);
        return 0;
    }

    // === <csignal> ===

    using sig_atomic_t = int;

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int SIGINT = 2;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int SIGILL = 4;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int SIGABRT = 6;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int SIGFPE = 8;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int SIGSEGV = 11;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int SIGTERM = 15;

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr void (*SIG_DFL)(int) = nullptr;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline void (*const SIG_IGN)(int) = reinterpret_cast<void (*)(int)>(1ull);
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline void (*const SIG_ERR)(int) = reinterpret_cast<void (*)(int)>(~0ull);

    inline auto signal(int sig, void (*func)(int)) noexcept -> void (*)(int)
    {
        if (sig <= 0 || sig >= 32)
        {
            return SIG_ERR;
        }
        void (*prev)(int) = luna::io_detail::g_sig_handlers[sig];
        luna::io_detail::g_sig_handlers[sig] = func;
        return prev;
    }

    inline int raise(int sig) noexcept
    {
        if (sig <= 0 || sig >= 32)
        {
            return -1;
        }
        void (*fn)(int) = luna::io_detail::g_sig_handlers[sig];
        if (fn == SIG_IGN)
        {
            return 0;
        }
        if (fn != nullptr && fn != SIG_DFL && fn != SIG_ERR)
        {
            luna::io_detail::g_sig_handlers[sig] = SIG_DFL;
            fn(sig);
            return 0;
        }
        if (sig == SIGABRT || sig == SIGTERM)
        {
            luna::pal::process_abort();
        }
        return 0;
    }

    // === <csetjmp> ===

    struct jmp_buf_storage
    {
        unsigned long long regs[32] =
        {
            0ull
        };
    };

    using jmp_buf = jmp_buf_storage[1];

    // Native supplies frameless entries. A normal wrapper would save its
    // own continuation, which is already dead when longjmp is called.
    [[luna_context]] int setjmp(jmp_buf env) noexcept;
    [[noreturn, luna_context]] void longjmp(jmp_buf env, int value) noexcept;

    // === <cctype> ===

    [[nodiscard]] constexpr auto isdigit(int ch) noexcept -> int
    {
        auto const u = static_cast<unsigned int>(ch);
        return (u >= '0' && u <= '9') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto islower(int ch) noexcept -> int
    {
        auto const u = static_cast<unsigned int>(ch);
        return (u >= 'a' && u <= 'z') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto isupper(int ch) noexcept -> int
    {
        auto const u = static_cast<unsigned int>(ch);
        return (u >= 'A' && u <= 'Z') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto isalpha(int ch) noexcept -> int
    {
        return (islower(ch) != 0 || isupper(ch) != 0) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto isalnum(int ch) noexcept -> int
    {
        return (isalpha(ch) != 0 || isdigit(ch) != 0) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto isxdigit(int ch) noexcept -> int
    {
        auto const u = static_cast<unsigned int>(ch);
        return (isdigit(ch) != 0 || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F')) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto isspace(int ch) noexcept -> int
    {
        return (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto isblank(int ch) noexcept -> int
    {
        return (ch == ' ' || ch == '\t') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto isprint(int ch) noexcept -> int
    {
        auto const u = static_cast<unsigned int>(ch);
        return (u >= 0x20u && u <= 0x7Eu) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto isgraph(int ch) noexcept -> int
    {
        auto const u = static_cast<unsigned int>(ch);
        return (u >= 0x21u && u <= 0x7Eu) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iscntrl(int ch) noexcept -> int
    {
        auto const u = static_cast<unsigned int>(ch);
        return (u < 0x20u || u == 0x7Fu) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto ispunct(int ch) noexcept -> int
    {
        return (isgraph(ch) != 0 && isalnum(ch) == 0) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto tolower(int ch) noexcept -> int
    {
        return isupper(ch) != 0 ? (ch + ('a' - 'A')) : ch;
    }

    [[nodiscard]] constexpr auto toupper(int ch) noexcept -> int
    {
        return islower(ch) != 0 ? (ch - ('a' - 'A')) : ch;
    }

    // === <cwctype> ===

    using wint_t = unsigned int;
    using wctype_t = unsigned long long;
    using wctrans_t = unsigned long long;

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr wint_t WEOF = static_cast<wint_t>(0xFFFFFFFFu);

    [[nodiscard]] constexpr auto iswdigit(wint_t ch) noexcept -> int
    {
        return (ch >= L'0' && ch <= L'9') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswlower(wint_t ch) noexcept -> int
    {
        return (ch >= L'a' && ch <= L'z') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswupper(wint_t ch) noexcept -> int
    {
        return (ch >= L'A' && ch <= L'Z') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswalpha(wint_t ch) noexcept -> int
    {
        return (iswlower(ch) != 0 || iswupper(ch) != 0) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswalnum(wint_t ch) noexcept -> int
    {
        return (iswalpha(ch) != 0 || iswdigit(ch) != 0) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswxdigit(wint_t ch) noexcept -> int
    {
        return (iswdigit(ch) != 0 || (ch >= L'a' && ch <= L'f') || (ch >= L'A' && ch <= L'F')) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswspace(wint_t ch) noexcept -> int
    {
        return (ch == L' ' || ch == L'\t' || ch == L'\n' || ch == L'\r' || ch == L'\f' || ch == L'\v') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswblank(wint_t ch) noexcept -> int
    {
        return (ch == L' ' || ch == L'\t') ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswprint(wint_t ch) noexcept -> int
    {
        return (ch >= 0x20u && ch != 0x7Fu && ch <= 0x10FFFFu) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswgraph(wint_t ch) noexcept -> int
    {
        return (iswprint(ch) != 0 && iswspace(ch) == 0) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswcntrl(wint_t ch) noexcept -> int
    {
        return (ch < 0x20u || ch == 0x7Fu) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto iswpunct(wint_t ch) noexcept -> int
    {
        return (iswgraph(ch) != 0 && iswalnum(ch) == 0) ? 1 : 0;
    }

    [[nodiscard]] constexpr auto towlower(wint_t ch) noexcept -> wint_t
    {
        return iswupper(ch) != 0 ? (ch + (L'a' - L'A')) : ch;
    }

    [[nodiscard]] constexpr auto towupper(wint_t ch) noexcept -> wint_t
    {
        return iswlower(ch) != 0 ? (ch - (L'a' - L'A')) : ch;
    }

    // === <cwchar> & <cuchar> ===

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr wchar_t WCHAR_MIN = static_cast<wchar_t>(0);
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr wchar_t WCHAR_MAX = static_cast<wchar_t>(0x7FFFFFFF);

    [[nodiscard]] constexpr auto wcslen(wchar_t const* s) noexcept -> size_t
    {
        return luna::io_detail::cstr_len_t(s);
    }

    [[nodiscard]] constexpr auto wcscmp(wchar_t const* a, wchar_t const* b) noexcept -> int
    {
        while (*a && (*a == *b))
        {
            ++a;
            ++b;
        }
        return *a < *b ? -1 : (*a > *b ? 1 : 0);
    }

    [[nodiscard]] constexpr auto wcsncmp(wchar_t const* a, wchar_t const* b, size_t n) noexcept -> int
    {
        for (size_t i = 0u; i < n; ++i)
        {
            if (a[i] != b[i] || a[i] == L'\0')
            {
                return a[i] < b[i] ? -1 : (a[i] > b[i] ? 1 : 0);
            }
        }
        return 0;
    }

    constexpr auto wcscpy(wchar_t* dst, wchar_t const* src) noexcept -> wchar_t*
    {
        size_t i = 0u;
        while ((dst[i] = src[i]) != L'\0')
        {
            ++i;
        }
        return dst;
    }

    constexpr auto wcsncpy(wchar_t* dst, wchar_t const* src, size_t n) noexcept -> wchar_t*
    {
        size_t i = 0u;
        for (; i < n && src[i] != L'\0'; ++i)
        {
            dst[i] = src[i];
        }
        for (; i < n; ++i)
        {
            dst[i] = L'\0';
        }
        return dst;
    }

    [[nodiscard]] constexpr auto wcschr(wchar_t const* s, wchar_t c) noexcept -> wchar_t const*
    {
        for (; *s != L'\0'; ++s)
        {
            if (*s == c)
            {
                return s;
            }
        }
        return c == L'\0' ? s : nullptr;
    }

    [[nodiscard]] constexpr auto wcschr(wchar_t* s, wchar_t c) noexcept -> wchar_t*
    {
        return const_cast<wchar_t*>(wcschr(static_cast<wchar_t const*>(s), c));
    }

    [[nodiscard]] constexpr auto wmemcpy(wchar_t* dst, wchar_t const* src, size_t n) noexcept -> wchar_t*
    {
        for (size_t i = 0u; i < n; ++i)
        {
            dst[i] = src[i];
        }
        return dst;
    }

    [[nodiscard]] constexpr auto wmemmove(wchar_t* dst, wchar_t const* src, size_t n) noexcept -> wchar_t*
    {
        if (dst < src)
        {
            for (size_t i = 0u; i < n; ++i)
            {
                dst[i] = src[i];
            }
        }
        else if (dst > src)
        {
            for (size_t i = n; i > 0u; --i)
            {
                dst[i - 1u] = src[i - 1u];
            }
        }
        return dst;
    }

    [[nodiscard]] constexpr auto wmemset(wchar_t* dst, wchar_t ch, size_t n) noexcept -> wchar_t*
    {
        for (size_t i = 0u; i < n; ++i)
        {
            dst[i] = ch;
        }
        return dst;
    }

    [[nodiscard]] constexpr auto wmemcmp(wchar_t const* a, wchar_t const* b, size_t n) noexcept -> int
    {
        for (size_t i = 0u; i < n; ++i)
        {
            if (a[i] != b[i])
            {
                return a[i] < b[i] ? -1 : 1;
            }
        }
        return 0;
    }

    [[nodiscard]] constexpr auto wmemchr(wchar_t const* s, wchar_t ch, size_t n) noexcept -> wchar_t const*
    {
        for (size_t i = 0u; i < n; ++i)
        {
            if (s[i] == ch)
            {
                return s + i;
            }
        }
        return nullptr;
    }

    [[nodiscard]] constexpr auto wmemchr(wchar_t* s, wchar_t ch, size_t n) noexcept -> wchar_t*
    {
        return const_cast<wchar_t*>(wmemchr(static_cast<wchar_t const*>(s), ch, n));
    }

    inline auto mbrtoc32(
        char32_t* pc32,
        char const* s,
        size_t n,
        mbstate_t* ps
    ) noexcept -> size_t
    {
        static mbstate_t internal_st;
        mbstate_t* st = ps ? ps : &internal_st;
        if (!s)
        {
            st->value = 0u;
            st->remaining = 0u;
            return 0u;
        }
        if (n == 0u)
        {
            return static_cast<size_t>(-2);
        }
        size_t consumed = 0u;
        if (st->remaining == 0u)
        {
            unsigned char const b = static_cast<unsigned char>(s[0]);
            if (b < 0x80u)
            {
                if (pc32)
                {
                    *pc32 = static_cast<char32_t>(b);
                }
                return b == 0u ? 0u : 1u;
            }
            if ((b & 0xE0u) == 0xC0u)
            {
                st->value = b & 0x1Fu;
                st->remaining = 1u;
            }
            else if ((b & 0xF0u) == 0xE0u)
            {
                st->value = b & 0x0Fu;
                st->remaining = 2u;
            }
            else if ((b & 0xF8u) == 0xF0u)
            {
                st->value = b & 0x07u;
                st->remaining = 3u;
            }
            else
            {
                luna::io_detail::g_errno = EILSEQ;
                return static_cast<size_t>(-1);
            }
            consumed = 1u;
        }
        while (consumed < n && st->remaining > 0u)
        {
            unsigned char const b = static_cast<unsigned char>(s[consumed]);
            if ((b & 0xC0u) != 0x80u)
            {
                st->value = 0u;
                st->remaining = 0u;
                luna::io_detail::g_errno = EILSEQ;
                return static_cast<size_t>(-1);
            }
            st->value = (st->value << 6u) | (b & 0x3Fu);
            --st->remaining;
            ++consumed;
        }
        if (st->remaining > 0u)
        {
            return static_cast<size_t>(-2);
        }
        char32_t const cp = static_cast<char32_t>(st->value);
        st->value = 0u;
        if (pc32)
        {
            *pc32 = cp;
        }
        return cp == U'\0' ? 0u : consumed;
    }

    inline auto c32rtomb(char* s, char32_t c32, mbstate_t* ps) noexcept -> size_t
    {
        if (ps)
        {
            ps->value = 0u;
            ps->remaining = 0u;
        }
        if (!s)
        {
            return 1u;
        }
        uint32_t const cp = static_cast<uint32_t>(c32);
        if (cp <= 0x7Fu)
        {
            s[0] = static_cast<char>(cp);
            return 1u;
        }
        if (cp <= 0x7FFu)
        {
            s[0] = static_cast<char>(0xC0u | (cp >> 6u));
            s[1] = static_cast<char>(0x80u | (cp & 0x3Fu));
            return 2u;
        }
        if (cp <= 0xFFFFu)
        {
            s[0] = static_cast<char>(0xE0u | (cp >> 12u));
            s[1] = static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu));
            s[2] = static_cast<char>(0x80u | (cp & 0x3Fu));
            return 3u;
        }
        if (cp <= 0x10FFFFu)
        {
            s[0] = static_cast<char>(0xF0u | (cp >> 18u));
            s[1] = static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu));
            s[2] = static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu));
            s[3] = static_cast<char>(0x80u | (cp & 0x3Fu));
            return 4u;
        }
        luna::io_detail::g_errno = EILSEQ;
        return static_cast<size_t>(-1);
    }

    inline auto mbrtowc(wchar_t* pwc, char const* s, size_t n, mbstate_t* ps) noexcept -> size_t
    {
        char32_t cp = U'\0';
        size_t const r = mbrtoc32(&cp, s, n, ps);
        if (pwc && r != static_cast<size_t>(-1) && r != static_cast<size_t>(-2))
        {
            *pwc = static_cast<wchar_t>(cp);
        }
        return r;
    }

    inline auto wcrtomb(char* s, wchar_t wc, mbstate_t* ps) noexcept -> size_t
    {
        return c32rtomb(s, static_cast<char32_t>(wc), ps);
    }

    inline auto mbrtoc16(char16_t* pc16, char const* s, size_t n, mbstate_t* ps) noexcept -> size_t
    {
        char32_t cp = U'\0';
        size_t const r = mbrtoc32(&cp, s, n, ps);
        if (pc16 && r != static_cast<size_t>(-1) && r != static_cast<size_t>(-2))
        {
            *pc16 = static_cast<char16_t>(cp);
        }
        return r;
    }

    inline auto c16rtomb(char* s, char16_t c16, mbstate_t* ps) noexcept -> size_t
    {
        return c32rtomb(s, static_cast<char32_t>(c16), ps);
    }

    // === <cstring> ===

    constexpr auto memcpy(void* dst, void const* src, size_t count) noexcept -> void*
    {
        return luna::pal::copy_bytes(dst, src, count);
    }

    constexpr auto memmove(void* dst, void const* src, size_t count) noexcept -> void*
    {
        return luna::pal::move_bytes(dst, src, count);
    }

    constexpr auto memset(void* dst, int ch, size_t count) noexcept -> void*
    {
        return luna::pal::fill_bytes(dst, static_cast<unsigned char>(ch), count);
    }

    [[nodiscard]] constexpr auto memcmp(void const* lhs, void const* rhs, size_t count) noexcept -> int
    {
        return luna::pal::compare_bytes(lhs, rhs, count);
    }

    [[nodiscard]] constexpr auto memchr(void const* ptr, int ch, size_t count) noexcept -> void const*
    {
        if !consteval
        {
            return __builtin_memchr(ptr, ch, count);
        }
        auto const* bytes = static_cast<unsigned char const*>(ptr);
        unsigned char const target = static_cast<unsigned char>(ch);
        for (size_t i = 0u; i < count; ++i)
        {
            if (bytes[i] == target)
            {
                return bytes + i;
            }
        }
        return nullptr;
    }

    [[nodiscard]] constexpr auto memchr(void* ptr, int ch, size_t count) noexcept -> void*
    {
        return const_cast<void*>(memchr(static_cast<void const*>(ptr), ch, count));
    }

    [[nodiscard]] constexpr auto strlen(char const* str) noexcept -> size_t
    {
        return luna::io_detail::cstr_len_t(str);
    }

    [[nodiscard]] constexpr auto strcmp(char const* lhs, char const* rhs) noexcept -> int
    {
        while (*lhs && (*lhs == *rhs))
        {
            ++lhs;
            ++rhs;
        }
        return static_cast<int>(static_cast<unsigned char>(*lhs))
            - static_cast<int>(static_cast<unsigned char>(*rhs));
    }

    [[nodiscard]] constexpr auto strncmp(char const* lhs, char const* rhs, size_t count) noexcept -> int
    {
        for (size_t i = 0u; i < count; ++i)
        {
            if (lhs[i] != rhs[i] || lhs[i] == '\0')
            {
                return static_cast<int>(static_cast<unsigned char>(lhs[i]))
                    - static_cast<int>(static_cast<unsigned char>(rhs[i]));
            }
        }
        return 0;
    }

    constexpr auto strcpy(char* dst, char const* src) noexcept -> char*
    {
        size_t i = 0u;
        while ((dst[i] = src[i]) != '\0')
        {
            ++i;
        }
        return dst;
    }

    constexpr auto strncpy(char* dst, char const* src, size_t count) noexcept -> char*
    {
        size_t i = 0u;
        for (; i < count && src[i] != '\0'; ++i)
        {
            dst[i] = src[i];
        }
        for (; i < count; ++i)
        {
            dst[i] = '\0';
        }
        return dst;
    }

    constexpr auto strcat(char* dst, char const* src) noexcept -> char*
    {
        size_t const dlen = strlen(dst);
        (void)strcpy(dst + dlen, src);
        return dst;
    }

    constexpr auto strncat(char* dst, char const* src, size_t count) noexcept -> char*
    {
        size_t const dlen = strlen(dst);
        size_t i = 0u;
        for (; i < count && src[i] != '\0'; ++i)
        {
            dst[dlen + i] = src[i];
        }
        dst[dlen + i] = '\0';
        return dst;
    }

    [[nodiscard]] constexpr auto strchr(char const* str, int ch) noexcept -> char const*
    {
        char const target = static_cast<char>(ch);
        for (; *str != '\0'; ++str)
        {
            if (*str == target)
            {
                return str;
            }
        }
        return target == '\0' ? str : nullptr;
    }

    [[nodiscard]] constexpr auto strchr(char* str, int ch) noexcept -> char*
    {
        return const_cast<char*>(strchr(static_cast<char const*>(str), ch));
    }

    [[nodiscard]] constexpr auto strrchr(char const* str, int ch) noexcept -> char const*
    {
        char const* last = nullptr;
        char const target = static_cast<char>(ch);
        for (; *str != '\0'; ++str)
        {
            if (*str == target)
            {
                last = str;
            }
        }
        return target == '\0' ? str : last;
    }

    [[nodiscard]] constexpr auto strrchr(char* str, int ch) noexcept -> char*
    {
        return const_cast<char*>(strrchr(static_cast<char const*>(str), ch));
    }

    [[nodiscard]] constexpr auto strstr(char const* haystack, char const* needle) noexcept -> char const*
    {
        if (*needle == '\0')
        {
            return haystack;
        }
        size_t const nlen = strlen(needle);
        for (; *haystack != '\0'; ++haystack)
        {
            if (*haystack == *needle && strncmp(haystack, needle, nlen) == 0)
            {
                return haystack;
            }
        }
        return nullptr;
    }

    [[nodiscard]] constexpr auto strstr(char* haystack, char const* needle) noexcept -> char*
    {
        return const_cast<char*>(strstr(static_cast<char const*>(haystack), needle));
    }

    [[nodiscard]] constexpr auto strcspn(char const* s, char const* reject) noexcept -> size_t
    {
        size_t n = 0u;
        while (s[n] != '\0')
        {
            if (strchr(reject, s[n]) != nullptr)
            {
                break;
            }
            ++n;
        }
        return n;
    }

    [[nodiscard]] constexpr auto strspn(char const* s, char const* accept) noexcept -> size_t
    {
        size_t n = 0u;
        while (s[n] != '\0')
        {
            if (strchr(accept, s[n]) == nullptr)
            {
                break;
            }
            ++n;
        }
        return n;
    }

    [[nodiscard]] inline auto strerror(int errnum) noexcept -> char*
    {
        static char buf[32] = "unknown error";
        if (errnum == 0)
        {
            static char ok_buf[8] = "Success";
            return ok_buf;
        }
        return buf;
    }

    // === <cstdlib> & <cinttypes> ===

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int EXIT_SUCCESS = 0;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int EXIT_FAILURE = 1;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int RAND_MAX = 32767;

    struct div_t
    {
        int quot = 0;
        int rem = 0;
    };

    struct ldiv_t
    {
        long quot = 0;
        long rem = 0;
    };

    struct lldiv_t
    {
        long long quot = 0;
        long long rem = 0;
    };

    [[nodiscard]] constexpr auto abs(int x) noexcept -> int
    {
        return x < 0 ? -x : x;
    }

    [[nodiscard]] constexpr auto labs(long x) noexcept -> long
    {
        return x < 0 ? -x : x;
    }

    [[nodiscard]] constexpr auto llabs(long long x) noexcept -> long long
    {
        return x < 0 ? -x : x;
    }

    [[nodiscard]] constexpr auto div(int x, int y) noexcept -> div_t
    {
        return div_t(x / y, x % y);
    }

    [[nodiscard]] constexpr auto ldiv(long x, long y) noexcept -> ldiv_t
    {
        return ldiv_t(x / y, x % y);
    }

    [[nodiscard]] constexpr auto lldiv(long long x, long long y) noexcept -> lldiv_t
    {
        return lldiv_t(x / y, x % y);
    }

    inline auto strtoull(char const* str, char** str_end, int base) noexcept -> unsigned long long
    {
        if (!str)
        {
            if (str_end)
            {
                *str_end = nullptr;
            }
            return 0ull;
        }
        char const* p = str;
        while (*p && isspace(static_cast<unsigned char>(*p)) != 0)
        {
            ++p;
        }
        bool neg = false;
        if (*p == '-')
        {
            neg = true;
            ++p;
        }
        else if (*p == '+')
        {
            ++p;
        }
        if (base == 0)
        {
            if (*p == '0')
            {
                if (p[1] == 'x' || p[1] == 'X')
                {
                    base = 16;
                    p += 2;
                }
                else
                {
                    base = 8;
                }
            }
            else
            {
                base = 10;
            }
        }
        else if (base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
        {
            p += 2;
        }
        unsigned long long acc = 0ull;
        char const* start_digits = p;
        while (*p != '\0')
        {
            int const d = luna::io_detail::digit_val(*p);
            if (d < 0 || d >= base)
            {
                break;
            }
            acc = acc * static_cast<unsigned long long>(base) + static_cast<unsigned long long>(d);
            ++p;
        }
        if (str_end)
        {
            *str_end = const_cast<char*>(p == start_digits ? str : p);
        }
        return neg ? (0ull - acc) : acc;
    }

    inline auto strtoll(char const* str, char** str_end, int base) noexcept -> long long
    {
        if (!str)
        {
            if (str_end)
            {
                *str_end = nullptr;
            }
            return 0LL;
        }
        char const* p = str;
        while (*p && isspace(static_cast<unsigned char>(*p)) != 0)
        {
            ++p;
        }
        bool neg = false;
        if (*p == '-')
        {
            neg = true;
            ++p;
        }
        else if (*p == '+')
        {
            ++p;
        }
        if (base == 0)
        {
            if (*p == '0')
            {
                if (p[1] == 'x' || p[1] == 'X')
                {
                    base = 16;
                    p += 2;
                }
                else
                {
                    base = 8;
                }
            }
            else
            {
                base = 10;
            }
        }
        else if (base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
        {
            p += 2;
        }
        unsigned long long acc = 0ull;
        char const* start_digits = p;
        while (*p != '\0')
        {
            int const d = luna::io_detail::digit_val(*p);
            if (d < 0 || d >= base)
            {
                break;
            }
            acc = acc * static_cast<unsigned long long>(base) + static_cast<unsigned long long>(d);
            ++p;
        }
        if (str_end)
        {
            *str_end = const_cast<char*>(p == start_digits ? str : p);
        }
        return neg ? -static_cast<long long>(acc) : static_cast<long long>(acc);
    }

    inline auto strtol(char const* str, char** str_end, int base) noexcept -> long
    {
        return static_cast<long>(strtoll(str, str_end, base));
    }

    inline auto strtoul(char const* str, char** str_end, int base) noexcept -> unsigned long
    {
        return static_cast<unsigned long>(strtoull(str, str_end, base));
    }

    inline auto strtod(char const* str, char** str_end) noexcept -> double
    {
        if (!str)
        {
            if (str_end)
            {
                *str_end = nullptr;
            }
            return 0.0;
        }
        char const* p = str;
        while (*p && isspace(static_cast<unsigned char>(*p)) != 0)
        {
            ++p;
        }
        if (*p == '+')
        {
            ++p;
        }
        double val = 0.0;
        auto r = from_chars(p, p + strlen(p), val);
        if (!r)
        {
            if (str_end)
            {
                *str_end = const_cast<char*>(str);
            }
            return 0.0;
        }
        if (str_end)
        {
            *str_end = const_cast<char*>(r.ptr);
        }
        return val;
    }

    inline auto strtof(char const* str, char** str_end) noexcept -> float
    {
        return static_cast<float>(strtod(str, str_end));
    }

    inline auto strtold(char const* str, char** str_end) noexcept -> long double
    {
        return static_cast<long double>(strtod(str, str_end));
    }

    [[nodiscard]] inline auto atoi(char const* str) noexcept -> int
    {
        return static_cast<int>(strtol(str, nullptr, 10));
    }

    [[nodiscard]] inline auto atol(char const* str) noexcept -> long
    {
        return strtol(str, nullptr, 10);
    }

    [[nodiscard]] inline auto atoll(char const* str) noexcept -> long long
    {
        return strtoll(str, nullptr, 10);
    }

    [[nodiscard]] inline auto atof(char const* str) noexcept -> double
    {
        return strtod(str, nullptr);
    }

    inline void srand(unsigned int seed) noexcept
    {
        luna::io_detail::g_rand_state = seed;
    }

    [[nodiscard]] inline auto rand() noexcept -> int
    {
        luna::io_detail::g_rand_state = luna::io_detail::g_rand_state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<int>((luna::io_detail::g_rand_state >> 32u) & static_cast<unsigned long long>(RAND_MAX));
    }

    inline void qsort(
        void* ptr,
        size_t count,
        size_t size,
        int (*comp)(void const*, void const*)
    )
    {
        if (!ptr || count < 2u || size == 0u || !comp)
        {
            return;
        }
        luna::io_detail::qsort_impl(static_cast<unsigned char*>(ptr), 0u, count - 1u, size, comp);
    }

    [[nodiscard]] inline auto bsearch(
        void const* key,
        void const* ptr,
        size_t count,
        size_t size,
        int (*comp)(void const*, void const*)
    ) -> void*
    {
        if (!key || !ptr || count == 0u || size == 0u || !comp)
        {
            return nullptr;
        }
        auto const* base = static_cast<unsigned char const*>(ptr);
        size_t lo = 0u;
        size_t hi = count;
        while (lo < hi)
        {
            size_t const mid = lo + (hi - lo) / 2u;
            void const* elem = base + mid * size;
            int const c = comp(key, elem);
            if (c == 0)
            {
                return const_cast<void*>(elem);
            }
            if (c < 0)
            {
                hi = mid;
            }
            else
            {
                lo = mid + 1u;
            }
        }
        return nullptr;
    }

    [[nodiscard]] inline auto getenv(char const* name) noexcept -> char*
    {
        if (!name || !*name)
        {
            return nullptr;
        }
        static char bufs[8][4096];
        static unsigned int slot = 0u;
        char* b = bufs[slot++ & 7u];
        luna::pal::u64 out_len = 0ull;
        luna::pal::pal_status const st = luna::pal::env_get(name, b, 4096ull, out_len);
        if (!luna::pal::pal_ok(st))
        {
            return nullptr;
        }
        b[out_len < 4096ull ? out_len : 4095ull] = '\0';
        return b;
    }

    inline int atexit(void (*func)()) noexcept
    {
        if (!func)
        {
            return 1;
        }
        static luna::io_detail::exit_scope cleanup;
        auto& registry = luna::io_detail::luna_exit_handlers;
        lock_guard<luna::conc_detail::static_mutex> hold(registry.gate);
        if (registry.count >= luna::io_detail::max_atexit) return 1;
        registry.callbacks[registry.count++] = func;
        return 0;
    }

    [[noreturn]] inline void exit(int status) noexcept
    {
        luna::io_detail::run_atexit_handlers();
        (void)detail::console_output.flush();
        luna::pal::process_exit(status);
    }

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    [[noreturn]] inline void _Exit(int status) noexcept
    {
        luna::pal::process_exit(status);
    }

    [[noreturn]] inline void abort() noexcept
    {
        luna::pal::process_abort();
    }

    // === <cstdio> ===

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int EOF = -1;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int SEEK_SET = 0;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int SEEK_CUR = 1;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int SEEK_END = 2;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr size_t BUFSIZ = 4096u;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr size_t FILENAME_MAX = 260u;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr size_t FOPEN_MAX = 64u;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr size_t TMP_MAX = 65536u;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr size_t L_tmpnam = 260u;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int _IOFBF = 0;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int _IOLBF = 1;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int _IONBF = 2;

    using fpos_t = long long;

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    struct FILE
    {
        enum class kind : unsigned char
        {
            none = 0,
            stdin_k = 1,
            stdout_k = 2,
            stderr_k = 3,
            pal_file = 4,
            mem_tmp = 5
        };

        // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
        FILE() = default;

        // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
        explicit FILE(kind init_k)
            : k(init_k)
        {
        }

        kind k = kind::none;
        luna::pal::file_handle fh = luna::pal::file_handle();
        string mem_buf;
        size_t mem_pos = 0u;
        bool eof_flag = false;
        bool err_flag = false;
        int ungot = -1;
        mutex mtx = mutex();
    };
}

namespace luna::io_detail
{
    // Zero initialization represents the default synchronized state.
    extern "C" inline unsigned luna_stdio_independent{};

    [[nodiscard]] inline auto synchronized() noexcept -> bool
    {
        return __atomic_load_n(&luna_stdio_independent, __ATOMIC_ACQUIRE) == 0;
    }

    inline std::FILE g_stdin_file(std::FILE::kind::stdin_k);
    inline std::FILE g_stdout_file(std::FILE::kind::stdout_k);
    inline std::FILE g_stderr_file(std::FILE::kind::stderr_k);
}

export namespace std
{
    inline FILE* const stdin = &luna::io_detail::g_stdin_file;
    inline FILE* const stdout = &luna::io_detail::g_stdout_file;
    inline FILE* const stderr = &luna::io_detail::g_stderr_file;

    [[nodiscard]] inline auto fopen(char const* filename, char const* mode) noexcept -> FILE*
    {
        if (!filename || !mode)
        {
            return nullptr;
        }
        luna::pal::open_flags flags;
        flags.read = false;
        flags.write = false;
        bool plus = false;
        for (size_t i = 0u; mode[i] != '\0'; ++i)
        {
            if (mode[i] == '+')
            {
                plus = true;
            }
        }
        if (mode[0] == 'r')
        {
            flags.read = true;
            flags.write = plus;
        }
        else if (mode[0] == 'w')
        {
            flags.write = true;
            flags.read = plus;
            flags.create = true;
            flags.truncate = true;
        }
        else if (mode[0] == 'a')
        {
            flags.write = true;
            flags.read = plus;
            flags.create = true;
            flags.append = true;
        }
        else
        {
            return nullptr;
        }
        luna::pal::file_handle fh;
        if (!luna::pal::pal_ok(luna::pal::open_file(filename, flags, fh)))
        {
            return nullptr;
        }
        void* mem = luna::pal::heap_alloc(sizeof(FILE), alignof(FILE));
        if (!mem)
        {
            (void)luna::pal::close_file(fh);
            return nullptr;
        }
        auto* f = construct_at(static_cast<FILE*>(mem));
        f->k = FILE::kind::pal_file;
        f->fh = fh;
        return f;
    }

    [[nodiscard]] inline auto tmpfile() noexcept -> FILE*
    {
        void* mem = luna::pal::heap_alloc(sizeof(FILE), alignof(FILE));
        if (!mem)
        {
            return nullptr;
        }
        auto* f = construct_at(static_cast<FILE*>(mem));
        f->k = FILE::kind::mem_tmp;
        return f;
    }

    inline int fclose(FILE* stream) noexcept
    {
        if (!stream)
        {
            return EOF;
        }
        if (stream->k == FILE::kind::stdin_k
            || stream->k == FILE::kind::stdout_k
            || stream->k == FILE::kind::stderr_k)
        {
            return 0;
        }
        if (stream->k == FILE::kind::pal_file && stream->fh.valid())
        {
            (void)luna::pal::close_file(stream->fh);
        }
        stream->~FILE();
        luna::pal::heap_free(stream, alignof(FILE));
        return 0;
    }

    inline int fflush(FILE* stream) noexcept
    {
        if (!stream || stream->k == FILE::kind::stdout_k)
        {
            if (detail::console_output.flush()) return 0;
            if (stream) stream->err_flag = true;
            return EOF;
        }
        if (stream->k == FILE::kind::pal_file && stream->fh.valid())
        {
            return luna::pal::pal_ok(luna::pal::flush_file(stream->fh)) ? 0 : EOF;
        }
        return 0;
    }

    inline auto fread(void* buffer, size_t size, size_t count, FILE* stream) noexcept -> size_t
    {
        if (!buffer || !stream || size == 0u || count == 0u)
        {
            return 0u;
        }
        size_t total = size * count;
        auto* dst = static_cast<unsigned char*>(buffer);
        size_t got_total = 0u;
        if (stream->ungot >= 0 && total > 0u)
        {
            dst[0] = static_cast<unsigned char>(stream->ungot);
            stream->ungot = -1;
            ++got_total;
        }
        if (got_total < total)
        {
            size_t const rem = total - got_total;
            if (stream->k == FILE::kind::stdin_k)
            {
                luna::pal::u64 got = scan_detail::luna_stdin_buffer.read(dst + got_total, rem);
                got_total += static_cast<size_t>(got);
                if (got < rem)
                {
                    stream->eof_flag = true;
                }
            }
            else if (stream->k == FILE::kind::pal_file)
            {
                luna::pal::u64 got = 0ull;
                luna::pal::pal_status st = luna::pal::read_file(stream->fh, dst + got_total, rem, got);
                got_total += static_cast<size_t>(got);
                if (!luna::pal::pal_ok(st))
                {
                    stream->err_flag = true;
                }
                else if (got < rem)
                {
                    stream->eof_flag = true;
                }
            }
            else if (stream->k == FILE::kind::mem_tmp)
            {
                size_t const avail = stream->mem_pos < stream->mem_buf.size()
                    ? (stream->mem_buf.size() - stream->mem_pos)
                    : 0u;
                size_t const take = rem < avail ? rem : avail;
                if (take > 0u)
                {
                    (void)luna::pal::copy_bytes(dst + got_total, stream->mem_buf.data() + stream->mem_pos, take);
                    stream->mem_pos += take;
                    got_total += take;
                }
                if (take < rem)
                {
                    stream->eof_flag = true;
                }
            }
        }
        return got_total / size;
    }

    inline auto fwrite(void const* buffer, size_t size, size_t count, FILE* stream) noexcept -> size_t
    {
        if (!buffer || !stream || size == 0u || count == 0u)
        {
            return 0u;
        }
        size_t const total = size * count;
        if (stream->k == FILE::kind::stdout_k)
        {
            size_t const w = detail::console_output.write(static_cast<char const*>(buffer), total);
            if (w != total) stream->err_flag = true;
            return w / size;
        }
        if (stream->k == FILE::kind::stderr_k)
        {
            luna::pal::u64 w = luna::pal::console_write_stderr(buffer, total);
            return static_cast<size_t>(w) / size;
        }
        if (stream->k == FILE::kind::pal_file)
        {
            luna::pal::u64 w = 0ull;
            luna::pal::pal_status st = luna::pal::write_file(stream->fh, buffer, total, w);
            if (!luna::pal::pal_ok(st))
            {
                stream->err_flag = true;
            }
            return static_cast<size_t>(w) / size;
        }
        if (stream->k == FILE::kind::mem_tmp)
        {
            auto const* src = static_cast<char const*>(buffer);
            if (stream->mem_pos == stream->mem_buf.size())
            {
                stream->mem_buf.append(string_view(src, total));
                stream->mem_pos = stream->mem_buf.size();
            }
            else
            {
                for (size_t i = 0u; i < total; ++i)
                {
                    if (stream->mem_pos < stream->mem_buf.size())
                    {
                        stream->mem_buf[stream->mem_pos++] = src[i];
                    }
                    else
                    {
                        stream->mem_buf.push_back(src[i]);
                        ++stream->mem_pos;
                    }
                }
            }
            return count;
        }
        return 0u;
    }

    inline int fseek(FILE* stream, long offset, int origin) noexcept
    {
        if (!stream)
        {
            return -1;
        }
        stream->eof_flag = false;
        stream->ungot = -1;
        if (stream->k == FILE::kind::mem_tmp)
        {
            long long base = 0;
            if (origin == SEEK_CUR)
            {
                base = static_cast<long long>(stream->mem_pos);
            }
            else if (origin == SEEK_END)
            {
                base = static_cast<long long>(stream->mem_buf.size());
            }
            else if (origin != SEEK_SET)
            {
                return -1;
            }
            long long const np = base + static_cast<long long>(offset);
            if (np < 0)
            {
                return -1;
            }
            stream->mem_pos = static_cast<size_t>(np);
            return 0;
        }
        if (stream->k == FILE::kind::pal_file)
        {
            luna::pal::seek_origin so = luna::pal::seek_origin::begin;
            if (origin == SEEK_CUR)
            {
                so = luna::pal::seek_origin::current;
            }
            else if (origin == SEEK_END)
            {
                so = luna::pal::seek_origin::end;
            }
            luna::pal::u64 new_pos = 0ull;
            return luna::pal::pal_ok(luna::pal::seek_file(stream->fh, offset, so, new_pos)) ? 0 : -1;
        }
        return -1;
    }

    [[nodiscard]] inline auto ftell(FILE* stream) noexcept -> long
    {
        if (!stream)
        {
            return -1L;
        }
        if (stream->k == FILE::kind::mem_tmp)
        {
            return static_cast<long>(stream->mem_pos);
        }
        if (stream->k == FILE::kind::pal_file)
        {
            luna::pal::u64 pos = 0ull;
            if (!luna::pal::pal_ok(luna::pal::seek_file(stream->fh, 0, luna::pal::seek_origin::current, pos)))
            {
                return -1L;
            }
            return static_cast<long>(pos);
        }
        return -1L;
    }

    inline void rewind(FILE* stream) noexcept
    {
        if (stream)
        {
            (void)fseek(stream, 0L, SEEK_SET);
            stream->err_flag = false;
            stream->eof_flag = false;
        }
    }

    [[nodiscard]] inline int feof(FILE* stream) noexcept
    {
        return (stream && stream->eof_flag) ? 1 : 0;
    }

    [[nodiscard]] inline int ferror(FILE* stream) noexcept
    {
        return (stream && stream->err_flag) ? 1 : 0;
    }

    inline void clearerr(FILE* stream) noexcept
    {
        if (stream)
        {
            stream->eof_flag = false;
            stream->err_flag = false;
        }
    }

    inline int fgetc(FILE* stream) noexcept
    {
        unsigned char c = 0u;
        if (fread(&c, 1u, 1u, stream) != 1u)
        {
            return EOF;
        }
        return static_cast<int>(c);
    }

    inline int getc(FILE* stream) noexcept
    {
        return fgetc(stream);
    }

    inline int getchar() noexcept
    {
        return fgetc(stdin);
    }

    inline int ungetc(int ch, FILE* stream) noexcept
    {
        if (!stream || ch == EOF)
        {
            return EOF;
        }
        if (stream->k == FILE::kind::stdin_k)
        {
            auto const pushed = scan_detail::luna_stdin_buffer.push(ch);
            if (pushed >= 0) stream->eof_flag = false;
            return pushed;
        }
        stream->ungot = static_cast<unsigned char>(ch);
        stream->eof_flag = false;
        return stream->ungot;
    }

    inline int fputc(int ch, FILE* stream) noexcept
    {
        unsigned char c = static_cast<unsigned char>(ch);
        if (fwrite(&c, 1u, 1u, stream) != 1u)
        {
            return EOF;
        }
        return static_cast<int>(c);
    }

    inline int putc(int ch, FILE* stream) noexcept
    {
        return fputc(ch, stream);
    }

    inline int putchar(int ch) noexcept
    {
        return fputc(ch, stdout);
    }

    inline int fputs(char const* str, FILE* stream) noexcept
    {
        if (!str || !stream)
        {
            return EOF;
        }
        size_t const n = strlen(str);
        return fwrite(str, 1u, n, stream) == n ? 0 : EOF;
    }

    inline int puts(char const* str) noexcept
    {
        if (fputs(str, stdout) == EOF)
        {
            return EOF;
        }
        return fputc('\n', stdout) == EOF ? EOF : 0;
    }

    inline auto fgets(char* str, int count, FILE* stream) noexcept -> char*
    {
        if (!str || count <= 0 || !stream)
        {
            return nullptr;
        }
        int pos = 0;
        while (pos + 1 < count)
        {
            int const c = fgetc(stream);
            if (c == EOF)
            {
                break;
            }
            str[pos++] = static_cast<char>(c);
            if (c == '\n')
            {
                break;
            }
        }
        if (pos == 0)
        {
            return nullptr;
        }
        str[pos] = '\0';
        return str;
    }

    inline int remove(char const* path) noexcept
    {
        return luna::pal::pal_ok(luna::pal::remove_path(path)) ? 0 : -1;
    }

    inline int rename(char const* old_p, char const* new_p) noexcept
    {
        return luna::pal::pal_ok(luna::pal::rename_path(old_p, new_p)) ? 0 : -1;
    }

    inline void perror(char const* s) noexcept
    {
        if (s && *s)
        {
            (void)fputs(s, stderr);
            (void)fputs(": ", stderr);
        }
        (void)fputs(strerror(luna::io_detail::g_errno), stderr);
        (void)fputc('\n', stderr);
    }

}

namespace luna::io_detail
{
    inline auto format_vprintf(
        char* buffer,
        std::size_t bufsz,
        char const* fmt,
        __builtin_va_list vlist
    ) noexcept -> int
    {
        if (!fmt)
        {
            return -1;
        }
        __builtin_va_list ap;
        __builtin_va_copy(ap, vlist);
        std::string out;

        auto next_signed = [&](int len_mod) noexcept -> long long
        {
            if (len_mod == 2)
            {
                return __builtin_va_arg(ap, long long);
            }
            if (len_mod == 1)
            {
                return static_cast<long long>(__builtin_va_arg(ap, long));
            }
            return static_cast<long long>(__builtin_va_arg(ap, int));
        };

        auto next_unsigned = [&](int len_mod) noexcept -> unsigned long long
        {
            if (len_mod == 2)
            {
                return __builtin_va_arg(ap, unsigned long long);
            }
            if (len_mod == 1)
            {
                return static_cast<unsigned long long>(
                    __builtin_va_arg(ap, unsigned long)
                );
            }
            return static_cast<unsigned long long>(
                __builtin_va_arg(ap, unsigned int)
            );
        };

        auto next_double = [&]() noexcept -> double
        {
            return __builtin_va_arg(ap, double);
        };

        auto next_cstr = [&]() noexcept -> char const*
        {
            return __builtin_va_arg(ap, char const*);
        };

        auto next_ptr = [&]() noexcept -> void const*
        {
            return __builtin_va_arg(ap, void const*);
        };

        for (std::size_t i = 0u; fmt[i] != '\0'; ++i)
        {
            if (fmt[i] != '%')
            {
                out.push_back(fmt[i]);
                continue;
            }
            ++i;
            if (fmt[i] == '\0')
            {
                break;
            }
            if (fmt[i] == '%')
            {
                out.push_back('%');
                continue;
            }
            bool left_align = false;
            bool force_sign = false;
            bool space_sign = false;
            bool alt = false;
            bool zero_pad = false;
            for (;;)
            {
                if (fmt[i] == '-')
                {
                    left_align = true;
                }
                else if (fmt[i] == '+')
                {
                    force_sign = true;
                }
                else if (fmt[i] == ' ')
                {
                    space_sign = true;
                }
                else if (fmt[i] == '#')
                {
                    alt = true;
                }
                else if (fmt[i] == '0')
                {
                    zero_pad = true;
                }
                else
                {
                    break;
                }
                ++i;
            }
            int width = 0;
            if (fmt[i] == '*')
            {
                width = static_cast<int>(next_signed(0));
                if (width < 0)
                {
                    left_align = true;
                    width = -width;
                }
                ++i;
            }
            else
            {
                while (fmt[i] >= '0' && fmt[i] <= '9')
                {
                    width = width * 10 + (fmt[i] - '0');
                    ++i;
                }
            }
            int prec = -1;
            if (fmt[i] == '.')
            {
                ++i;
                if (fmt[i] == '*')
                {
                    prec = static_cast<int>(next_signed(0));
                    ++i;
                }
                else
                {
                    prec = 0;
                    while (fmt[i] >= '0' && fmt[i] <= '9')
                    {
                        prec = prec * 10 + (fmt[i] - '0');
                        ++i;
                    }
                }
            }
            int length_mod = 0;
            if (fmt[i] == 'l')
            {
                length_mod = 1;
                ++i;
                if (fmt[i] == 'l')
                {
                    length_mod = 2;
                    ++i;
                }
            }
            else if (fmt[i] == 'h')
            {
                length_mod = -1;
                ++i;
                if (fmt[i] == 'h')
                {
                    length_mod = -2;
                    ++i;
                }
            }
            else if (fmt[i] == 'z' || fmt[i] == 't' || fmt[i] == 'j')
            {
                length_mod = 2;
                ++i;
            }

            char const spec = fmt[i];
            std::string prefix;
            std::string body;
            if (spec == 'd' || spec == 'i')
            {
                long long const v = next_signed(length_mod);
                if (v < 0)
                {
                    prefix.push_back('-');
                    unsigned long long const mag = 0ull - static_cast<unsigned long long>(v);
                    char tmp[32] =
                    {
                        0
                    };
                    auto r = std::to_chars(tmp, tmp + sizeof(tmp), mag, 10);
                    body = std::string(std::string_view(tmp, static_cast<std::size_t>(r.ptr - tmp)));
                }
                else
                {
                    if (force_sign)
                    {
                        prefix.push_back('+');
                    }
                    else if (space_sign)
                    {
                        prefix.push_back(' ');
                    }
                    char tmp[32] =
                    {
                        0
                    };
                    auto r = std::to_chars(tmp, tmp + sizeof(tmp), static_cast<unsigned long long>(v), 10);
                    body = std::string(std::string_view(tmp, static_cast<std::size_t>(r.ptr - tmp)));
                }
            }
            else if (spec == 'u' || spec == 'o' || spec == 'x' || spec == 'X')
            {
                unsigned long long const v = next_unsigned(length_mod);
                int const base = (spec == 'o') ? 8 : ((spec == 'x' || spec == 'X') ? 16 : 10);
                if (alt && v != 0ull)
                {
                    if (spec == 'o')
                    {
                        prefix = "0";
                    }
                    else if (spec == 'x')
                    {
                        prefix = "0x";
                    }
                    else if (spec == 'X')
                    {
                        prefix = "0X";
                    }
                }
                char tmp[72] =
                {
                    0
                };
                auto r = std::to_chars(tmp, tmp + sizeof(tmp), v, base);
                std::size_t const len = static_cast<std::size_t>(r.ptr - tmp);
                if (spec == 'X')
                {
                    for (std::size_t k = 0u; k < len; ++k)
                    {
                        if (tmp[k] >= 'a' && tmp[k] <= 'f')
                        {
                            tmp[k] = static_cast<char>(tmp[k] - 'a' + 'A');
                        }
                    }
                }
                body = std::string(std::string_view(tmp, len));
            }
            else if (spec == 'p')
            {
                void const* p = next_ptr();
                prefix = "0x";
                char tmp[24] =
                {
                    0
                };
                auto r = std::to_chars(tmp, tmp + sizeof(tmp), reinterpret_cast<std::uintptr_t>(p), 16);
                body = std::string(std::string_view(tmp, static_cast<std::size_t>(r.ptr - tmp)));
            }
            else if (spec == 'c')
            {
                char const ch = static_cast<char>(next_signed(0));
                body.push_back(ch);
            }
            else if (spec == 's')
            {
                char const* s = next_cstr();
                if (!s)
                {
                    s = "(null)";
                }
                std::size_t slen = cstr_len_t(s);
                if (prec >= 0 && static_cast<std::size_t>(prec) < slen)
                {
                    slen = static_cast<std::size_t>(prec);
                }
                body = std::string(std::string_view(s, slen));
            }
            else if (spec == 'f' || spec == 'F' || spec == 'e' || spec == 'E' || spec == 'g' || spec == 'G')
            {
                double const d = next_double();
                std::chars_format cfmt = std::chars_format::general;
                if (spec == 'f' || spec == 'F')
                {
                    cfmt = std::chars_format::fixed;
                }
                else if (spec == 'e' || spec == 'E')
                {
                    cfmt = std::chars_format::scientific;
                }
                char tmp[256] =
                {
                    0
                };
                int const p_eff = prec >= 0 ? prec : 6;
                auto r = std::to_chars(tmp, tmp + sizeof(tmp), d, cfmt, p_eff);
                body = std::string(std::string_view(tmp, static_cast<std::size_t>(r.ptr - tmp)));
            }
            else
            {
                body.push_back(spec);
            }

            std::size_t const total = prefix.size() + body.size();
            std::size_t const min_w = width > 0 ? static_cast<std::size_t>(width) : 0u;
            if (total >= min_w)
            {
                out.append(prefix);
                out.append(body);
            }
            else
            {
                std::size_t const pad = min_w - total;
                if (left_align)
                {
                    out.append(prefix);
                    out.append(body);
                    for (std::size_t k = 0u; k < pad; ++k)
                    {
                        out.push_back(' ');
                    }
                }
                else if (zero_pad)
                {
                    out.append(prefix);
                    for (std::size_t k = 0u; k < pad; ++k)
                    {
                        out.push_back('0');
                    }
                    out.append(body);
                }
                else
                {
                    for (std::size_t k = 0u; k < pad; ++k)
                    {
                        out.push_back(' ');
                    }
                    out.append(prefix);
                    out.append(body);
                }
            }
        }

        __builtin_va_end(ap);
        if (buffer && bufsz > 0u)
        {
            std::size_t const copy_n = out.size() < (bufsz - 1u) ? out.size() : (bufsz - 1u);
            if (copy_n > 0u)
            {
                (void)luna::pal::copy_bytes(buffer, out.data(), copy_n);
            }
            buffer[copy_n] = '\0';
        }
        return static_cast<int>(out.size());
    }

    inline auto write_vprintf_stream(
        std::FILE* stream,
        char const* fmt,
        __builtin_va_list vlist
    ) noexcept -> int
    {
        char stack_buf[1024] =
        {
            0
        };
        int const n = format_vprintf(stack_buf, sizeof(stack_buf), fmt, vlist);
        if (n < 0)
        {
            return n;
        }
        if (static_cast<std::size_t>(n) < sizeof(stack_buf))
        {
            (void)std::fwrite(stack_buf, 1u, static_cast<std::size_t>(n), stream);
            return n;
        }
        std::string big;
        big.resize(static_cast<std::size_t>(n) + 1u);
        (void)format_vprintf(big.data(), big.size(), fmt, vlist);
        (void)std::fwrite(big.data(), 1u, static_cast<std::size_t>(n), stream);
        return n;
    }
}

export namespace std
{
    inline int vsnprintf(char* buffer, size_t bufsz, char const* fmt, va_list vlist) noexcept
    {
        return luna::io_detail::format_vprintf(buffer, bufsz, fmt, vlist);
    }

    inline int snprintf(char* buffer, size_t bufsz, char const* fmt, ...) noexcept
    {
        va_list ap;
        __builtin_va_start(ap, fmt);
        int const r = luna::io_detail::format_vprintf(buffer, bufsz, fmt, ap);
        __builtin_va_end(ap);
        return r;
    }

    inline int vsprintf(char* buffer, char const* fmt, va_list args) noexcept
    {
        return vsnprintf(buffer, 0x7FFFFFFFu, fmt, args);
    }

    inline int sprintf(char* buffer, char const* fmt, ...) noexcept
    {
        va_list ap;
        __builtin_va_start(ap, fmt);
        int const r = luna::io_detail::format_vprintf(buffer, 0x7FFFFFFFu, fmt, ap);
        __builtin_va_end(ap);
        return r;
    }

    inline int vfprintf(FILE* stream, char const* fmt, va_list args) noexcept
    {
        return luna::io_detail::write_vprintf_stream(stream, fmt, args);
    }

    inline int fprintf(FILE* stream, char const* fmt, ...) noexcept
    {
        va_list ap;
        __builtin_va_start(ap, fmt);
        int const r = luna::io_detail::write_vprintf_stream(stream, fmt, ap);
        __builtin_va_end(ap);
        return r;
    }

    inline int vprintf(char const* fmt, va_list args) noexcept
    {
        return vfprintf(stdout, fmt, args);
    }

    inline int printf(char const* fmt, ...) noexcept
    {
        va_list ap;
        __builtin_va_start(ap, fmt);
        int const r = luna::io_detail::write_vprintf_stream(stdout, fmt, ap);
        __builtin_va_end(ap);
        return r;
    }

    // <print> FILE* overloads
    inline void vprint_unicode(FILE* stream, string_view fmt, format_args args)
    {
        string out = vformat(fmt, args);
        (void)fwrite(out.data(), 1u, out.size(), stream);
    }

    inline void vprint_nonunicode(FILE* stream, string_view fmt, format_args args)
    {
        vprint_unicode(stream, fmt, args);
    }

    template <typename... args_t>
    inline void print(FILE* stream, format_string<args_t...> fmt, args_t&&... args)
    {
        auto store = make_format_args(args...);
        vprint_unicode(stream, fmt.get(), store);
    }

    template <typename... args_t>
    inline void println(FILE* stream, format_string<args_t...> fmt, args_t&&... args)
    {
        string out = format(fmt, forward<args_t>(args)...);
        out.push_back('\n');
        (void)fwrite(out.data(), 1u, out.size(), stream);
    }

    inline void println(FILE* stream)
    {
        (void)fputc('\n', stream);
    }

    // === <iosfwd> / <ios> / <streambuf> ===

    using streamsize = long long;

    class ios_base
    {
      public:

        using fmtflags = unsigned int;
        static constexpr fmtflags boolalpha = 1u << 0u;
        static constexpr fmtflags dec = 1u << 1u;
        static constexpr fmtflags fixed = 1u << 2u;
        static constexpr fmtflags hex = 1u << 3u;
        static constexpr fmtflags internal = 1u << 4u;
        static constexpr fmtflags left = 1u << 5u;
        static constexpr fmtflags oct = 1u << 6u;
        static constexpr fmtflags right = 1u << 7u;
        static constexpr fmtflags scientific = 1u << 8u;
        static constexpr fmtflags showbase = 1u << 9u;
        static constexpr fmtflags showpoint = 1u << 10u;
        static constexpr fmtflags showpos = 1u << 11u;
        static constexpr fmtflags skipws = 1u << 12u;
        static constexpr fmtflags unitbuf = 1u << 13u;
        static constexpr fmtflags uppercase = 1u << 14u;
        static constexpr fmtflags adjustfield = left | right | internal;
        static constexpr fmtflags basefield = dec | oct | hex;
        static constexpr fmtflags floatfield = scientific | fixed;

        using iostate = unsigned int;
        static constexpr iostate goodbit = 0u;
        static constexpr iostate badbit = 1u << 0u;
        static constexpr iostate eofbit = 1u << 1u;
        static constexpr iostate failbit = 1u << 2u;

        using openmode = unsigned int;
        static constexpr openmode app = 1u << 0u;
        static constexpr openmode binary = 1u << 1u;
        static constexpr openmode in = 1u << 2u;
        static constexpr openmode out = 1u << 3u;
        static constexpr openmode trunc = 1u << 4u;
        static constexpr openmode ate = 1u << 5u;
        static constexpr openmode noreplace = 1u << 6u;

        using seekdir = unsigned int;
        static constexpr seekdir beg = 0u;
        static constexpr seekdir cur = 1u;
        static constexpr seekdir end = 2u;

        class failure : public runtime_error
        {
          public:

            explicit failure(string const& msg)
                : runtime_error(msg.c_str())
            {
            }

            explicit failure(char const* msg)
                : runtime_error(msg)
            {
            }
        };

        ios_base(ios_base const&) = delete;
        auto operator=(ios_base const&) -> ios_base& = delete;

        virtual ~ios_base() = default;

        [[nodiscard]] auto flags() const noexcept -> fmtflags
        {
            return flags_;
        }

        auto flags(fmtflags f) noexcept -> fmtflags
        {
            fmtflags const prev = flags_;
            flags_ = f;
            return prev;
        }

        auto setf(fmtflags f) noexcept -> fmtflags
        {
            fmtflags const prev = flags_;
            flags_ |= f;
            return prev;
        }

        auto setf(fmtflags f, fmtflags mask) noexcept -> fmtflags
        {
            fmtflags const prev = flags_;
            flags_ = (flags_ & ~mask) | (f & mask);
            return prev;
        }

        void unsetf(fmtflags mask) noexcept
        {
            flags_ &= ~mask;
        }

        [[nodiscard]] auto precision() const noexcept -> streamsize
        {
            return prec_;
        }

        auto precision(streamsize p) noexcept -> streamsize
        {
            streamsize const prev = prec_;
            prec_ = p;
            return prev;
        }

        [[nodiscard]] auto width() const noexcept -> streamsize
        {
            return width_;
        }

        auto width(streamsize w) noexcept -> streamsize
        {
            streamsize const prev = width_;
            width_ = w;
            return prev;
        }

        auto imbue(locale const& loc) -> locale
        {
            locale prev = loc_;
            loc_ = loc;
            return prev;
        }

        [[nodiscard]] auto getloc() const -> locale
        {
            return loc_;
        }

        static auto sync_with_stdio(bool enabled = true) noexcept -> bool
        {
            return __atomic_exchange_n(
                &luna::io_detail::luna_stdio_independent, enabled ? 0u : 1u, __ATOMIC_ACQ_REL
            ) == 0;
        }

      protected:

        ios_base() noexcept = default;

      private:

        fmtflags flags_ = skipws | dec;
        streamsize prec_ = 6;
        streamsize width_ = 0;
        locale loc_;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_streambuf
    {
      public:

        using char_type = char_t;
        using traits_type = traits_t;
        using int_type = typename traits_t::int_type;
        using pos_type = streampos;
        using off_type = streamoff;

        virtual ~basic_streambuf() = default;

        auto pubimbue(locale const& loc) -> locale
        {
            locale prev = loc_;
            loc_ = loc;
            return prev;
        }

        [[nodiscard]] auto getloc() const -> locale
        {
            return loc_;
        }

        auto pubsetbuf(char_type* s, streamsize n) -> basic_streambuf*
        {
            return setbuf(s, n);
        }

        auto pubseekoff(
            off_type off,
            ios_base::seekdir way,
            ios_base::openmode which = ios_base::in | ios_base::out
        ) -> pos_type
        {
            return seekoff(off, way, which);
        }

        auto pubseekpos(
            pos_type sp,
            ios_base::openmode which = ios_base::in | ios_base::out
        ) -> pos_type
        {
            return seekpos(sp, which);
        }

        auto pubsync() -> int
        {
            return sync();
        }

        [[nodiscard]] auto in_avail() -> streamsize
        {
            if (gptr_ && egptr_ && gptr_ < egptr_)
            {
                return static_cast<streamsize>(egptr_ - gptr_);
            }
            return showmanyc();
        }

        auto snextc() -> int_type
        {
            if (traits_t::eq_int_type(sbumpc(), traits_t::eof()))
            {
                return traits_t::eof();
            }
            return sgetc();
        }

        auto sbumpc() -> int_type
        {
            if (gptr_ && gptr_ < egptr_)
            {
                return traits_t::to_int_type(*gptr_++);
            }
            return uflow();
        }

        auto sgetc() -> int_type
        {
            if (gptr_ && gptr_ < egptr_)
            {
                return traits_t::to_int_type(*gptr_);
            }
            return underflow();
        }

        auto sgetn(char_type* s, streamsize count) -> streamsize
        {
            return xsgetn(s, count);
        }

        auto sputbackc(char_type c) -> int_type
        {
            if (gptr_ && eback_ && gptr_ > eback_ && traits_t::eq(c, gptr_[-1]))
            {
                --gptr_;
                return traits_t::to_int_type(*gptr_);
            }
            return pbackfail(traits_t::to_int_type(c));
        }

        auto sungetc() -> int_type
        {
            if (gptr_ && eback_ && gptr_ > eback_)
            {
                --gptr_;
                return traits_t::to_int_type(*gptr_);
            }
            return pbackfail(traits_t::eof());
        }

        auto sputc(char_type c) -> int_type
        {
            if (pptr_ && pptr_ < epptr_)
            {
                *pptr_++ = c;
                return traits_t::to_int_type(c);
            }
            return overflow(traits_t::to_int_type(c));
        }

        auto sputn(char_type const* s, streamsize count) -> streamsize
        {
            return xsputn(s, count);
        }

      protected:

        basic_streambuf() = default;

        [[nodiscard]] auto eback() const noexcept -> char_type*
        {
            return eback_;
        }

        [[nodiscard]] auto gptr() const noexcept -> char_type*
        {
            return gptr_;
        }

        [[nodiscard]] auto egptr() const noexcept -> char_type*
        {
            return egptr_;
        }

        void gbump(int n) noexcept
        {
            gptr_ += n;
        }

        void setg(char_type* gbeg, char_type* gnext, char_type* gend) noexcept
        {
            eback_ = gbeg;
            gptr_ = gnext;
            egptr_ = gend;
        }

        [[nodiscard]] auto pbase() const noexcept -> char_type*
        {
            return pbase_;
        }

        [[nodiscard]] auto pptr() const noexcept -> char_type*
        {
            return pptr_;
        }

        [[nodiscard]] auto epptr() const noexcept -> char_type*
        {
            return epptr_;
        }

        void pbump(int n) noexcept
        {
            pptr_ += n;
        }

        void setp(char_type* pbeg, char_type* pend) noexcept
        {
            pbase_ = pbeg;
            pptr_ = pbeg;
            epptr_ = pend;
        }

        virtual auto setbuf(char_type*, streamsize) -> basic_streambuf*
        {
            return this;
        }

        virtual auto seekoff(
            off_type,
            ios_base::seekdir,
            ios_base::openmode = ios_base::in | ios_base::out
        ) -> pos_type
        {
            return pos_type(-1);
        }

        virtual auto seekpos(
            pos_type,
            ios_base::openmode = ios_base::in | ios_base::out
        ) -> pos_type
        {
            return pos_type(-1);
        }

        virtual auto sync() -> int
        {
            return 0;
        }

        virtual auto showmanyc() -> streamsize
        {
            return 0;
        }

        virtual auto xsgetn(char_type* s, streamsize count) -> streamsize
        {
            streamsize n = 0;
            while (n < count)
            {
                int_type const ch = sbumpc();
                if (traits_t::eq_int_type(ch, traits_t::eof()))
                {
                    break;
                }
                s[n++] = traits_t::to_char_type(ch);
            }
            return n;
        }

        virtual auto underflow() -> int_type
        {
            return traits_t::eof();
        }

        virtual auto uflow() -> int_type
        {
            int_type const ch = underflow();
            if (!traits_t::eq_int_type(ch, traits_t::eof()))
            {
                gbump(1);
            }
            return ch;
        }

        virtual auto pbackfail(int_type = traits_t::eof()) -> int_type
        {
            return traits_t::eof();
        }

        virtual auto xsputn(char_type const* s, streamsize count) -> streamsize
        {
            streamsize n = 0;
            while (n < count)
            {
                if (traits_t::eq_int_type(sputc(s[n]), traits_t::eof()))
                {
                    break;
                }
                ++n;
            }
            return n;
        }

        virtual auto overflow(int_type = traits_t::eof()) -> int_type
        {
            return traits_t::eof();
        }

      private:

        char_type* eback_ = nullptr;
        char_type* gptr_ = nullptr;
        char_type* egptr_ = nullptr;
        char_type* pbase_ = nullptr;
        char_type* pptr_ = nullptr;
        char_type* epptr_ = nullptr;
        locale loc_;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_ostream;

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_ios : public ios_base
    {
      public:

        using char_type = char_t;
        using traits_type = traits_t;
        using int_type = typename traits_t::int_type;
        using iostate = ios_base::iostate;
        using fmtflags = ios_base::fmtflags;
        using openmode = ios_base::openmode;
        using seekdir = ios_base::seekdir;
        using failure = ios_base::failure;

        explicit basic_ios(basic_streambuf<char_t, traits_t>* sb)
        {
            init(sb);
        }

        [[nodiscard]] auto good() const noexcept -> bool
        {
            return state_ == goodbit;
        }

        [[nodiscard]] auto eof() const noexcept -> bool
        {
            return (state_ & eofbit) != 0u;
        }

        [[nodiscard]] auto fail() const noexcept -> bool
        {
            return (state_ & (failbit | badbit)) != 0u;
        }

        [[nodiscard]] auto bad() const noexcept -> bool
        {
            return (state_ & badbit) != 0u;
        }

        [[nodiscard]] auto operator!() const noexcept -> bool
        {
            return fail();
        }

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return !fail();
        }

        [[nodiscard]] auto rdstate() const noexcept -> iostate
        {
            return state_;
        }

        void clear(iostate st = goodbit)
        {
            state_ = rdbuf_ ? st : (st | badbit);
            if ((state_ & exceptions_) != 0u)
            {
                throw failure("basic_ios::clear");
            }
        }

        void setstate(iostate st)
        {
            clear(state_ | st);
        }

        [[nodiscard]] auto exceptions() const noexcept -> iostate
        {
            return exceptions_;
        }

        void exceptions(iostate except)
        {
            exceptions_ = except;
            clear(state_);
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_streambuf<char_t, traits_t>*
        {
            return rdbuf_;
        }

        auto rdbuf(basic_streambuf<char_t, traits_t>* sb) -> basic_streambuf<char_t, traits_t>*
        {
            basic_streambuf<char_t, traits_t>* prev = rdbuf_;
            rdbuf_ = sb;
            clear();
            return prev;
        }

        [[nodiscard]] auto fill() const noexcept -> char_type
        {
            return fill_;
        }

        auto fill(char_type ch) noexcept -> char_type
        {
            char_type const prev = fill_;
            fill_ = ch;
            return prev;
        }

        [[nodiscard]] auto tie() const noexcept -> basic_ostream<char_t, traits_t>*
        {
            return tie_;
        }

        auto tie(basic_ostream<char_t, traits_t>* str) noexcept -> basic_ostream<char_t, traits_t>*
        {
            basic_ostream<char_t, traits_t>* prev = tie_;
            tie_ = str;
            return prev;
        }

      protected:

        basic_ios() noexcept = default;

        void init(basic_streambuf<char_t, traits_t>* sb)
        {
            rdbuf_ = sb;
            state_ = sb ? goodbit : badbit;
            exceptions_ = goodbit;
            (void)this->flags(skipws | dec);
            (void)this->width(0);
            (void)this->precision(6);
            fill_ = char_type(' ');
            tie_ = nullptr;
        }

      private:

        basic_streambuf<char_t, traits_t>* rdbuf_ = nullptr;
        iostate state_ = badbit;
        iostate exceptions_ = goodbit;
        char_type fill_ = char_type(' ');
        basic_ostream<char_t, traits_t>* tie_ = nullptr;
    };

    // === <ostream> ===

    template <typename char_t, typename traits_t>
    class basic_ostream : virtual public basic_ios<char_t, traits_t>
    {
      public:

        using char_type = char_t;
        using traits_type = traits_t;
        using int_type = typename traits_t::int_type;
        using pos_type = streampos;
        using off_type = streamoff;

        explicit basic_ostream(basic_streambuf<char_t, traits_t>* sb)
        {
            this->init(sb);
        }

        basic_ostream(basic_streambuf<char_t, traits_t>* sb, ios_base::fmtflags extra_flags)
        {
            this->init(sb);
            (void)this->setf(extra_flags);
        }

        ~basic_ostream() override = default;

      protected:

        basic_ostream() noexcept = default;

      public:

        class sentry
        {
          public:

            explicit sentry(basic_ostream& os)
                : os_(os)
            {
                if (os.good())
                {
                    if (os.tie())
                    {
                        (void)os.tie()->flush();
                    }
                    ok_ = true;
                }
            }

            ~sentry()
            {
                if ((os_.flags() & ios_base::unitbuf) != 0u && !os_.bad())
                {
                    (void)os_.flush();
                }
            }

            [[nodiscard]] explicit operator bool() const noexcept
            {
                return ok_;
            }

            sentry(sentry const&) = delete;
            auto operator=(sentry const&) -> sentry& = delete;

          private:

            basic_ostream& os_;
            bool ok_ = false;
        };

        auto put(char_type c) -> basic_ostream&
        {
            sentry s(*this);
            if (s)
            {
                if (traits_t::eq_int_type(this->rdbuf()->sputc(c), traits_t::eof()))
                {
                    this->setstate(ios_base::badbit);
                }
            }
            return *this;
        }

        auto write(char_type const* s, streamsize count) -> basic_ostream&
        {
            sentry sen(*this);
            if (sen && s && count > 0)
            {
                if (this->rdbuf()->sputn(s, count) != count)
                {
                    this->setstate(ios_base::badbit);
                }
            }
            return *this;
        }

        auto flush() -> basic_ostream&
        {
            if (this->rdbuf())
            {
                if (this->rdbuf()->pubsync() == -1)
                {
                    this->setstate(ios_base::badbit);
                }
            }
            return *this;
        }

        [[nodiscard]] auto tellp() -> pos_type
        {
            if (this->fail() || !this->rdbuf())
            {
                return pos_type(-1);
            }
            return this->rdbuf()->pubseekoff(0, ios_base::cur, ios_base::out);
        }

        auto seekp(pos_type pos) -> basic_ostream&
        {
            if (!this->fail() && this->rdbuf())
            {
                if (this->rdbuf()->pubseekpos(pos, ios_base::out) == pos_type(-1))
                {
                    this->setstate(ios_base::failbit);
                }
            }
            return *this;
        }

        auto seekp(off_type off, ios_base::seekdir dir) -> basic_ostream&
        {
            if (!this->fail() && this->rdbuf())
            {
                if (this->rdbuf()->pubseekoff(off, dir, ios_base::out) == pos_type(-1))
                {
                    this->setstate(ios_base::failbit);
                }
            }
            return *this;
        }

        auto operator<<(basic_ostream& (*pf)(basic_ostream&)) -> basic_ostream&
        {
            return pf(*this);
        }

        auto operator<<(ios_base& (*pf)(ios_base&)) -> basic_ostream&
        {
            (void)pf(*this);
            return *this;
        }

        auto operator<<(bool v) -> basic_ostream&
        {
            if ((this->flags() & ios_base::boolalpha) != 0u)
            {
                return write_padded(v ? "true" : "false", v ? 4u : 5u);
            }
            return *this << static_cast<long>(v ? 1 : 0);
        }

        auto operator<<(short v) -> basic_ostream&
        {
            return emit_signed(v);
        }

        auto operator<<(unsigned short v) -> basic_ostream&
        {
            return emit_unsigned(v);
        }

        auto operator<<(int v) -> basic_ostream&
        {
            return emit_signed(v);
        }

        auto operator<<(unsigned int v) -> basic_ostream&
        {
            return emit_unsigned(v);
        }

        auto operator<<(long v) -> basic_ostream&
        {
            return emit_signed(v);
        }

        auto operator<<(unsigned long v) -> basic_ostream&
        {
            return emit_unsigned(v);
        }

        auto operator<<(long long v) -> basic_ostream&
        {
            return emit_signed(v);
        }

        auto operator<<(unsigned long long v) -> basic_ostream&
        {
            return emit_unsigned(v);
        }

        auto operator<<(float v) -> basic_ostream&
        {
            return emit_float(static_cast<double>(v));
        }

        auto operator<<(double v) -> basic_ostream&
        {
            return emit_float(v);
        }

        auto operator<<(long double v) -> basic_ostream&
        {
            return emit_float(static_cast<double>(v));
        }

        auto operator<<(void const* p) -> basic_ostream&
        {
            char buf[24] =
            {
                '0', 'x', 0
            };
            auto r = to_chars(buf + 2, buf + sizeof(buf), reinterpret_cast<uintptr_t>(p), 16);
            return write_padded(buf, static_cast<size_t>(r.ptr - buf));
        }

        auto write_padded(char const* s, size_t len) -> basic_ostream&
        {
            sentry sen(*this);
            if (!sen)
            {
                return *this;
            }
            streamsize const w = this->width();
            this->width(0);
            if (w > static_cast<streamsize>(len))
            {
                size_t const pad = static_cast<size_t>(w) - len;
                bool const is_left = (this->flags() & ios_base::adjustfield) == ios_base::left;
                if (!is_left)
                {
                    for (size_t i = 0u; i < pad; ++i)
                    {
                        if (traits_t::eq_int_type(this->rdbuf()->sputc(this->fill()), traits_t::eof()))
                        {
                            this->setstate(ios_base::badbit);
                            return *this;
                        }
                    }
                }
                for (size_t i = 0u; i < len; ++i)
                {
                    if (traits_t::eq_int_type(this->rdbuf()->sputc(static_cast<char_type>(s[i])), traits_t::eof()))
                    {
                        this->setstate(ios_base::badbit);
                        return *this;
                    }
                }
                if (is_left)
                {
                    for (size_t i = 0u; i < pad; ++i)
                    {
                        if (traits_t::eq_int_type(this->rdbuf()->sputc(this->fill()), traits_t::eof()))
                        {
                            this->setstate(ios_base::badbit);
                            return *this;
                        }
                    }
                }
                return *this;
            }
            for (size_t i = 0u; i < len; ++i)
            {
                if (traits_t::eq_int_type(this->rdbuf()->sputc(static_cast<char_type>(s[i])), traits_t::eof()))
                {
                    this->setstate(ios_base::badbit);
                    return *this;
                }
            }
            return *this;
        }

      private:

        template <typename int_t>
        auto emit_signed(int_t v) -> basic_ostream&
        {
            ios_base::fmtflags const base_f = this->flags() & ios_base::basefield;
            if (base_f == ios_base::hex || base_f == ios_base::oct)
            {
                return emit_unsigned(static_cast<make_unsigned_t<int_t>>(v));
            }
            char buf[40] =
            {
                0
            };
            size_t pos = 0u;
            if (v >= 0 && (this->flags() & ios_base::showpos) != 0u)
            {
                buf[pos++] = '+';
            }
            auto r = to_chars(buf + pos, buf + sizeof(buf), v, 10);
            return write_padded(buf, static_cast<size_t>(r.ptr - buf));
        }

        template <typename uint_t>
        auto emit_unsigned(uint_t v) -> basic_ostream&
        {
            ios_base::fmtflags const base_f = this->flags() & ios_base::basefield;
            int const base = (base_f == ios_base::hex) ? 16 : ((base_f == ios_base::oct) ? 8 : 10);
            char buf[72] =
            {
                0
            };
            size_t pos = 0u;
            if ((this->flags() & ios_base::showbase) != 0u && v != 0)
            {
                if (base == 16)
                {
                    buf[pos++] = '0';
                    buf[pos++] = (this->flags() & ios_base::uppercase) != 0u ? 'X' : 'x';
                }
                else if (base == 8)
                {
                    buf[pos++] = '0';
                }
            }
            auto r = to_chars(buf + pos, buf + sizeof(buf), v, base);
            size_t const total = static_cast<size_t>(r.ptr - buf);
            if (base == 16 && (this->flags() & ios_base::uppercase) != 0u)
            {
                for (size_t i = pos; i < total; ++i)
                {
                    if (buf[i] >= 'a' && buf[i] <= 'f')
                    {
                        buf[i] = static_cast<char>(buf[i] - 'a' + 'A');
                    }
                }
            }
            return write_padded(buf, total);
        }

        auto emit_float(double v) -> basic_ostream&
        {
            ios_base::fmtflags const ff = this->flags() & ios_base::floatfield;
            chars_format cfmt = chars_format::general;
            if (ff == ios_base::fixed)
            {
                cfmt = chars_format::fixed;
            }
            else if (ff == ios_base::scientific)
            {
                cfmt = chars_format::scientific;
            }
            else if (ff == (ios_base::fixed | ios_base::scientific))
            {
                cfmt = chars_format::hex;
            }
            char buf[256] =
            {
                0
            };
            int const p = static_cast<int>(this->precision());
            auto r = to_chars(buf, buf + sizeof(buf), v, cfmt, p >= 0 ? p : 6);
            return write_padded(buf, static_cast<size_t>(r.ptr - buf));
        }
    };

    template <typename char_t, typename traits_t>
    inline auto operator<<(basic_ostream<char_t, traits_t>& os, char_t c) -> basic_ostream<char_t, traits_t>&
    {
        char const ch = static_cast<char>(c);
        return os.write_padded(&ch, 1u);
    }

    template <typename char_t, typename traits_t>
    inline auto operator<<(basic_ostream<char_t, traits_t>& os, char const* s) -> basic_ostream<char_t, traits_t>&
    {
        if (!s)
        {
            os.setstate(ios_base::badbit);
            return os;
        }
        return os.write_padded(s, strlen(s));
    }

    template <typename char_t, typename traits_t>
    inline auto operator<<(
        basic_ostream<char_t, traits_t>& os,
        basic_string_view<char_t, traits_t> sv
    ) -> basic_ostream<char_t, traits_t>&
    {
        return os.write_padded(sv.data(), sv.size());
    }

    template <typename char_t, typename traits_t, typename alloc_t>
    inline auto operator<<(
        basic_ostream<char_t, traits_t>& os,
        basic_string<char_t, traits_t, alloc_t> const& s
    ) -> basic_ostream<char_t, traits_t>&
    {
        return os.write_padded(s.data(), s.size());
    }

    template <typename traits_t, typename rep_t, typename period_t>
    inline auto operator<<(
        basic_ostream<char, traits_t>& os,
        chrono::duration<rep_t, period_t> const& d
    ) -> basic_ostream<char, traits_t>&
    {
        string const s = format("{}", d);
        return os.write_padded(s.data(), s.size());
    }

    template <typename char_t, typename traits_t>
    inline auto endl(basic_ostream<char_t, traits_t>& os) -> basic_ostream<char_t, traits_t>&
    {
        os.put(char_t('\n'));
        return os.flush();
    }

    template <typename char_t, typename traits_t>
    inline auto ends(basic_ostream<char_t, traits_t>& os) -> basic_ostream<char_t, traits_t>&
    {
        return os.put(char_t('\0'));
    }

    template <typename char_t, typename traits_t>
    inline auto flush(basic_ostream<char_t, traits_t>& os) -> basic_ostream<char_t, traits_t>&
    {
        return os.flush();
    }

    // === <istream> ===

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_istream : virtual public basic_ios<char_t, traits_t>
    {
      public:

        using char_type = char_t;
        using traits_type = traits_t;
        using int_type = typename traits_t::int_type;
        using pos_type = streampos;
        using off_type = streamoff;

        explicit basic_istream(basic_streambuf<char_t, traits_t>* sb)
        {
            this->init(sb);
        }

        basic_istream(
            basic_streambuf<char_t, traits_t>* sb,
            basic_ostream<char_t, traits_t>* tied
        )
        {
            this->init(sb);
            (void)this->tie(tied);
        }

        ~basic_istream() override = default;

        class sentry
        {
          public:

            explicit sentry(basic_istream& is, bool noskipws = false)
            {
                if (!is.good())
                {
                    is.setstate(ios_base::failbit);
                    return;
                }
                if (is.tie())
                {
                    (void)is.tie()->flush();
                }
                if (!noskipws && (is.flags() & ios_base::skipws) != 0u)
                {
                    for (;;)
                    {
                        int_type const ch = is.rdbuf()->sgetc();
                        if (traits_t::eq_int_type(ch, traits_t::eof()))
                        {
                            is.setstate(ios_base::eofbit | ios_base::failbit);
                            return;
                        }
                        if (isspace(static_cast<unsigned char>(traits_t::to_char_type(ch))) == 0)
                        {
                            break;
                        }
                        (void)is.rdbuf()->sbumpc();
                    }
                }
                ok_ = true;
            }

            [[nodiscard]] explicit operator bool() const noexcept
            {
                return ok_;
            }

            sentry(sentry const&) = delete;
            auto operator=(sentry const&) -> sentry& = delete;

          private:

            bool ok_ = false;
        };

        [[nodiscard]] auto gcount() const noexcept -> streamsize
        {
            return gcount_;
        }

        auto get() -> int_type
        {
            gcount_ = 0;
            sentry sen(*this, true);
            if (!sen)
            {
                return traits_t::eof();
            }
            int_type const ch = this->rdbuf()->sbumpc();
            if (traits_t::eq_int_type(ch, traits_t::eof()))
            {
                this->setstate(ios_base::eofbit | ios_base::failbit);
            }
            else
            {
                gcount_ = 1;
            }
            return ch;
        }

        auto get(char_type& c) -> basic_istream&
        {
            int_type const ch = get();
            if (!traits_t::eq_int_type(ch, traits_t::eof()))
            {
                c = traits_t::to_char_type(ch);
            }
            return *this;
        }

        auto peek() -> int_type
        {
            gcount_ = 0;
            sentry sen(*this, true);
            if (!sen)
            {
                return traits_t::eof();
            }
            int_type const ch = this->rdbuf()->sgetc();
            if (traits_t::eq_int_type(ch, traits_t::eof()))
            {
                this->setstate(ios_base::eofbit);
            }
            return ch;
        }

        auto read(char_type* s, streamsize count) -> basic_istream&
        {
            gcount_ = 0;
            sentry sen(*this, true);
            if (sen && s && count > 0)
            {
                gcount_ = this->rdbuf()->sgetn(s, count);
                if (gcount_ < count)
                {
                    this->setstate(ios_base::eofbit | ios_base::failbit);
                }
            }
            return *this;
        }

        auto getline(char_type* s, streamsize count, char_type delim = char_type('\n')) -> basic_istream&
        {
            gcount_ = 0;
            sentry sen(*this, true);
            if (sen && s && count > 0)
            {
                while (gcount_ + 1 < count)
                {
                    int_type const ch = this->rdbuf()->sbumpc();
                    if (traits_t::eq_int_type(ch, traits_t::eof()))
                    {
                        this->setstate(ios_base::eofbit);
                        break;
                    }
                    char_type const c = traits_t::to_char_type(ch);
                    if (traits_t::eq(c, delim))
                    {
                        ++gcount_;
                        break;
                    }
                    s[gcount_++] = c;
                }
                s[gcount_ > 0 && gcount_ < count ? gcount_ : (count - 1)] = char_type(0);
                if (gcount_ == 0)
                {
                    this->setstate(ios_base::failbit);
                }
            }
            return *this;
        }

        auto ignore(streamsize count = 1, int_type delim = traits_t::eof()) -> basic_istream&
        {
            gcount_ = 0;
            sentry sen(*this, true);
            if (!sen)
            {
                return *this;
            }
            while (gcount_ < count)
            {
                int_type const ch = this->rdbuf()->sbumpc();
                if (traits_t::eq_int_type(ch, traits_t::eof()))
                {
                    this->setstate(ios_base::eofbit);
                    break;
                }
                ++gcount_;
                if (traits_t::eq_int_type(ch, delim))
                {
                    break;
                }
            }
            return *this;
        }

        auto unget() -> basic_istream&
        {
            gcount_ = 0;
            this->clear(this->rdstate() & ~ios_base::eofbit);
            if (this->rdbuf() && traits_t::eq_int_type(this->rdbuf()->sungetc(), traits_t::eof()))
            {
                this->setstate(ios_base::badbit);
            }
            return *this;
        }

        auto putback(char_type c) -> basic_istream&
        {
            gcount_ = 0;
            this->clear(this->rdstate() & ~ios_base::eofbit);
            if (this->rdbuf() && traits_t::eq_int_type(this->rdbuf()->sputbackc(c), traits_t::eof()))
            {
                this->setstate(ios_base::badbit);
            }
            return *this;
        }

        [[nodiscard]] auto tellg() -> pos_type
        {
            if (this->fail() || !this->rdbuf())
            {
                return pos_type(-1);
            }
            return this->rdbuf()->pubseekoff(0, ios_base::cur, ios_base::in);
        }

        auto seekg(pos_type pos) -> basic_istream&
        {
            this->clear(this->rdstate() & ~ios_base::eofbit);
            if (!this->fail() && this->rdbuf())
            {
                if (this->rdbuf()->pubseekpos(pos, ios_base::in) == pos_type(-1))
                {
                    this->setstate(ios_base::failbit);
                }
            }
            return *this;
        }

        auto seekg(off_type off, ios_base::seekdir dir) -> basic_istream&
        {
            this->clear(this->rdstate() & ~ios_base::eofbit);
            if (!this->fail() && this->rdbuf())
            {
                if (this->rdbuf()->pubseekoff(off, dir, ios_base::in) == pos_type(-1))
                {
                    this->setstate(ios_base::failbit);
                }
            }
            return *this;
        }

        auto operator>>(basic_istream& (*pf)(basic_istream&)) -> basic_istream&
        {
            return pf(*this);
        }

        auto operator>>(ios_base& (*pf)(ios_base&)) -> basic_istream&
        {
            (void)pf(*this);
            return *this;
        }

        auto operator>>(int& v) -> basic_istream&
        {
            return read_int(v);
        }

        auto operator>>(unsigned int& v) -> basic_istream&
        {
            return read_int(v);
        }

        auto operator>>(long& v) -> basic_istream&
        {
            return read_int(v);
        }

        auto operator>>(unsigned long& v) -> basic_istream&
        {
            return read_int(v);
        }

        auto operator>>(long long& v) -> basic_istream&
        {
            return read_int(v);
        }

        auto operator>>(unsigned long long& v) -> basic_istream&
        {
            return read_int(v);
        }

        auto operator>>(double& v) -> basic_istream&
        {
            return read_float(v);
        }

        auto operator>>(float& v) -> basic_istream&
        {
            double d = 0.0;
            read_float(d);
            if (!this->fail())
            {
                v = static_cast<float>(d);
            }
            return *this;
        }

        auto operator>>(bool& v) -> basic_istream&
        {
            long tmp = 0;
            read_int(tmp);
            if (!this->fail())
            {
                v = (tmp != 0);
            }
            return *this;
        }

      private:

        template <typename int_t>
        auto read_int(int_t& out) -> basic_istream&
        {
            sentry sen(*this);
            if (!sen)
            {
                return *this;
            }
            string tok;
            for (;;)
            {
                int_type const ch = this->rdbuf()->sgetc();
                if (traits_t::eq_int_type(ch, traits_t::eof()))
                {
                    this->setstate(ios_base::eofbit);
                    break;
                }
                char const c = static_cast<char>(traits_t::to_char_type(ch));
                if (tok.empty() && (c == '-' || c == '+'))
                {
                    tok.push_back(c);
                    (void)this->rdbuf()->sbumpc();
                    continue;
                }
                if (luna::io_detail::digit_val(c) >= 0 || c == 'x' || c == 'X')
                {
                    tok.push_back(c);
                    (void)this->rdbuf()->sbumpc();
                    continue;
                }
                break;
            }
            if (tok.empty())
            {
                this->setstate(ios_base::failbit);
                return *this;
            }
            char const* p = tok.c_str();
            char* end_p = nullptr;
            if constexpr (is_signed_v<int_t>)
            {
                long long val = strtoll(p, &end_p, 0);
                if (end_p == p)
                {
                    this->setstate(ios_base::failbit);
                }
                else
                {
                    out = static_cast<int_t>(val);
                }
            }
            else
            {
                unsigned long long val = strtoull(p, &end_p, 0);
                if (end_p == p)
                {
                    this->setstate(ios_base::failbit);
                }
                else
                {
                    out = static_cast<int_t>(val);
                }
            }
            return *this;
        }

        auto read_float(double& out) -> basic_istream&
        {
            sentry sen(*this);
            if (!sen)
            {
                return *this;
            }
            string tok;
            for (;;)
            {
                int_type const ch = this->rdbuf()->sgetc();
                if (traits_t::eq_int_type(ch, traits_t::eof()))
                {
                    this->setstate(ios_base::eofbit);
                    break;
                }
                char const c = static_cast<char>(traits_t::to_char_type(ch));
                if (isspace(static_cast<unsigned char>(c)) != 0)
                {
                    break;
                }
                tok.push_back(c);
                (void)this->rdbuf()->sbumpc();
            }
            auto r = from_chars(tok.data(), tok.data() + tok.size(), out);
            if (!r)
            {
                this->setstate(ios_base::failbit);
            }
            return *this;
        }

        streamsize gcount_ = 0;
    };

    template <typename char_t, typename traits_t>
    inline auto ws(basic_istream<char_t, traits_t>& is) -> basic_istream<char_t, traits_t>&
    {
        for (;;)
        {
            auto ch = is.peek();
            if (traits_t::eq_int_type(ch, traits_t::eof()))
            {
                is.setstate(ios_base::eofbit);
                break;
            }
            if (isspace(static_cast<unsigned char>(traits_t::to_char_type(ch))) == 0)
            {
                break;
            }
            (void)is.get();
        }
        return is;
    }

    template <typename char_t, typename traits_t>
    inline auto operator>>(basic_istream<char_t, traits_t>& is, char_t& c) -> basic_istream<char_t, traits_t>&
    {
        typename basic_istream<char_t, traits_t>::sentry sen(is);
        if (sen)
        {
            auto ch = is.rdbuf()->sbumpc();
            if (traits_t::eq_int_type(ch, traits_t::eof()))
            {
                is.setstate(ios_base::eofbit | ios_base::failbit);
            }
            else
            {
                c = traits_t::to_char_type(ch);
            }
        }
        return is;
    }

    template <typename char_t, typename traits_t, typename alloc_t>
    inline auto operator>>(
        basic_istream<char_t, traits_t>& is,
        basic_string<char_t, traits_t, alloc_t>& str
    ) -> basic_istream<char_t, traits_t>&
    {
        typename basic_istream<char_t, traits_t>::sentry sen(is);
        if (!sen)
        {
            return is;
        }
        str.clear();
        for (;;)
        {
            auto ch = is.rdbuf()->sgetc();
            if (traits_t::eq_int_type(ch, traits_t::eof()))
            {
                is.setstate(ios_base::eofbit);
                break;
            }
            char_t const c = traits_t::to_char_type(ch);
            if (isspace(static_cast<unsigned char>(c)) != 0)
            {
                break;
            }
            str.push_back(c);
            (void)is.rdbuf()->sbumpc();
        }
        if (str.empty())
        {
            is.setstate(ios_base::failbit);
        }
        return is;
    }

    template <typename char_t, typename traits_t, typename alloc_t>
    inline auto getline(
        basic_istream<char_t, traits_t>& is,
        basic_string<char_t, traits_t, alloc_t>& str,
        char_t delim = char_t('\n')
    ) -> basic_istream<char_t, traits_t>&
    {
        typename basic_istream<char_t, traits_t>::sentry sen(is, true);
        if (!sen)
        {
            return is;
        }
        str.clear();
        bool any = false;
        for (;;)
        {
            auto ch = is.rdbuf()->sbumpc();
            if (traits_t::eq_int_type(ch, traits_t::eof()))
            {
                is.setstate(ios_base::eofbit);
                break;
            }
            any = true;
            char_t const c = traits_t::to_char_type(ch);
            if (traits_t::eq(c, delim))
            {
                break;
            }
            str.push_back(c);
        }
        if (!any)
        {
            is.setstate(ios_base::failbit);
        }
        return is;
    }

    // std::chrono::parse stream extraction
    template <typename char_t, typename traits_t, typename parsable_t>
    inline auto operator>>(
        basic_istream<char_t, traits_t>& is,
        chrono::parse_manip<parsable_t> manip
    ) -> basic_istream<char_t, traits_t>&
    {
        typename basic_istream<char_t, traits_t>::sentry sen(is);
        if (!sen || !manip.fmt)
        {
            is.setstate(ios_base::failbit);
            return is;
        }
        auto read_fixed_int = [&](int digits, int& out_val) -> bool
        {
            int v = 0;
            for (int i = 0; i < digits; ++i)
            {
                auto ch = is.rdbuf()->sbumpc();
                if (traits_t::eq_int_type(ch, traits_t::eof()))
                {
                    return false;
                }
                char const c = static_cast<char>(traits_t::to_char_type(ch));
                if (c < '0' || c > '9')
                {
                    return false;
                }
                v = v * 10 + (c - '0');
            }
            out_val = v;
            return true;
        };

        int year_v = 1970;
        int month_v = 1;
        int day_v = 1;
        for (size_t i = 0u; manip.fmt[i] != '\0'; ++i)
        {
            if (manip.fmt[i] != '%')
            {
                auto ch = is.rdbuf()->sbumpc();
                if (traits_t::eq_int_type(ch, traits_t::eof())
                    || static_cast<char>(traits_t::to_char_type(ch)) != manip.fmt[i])
                {
                    is.setstate(ios_base::failbit);
                    return is;
                }
                continue;
            }
            ++i;
            char const sp = manip.fmt[i];
            if (sp == 'F')
            {
                auto expect_dash = [&]() -> bool
                {
                    auto ch = is.rdbuf()->sbumpc();
                    return !traits_t::eq_int_type(ch, traits_t::eof())
                        && static_cast<char>(traits_t::to_char_type(ch)) == '-';
                };
                if (!read_fixed_int(4, year_v) || !expect_dash()
                    || !read_fixed_int(2, month_v) || !expect_dash()
                    || !read_fixed_int(2, day_v))
                {
                    is.setstate(ios_base::failbit);
                    return is;
                }
            }
            else if (sp == 'Y')
            {
                if (!read_fixed_int(4, year_v))
                {
                    is.setstate(ios_base::failbit);
                    return is;
                }
            }
            else if (sp == 'm')
            {
                if (!read_fixed_int(2, month_v))
                {
                    is.setstate(ios_base::failbit);
                    return is;
                }
            }
            else if (sp == 'd')
            {
                if (!read_fixed_int(2, day_v))
                {
                    is.setstate(ios_base::failbit);
                    return is;
                }
            }
        }
        if constexpr (is_same_v<parsable_t, chrono::year_month_day>)
        {
            chrono::year_month_day ymd(
                chrono::year(year_v),
                chrono::month(static_cast<unsigned>(month_v)),
                chrono::day(static_cast<unsigned>(day_v))
            );
            if (!ymd.ok())
            {
                is.setstate(ios_base::failbit);
            }
            else
            {
                manip.target = ymd;
            }
        }
        return is;
    }

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_iostream
        : public basic_istream<char_t, traits_t>
        , public basic_ostream<char_t, traits_t>
    {
      public:

        using char_type = char_t;
        using traits_type = traits_t;
        using int_type = typename traits_t::int_type;
        using pos_type = streampos;
        using off_type = streamoff;

        explicit basic_iostream(basic_streambuf<char_t, traits_t>* sb)
            : basic_istream<char_t, traits_t>(sb)
            , basic_ostream<char_t, traits_t>()
        {
        }

        ~basic_iostream() override = default;
    };

    // === <iomanip> ===

    inline auto boolalpha(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::boolalpha);
        return str;
    }

    inline auto noboolalpha(ios_base& str) -> ios_base&
    {
        str.unsetf(ios_base::boolalpha);
        return str;
    }

    inline auto showbase(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::showbase);
        return str;
    }

    inline auto noshowbase(ios_base& str) -> ios_base&
    {
        str.unsetf(ios_base::showbase);
        return str;
    }

    inline auto showpos(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::showpos);
        return str;
    }

    inline auto noshowpos(ios_base& str) -> ios_base&
    {
        str.unsetf(ios_base::showpos);
        return str;
    }

    inline auto uppercase(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::uppercase);
        return str;
    }

    inline auto nouppercase(ios_base& str) -> ios_base&
    {
        str.unsetf(ios_base::uppercase);
        return str;
    }

    inline auto left(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::left, ios_base::adjustfield);
        return str;
    }

    inline auto right(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::right, ios_base::adjustfield);
        return str;
    }

    inline auto dec(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::dec, ios_base::basefield);
        return str;
    }

    inline auto hex(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::hex, ios_base::basefield);
        return str;
    }

    inline auto oct(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::oct, ios_base::basefield);
        return str;
    }

    inline auto fixed(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::fixed, ios_base::floatfield);
        return str;
    }

    inline auto scientific(ios_base& str) -> ios_base&
    {
        (void)str.setf(ios_base::scientific, ios_base::floatfield);
        return str;
    }

    inline auto defaultfloat(ios_base& str) -> ios_base&
    {
        str.unsetf(ios_base::floatfield);
        return str;
    }

    namespace detail
    {
        struct setw_t
        {
            int w = 0;
        };

        struct setprecision_t
        {
            int p = 0;
        };

        struct setfill_t
        {
            char c = ' ';
        };

        struct setbase_t
        {
            int b = 10;
        };
    }

    [[nodiscard]] constexpr auto setw(int n) noexcept -> detail::setw_t
    {
        return detail::setw_t(n);
    }

    [[nodiscard]] constexpr auto setprecision(int n) noexcept -> detail::setprecision_t
    {
        return detail::setprecision_t(n);
    }

    [[nodiscard]] constexpr auto setfill(char c) noexcept -> detail::setfill_t
    {
        return detail::setfill_t(c);
    }

    [[nodiscard]] constexpr auto setbase(int b) noexcept -> detail::setbase_t
    {
        return detail::setbase_t(b);
    }

    template <typename char_t, typename traits_t>
    inline auto operator<<(
        basic_ostream<char_t, traits_t>& os,
        detail::setw_t s
    ) -> basic_ostream<char_t, traits_t>&
    {
        (void)os.width(s.w);
        return os;
    }

    template <typename char_t, typename traits_t>
    inline auto operator<<(
        basic_ostream<char_t, traits_t>& os,
        detail::setprecision_t s
    ) -> basic_ostream<char_t, traits_t>&
    {
        (void)os.precision(s.p);
        return os;
    }

    template <typename char_t, typename traits_t>
    inline auto operator<<(
        basic_ostream<char_t, traits_t>& os,
        detail::setfill_t s
    ) -> basic_ostream<char_t, traits_t>&
    {
        (void)os.fill(static_cast<char_t>(s.c));
        return os;
    }

    template <typename char_t, typename traits_t>
    inline auto operator<<(
        basic_ostream<char_t, traits_t>& os,
        detail::setbase_t s
    ) -> basic_ostream<char_t, traits_t>&
    {
        ios_base::fmtflags f = (s.b == 8) ? ios_base::oct : ((s.b == 16) ? ios_base::hex : ios_base::dec);
        (void)os.setf(f, ios_base::basefield);
        return os;
    }

    // === <sstream> ===

    template <typename char_t, typename traits_t = char_traits<char_t>, typename alloc_t = allocator<char_t>>
    class basic_stringbuf : public basic_streambuf<char_t, traits_t>
    {
      public:

        using string_type = basic_string<char_t, traits_t, alloc_t>;
        using int_type = typename traits_t::int_type;
        using pos_type = streampos;
        using off_type = streamoff;

        explicit basic_stringbuf(ios_base::openmode mode = ios_base::in | ios_base::out)
            : mode_(mode)
        {
        }

        explicit basic_stringbuf(
            string_type const& s,
            ios_base::openmode mode = ios_base::in | ios_base::out
        )
            : str_(s)
            , mode_(mode)
        {
            if ((mode_ & ios_base::ate) != 0u)
            {
                out_pos_ = str_.size();
            }
        }

        explicit basic_stringbuf(
            basic_string_view<char_t, traits_t> sv,
            ios_base::openmode mode = ios_base::in | ios_base::out
        )
            : str_(sv)
            , mode_(mode)
        {
            if ((mode_ & ios_base::ate) != 0u)
            {
                out_pos_ = str_.size();
            }
        }

        [[nodiscard]] auto str() const -> string_type
        {
            return str_;
        }

        void str(string_type const& s)
        {
            str_ = s;
            in_pos_ = 0u;
            out_pos_ = (mode_ & ios_base::ate) != 0u ? str_.size() : 0u;
        }

        void str(basic_string_view<char_t, traits_t> sv)
        {
            str_ = string_type(sv);
            in_pos_ = 0u;
            out_pos_ = (mode_ & ios_base::ate) != 0u ? str_.size() : 0u;
        }

        [[nodiscard]] auto view() const noexcept -> basic_string_view<char_t, traits_t>
        {
            return basic_string_view<char_t, traits_t>(str_);
        }

      protected:

        auto underflow() -> int_type override
        {
            if ((mode_ & ios_base::in) == 0u || in_pos_ >= str_.size())
            {
                return traits_t::eof();
            }
            return traits_t::to_int_type(str_[in_pos_]);
        }

        auto uflow() -> int_type override
        {
            if ((mode_ & ios_base::in) == 0u || in_pos_ >= str_.size())
            {
                return traits_t::eof();
            }
            return traits_t::to_int_type(str_[in_pos_++]);
        }

        auto pbackfail(int_type c = traits_t::eof()) -> int_type override
        {
            if (in_pos_ == 0u)
            {
                return traits_t::eof();
            }
            --in_pos_;
            if (!traits_t::eq_int_type(c, traits_t::eof()))
            {
                str_[in_pos_] = traits_t::to_char_type(c);
            }
            return traits_t::to_int_type(str_[in_pos_]);
        }

        auto overflow(int_type c = traits_t::eof()) -> int_type override
        {
            if ((mode_ & ios_base::out) == 0u)
            {
                return traits_t::eof();
            }
            if (traits_t::eq_int_type(c, traits_t::eof()))
            {
                return 0;
            }
            char_t const ch = traits_t::to_char_type(c);
            if ((mode_ & ios_base::app) != 0u || out_pos_ >= str_.size())
            {
                str_.push_back(ch);
                out_pos_ = str_.size();
            }
            else
            {
                str_[out_pos_++] = ch;
            }
            return c;
        }

        auto seekoff(
            off_type off,
            ios_base::seekdir way,
            ios_base::openmode which = ios_base::in | ios_base::out
        ) -> pos_type override
        {
            off_type base = 0;
            if (way == ios_base::end)
            {
                base = static_cast<off_type>(str_.size());
            }
            else if (way == ios_base::cur)
            {
                base = static_cast<off_type>((which & ios_base::in) != 0u ? in_pos_ : out_pos_);
            }
            off_type const np = base + off;
            if (np < 0 || static_cast<size_t>(np) > str_.size())
            {
                return pos_type(-1);
            }
            if ((which & ios_base::in) != 0u)
            {
                in_pos_ = static_cast<size_t>(np);
            }
            if ((which & ios_base::out) != 0u)
            {
                out_pos_ = static_cast<size_t>(np);
            }
            return pos_type(np);
        }

        auto seekpos(
            pos_type sp,
            ios_base::openmode which = ios_base::in | ios_base::out
        ) -> pos_type override
        {
            return seekoff(sp, ios_base::beg, which);
        }

      private:

        string_type str_;
        ios_base::openmode mode_ = ios_base::in | ios_base::out;
        size_t in_pos_ = 0u;
        size_t out_pos_ = 0u;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>, typename alloc_t = allocator<char_t>>
    class basic_istringstream : public basic_istream<char_t, traits_t>
    {
      public:

        using string_type = basic_string<char_t, traits_t, alloc_t>;

        explicit basic_istringstream(ios_base::openmode mode = ios_base::in)
            : basic_istream<char_t, traits_t>(&buf_)
            , buf_(mode | ios_base::in)
        {
        }

        explicit basic_istringstream(string_type const& s, ios_base::openmode mode = ios_base::in)
            : basic_istream<char_t, traits_t>(&buf_)
            , buf_(s, mode | ios_base::in)
        {
        }

        explicit basic_istringstream(
            basic_string_view<char_t, traits_t> sv,
            ios_base::openmode mode = ios_base::in
        )
            : basic_istream<char_t, traits_t>(&buf_)
            , buf_(sv, mode | ios_base::in)
        {
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_stringbuf<char_t, traits_t, alloc_t>*
        {
            return const_cast<basic_stringbuf<char_t, traits_t, alloc_t>*>(&buf_);
        }

        [[nodiscard]] auto str() const -> string_type
        {
            return buf_.str();
        }

        void str(string_type const& s)
        {
            buf_.str(s);
            this->clear();
        }

        void str(basic_string_view<char_t, traits_t> sv)
        {
            buf_.str(sv);
            this->clear();
        }

        [[nodiscard]] auto view() const noexcept -> basic_string_view<char_t, traits_t>
        {
            return buf_.view();
        }

      private:

        basic_stringbuf<char_t, traits_t, alloc_t> buf_;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>, typename alloc_t = allocator<char_t>>
    class basic_ostringstream : public basic_ostream<char_t, traits_t>
    {
      public:

        using string_type = basic_string<char_t, traits_t, alloc_t>;

        explicit basic_ostringstream(ios_base::openmode mode = ios_base::out)
            : basic_ostream<char_t, traits_t>(&buf_)
            , buf_(mode | ios_base::out)
        {
        }

        explicit basic_ostringstream(string_type const& s, ios_base::openmode mode = ios_base::out)
            : basic_ostream<char_t, traits_t>(&buf_)
            , buf_(s, mode | ios_base::out)
        {
        }

        explicit basic_ostringstream(
            basic_string_view<char_t, traits_t> sv,
            ios_base::openmode mode = ios_base::out
        )
            : basic_ostream<char_t, traits_t>(&buf_)
            , buf_(sv, mode | ios_base::out)
        {
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_stringbuf<char_t, traits_t, alloc_t>*
        {
            return const_cast<basic_stringbuf<char_t, traits_t, alloc_t>*>(&buf_);
        }

        [[nodiscard]] auto str() const -> string_type
        {
            return buf_.str();
        }

        void str(string_type const& s)
        {
            buf_.str(s);
            this->clear();
        }

        void str(basic_string_view<char_t, traits_t> sv)
        {
            buf_.str(sv);
            this->clear();
        }

        [[nodiscard]] auto view() const noexcept -> basic_string_view<char_t, traits_t>
        {
            return buf_.view();
        }

      private:

        basic_stringbuf<char_t, traits_t, alloc_t> buf_;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>, typename alloc_t = allocator<char_t>>
    class basic_stringstream : public basic_iostream<char_t, traits_t>
    {
      public:

        using string_type = basic_string<char_t, traits_t, alloc_t>;

        explicit basic_stringstream(ios_base::openmode mode = ios_base::in | ios_base::out)
            : basic_iostream<char_t, traits_t>(&buf_)
            , buf_(mode)
        {
        }

        explicit basic_stringstream(
            string_type const& s,
            ios_base::openmode mode = ios_base::in | ios_base::out
        )
            : basic_iostream<char_t, traits_t>(&buf_)
            , buf_(s, mode)
        {
        }

        explicit basic_stringstream(
            basic_string_view<char_t, traits_t> sv,
            ios_base::openmode mode = ios_base::in | ios_base::out
        )
            : basic_iostream<char_t, traits_t>(&buf_)
            , buf_(sv, mode)
        {
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_stringbuf<char_t, traits_t, alloc_t>*
        {
            return const_cast<basic_stringbuf<char_t, traits_t, alloc_t>*>(&buf_);
        }

        [[nodiscard]] auto str() const -> string_type
        {
            return buf_.str();
        }

        void str(string_type const& s)
        {
            buf_.str(s);
            this->clear();
        }

        void str(basic_string_view<char_t, traits_t> sv)
        {
            buf_.str(sv);
            this->clear();
        }

        [[nodiscard]] auto view() const noexcept -> basic_string_view<char_t, traits_t>
        {
            return buf_.view();
        }

      private:

        basic_stringbuf<char_t, traits_t, alloc_t> buf_;
    };

    // === <fstream> ===

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_filebuf : public basic_streambuf<char_t, traits_t>
    {
      public:

        using int_type = typename traits_t::int_type;
        using pos_type = streampos;
        using off_type = streamoff;
        using native_handle_type = void*;

        basic_filebuf() noexcept = default;

        ~basic_filebuf() override
        {
            (void)close();
        }

        [[nodiscard]] auto is_open() const noexcept -> bool
        {
            return fh_.valid();
        }

        [[nodiscard]] auto native_handle() const noexcept -> native_handle_type
        {
            return fh_.handle;
        }

        auto open(char const* s, ios_base::openmode mode) -> basic_filebuf*
        {
            if (is_open() || !s)
            {
                return nullptr;
            }
            luna::pal::open_flags flags;
            flags.read = (mode & ios_base::in) != 0u;
            flags.write = (mode & ios_base::out) != 0u;
            flags.append = (mode & ios_base::app) != 0u;
            flags.truncate = (mode & ios_base::trunc) != 0u;
            flags.create = flags.write;
            flags.create_new = (mode & ios_base::noreplace) != 0u;
            if (!luna::pal::pal_ok(luna::pal::open_file(s, flags, fh_)))
            {
                return nullptr;
            }
            if ((mode & ios_base::ate) != 0u)
            {
                luna::pal::u64 np = 0ull;
                (void)luna::pal::seek_file(fh_, 0, luna::pal::seek_origin::end, np);
            }
            has_ungot_ = false;
            return this;
        }

        auto close() -> basic_filebuf*
        {
            if (!is_open())
            {
                return nullptr;
            }
            (void)luna::pal::close_file(fh_);
            fh_ = luna::pal::file_handle();
            has_ungot_ = false;
            return this;
        }

      protected:

        auto underflow() -> int_type override
        {
            if (!is_open())
            {
                return traits_t::eof();
            }
            if (!has_ungot_)
            {
                luna::pal::u64 got = 0ull;
                char_t ch = char_t();
                if (!luna::pal::pal_ok(luna::pal::read_file(fh_, &ch, sizeof(char_t), got)) || got != sizeof(char_t))
                {
                    return traits_t::eof();
                }
                cur_char_ = ch;
                has_ungot_ = true;
            }
            return traits_t::to_int_type(cur_char_);
        }

        auto uflow() -> int_type override
        {
            int_type const ch = underflow();
            if (!traits_t::eq_int_type(ch, traits_t::eof()))
            {
                has_ungot_ = false;
            }
            return ch;
        }

        auto overflow(int_type c = traits_t::eof()) -> int_type override
        {
            if (!is_open())
            {
                return traits_t::eof();
            }
            if (traits_t::eq_int_type(c, traits_t::eof()))
            {
                return 0;
            }
            char_t ch = traits_t::to_char_type(c);
            luna::pal::u64 w = 0ull;
            if (!luna::pal::pal_ok(luna::pal::write_file(fh_, &ch, sizeof(char_t), w)) || w != sizeof(char_t))
            {
                return traits_t::eof();
            }
            return c;
        }

        auto xsputn(char_t const* s, streamsize count) -> streamsize override
        {
            if (!is_open() || !s || count <= 0)
            {
                return 0;
            }
            luna::pal::u64 w = 0ull;
            (void)luna::pal::write_file(fh_, s, static_cast<luna::pal::u64>(count) * sizeof(char_t), w);
            return static_cast<streamsize>(w / sizeof(char_t));
        }

        auto sync() -> int override
        {
            if (!is_open())
            {
                return -1;
            }
            return luna::pal::pal_ok(luna::pal::flush_file(fh_)) ? 0 : -1;
        }

        auto seekoff(
            off_type off,
            ios_base::seekdir way,
            ios_base::openmode = ios_base::in | ios_base::out
        ) -> pos_type override
        {
            if (!is_open())
            {
                return pos_type(-1);
            }
            has_ungot_ = false;
            luna::pal::seek_origin so = luna::pal::seek_origin::begin;
            if (way == ios_base::cur)
            {
                so = luna::pal::seek_origin::current;
            }
            else if (way == ios_base::end)
            {
                so = luna::pal::seek_origin::end;
            }
            luna::pal::u64 np = 0ull;
            if (!luna::pal::pal_ok(luna::pal::seek_file(fh_, off * static_cast<off_type>(sizeof(char_t)), so, np)))
            {
                return pos_type(-1);
            }
            return static_cast<pos_type>(np / sizeof(char_t));
        }

        auto seekpos(
            pos_type sp,
            ios_base::openmode which = ios_base::in | ios_base::out
        ) -> pos_type override
        {
            return seekoff(sp, ios_base::beg, which);
        }

      private:

        luna::pal::file_handle fh_ = luna::pal::file_handle();
        char_t cur_char_ = char_t();
        bool has_ungot_ = false;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_ifstream : public basic_istream<char_t, traits_t>
    {
      public:

        using native_handle_type = typename basic_filebuf<char_t, traits_t>::native_handle_type;

        basic_ifstream()
            : basic_istream<char_t, traits_t>(&fb_)
        {
        }

        explicit basic_ifstream(char const* filename, ios_base::openmode mode = ios_base::in)
            : basic_istream<char_t, traits_t>(&fb_)
        {
            open(filename, mode);
        }

        explicit basic_ifstream(string const& filename, ios_base::openmode mode = ios_base::in)
            : basic_ifstream(filename.c_str(), mode)
        {
        }

        template <typename path_like_t>
            requires requires(path_like_t const& p)
            {
                p.string();
            }
        explicit basic_ifstream(path_like_t const& p, ios_base::openmode mode = ios_base::in)
            : basic_ifstream(p.string().c_str(), mode)
        {
        }

        [[nodiscard]] auto is_open() const noexcept -> bool
        {
            return fb_.is_open();
        }

        [[nodiscard]] auto native_handle() const noexcept -> native_handle_type
        {
            return fb_.native_handle();
        }

        void open(char const* filename, ios_base::openmode mode = ios_base::in)
        {
            if (!fb_.open(filename, mode | ios_base::in))
            {
                this->setstate(ios_base::failbit);
            }
            else
            {
                this->clear();
            }
        }

        void close()
        {
            if (!fb_.close())
            {
                this->setstate(ios_base::failbit);
            }
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_filebuf<char_t, traits_t>*
        {
            return const_cast<basic_filebuf<char_t, traits_t>*>(&fb_);
        }

      private:

        basic_filebuf<char_t, traits_t> fb_;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_ofstream : public basic_ostream<char_t, traits_t>
    {
      public:

        using native_handle_type = typename basic_filebuf<char_t, traits_t>::native_handle_type;

        basic_ofstream()
            : basic_ostream<char_t, traits_t>(&fb_)
        {
        }

        explicit basic_ofstream(char const* filename, ios_base::openmode mode = ios_base::out)
            : basic_ostream<char_t, traits_t>(&fb_)
        {
            open(filename, mode);
        }

        explicit basic_ofstream(string const& filename, ios_base::openmode mode = ios_base::out)
            : basic_ofstream(filename.c_str(), mode)
        {
        }

        template <typename path_like_t>
            requires requires(path_like_t const& p)
            {
                p.string();
            }
        explicit basic_ofstream(path_like_t const& p, ios_base::openmode mode = ios_base::out)
            : basic_ofstream(p.string().c_str(), mode)
        {
        }

        [[nodiscard]] auto is_open() const noexcept -> bool
        {
            return fb_.is_open();
        }

        [[nodiscard]] auto native_handle() const noexcept -> native_handle_type
        {
            return fb_.native_handle();
        }

        void open(char const* filename, ios_base::openmode mode = ios_base::out)
        {
            if (!fb_.open(filename, mode | ios_base::out))
            {
                this->setstate(ios_base::failbit);
            }
            else
            {
                this->clear();
            }
        }

        void close()
        {
            if (!fb_.close())
            {
                this->setstate(ios_base::failbit);
            }
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_filebuf<char_t, traits_t>*
        {
            return const_cast<basic_filebuf<char_t, traits_t>*>(&fb_);
        }

      private:

        basic_filebuf<char_t, traits_t> fb_;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_fstream : public basic_iostream<char_t, traits_t>
    {
      public:

        using native_handle_type = typename basic_filebuf<char_t, traits_t>::native_handle_type;

        basic_fstream()
            : basic_iostream<char_t, traits_t>(&fb_)
        {
        }

        explicit basic_fstream(
            char const* filename,
            ios_base::openmode mode = ios_base::in | ios_base::out
        )
            : basic_iostream<char_t, traits_t>(&fb_)
        {
            open(filename, mode);
        }

        [[nodiscard]] auto is_open() const noexcept -> bool
        {
            return fb_.is_open();
        }

        [[nodiscard]] auto native_handle() const noexcept -> native_handle_type
        {
            return fb_.native_handle();
        }

        void open(char const* filename, ios_base::openmode mode = ios_base::in | ios_base::out)
        {
            if (!fb_.open(filename, mode))
            {
                this->setstate(ios_base::failbit);
            }
            else
            {
                this->clear();
            }
        }

        void close()
        {
            if (!fb_.close())
            {
                this->setstate(ios_base::failbit);
            }
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_filebuf<char_t, traits_t>*
        {
            return const_cast<basic_filebuf<char_t, traits_t>*>(&fb_);
        }

      private:

        basic_filebuf<char_t, traits_t> fb_;
    };

    // === <spanstream> (C++23) ===

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_spanbuf : public basic_streambuf<char_t, traits_t>
    {
      public:

        using int_type = typename traits_t::int_type;
        using pos_type = streampos;
        using off_type = streamoff;

        explicit basic_spanbuf(ios_base::openmode mode = ios_base::in | ios_base::out) noexcept
            : mode_(mode)
        {
        }

        explicit basic_spanbuf(
            std::span<char_t> s,
            ios_base::openmode mode = ios_base::in | ios_base::out
        ) noexcept
            : buf_(s)
            , mode_(mode)
        {
            if ((mode_ & ios_base::ate) != 0u)
            {
                out_pos_ = buf_.size();
            }
        }

        [[nodiscard]] auto span() const noexcept -> std::span<char_t>
        {
            if ((mode_ & ios_base::out) != 0u)
            {
                return buf_.subspan(0u, out_pos_);
            }
            return buf_.subspan(in_pos_);
        }

        void span(std::span<char_t> s) noexcept
        {
            buf_ = s;
            in_pos_ = 0u;
            out_pos_ = (mode_ & ios_base::ate) != 0u ? buf_.size() : 0u;
        }

      protected:

        auto underflow() -> int_type override
        {
            if ((mode_ & ios_base::in) == 0u || in_pos_ >= buf_.size())
            {
                return traits_t::eof();
            }
            return traits_t::to_int_type(buf_[in_pos_]);
        }

        auto uflow() -> int_type override
        {
            if ((mode_ & ios_base::in) == 0u || in_pos_ >= buf_.size())
            {
                return traits_t::eof();
            }
            return traits_t::to_int_type(buf_[in_pos_++]);
        }

        auto overflow(int_type c = traits_t::eof()) -> int_type override
        {
            if ((mode_ & ios_base::out) == 0u)
            {
                return traits_t::eof();
            }
            if (traits_t::eq_int_type(c, traits_t::eof()))
            {
                return 0;
            }
            if (out_pos_ >= buf_.size())
            {
                return traits_t::eof();
            }
            buf_[out_pos_++] = traits_t::to_char_type(c);
            return c;
        }

        auto seekoff(
            off_type off,
            ios_base::seekdir way,
            ios_base::openmode which = ios_base::in | ios_base::out
        ) -> pos_type override
        {
            off_type base = 0;
            if (way == ios_base::end)
            {
                base = static_cast<off_type>(buf_.size());
            }
            else if (way == ios_base::cur)
            {
                base = static_cast<off_type>((which & ios_base::in) != 0u ? in_pos_ : out_pos_);
            }
            off_type const np = base + off;
            if (np < 0 || static_cast<size_t>(np) > buf_.size())
            {
                return pos_type(-1);
            }
            if ((which & ios_base::in) != 0u)
            {
                in_pos_ = static_cast<size_t>(np);
            }
            if ((which & ios_base::out) != 0u)
            {
                out_pos_ = static_cast<size_t>(np);
            }
            return pos_type(np);
        }

        auto seekpos(
            pos_type sp,
            ios_base::openmode which = ios_base::in | ios_base::out
        ) -> pos_type override
        {
            return seekoff(sp, ios_base::beg, which);
        }

      private:

        std::span<char_t> buf_;
        ios_base::openmode mode_ = ios_base::in | ios_base::out;
        size_t in_pos_ = 0u;
        size_t out_pos_ = 0u;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_ispanstream : public basic_istream<char_t, traits_t>
    {
      public:

        explicit basic_ispanstream(
            std::span<char_t> s,
            ios_base::openmode mode = ios_base::in
        )
            : basic_istream<char_t, traits_t>(&sb_)
            , sb_(s, mode | ios_base::in)
        {
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_spanbuf<char_t, traits_t>*
        {
            return const_cast<basic_spanbuf<char_t, traits_t>*>(&sb_);
        }

        [[nodiscard]] auto span() const noexcept -> std::span<char_t>
        {
            return sb_.span();
        }

        void span(std::span<char_t> s) noexcept
        {
            sb_.span(s);
            this->clear();
        }

      private:

        basic_spanbuf<char_t, traits_t> sb_;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_ospanstream : public basic_ostream<char_t, traits_t>
    {
      public:

        explicit basic_ospanstream(
            std::span<char_t> s,
            ios_base::openmode mode = ios_base::out
        )
            : basic_ostream<char_t, traits_t>(&sb_)
            , sb_(s, mode | ios_base::out)
        {
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_spanbuf<char_t, traits_t>*
        {
            return const_cast<basic_spanbuf<char_t, traits_t>*>(&sb_);
        }

        [[nodiscard]] auto span() const noexcept -> std::span<char_t>
        {
            return sb_.span();
        }

        void span(std::span<char_t> s) noexcept
        {
            sb_.span(s);
            this->clear();
        }

      private:

        basic_spanbuf<char_t, traits_t> sb_;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class basic_spanstream : public basic_iostream<char_t, traits_t>
    {
      public:

        explicit basic_spanstream(
            std::span<char_t> s,
            ios_base::openmode mode = ios_base::in | ios_base::out
        )
            : basic_iostream<char_t, traits_t>(&sb_)
            , sb_(s, mode)
        {
        }

        [[nodiscard]] auto rdbuf() const noexcept -> basic_spanbuf<char_t, traits_t>*
        {
            return const_cast<basic_spanbuf<char_t, traits_t>*>(&sb_);
        }

        [[nodiscard]] auto span() const noexcept -> std::span<char_t>
        {
            return sb_.span();
        }

        void span(std::span<char_t> s) noexcept
        {
            sb_.span(s);
            this->clear();
        }

      private:

        basic_spanbuf<char_t, traits_t> sb_;
    };

    // === <syncstream> (C++20) ===

    template <typename char_t, typename traits_t = char_traits<char_t>, typename alloc_t = allocator<char_t>>
    class basic_syncbuf : public basic_streambuf<char_t, traits_t>
    {
      public:

        using streambuf_type = basic_streambuf<char_t, traits_t>;
        using int_type = typename traits_t::int_type;

        explicit basic_syncbuf(streambuf_type* obuf = nullptr)
            : wrapped_(obuf)
        {
        }

        ~basic_syncbuf() override
        {
            (void)emit();
        }

        [[nodiscard]] auto get_wrapped() const noexcept -> streambuf_type*
        {
            return wrapped_;
        }

        auto emit() -> bool
        {
            if (!wrapped_)
            {
                return false;
            }
            if (buf_.empty())
            {
                return true;
            }
            static mutex g_sync_mtx;
            lock_guard<mutex> lg(g_sync_mtx);
            streamsize const n = static_cast<streamsize>(buf_.size());
            streamsize const written = wrapped_->sputn(buf_.data(), n);
            buf_.clear();
            return written == n;
        }

      protected:

        auto overflow(int_type c = traits_t::eof()) -> int_type override
        {
            if (traits_t::eq_int_type(c, traits_t::eof()))
            {
                return 0;
            }
            buf_.push_back(traits_t::to_char_type(c));
            return c;
        }

        auto sync() -> int override
        {
            return emit() ? 0 : -1;
        }

      private:

        streambuf_type* wrapped_ = nullptr;
        basic_string<char_t, traits_t, alloc_t> buf_;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>, typename alloc_t = allocator<char_t>>
    class basic_osyncstream : public basic_ostream<char_t, traits_t>
    {
      public:

        using streambuf_type = basic_streambuf<char_t, traits_t>;
        using syncbuf_type = basic_syncbuf<char_t, traits_t, alloc_t>;

        explicit basic_osyncstream(streambuf_type* obuf)
            : basic_ostream<char_t, traits_t>(&sb_)
            , sb_(obuf)
        {
        }

        explicit basic_osyncstream(basic_ostream<char_t, traits_t>& os)
            : basic_osyncstream(os.rdbuf())
        {
        }

        ~basic_osyncstream() override = default;

        void emit()
        {
            if (!sb_.emit())
            {
                this->setstate(ios_base::badbit);
            }
        }

        [[nodiscard]] auto get_wrapped() const noexcept -> streambuf_type*
        {
            return sb_.get_wrapped();
        }

        [[nodiscard]] auto rdbuf() const noexcept -> syncbuf_type*
        {
            return const_cast<syncbuf_type*>(&sb_);
        }

      private:

        syncbuf_type sb_;
    };

    // === Standard Narrow & Wide Stream Aliases and <iostream> Globals ===

    using ios = basic_ios<char>;
    using wios = basic_ios<wchar_t>;
    using streambuf = basic_streambuf<char>;
    using wstreambuf = basic_streambuf<wchar_t>;
    using istream = basic_istream<char>;
    using wistream = basic_istream<wchar_t>;
    using ostream = basic_ostream<char>;
    using wostream = basic_ostream<wchar_t>;
    using iostream = basic_iostream<char>;
    using wiostream = basic_iostream<wchar_t>;
    using stringbuf = basic_stringbuf<char>;
    using istringstream = basic_istringstream<char>;
    using ostringstream = basic_ostringstream<char>;
    using stringstream = basic_stringstream<char>;
    using filebuf = basic_filebuf<char>;
    using ifstream = basic_ifstream<char>;
    using ofstream = basic_ofstream<char>;
    using fstream = basic_fstream<char>;
    using spanbuf = basic_spanbuf<char>;
    using ispanstream = basic_ispanstream<char>;
    using ospanstream = basic_ospanstream<char>;
    using spanstream = basic_spanstream<char>;
    using syncbuf = basic_syncbuf<char>;
    using osyncstream = basic_osyncstream<char>;

    template <typename... args_t>
    inline void print(ostream& os, format_string<args_t...> fmt, args_t&&... args)
    {
        string out = format(fmt, forward<args_t>(args)...);
        (void)os.write(out.data(), static_cast<streamsize>(out.size()));
    }

    template <typename... args_t>
    inline void println(ostream& os, format_string<args_t...> fmt, args_t&&... args)
    {
        string out = format(fmt, forward<args_t>(args)...);
        out.push_back('\n');
        (void)os.write(out.data(), static_cast<streamsize>(out.size()));
    }
}

namespace luna::io_detail
{
    class pal_console_buf final : public std::streambuf
    {
      public:

        explicit pal_console_buf(int fd) noexcept
            : fd_(fd)
        {
        }

      protected:

        auto underflow() -> int_type override
        {
            if (fd_ != 0)
            {
                return traits_type::eof();
            }
            if (!has_ch_)
            {
                // A synchronized peek must leave the byte visible to getchar.
                if (synchronized()) return std::ungetc(std::getchar(), std::stdin);
                char c = 0;
                if (std::scan_detail::luna_stdin_buffer.read(&c, 1u) != 1ull)
                {
                    return traits_type::eof();
                }
                ch_ = c;
                has_ch_ = true;
            }
            return traits_type::to_int_type(ch_);
        }

        auto uflow() -> int_type override
        {
            if (fd_ == 0 && !has_ch_ && synchronized()) return std::getchar();
            int_type const ch = underflow();
            if (!traits_type::eq_int_type(ch, traits_type::eof()))
            {
                has_ch_ = false;
            }
            return ch;
        }

        auto pbackfail(int_type c = traits_type::eof()) -> int_type override
        {
            if (fd_ != 0 || has_ch_ || traits_type::eq_int_type(c, traits_type::eof()))
                return traits_type::eof();
            if (synchronized()) return std::ungetc(c, std::stdin);
            ch_ = traits_type::to_char_type(c);
            has_ch_ = true;
            return c;
        }

        auto overflow(int_type c = traits_type::eof()) -> int_type override
        {
            if (traits_type::eq_int_type(c, traits_type::eof()))
            {
                return 0;
            }
            char const ch = traits_type::to_char_type(c);
            return xsputn(&ch, 1) == 1 ? c : traits_type::eof();
        }

        auto sync() -> int override
        {
            if (fd_ != 1) return 0;
            if (synchronized()) return std::fflush(std::stdout);
            return std::detail::console_output.flush() ? 0 : -1;
        }

        auto xsputn(char const* s, std::streamsize count) -> std::streamsize override
        {
            if (!s || count <= 0)
            {
                return 0;
            }
            if ((fd_ == 1 || fd_ == 2) && synchronized())
            {
                auto* file = fd_ == 1 ? std::stdout : std::stderr;
                return static_cast<std::streamsize>(std::fwrite(s, 1, static_cast<std::size_t>(count), file));
            }
            if (fd_ == 1)
            {
                return static_cast<std::streamsize>(
                    std::detail::console_output.write(s, static_cast<std::size_t>(count))
                );
            }
            if (fd_ == 2)
            {
                return static_cast<std::streamsize>(
                    luna::pal::console_write_stderr(s, static_cast<luna::pal::u64>(count))
                );
            }
            return 0;
        }

      private:

        int fd_ = 1;
        char ch_ = 0;
        bool has_ch_ = false;
    };

    inline pal_console_buf g_stdin_buf(0);
    inline pal_console_buf g_stdout_buf(1);
    inline pal_console_buf g_stderr_buf(2);

    inline std::ostream g_cout_stream(&g_stdout_buf);
    inline std::ostream g_cerr_stream(&g_stderr_buf, std::ios_base::unitbuf);
    inline std::ostream g_clog_stream(&g_stderr_buf);
    inline std::istream g_cin_stream(&g_stdin_buf, &g_cout_stream);
}

export namespace std
{
    inline ostream& cout = luna::io_detail::g_cout_stream;
    inline ostream& cerr = luna::io_detail::g_cerr_stream;
    inline ostream& clog = luna::io_detail::g_clog_stream;
    inline istream& cin = luna::io_detail::g_cin_stream;
}
