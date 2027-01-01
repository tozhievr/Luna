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
export import std.vocab;
import std.functional;
import std.iterator;
import std.ranges;
import std.algorithm;
export import std.collections.string;
import std.collections.sequence;
import std.chrono;
import std.concurrency;

export namespace std
{
    class format_error : public runtime_error
    {
      public:

        explicit format_error(string const& what_arg)
            : runtime_error(what_arg.c_str())
        {
        }

        explicit format_error(char const* what_arg)
            : runtime_error(what_arg)
        {
        }
    };
}

namespace luna::text_detail
{
    [[noreturn]] constexpr void fail_format(char const* msg)
    {
        if consteval
        {
            throw msg;
        }
        else
        {
            throw std::format_error(msg);
        }
    }

    [[nodiscard]] constexpr auto cstr_len(char const* s) noexcept -> std::size_t
    {
        std::size_t n = 0;
        if (!s)
        {
            return 0;
        }
        while (s[n] != '\0')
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

    [[nodiscard]] constexpr auto is_ascii_space(char c) noexcept -> bool
    {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
    }

    [[nodiscard]] constexpr auto ascii_lower(char c) noexcept -> char
    {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }

    [[nodiscard]] constexpr auto ci_match(
        char const* first,
        char const* last,
        char const* lit
    ) noexcept -> bool
    {
        std::size_t const len = cstr_len(lit);
        if (static_cast<std::size_t>(last - first) < len)
        {
            return false;
        }
        for (std::size_t i = 0; i < len; ++i)
        {
            if (ascii_lower(first[i]) != ascii_lower(lit[i]))
            {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] constexpr auto pow10_u64(int exp) noexcept -> double
    {
        double res = 1.0;
        double base = 10.0;
        int e = exp < 0 ? -exp : exp;
        while (e > 0)
        {
            if ((e & 1) != 0)
            {
                res *= base;
            }
            base *= base;
            e >>= 1;
        }
        return exp < 0 ? (1.0 / res) : res;
    }

    [[nodiscard]] constexpr auto ldexp_val(double v, int exp) noexcept -> double
    {
        if (exp > 0)
        {
            while (exp >= 32)
            {
                v *= 4294967296.0;
                exp -= 32;
            }
            while (exp > 0)
            {
                v *= 2.0;
                --exp;
            }
        }
        else if (exp < 0)
        {
            while (exp <= -32)
            {
                v /= 4294967296.0;
                exp += 32;
            }
            while (exp < 0)
            {
                v *= 0.5;
                ++exp;
            }
        }
        return v;
    }
}

export namespace std
{
    // === <charconv> ===

    enum class chars_format : unsigned int
    {
        scientific = 1u << 0u,
        fixed = 1u << 1u,
        hex = 1u << 2u,
        general = fixed | scientific
    };

    [[nodiscard]] constexpr auto operator|(chars_format a, chars_format b) noexcept -> chars_format
    {
        return static_cast<chars_format>(static_cast<unsigned int>(a) | static_cast<unsigned int>(b));
    }

    [[nodiscard]] constexpr auto operator&(chars_format a, chars_format b) noexcept -> chars_format
    {
        return static_cast<chars_format>(static_cast<unsigned int>(a) & static_cast<unsigned int>(b));
    }

    [[nodiscard]] constexpr auto operator^(chars_format a, chars_format b) noexcept -> chars_format
    {
        return static_cast<chars_format>(static_cast<unsigned int>(a) ^ static_cast<unsigned int>(b));
    }

    [[nodiscard]] constexpr auto operator~(chars_format a) noexcept -> chars_format
    {
        return static_cast<chars_format>(~static_cast<unsigned int>(a));
    }

    struct to_chars_result
    {
        char* ptr = nullptr;
        errc ec = errc();

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ec == errc();
        }

        [[nodiscard]] friend constexpr auto operator==(
            to_chars_result const&,
            to_chars_result const&
        ) noexcept -> bool = default;
    };

    struct from_chars_result
    {
        char const* ptr = nullptr;
        errc ec = errc();

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ec == errc();
        }

        [[nodiscard]] friend constexpr auto operator==(
            from_chars_result const&,
            from_chars_result const&
        ) noexcept -> bool = default;
    };

    namespace detail
    {
        constexpr auto decimal_digits(char* end, unsigned long long value) noexcept -> char*
        {
            char const* const pairs =
                "00010203040506070809101112131415161718192021222324"
                "25262728293031323334353637383940414243444546474849"
                "50515253545556575859606162636465666768697071727374"
                "75767778798081828384858687888990919293949596979899";
            while (value >= 100u)
            {
                auto const high = value / 100u;
                unsigned const pair = static_cast<unsigned>(value - high * 100u) * 2u;
                *--end = pairs[pair + 1u];
                *--end = pairs[pair];
                value = high;
            }
            if (value < 10u)
            {
                *--end = static_cast<char>('0' + value);
            }
            else
            {
                *--end = pairs[value * 2u + 1u];
                *--end = pairs[value * 2u];
            }
            return end;
        }

        template <integral t>
        constexpr auto to_chars_int_impl(
            char* first,
            char* last,
            t value,
            int base
        ) noexcept -> to_chars_result
        {
            if (base < 2 || base > 36)
            {
                return to_chars_result(first, errc::invalid_argument);
            }
            if (first >= last)
            {
                return to_chars_result(last, errc::value_too_large);
            }
            using u_t = make_unsigned_t<t>;
            u_t mag = u_t(0);
            bool neg = false;
            if constexpr (is_signed_v<t>)
            {
                if (value < 0)
                {
                    neg = true;
                    mag = static_cast<u_t>(0) - static_cast<u_t>(value);
                }
                else
                {
                    mag = static_cast<u_t>(value);
                }
            }
            else
            {
                mag = static_cast<u_t>(value);
            }

            char buf[72];
            char* const end = buf + sizeof(buf);
            char* begin = end;
            if (base == 10)
            {
                begin = decimal_digits(end, mag);
            }
            else
            {
                char const* const digits = "0123456789abcdefghijklmnopqrstuvwxyz";
                u_t const ub = static_cast<u_t>(base);
                do
                {
                    *--begin = digits[mag % ub];
                    mag /= ub;
                }
                while (mag);
            }
            if (neg) *--begin = '-';
            if (last - first < end - begin)
            {
                return to_chars_result(last, errc::value_too_large);
            }
            while (begin != end) *first++ = *begin++;
            return to_chars_result(first, errc());
        }

        // For up to 32 bits the first out-of-range product still fits in
        // 64 bits. For a wider integer test the cutoff before multiplying.
        // On overflow consume the entire digit sequence without modifying out.
        template <integral t>
        constexpr auto read_decimal(
            char const* first,
            char const* p,
            char const* last,
            t& out,
            bool neg
        ) noexcept -> from_chars_result
        {
            auto const limit = static_cast<unsigned long long>(numeric_limits<t>::max()) + (neg ? 1u : 0u);
            auto const start = p;
            unsigned long long acc = 0;
            while (p != last)
            {
                unsigned const digit = static_cast<unsigned>(*p - '0');
                if (digit > 9u) break;
                if constexpr (sizeof(t) > 4)
                {
                    if (acc >= limit / 10u && (acc > limit / 10u || digit > limit % 10u)) break;
                }
                acc = acc * 10u + digit;
                if constexpr (sizeof(t) <= 4)
                {
                    if (acc > limit) break;
                }
                ++p;
            }
            if (p == start) return from_chars_result(first, errc::invalid_argument);
            if (p != last && static_cast<unsigned>(*p - '0') <= 9u)
            {
                do
                {
                    ++p;
                }
                while (p != last && static_cast<unsigned>(*p - '0') <= 9u);
                return from_chars_result(p, errc::result_out_of_range);
            }
            out = static_cast<t>(neg ? 0ull - acc : acc);
            return from_chars_result(p, errc());
        }

        template <integral t>
        constexpr auto read_digits(
            char const* first,
            char const* p,
            char const* last,
            t& value,
            int base,
            bool neg
        ) noexcept -> from_chars_result
        {
            if (base == 10)
            {
                return read_decimal(first, p, last, value, neg);
            }
            using u_t = make_unsigned_t<t>;
            u_t const max_mag = [&]() constexpr noexcept -> u_t
            {
                if constexpr (is_signed_v<t>)
                {
                    u_t const pos_max = static_cast<u_t>(numeric_limits<t>::max());
                    return neg ? static_cast<u_t>(pos_max + u_t(1)) : pos_max;
                }
                else
                {
                    return static_cast<u_t>(numeric_limits<t>::max());
                }
            }();
            u_t const ub = static_cast<u_t>(base);
            u_t const cutoff = max_mag / ub;
            u_t const cutlim = max_mag % ub;

            u_t acc = u_t(0);
            bool any = false;
            bool overflow = false;
            while (p < last)
            {
                int const d = luna::text_detail::digit_val(*p);
                if (d < 0 || d >= base)
                {
                    break;
                }
                any = true;
                u_t const ud = static_cast<u_t>(d);
                if (!overflow)
                {
                    if (acc > cutoff || (acc == cutoff && ud > cutlim))
                    {
                        overflow = true;
                    }
                    else
                    {
                        acc = static_cast<u_t>(acc * ub + ud);
                    }
                }
                ++p;
            }
            if (!any)
            {
                return from_chars_result(first, errc::invalid_argument);
            }
            if (overflow)
            {
                return from_chars_result(p, errc::result_out_of_range);
            }
            value = static_cast<t>(neg ? static_cast<u_t>(0) - acc : acc);
            return from_chars_result(p, errc());
        }

        template <integral t>
        constexpr auto from_chars_int_impl(
            char const* first,
            char const* last,
            t& value,
            int base
        ) noexcept -> from_chars_result
        {
            if (base < 2 || base > 36 || first >= last)
            {
                return from_chars_result(first, errc::invalid_argument);
            }
            bool const neg = is_signed_v<t> && *first == '-';
            return read_digits(first, first + (neg ? 1 : 0), last, value, base, neg);
        }
    }

    constexpr auto to_chars(char* first, char* last, char value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(char* first, char* last, signed char value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(char* first, char* last, unsigned char value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(char* first, char* last, short value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(char* first, char* last, unsigned short value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(char* first, char* last, int value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(char* first, char* last, unsigned int value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(char* first, char* last, long value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(char* first, char* last, unsigned long value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(char* first, char* last, long long value, int base = 10) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    constexpr auto to_chars(
        char* first,
        char* last,
        unsigned long long value,
        int base = 10
    ) noexcept -> to_chars_result
    {
        return detail::to_chars_int_impl(first, last, value, base);
    }

    auto to_chars(char* first, char* last, bool value, int base = 10) -> to_chars_result = delete;

    constexpr auto from_chars(
        char const* first,
        char const* last,
        char& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        signed char& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        unsigned char& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        short& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        unsigned short& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        int& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        unsigned int& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        long& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        unsigned long& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        long long& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        unsigned long long& value,
        int base = 10
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_int_impl(first, last, value, base);
    }

    namespace detail
    {
        template <typename float_t>
        constexpr auto to_chars_float_impl(
            char* first,
            char* last,
            float_t value,
            chars_format fmt,
            int precision
        ) noexcept -> to_chars_result
        {
            if (first >= last)
            {
                return to_chars_result(last, errc::value_too_large);
            }
            double d = static_cast<double>(value);
            uint64_t const bits = bit_cast<uint64_t>(d);
            bool const neg = (bits >> 63u) != 0ull;
            uint64_t const exp_bits = (bits >> 52u) & 0x7FFull;
            uint64_t const mant_bits = bits & ((1ull << 52u) - 1ull);

            char buf[256] =
            {
                0
            };
            size_t pos = 0u;
            if (neg)
            {
                buf[pos++] = '-';
            }

            if (exp_bits == 0x7FFull)
            {
                char const* word = (mant_bits != 0ull) ? "nan" : "inf";
                for (size_t i = 0u; i < 3u; ++i)
                {
                    buf[pos++] = word[i];
                }
                if (static_cast<size_t>(last - first) < pos)
                {
                    return to_chars_result(last, errc::value_too_large);
                }
                for (size_t i = 0u; i < pos; ++i)
                {
                    first[i] = buf[i];
                }
                return to_chars_result(first + pos, errc());
            }

            if (neg)
            {
                d = -d;
            }

            if (fmt == chars_format::hex)
            {
                if (exp_bits == 0ull && mant_bits == 0ull)
                {
                    buf[pos++] = '0';
                    if (precision > 0)
                    {
                        buf[pos++] = '.';
                        for (int i = 0; i < precision; ++i)
                        {
                            buf[pos++] = '0';
                        }
                    }
                    buf[pos++] = 'p';
                    buf[pos++] = '+';
                    buf[pos++] = '0';
                }
                else
                {
                    int exp2 = (exp_bits == 0ull) ? -1022 : static_cast<int>(exp_bits) - 1023;
                    buf[pos++] = (exp_bits == 0ull) ? '0' : '1';
                    uint64_t m = mant_bits;
                    int last_nz = 0;
                    for (int nibble = 1; nibble <= 13; ++nibble)
                    {
                        uint64_t const nib = (m >> static_cast<unsigned>(52 - nibble * 4)) & 0xFull;
                        if (nib != 0ull)
                        {
                            last_nz = nibble;
                        }
                    }
                    int const hex_digits = (precision >= 0) ? (precision > 13 ? 13 : precision) : last_nz;
                    if (hex_digits > 0)
                    {
                        buf[pos++] = '.';
                        constexpr char const hex_chars[17] = "0123456789abcdef";
                        for (int nibble = 1; nibble <= hex_digits; ++nibble)
                        {
                            uint64_t const nib = (m >> static_cast<unsigned>(52 - nibble * 4)) & 0xFull;
                            buf[pos++] = hex_chars[nib];
                        }
                    }
                    buf[pos++] = 'p';
                    buf[pos++] = exp2 >= 0 ? '+' : '-';
                    int ae = exp2 < 0 ? -exp2 : exp2;
                    auto er = to_chars(buf + pos, buf + sizeof(buf), ae, 10);
                    pos = static_cast<size_t>(er.ptr - buf);
                }
                if (static_cast<size_t>(last - first) < pos)
                {
                    return to_chars_result(last, errc::value_too_large);
                }
                for (size_t i = 0u; i < pos; ++i)
                {
                    first[i] = buf[i];
                }
                return to_chars_result(first + pos, errc());
            }

            if (d == 0.0)
            {
                buf[pos++] = '0';
                if (precision > 0 && (fmt == chars_format::fixed || fmt == chars_format::scientific))
                {
                    buf[pos++] = '.';
                    for (int i = 0; i < precision && pos + 8u < sizeof(buf); ++i)
                    {
                        buf[pos++] = '0';
                    }
                }
                if (fmt == chars_format::scientific)
                {
                    buf[pos++] = 'e';
                    buf[pos++] = '+';
                    buf[pos++] = '0';
                    buf[pos++] = '0';
                }
                if (static_cast<size_t>(last - first) < pos)
                {
                    return to_chars_result(last, errc::value_too_large);
                }
                for (size_t i = 0u; i < pos; ++i)
                {
                    first[i] = buf[i];
                }
                return to_chars_result(first + pos, errc());
            }

            // Compute base-10 exponent and normalized mantissa in [1.0, 10.0)
            int exp10 = 0;
            double norm = d;
            while (norm >= 10.0)
            {
                norm *= 0.1;
                ++exp10;
            }
            while (norm < 1.0)
            {
                norm *= 10.0;
                --exp10;
            }

            int const gen_limit = (precision >= 0 ? (precision == 0 ? 1 : precision) : 6);
            bool const use_sci = (fmt == chars_format::scientific)
                || (fmt == chars_format::general && (exp10 < -4 || exp10 >= gen_limit));

            int eff_prec = precision;
            if (eff_prec < 0)
            {
                eff_prec = 6;
            }

            if (use_sci)
            {
                int const total_digits = (fmt == chars_format::general && precision < 0)
                    ? 15
                    : ((fmt == chars_format::general) ? (eff_prec > 0 ? eff_prec : 1) : (eff_prec + 1));
                int const clamped = total_digits > 17 ? 17 : total_digits;
                int digs[20] =
                {
                    0
                };
                double rem = norm;
                for (int i = 0; i <= clamped; ++i)
                {
                    int digit = static_cast<int>(rem);
                    if (digit < 0)
                    {
                        digit = 0;
                    }
                    if (digit > 9)
                    {
                        digit = 9;
                    }
                    digs[i] = digit;
                    rem = (rem - static_cast<double>(digit)) * 10.0;
                }
                // Round to even at digs[clamped]
                bool round_up = false;
                if (digs[clamped] > 5)
                {
                    round_up = true;
                }
                else if (digs[clamped] == 5)
                {
                    if (rem > 1e-9 || (digs[clamped - 1] & 1) != 0)
                    {
                        round_up = true;
                    }
                }
                if (round_up)
                {
                    int k = clamped - 1;
                    while (k >= 0)
                    {
                        if (digs[k] < 9)
                        {
                            ++digs[k];
                            break;
                        }
                        digs[k] = 0;
                        --k;
                    }
                    if (k < 0)
                    {
                        digs[0] = 1;
                        ++exp10;
                    }
                }
                int emit_cnt = clamped;
                if (fmt == chars_format::general)
                {
                    while (emit_cnt > 1 && digs[emit_cnt - 1] == 0)
                    {
                        --emit_cnt;
                    }
                }
                buf[pos++] = static_cast<char>('0' + digs[0]);
                if (emit_cnt > 1)
                {
                    buf[pos++] = '.';
                    for (int i = 1; i < emit_cnt; ++i)
                    {
                        buf[pos++] = static_cast<char>('0' + digs[i]);
                    }
                }
                buf[pos++] = 'e';
                buf[pos++] = exp10 >= 0 ? '+' : '-';
                int ae = exp10 < 0 ? -exp10 : exp10;
                if (ae < 10)
                {
                    buf[pos++] = '0';
                }
                auto er = to_chars(buf + pos, buf + sizeof(buf), ae, 10);
                pos = static_cast<size_t>(er.ptr - buf);
            }
            else
            {
                // Fixed / general non-scientific
                int frac_prec = eff_prec;
                if (fmt == chars_format::general)
                {
                    if (precision < 0)
                    {
                        frac_prec = (exp10 >= 0) ? (14 - exp10) : (6 - exp10);
                        if (frac_prec < 0)
                        {
                            frac_prec = 0;
                        }
                    }
                    else
                    {
                        int sig = eff_prec == 0 ? 1 : eff_prec;
                        frac_prec = sig - 1 - exp10;
                        if (frac_prec < 0)
                        {
                            frac_prec = 0;
                        }
                    }
                }
                if (frac_prec > 18)
                {
                    frac_prec = 18;
                }
                double const scale = luna::text_detail::pow10_u64(frac_prec);
                double const scaled_d = d * scale;
                uint64_t scaled = static_cast<uint64_t>(scaled_d);
                double const frac_rem = scaled_d - static_cast<double>(scaled);
                if (frac_rem > 0.5 || (frac_rem == 0.5 && (scaled & 1ull) != 0ull))
                {
                    ++scaled;
                }
                uint64_t iscale = 1ull;
                for (int i = 0; i < frac_prec; ++i)
                {
                    iscale *= 10ull;
                }
                uint64_t const int_part = scaled / iscale;
                uint64_t const frac_part = scaled % iscale;

                auto ir = to_chars(buf + pos, buf + sizeof(buf), int_part, 10);
                pos = static_cast<size_t>(ir.ptr - buf);
                if (frac_prec > 0)
                {
                    char fbuf[24] =
                    {
                        0
                    };
                    auto fr = to_chars(fbuf, fbuf + sizeof(fbuf), frac_part, 10);
                    size_t const flen = static_cast<size_t>(fr.ptr - fbuf);
                    char full_frac[24] =
                    {
                        0
                    };
                    size_t const zeros = static_cast<size_t>(frac_prec) - flen;
                    for (size_t z = 0u; z < zeros; ++z)
                    {
                        full_frac[z] = '0';
                    }
                    for (size_t k = 0u; k < flen; ++k)
                    {
                        full_frac[zeros + k] = fbuf[k];
                    }
                    size_t emit_frac = static_cast<size_t>(frac_prec);
                    if (fmt == chars_format::general)
                    {
                        while (emit_frac > 0u && full_frac[emit_frac - 1u] == '0')
                        {
                            --emit_frac;
                        }
                    }
                    if (emit_frac > 0u)
                    {
                        buf[pos++] = '.';
                        for (size_t k = 0u; k < emit_frac; ++k)
                        {
                            buf[pos++] = full_frac[k];
                        }
                    }
                }
            }

            if (static_cast<size_t>(last - first) < pos)
            {
                return to_chars_result(last, errc::value_too_large);
            }
            for (size_t i = 0u; i < pos; ++i)
            {
                first[i] = buf[i];
            }
            return to_chars_result(first + pos, errc());
        }

        template <typename float_t>
        constexpr auto from_chars_float_impl(
            char const* first,
            char const* last,
            float_t& value,
            chars_format fmt,
            bool* underflow = nullptr
        ) noexcept -> from_chars_result
        {
            if (first >= last)
            {
                return from_chars_result(first, errc::invalid_argument);
            }
            char const* p = first;
            bool neg = false;
            if (*p == '-')
            {
                neg = true;
                ++p;
                if (p >= last)
                {
                    return from_chars_result(first, errc::invalid_argument);
                }
            }

            if (luna::text_detail::ci_match(p, last, "infinity"))
            {
                p += 8;
                float_t inf_v = numeric_limits<float_t>::infinity();
                value = neg ? -inf_v : inf_v;
                return from_chars_result(p, errc());
            }
            if (luna::text_detail::ci_match(p, last, "inf"))
            {
                p += 3;
                float_t inf_v = numeric_limits<float_t>::infinity();
                value = neg ? -inf_v : inf_v;
                return from_chars_result(p, errc());
            }
            if (luna::text_detail::ci_match(p, last, "nan"))
            {
                p += 3;
                if (p < last && *p == '(')
                {
                    char const* q = p + 1;
                    while (q < last && *q != ')')
                    {
                        ++q;
                    }
                    if (q < last && *q == ')')
                    {
                        p = q + 1;
                    }
                }
                float_t nan_v = numeric_limits<float_t>::quiet_NaN();
                value = neg ? -nan_v : nan_v;
                return from_chars_result(p, errc());
            }

            if (fmt == chars_format::hex)
            {
                double mant = 0.0;
                int frac_nibbles = 0;
                bool any_digit = false;
                while (p < last)
                {
                    int const d = luna::text_detail::digit_val(*p);
                    if (d < 0 || d >= 16)
                    {
                        break;
                    }
                    any_digit = true;
                    mant = mant * 16.0 + static_cast<double>(d);
                    ++p;
                }
                if (p < last && *p == '.')
                {
                    ++p;
                    while (p < last)
                    {
                        int const d = luna::text_detail::digit_val(*p);
                        if (d < 0 || d >= 16)
                        {
                            break;
                        }
                        any_digit = true;
                        mant = mant * 16.0 + static_cast<double>(d);
                        ++frac_nibbles;
                        ++p;
                    }
                }
                if (!any_digit)
                {
                    return from_chars_result(first, errc::invalid_argument);
                }
                int exp2 = -4 * frac_nibbles;
                if (p < last && (*p == 'p' || *p == 'P'))
                {
                    char const* exp_start = p;
                    ++p;
                    bool eneg = false;
                    if (p < last && (*p == '+' || *p == '-'))
                    {
                        eneg = (*p == '-');
                        ++p;
                    }
                    int ev = 0;
                    bool eany = false;
                    while (p < last && *p >= '0' && *p <= '9')
                    {
                        eany = true;
                        if (ev < 100000)
                        {
                            ev = ev * 10 + (*p - '0');
                        }
                        ++p;
                    }
                    if (!eany)
                    {
                        p = exp_start;
                    }
                    else
                    {
                        exp2 += eneg ? -ev : ev;
                    }
                }
                double res = luna::text_detail::ldexp_val(mant, exp2);
                if (res > static_cast<double>(numeric_limits<float_t>::max()))
                {
                    return from_chars_result(p, errc::result_out_of_range);
                }
                if (mant != 0.0 && static_cast<float_t>(res) == 0.0)
                {
                    if (underflow) *underflow = true;
                    return from_chars_result(p, errc::result_out_of_range);
                }
                value = static_cast<float_t>(neg ? -res : res);
                return from_chars_result(p, errc());
            }

            uint64_t sig = 0ull;
            int sig_digits = 0;
            int extra_digits = 0;
            bool any_digit = false;
            bool seen_nonzero = false;
            while (p < last && *p >= '0' && *p <= '9')
            {
                any_digit = true;
                int const d = *p - '0';
                if (d != 0 || seen_nonzero)
                {
                    seen_nonzero = true;
                    if (sig_digits < 18)
                    {
                        sig = sig * 10ull + static_cast<uint64_t>(d);
                        ++sig_digits;
                    }
                    else
                    {
                        ++extra_digits;
                    }
                }
                ++p;
            }

            int frac_digits = 0;
            if (p < last && *p == '.')
            {
                char const* after_dot = p + 1;
                if (any_digit || (after_dot < last && *after_dot >= '0' && *after_dot <= '9'))
                {
                    ++p;
                    while (p < last && *p >= '0' && *p <= '9')
                    {
                        any_digit = true;
                        int const d = *p - '0';
                        if (d != 0 || seen_nonzero)
                        {
                            seen_nonzero = true;
                            if (sig_digits < 18)
                            {
                                sig = sig * 10ull + static_cast<uint64_t>(d);
                                ++sig_digits;
                                ++frac_digits;
                            }
                        }
                        else
                        {
                            ++frac_digits;
                        }
                        ++p;
                    }
                }
            }

            if (!any_digit)
            {
                return from_chars_result(first, errc::invalid_argument);
            }

            int exp10 = extra_digits - frac_digits;
            bool has_exp = false;
            if (fmt != chars_format::fixed && p < last && (*p == 'e' || *p == 'E'))
            {
                char const* exp_start = p;
                ++p;
                bool eneg = false;
                if (p < last && (*p == '+' || *p == '-'))
                {
                    eneg = (*p == '-');
                    ++p;
                }
                int ev = 0;
                bool eany = false;
                while (p < last && *p >= '0' && *p <= '9')
                {
                    eany = true;
                    if (ev < 100000)
                    {
                        ev = ev * 10 + (*p - '0');
                    }
                    ++p;
                }
                if (!eany)
                {
                    p = exp_start;
                }
                else
                {
                    has_exp = true;
                    exp10 += eneg ? -ev : ev;
                }
            }

            if (fmt == chars_format::scientific && !has_exp)
            {
                return from_chars_result(first, errc::invalid_argument);
            }

            if (sig == 0ull)
            {
                value = neg ? -float_t(0.0) : float_t(0.0);
                return from_chars_result(p, errc());
            }

            if (exp10 + sig_digits > 310)
            {
                return from_chars_result(p, errc::result_out_of_range);
            }
            if (exp10 + sig_digits < -325)
            {
                if (underflow) *underflow = true;
                return from_chars_result(p, errc::result_out_of_range);
            }

            // Apply the scale in two steps for subnormals. Computing
            // 1 / 10^324 first would round to zero even for 5e-324.
            double val = static_cast<double>(sig);
            if (exp10 < -300)
            {
                val *= luna::text_detail::pow10_u64(exp10 + 300);
                exp10 = -300;
            }
            val *= luna::text_detail::pow10_u64(exp10);
            if (static_cast<float_t>(val) == 0.0)
            {
                if (underflow) *underflow = true;
                return from_chars_result(p, errc::result_out_of_range);
            }
            if (val > static_cast<double>(numeric_limits<float_t>::max()))
            {
                return from_chars_result(p, errc::result_out_of_range);
            }
            value = static_cast<float_t>(neg ? -val : val);
            return from_chars_result(p, errc());
        }
    }

    constexpr auto to_chars(char* first, char* last, float value) noexcept -> to_chars_result
    {
        return detail::to_chars_float_impl(first, last, value, chars_format::general, -1);
    }

    constexpr auto to_chars(char* first, char* last, double value) noexcept -> to_chars_result
    {
        return detail::to_chars_float_impl(first, last, value, chars_format::general, -1);
    }

    constexpr auto to_chars(char* first, char* last, long double value) noexcept -> to_chars_result
    {
        return detail::to_chars_float_impl(first, last, value, chars_format::general, -1);
    }

    constexpr auto to_chars(char* first, char* last, float value, chars_format fmt) noexcept -> to_chars_result
    {
        return detail::to_chars_float_impl(first, last, value, fmt, -1);
    }

    constexpr auto to_chars(char* first, char* last, double value, chars_format fmt) noexcept -> to_chars_result
    {
        return detail::to_chars_float_impl(first, last, value, fmt, -1);
    }

    constexpr auto to_chars(char* first, char* last, long double value, chars_format fmt) noexcept -> to_chars_result
    {
        return detail::to_chars_float_impl(first, last, value, fmt, -1);
    }

    constexpr auto to_chars(
        char* first,
        char* last,
        float value,
        chars_format fmt,
        int precision
    ) noexcept -> to_chars_result
    {
        return detail::to_chars_float_impl(first, last, value, fmt, precision);
    }

    constexpr auto to_chars(
        char* first,
        char* last,
        double value,
        chars_format fmt,
        int precision
    ) noexcept -> to_chars_result
    {
        return detail::to_chars_float_impl(first, last, value, fmt, precision);
    }

    constexpr auto to_chars(
        char* first,
        char* last,
        long double value,
        chars_format fmt,
        int precision
    ) noexcept -> to_chars_result
    {
        return detail::to_chars_float_impl(first, last, value, fmt, precision);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        float& value,
        chars_format fmt = chars_format::general
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_float_impl(first, last, value, fmt);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        double& value,
        chars_format fmt = chars_format::general
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_float_impl(first, last, value, fmt);
    }

    constexpr auto from_chars(
        char const* first,
        char const* last,
        long double& value,
        chars_format fmt = chars_format::general
    ) noexcept -> from_chars_result
    {
        return detail::from_chars_float_impl(first, last, value, fmt);
    }

    // === <format> ===

    template <typename char_t>
    class basic_format_parse_context
    {
      public:

        using char_type = char_t;
        using const_iterator = char_t const*;
        using iterator = const_iterator;

        constexpr explicit basic_format_parse_context(
            basic_string_view<char_t> fmt,
            size_t num_args = 0u
        ) noexcept
            : begin_(fmt.data())
            , end_(fmt.data() + fmt.size())
            , num_args_(num_args)
        {
        }

        basic_format_parse_context(basic_format_parse_context const&) = delete;
        auto operator=(basic_format_parse_context const&) -> basic_format_parse_context& = delete;

        [[nodiscard]] constexpr auto begin() const noexcept -> const_iterator
        {
            return begin_;
        }

        [[nodiscard]] constexpr auto end() const noexcept -> const_iterator
        {
            return end_;
        }

        constexpr void advance_to(const_iterator it) noexcept
        {
            begin_ = it;
        }

        [[nodiscard]] constexpr auto next_arg_id() -> size_t
        {
            if (indexing_ == 2)
            {
                luna::text_detail::fail_format("cannot switch from manual to automatic indexing");
            }
            indexing_ = 1;
            if (next_id_ >= num_args_)
            {
                luna::text_detail::fail_format("argument index out of range");
            }
            return next_id_++;
        }

        constexpr void check_arg_id(size_t id)
        {
            if (indexing_ == 1)
            {
                luna::text_detail::fail_format("cannot switch from automatic to manual indexing");
            }
            indexing_ = 2;
            if (id >= num_args_)
            {
                luna::text_detail::fail_format("argument index out of range");
            }
        }

        template <typename... ts>
        constexpr void check_dynamic_spec_integral(size_t id) noexcept
        {
            check_arg_id(id);
        }

      private:

        const_iterator begin_ = nullptr;
        const_iterator end_ = nullptr;
        size_t num_args_ = 0u;
        size_t next_id_ = 0u;
        int indexing_ = 0;
    };

    using format_parse_context = basic_format_parse_context<char>;
    using wformat_parse_context = basic_format_parse_context<wchar_t>;

    template <typename t, typename char_t = char>
    struct formatter;

    struct format_sink_it;

    template <typename context_t>
    class basic_format_arg;

    template <typename context_t>
    class basic_format_args;

    template <typename context_t, typename... args_t>
    class format_arg_store;

    namespace detail
    {
        struct format_spec_info
        {
            char fill = ' ';
            char align = 0;
            char sign = 0;
            bool alt = false;
            bool zero_pad = false;
            int width = -1;
            int width_arg = -1;
            int precision = -1;
            int precision_arg = -1;
            char type = 0;
        };

        template <typename char_t>
        constexpr auto parse_uint_field(
            char_t const*& it,
            char_t const* end,
            int& out_val
        ) noexcept -> bool
        {
            if (it >= end || *it < char_t('0') || *it > char_t('9'))
            {
                return false;
            }
            int v = 0;
            while (it < end && *it >= char_t('0') && *it <= char_t('9'))
            {
                int digit = static_cast<int>(*it - char_t('0'));
                if (v > (numeric_limits<int>::max() - digit) / 10)
                {
                    return false;
                }
                v = v * 10 + digit;
                ++it;
            }
            out_val = v;
            return true;
        }

        template <typename parse_ctx_t>
        constexpr auto parse_dynamic_arg(
            typename parse_ctx_t::const_iterator& it,
            typename parse_ctx_t::const_iterator end,
            parse_ctx_t& ctx,
            int& out_arg
        ) -> bool
        {
            if (it >= end || *it != '{')
            {
                return false;
            }
            ++it;
            if (it < end && *it == '}')
            {
                out_arg = static_cast<int>(ctx.next_arg_id());
                ++it;
                return true;
            }
            int idx = 0;
            if (!parse_uint_field(it, end, idx) || it >= end || *it != '}')
            {
                luna::text_detail::fail_format("invalid dynamic width/precision spec");
            }
            ctx.check_arg_id(static_cast<size_t>(idx));
            out_arg = idx;
            ++it;
            return true;
        }

        template <typename parse_ctx_t>
        constexpr auto parse_standard_spec(
            parse_ctx_t& ctx,
            format_spec_info& sp,
            bool allow_sign,
            bool allow_alt,
            bool allow_zero,
            bool allow_prec,
            char const* valid_types
        ) -> typename parse_ctx_t::const_iterator
        {
            auto it = ctx.begin();
            auto end = ctx.end();
            if (it == end || *it == '}')
            {
                return it;
            }

            if ((it + 1) < end && (it[1] == '<' || it[1] == '>' || it[1] == '^'))
            {
                sp.fill = static_cast<char>(it[0]);
                sp.align = static_cast<char>(it[1]);
                it += 2;
            }
            else if (*it == '<' || *it == '>' || *it == '^')
            {
                sp.align = static_cast<char>(*it);
                ++it;
            }

            if (it < end && (*it == '+' || *it == '-' || *it == ' '))
            {
                if (!allow_sign)
                {
                    luna::text_detail::fail_format("sign not allowed for this type");
                }
                sp.sign = static_cast<char>(*it);
                ++it;
            }

            if (it < end && *it == '#')
            {
                if (!allow_alt)
                {
                    luna::text_detail::fail_format("alternate form not allowed for this type");
                }
                sp.alt = true;
                ++it;
            }

            if (it < end && *it == '0')
            {
                if (!allow_zero)
                {
                    luna::text_detail::fail_format("zero pad not allowed for this type");
                }
                sp.zero_pad = true;
                ++it;
            }

            if (it < end && *it == '{')
            {
                (void)parse_dynamic_arg(it, end, ctx, sp.width_arg);
            }
            else
            {
                int w = 0;
                if (parse_uint_field(it, end, w))
                {
                    sp.width = w;
                }
            }

            if (it < end && *it == '.')
            {
                if (!allow_prec)
                {
                    luna::text_detail::fail_format("precision not allowed for this type");
                }
                ++it;
                if (it < end && *it == '{')
                {
                    (void)parse_dynamic_arg(it, end, ctx, sp.precision_arg);
                }
                else
                {
                    int p = 0;
                    if (!parse_uint_field(it, end, p))
                    {
                        luna::text_detail::fail_format("missing precision after '.'");
                    }
                    sp.precision = p;
                }
            }

            if (it < end && *it != '}')
            {
                char const t = static_cast<char>(*it);
                bool valid = false;
                for (size_t k = 0u; valid_types[k] != '\0'; ++k)
                {
                    if (valid_types[k] == t)
                    {
                        valid = true;
                        break;
                    }
                }
                if (!valid)
                {
                    luna::text_detail::fail_format("invalid format type specifier");
                }
                sp.type = t;
                ++it;
            }

            if (it < end && *it != '}')
            {
                luna::text_detail::fail_format("unexpected characters in format spec");
            }
            return it;
        }

        template <typename out_it_t>
        inline auto write_str(out_it_t out, string_view sv) -> out_it_t
        {
            if constexpr (is_same_v<out_it_t, format_sink_it>)
            {
                if (out.text)
                {
                    if (!sv.empty()) out.text->append(sv.data(), sv.size());
                    return out;
                }
            }
            for (size_t i = 0u; i < sv.size(); ++i)
            {
                *out++ = sv[i];
            }
            return out;
        }

        template <typename out_it_t>
        inline auto write_fill(out_it_t out, char c, size_t count) -> out_it_t
        {
            for (size_t i = 0u; i < count; ++i)
            {
                *out++ = c;
            }
            return out;
        }

        template <typename out_it_t>
        inline auto emit_aligned(
            out_it_t out,
            string_view prefix,
            string_view body,
            format_spec_info const& sp,
            bool default_right
        ) -> out_it_t
        {
            size_t const total = prefix.size() + body.size();
            size_t const min_w = sp.width > 0 ? static_cast<size_t>(sp.width) : 0u;
            if (total >= min_w)
            {
                out = write_str(out, prefix);
                return write_str(out, body);
            }
            size_t const pad = min_w - total;
            if (sp.align == 0 && sp.zero_pad)
            {
                out = write_str(out, prefix);
                out = write_fill(out, '0', pad);
                return write_str(out, body);
            }
            char const align = sp.align != 0 ? sp.align : (default_right ? '>' : '<');
            if (align == '<')
            {
                out = write_str(out, prefix);
                out = write_str(out, body);
                return write_fill(out, sp.fill, pad);
            }
            if (align == '^')
            {
                size_t const left = pad / 2u;
                size_t const right = pad - left;
                out = write_fill(out, sp.fill, left);
                out = write_str(out, prefix);
                out = write_str(out, body);
                return write_fill(out, sp.fill, right);
            }
            out = write_fill(out, sp.fill, pad);
            out = write_str(out, prefix);
            return write_str(out, body);
        }
    }

    template <typename context_t>
    class basic_format_arg
    {
      public:

        class handle
        {
          public:

            void format(basic_format_parse_context<typename context_t::char_type>& pc, context_t& ctx) const
            {
                fn_(pc, ctx, ptr_);
            }

          private:

            friend class basic_format_arg;

            void const* ptr_ = nullptr;
            void (*fn_)(basic_format_parse_context<typename context_t::char_type>&, context_t&, void const*) = nullptr;

            handle(
                void const* p,
                void (*f)(basic_format_parse_context<typename context_t::char_type>&, context_t&, void const*)
            ) noexcept
                : ptr_(p)
                , fn_(f)
            {
            }
        };

        enum class kind : unsigned char
        {
            none = 0,
            bool_k = 1,
            char_k = 2,
            i64_k = 3,
            u64_k = 4,
            double_k = 5,
            cstr_k = 6,
            sv_k = 7,
            ptr_k = 8,
            handle_k = 9
        };

        basic_format_arg() noexcept = default;

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return kind_ != kind::none;
        }

        [[nodiscard]] auto arg_kind() const noexcept -> kind
        {
            return kind_;
        }

        [[nodiscard]] auto as_int() const -> int
        {
            if (kind_ == kind::i64_k)
            {
                return static_cast<int>(i64_v_);
            }
            if (kind_ == kind::u64_k)
            {
                return static_cast<int>(u64_v_);
            }
            throw format_error("dynamic width/precision argument is not integral");
        }

        template <typename visitor_t>
        auto visit(visitor_t&& vis) const
        {
            switch (kind_)
            {
                case kind::bool_k:
                    return vis(bool_v_);
                case kind::char_k:
                    return vis(char_v_);
                case kind::i64_k:
                    return vis(i64_v_);
                case kind::u64_k:
                    return vis(u64_v_);
                case kind::double_k:
                    return vis(double_v_);
                case kind::cstr_k:
                    return vis(cstr_v_);
                case kind::sv_k:
                    return vis(sv_v_);
                case kind::ptr_k:
                    return vis(ptr_v_);
                case kind::handle_k:
                    return vis(handle_v_);
                default:
                    return vis(monostate());
            }
        }

      private:

        template <typename ctx_t, typename... args_t>
        friend class format_arg_store;

        kind kind_ = kind::none;
        union
        {
            bool bool_v_;
            char char_v_;
            long long i64_v_;
            unsigned long long u64_v_;
            double double_v_;
            char const* cstr_v_;
            string_view sv_v_;
            void const* ptr_v_;
            handle handle_v_;
        };
    };

    template <typename context_t>
    class basic_format_args
    {
      public:

        basic_format_args() noexcept = default;

        basic_format_args(basic_format_arg<context_t> const* data, size_t count) noexcept
            : data_(data)
            , count_(count)
        {
        }

        template <typename... args_t>
        basic_format_args(format_arg_store<context_t, args_t...> const& store) noexcept
            : data_(store.args)
            , count_(sizeof...(args_t))
        {
        }

        [[nodiscard]] auto get(size_t i) const noexcept -> basic_format_arg<context_t>
        {
            if (i >= count_ || !data_)
            {
                return basic_format_arg<context_t>();
            }
            return data_[i];
        }

        [[nodiscard]] auto size() const noexcept -> size_t
        {
            return count_;
        }

      private:

        basic_format_arg<context_t> const* data_ = nullptr;
        size_t count_ = 0u;
    };

    template <typename output_it_t, typename char_t>
    class basic_format_context
    {
      public:

        using iterator = output_it_t;
        using char_type = char_t;
        template <typename t>
        using formatter_type = formatter<t, char_t>;

        basic_format_context(output_it_t out, basic_format_args<basic_format_context> args) noexcept
            : out_(out)
            , args_(args)
        {
        }

        [[nodiscard]] auto arg(size_t id) const noexcept -> basic_format_arg<basic_format_context>
        {
            return args_.get(id);
        }

        [[nodiscard]] auto out() -> iterator
        {
            return out_;
        }

        void advance_to(iterator it)
        {
            out_ = it;
        }

      private:

        output_it_t out_;
        basic_format_args<basic_format_context> args_;
    };

    struct format_sink_it
    {
        using iterator_category = output_iterator_tag;
        using value_type = char;
        using difference_type = ptrdiff_t;

        void* ctx = nullptr;
        void (*push_fn)(void*, char) = nullptr;
        string* text = nullptr;

        auto operator*() noexcept -> format_sink_it&
        {
            return *this;
        }

        auto operator++() noexcept -> format_sink_it&
        {
            return *this;
        }

        auto operator++(int) noexcept -> format_sink_it&
        {
            return *this;
        }

        auto operator=(format_sink_it const&) noexcept -> format_sink_it& = default;

        auto operator=(char c) -> format_sink_it&
        {
            if (text) text->push_back(c);
            else push_fn(ctx, c);
            return *this;
        }
    };

    using format_context = basic_format_context<format_sink_it, char>;
    using wformat_context = basic_format_context<wchar_t*, wchar_t>;
    using format_args = basic_format_args<format_context>;
    using wformat_args = basic_format_args<wformat_context>;

    template <typename context_t, typename... args_t>
    class format_arg_store
    {
      public:

        basic_format_arg<context_t> args[sizeof...(args_t) == 0 ? 1 : sizeof...(args_t)];

        explicit format_arg_store(args_t&... vals)
        {
            size_t idx = 0u;
            (fill_one(args[idx++], vals), ...);
        }

      private:

        template <typename t>
        static void fill_one(basic_format_arg<context_t>& dst, t& val)
        {
            using d_t = remove_cvref_t<t>;
            if constexpr (is_same_v<d_t, bool>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::bool_k;
                dst.bool_v_ = val;
            }
            else if constexpr (is_same_v<d_t, char>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::char_k;
                dst.char_v_ = val;
            }
            else if constexpr (is_integral_v<d_t> && is_signed_v<d_t>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::i64_k;
                dst.i64_v_ = static_cast<long long>(val);
            }
            else if constexpr (is_integral_v<d_t> && is_unsigned_v<d_t>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::u64_k;
                dst.u64_v_ = static_cast<unsigned long long>(val);
            }
            else if constexpr (is_floating_point_v<d_t>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::double_k;
                dst.double_v_ = static_cast<double>(val);
            }
            else if constexpr (is_same_v<d_t, char const*> || is_same_v<d_t, char*>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::cstr_k;
                dst.cstr_v_ = val;
            }
            else if constexpr (is_array_v<remove_reference_t<t>>
                               && is_same_v<remove_cv_t<remove_extent_t<remove_reference_t<t>>>, char>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::cstr_k;
                dst.cstr_v_ = val;
            }
            else if constexpr (is_same_v<d_t, string_view>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::sv_k;
                dst.sv_v_ = val;
            }
            else if constexpr (is_same_v<d_t, string>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::sv_k;
                dst.sv_v_ = string_view(val);
            }
            else if constexpr (is_same_v<d_t, void const*> || is_same_v<d_t, void*> || is_same_v<d_t, nullptr_t>)
            {
                dst.kind_ = basic_format_arg<context_t>::kind::ptr_k;
                dst.ptr_v_ = static_cast<void const*>(val);
            }
            else
            {
                dst.kind_ = basic_format_arg<context_t>::kind::handle_k;
                dst.handle_v_ = typename basic_format_arg<context_t>::handle(
                    static_cast<void const*>(addressof(val)),
                    [](basic_format_parse_context<typename context_t::char_type>& pc, context_t& ctx, void const* p)
                    {
                        formatter<d_t, typename context_t::char_type> fmt_obj;
                        pc.advance_to(fmt_obj.parse(pc));
                        ctx.advance_to(fmt_obj.format(*static_cast<d_t const*>(p), ctx));
                    }
                );
            }
        }
    };

    template <typename context_t = format_context, typename... args_t>
    [[nodiscard]] inline auto make_format_args(args_t&... args) -> format_arg_store<context_t, args_t...>
    {
        return format_arg_store<context_t, args_t...>(args...);
    }

    namespace detail
    {
        inline void resolve_dynamic_specs(format_spec_info& sp, format_context const& ctx)
        {
            if (sp.width_arg >= 0)
            {
                int const w = ctx.arg(static_cast<size_t>(sp.width_arg)).as_int();
                if (w < 0)
                {
                    throw format_error("negative dynamic width");
                }
                sp.width = w;
            }
            if (sp.precision_arg >= 0)
            {
                int const p = ctx.arg(static_cast<size_t>(sp.precision_arg)).as_int();
                if (p < 0)
                {
                    throw format_error("negative dynamic precision");
                }
                sp.precision = p;
            }
        }

        template <typename int_t>
        inline auto format_int_with_spec(
            int_t v,
            format_spec_info const& sp,
            format_context& ctx
        ) -> format_context::iterator
        {
            char const type = sp.type == 0 ? 'd' : sp.type;
            if (type == 'c')
            {
                char ch = static_cast<char>(v);
                return emit_aligned(ctx.out(), string_view(), string_view(&ch, 1u), sp, false);
            }
            int base = 10;
            bool upper = false;
            char const* alt_prefix = "";
            if (type == 'x')
            {
                base = 16;
                alt_prefix = "0x";
            }
            else if (type == 'X')
            {
                base = 16;
                upper = true;
                alt_prefix = "0X";
            }
            else if (type == 'b')
            {
                base = 2;
                alt_prefix = "0b";
            }
            else if (type == 'B')
            {
                base = 2;
                alt_prefix = "0B";
            }
            else if (type == 'o')
            {
                base = 8;
                alt_prefix = "0";
            }

            bool neg = false;
            uint64_t mag = 0ull;
            if constexpr (is_signed_v<int_t>)
            {
                if (v < 0)
                {
                    neg = true;
                    mag = 0ull - static_cast<uint64_t>(v);
                }
                else
                {
                    mag = static_cast<uint64_t>(v);
                }
            }
            else
            {
                mag = static_cast<uint64_t>(v);
            }

            char prefix[8] =
            {
                0
            };
            size_t plen = 0u;
            if (neg)
            {
                prefix[plen++] = '-';
            }
            else if (sp.sign == '+' || sp.sign == ' ')
            {
                prefix[plen++] = sp.sign;
            }
            if (sp.alt && alt_prefix[0] != '\0')
            {
                if (!(type == 'o' && mag == 0ull))
                {
                    for (size_t i = 0u; alt_prefix[i] != '\0'; ++i)
                    {
                        prefix[plen++] = alt_prefix[i];
                    }
                }
            }

            char body[72] =
            {
                0
            };
            auto res = to_chars(body, body + sizeof(body), mag, base);
            size_t const blen = static_cast<size_t>(res.ptr - body);
            if (upper)
            {
                for (size_t i = 0u; i < blen; ++i)
                {
                    if (body[i] >= 'a' && body[i] <= 'f')
                    {
                        body[i] = static_cast<char>(body[i] - 'a' + 'A');
                    }
                }
            }
            return emit_aligned(ctx.out(), string_view(prefix, plen), string_view(body, blen), sp, true);
        }

        inline auto format_float_with_spec(
            double v,
            format_spec_info const& sp,
            format_context& ctx
        ) -> format_context::iterator
        {
            uint64_t const bits = bit_cast<uint64_t>(v);
            bool const neg = (bits >> 63u) != 0ull;
            double const abs_v = neg ? -v : v;

            char prefix[4] =
            {
                0
            };
            size_t plen = 0u;
            if (neg)
            {
                prefix[plen++] = '-';
            }
            else if (sp.sign == '+' || sp.sign == ' ')
            {
                prefix[plen++] = sp.sign;
            }

            chars_format cfmt = chars_format::general;
            bool upper = false;
            switch (sp.type)
            {
                case 'f':
                    cfmt = chars_format::fixed;
                    break;
                case 'F':
                    cfmt = chars_format::fixed;
                    upper = true;
                    break;
                case 'e':
                    cfmt = chars_format::scientific;
                    break;
                case 'E':
                    cfmt = chars_format::scientific;
                    upper = true;
                    break;
                case 'a':
                    cfmt = chars_format::hex;
                    break;
                case 'A':
                    cfmt = chars_format::hex;
                    upper = true;
                    break;
                case 'G':
                    cfmt = chars_format::general;
                    upper = true;
                    break;
                default:
                    cfmt = chars_format::general;
                    break;
            }

            char body[256] =
            {
                0
            };
            to_chars_result r = (sp.precision >= 0)
                ? to_chars(body, body + sizeof(body), abs_v, cfmt, sp.precision)
                : (sp.type != 0
                    ? to_chars(body, body + sizeof(body), abs_v, cfmt)
                    : to_chars(body, body + sizeof(body), abs_v));
            size_t blen = static_cast<size_t>(r.ptr - body);
            if (upper)
            {
                for (size_t i = 0u; i < blen; ++i)
                {
                    if (body[i] >= 'a' && body[i] <= 'z')
                    {
                        body[i] = static_cast<char>(body[i] - 'a' + 'A');
                    }
                }
            }
            return emit_aligned(ctx.out(), string_view(prefix, plen), string_view(body, blen), sp, true);
        }

        inline auto format_string_with_spec(
            string_view sv,
            format_spec_info const& sp,
            format_context& ctx
        ) -> format_context::iterator
        {
            if (sp.precision >= 0 && static_cast<size_t>(sp.precision) < sv.size())
            {
                sv = sv.substr(0u, static_cast<size_t>(sp.precision));
            }
            if (sp.type == '?')
            {
                string esc;
                esc.push_back('"');
                for (size_t i = 0u; i < sv.size(); ++i)
                {
                    char const c = sv[i];
                    if (c == '"')
                    {
                        esc.append("\\\"");
                    }
                    else if (c == '\\')
                    {
                        esc.append("\\\\");
                    }
                    else if (c == '\n')
                    {
                        esc.append("\\n");
                    }
                    else if (c == '\r')
                    {
                        esc.append("\\r");
                    }
                    else if (c == '\t')
                    {
                        esc.append("\\t");
                    }
                    else
                    {
                        esc.push_back(c);
                    }
                }
                esc.push_back('"');
                return emit_aligned(ctx.out(), string_view(), string_view(esc), sp, false);
            }
            return emit_aligned(ctx.out(), string_view(), sv, sp, false);
        }
    }

    // === Standard formatter<T> Specializations ===

    template <integral t>
        requires (!is_same_v<remove_cv_t<t>, bool> && !is_same_v<remove_cv_t<t>, char>)
    struct formatter<t, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return detail::parse_standard_spec(ctx, sp, true, true, true, false, "bBcdoxX");
        }

        auto format(t val, format_context& ctx) const -> format_context::iterator
        {
            detail::format_spec_info eff = sp;
            detail::resolve_dynamic_specs(eff, ctx);
            return detail::format_int_with_spec(val, eff, ctx);
        }
    };

    template <>
    struct formatter<char, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return detail::parse_standard_spec(ctx, sp, true, true, true, false, "bBcdoxX?");
        }

        auto format(char val, format_context& ctx) const -> format_context::iterator
        {
            detail::format_spec_info eff = sp;
            detail::resolve_dynamic_specs(eff, ctx);
            if (eff.type != 0 && eff.type != 'c' && eff.type != '?')
            {
                return detail::format_int_with_spec(static_cast<unsigned char>(val), eff, ctx);
            }
            if (eff.type == '?')
            {
                char buf[8] =
                {
                    '\'', val, '\'', 0
                };
                return detail::emit_aligned(ctx.out(), string_view(), string_view(buf, 3u), eff, false);
            }
            return detail::emit_aligned(ctx.out(), string_view(), string_view(&val, 1u), eff, false);
        }
    };

    template <>
    struct formatter<bool, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return detail::parse_standard_spec(ctx, sp, true, true, true, false, "sbBcdoxX");
        }

        auto format(bool val, format_context& ctx) const -> format_context::iterator
        {
            detail::format_spec_info eff = sp;
            detail::resolve_dynamic_specs(eff, ctx);
            if (eff.type != 0 && eff.type != 's')
            {
                return detail::format_int_with_spec(static_cast<int>(val ? 1 : 0), eff, ctx);
            }
            return detail::emit_aligned(
                ctx.out(),
                string_view(),
                val ? string_view("true") : string_view("false"),
                eff,
                false
            );
        }
    };

    template <floating_point t>
    struct formatter<t, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return detail::parse_standard_spec(ctx, sp, true, true, true, true, "aAeEfFgG");
        }

        auto format(t val, format_context& ctx) const -> format_context::iterator
        {
            detail::format_spec_info eff = sp;
            detail::resolve_dynamic_specs(eff, ctx);
            return detail::format_float_with_spec(static_cast<double>(val), eff, ctx);
        }
    };

    template <>
    struct formatter<string_view, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return detail::parse_standard_spec(ctx, sp, false, false, false, true, "s?");
        }

        auto format(string_view val, format_context& ctx) const -> format_context::iterator
        {
            detail::format_spec_info eff = sp;
            detail::resolve_dynamic_specs(eff, ctx);
            return detail::format_string_with_spec(val, eff, ctx);
        }
    };

    template <>
    struct formatter<string, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return detail::parse_standard_spec(ctx, sp, false, false, false, true, "s?");
        }

        auto format(string const& val, format_context& ctx) const -> format_context::iterator
        {
            detail::format_spec_info eff = sp;
            detail::resolve_dynamic_specs(eff, ctx);
            return detail::format_string_with_spec(string_view(val), eff, ctx);
        }
    };

    template <>
    struct formatter<char const*, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return detail::parse_standard_spec(ctx, sp, false, false, false, true, "s?");
        }

        auto format(char const* val, format_context& ctx) const -> format_context::iterator
        {
            detail::format_spec_info eff = sp;
            detail::resolve_dynamic_specs(eff, ctx);
            return detail::format_string_with_spec(val ? string_view(val) : string_view("(null)"), eff, ctx);
        }
    };

    template <>
    struct formatter<char*, char> : formatter<char const*, char>
    {
    };

    template <size_t n>
    struct formatter<char[n], char> : formatter<char const*, char>
    {
    };

    template <>
    struct formatter<void const*, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return detail::parse_standard_spec(ctx, sp, false, false, true, false, "pP");
        }

        auto format(void const* val, format_context& ctx) const -> format_context::iterator
        {
            detail::format_spec_info eff = sp;
            detail::resolve_dynamic_specs(eff, ctx);
            char body[24] =
            {
                0
            };
            auto r = to_chars(body, body + sizeof(body), reinterpret_cast<uintptr_t>(val), 16);
            size_t const len = static_cast<size_t>(r.ptr - body);
            char const* pre = (eff.type == 'P') ? "0X" : "0x";
            if (eff.type == 'P')
            {
                for (size_t i = 0u; i < len; ++i)
                {
                    if (body[i] >= 'a' && body[i] <= 'f')
                    {
                        body[i] = static_cast<char>(body[i] - 'a' + 'A');
                    }
                }
            }
            return detail::emit_aligned(ctx.out(), string_view(pre, 2u), string_view(body, len), eff, true);
        }
    };

    template <>
    struct formatter<void*, char> : formatter<void const*, char>
    {
    };

    template <>
    struct formatter<nullptr_t, char> : formatter<void const*, char>
    {
    };

    // === Range & Tuple Formatters (C++23/26) ===

    template <ranges::input_range r_t>
        requires (!is_same_v<remove_cvref_t<r_t>, string>
                  && !is_same_v<remove_cvref_t<r_t>, string_view>
                  && !is_array_v<remove_cvref_t<r_t>>)
    struct formatter<r_t, char>
    {
        detail::format_spec_info sp;
        bool no_brackets = false;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            auto it = ctx.begin();
            auto end = ctx.end();
            if (it < end && *it == 'n')
            {
                no_brackets = true;
                ++it;
                ctx.advance_to(it);
            }
            return detail::parse_standard_spec(ctx, sp, false, false, false, false, "sm");
        }

        auto format(r_t const& rng, format_context& ctx) const -> format_context::iterator
        {
            string buf;
            if (!no_brackets)
            {
                buf.push_back('[');
            }
            format_sink_it sink;
            sink.ctx = &buf;
            sink.push_fn = [](void* p, char c)
            {
                static_cast<string*>(p)->push_back(c);
            };
            format_context sub_ctx(sink, format_args());
            bool first = true;
            for (auto const& elem : rng)
            {
                if (!first)
                {
                    buf.append(", ");
                }
                first = false;
                using elem_t = remove_cvref_t<decltype(elem)>;
                formatter<elem_t, char> ef;
                sub_ctx.advance_to(ef.format(elem, sub_ctx));
            }
            if (!no_brackets)
            {
                buf.push_back(']');
            }
            return detail::emit_aligned(ctx.out(), string_view(), string_view(buf), sp, false);
        }
    };

    template <typename... ts>
    struct formatter<tuple<ts...>, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return detail::parse_standard_spec(ctx, sp, false, false, false, false, "mn");
        }

        auto format(tuple<ts...> const& tup, format_context& ctx) const -> format_context::iterator
        {
            string buf;
            buf.push_back('(');
            format_sink_it sink;
            sink.ctx = &buf;
            sink.push_fn = [](void* p, char c)
            {
                static_cast<string*>(p)->push_back(c);
            };
            format_context sub_ctx(sink, format_args());
            bool first = true;
            apply([&](auto const&... elems)
            {
                auto emit_one = [&](auto const& el)
                {
                    if (!first)
                    {
                        buf.append(", ");
                    }
                    first = false;
                    using elem_t = remove_cvref_t<decltype(el)>;
                    formatter<elem_t, char> ef;
                    sub_ctx.advance_to(ef.format(el, sub_ctx));
                };
                (emit_one(elems), ...);
            }, tup);
            buf.push_back(')');
            return detail::emit_aligned(ctx.out(), string_view(), string_view(buf), sp, false);
        }
    };

    // === Chrono Formatters ===

    template <>
    struct formatter<chrono::year_month_day, char>
    {
        string_view chrono_spec;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            auto it = ctx.begin();
            auto end = ctx.end();
            auto start = it;
            while (it < end && *it != '}')
            {
                ++it;
            }
            chrono_spec = string_view(start, static_cast<size_t>(it - start));
            return it;
        }

        auto format(chrono::year_month_day const& ymd, format_context& ctx) const -> format_context::iterator
        {
            tm t = tm();
            t.tm_year = static_cast<int>(ymd.year()) - 1900;
            t.tm_mon = static_cast<int>(static_cast<unsigned>(ymd.month())) - 1;
            t.tm_mday = static_cast<int>(static_cast<unsigned>(ymd.day()));
            chrono::sys_days const sd(ymd);
            t.tm_wday = static_cast<int>(chrono::weekday(sd).c_encoding());
            string fmt_str = chrono_spec.empty() ? string("%F") : string(chrono_spec);
            char buf[128] =
            {
                0
            };
            size_t const n = strftime(buf, sizeof(buf), fmt_str.c_str(), &t);
            return detail::write_str(ctx.out(), string_view(buf, n));
        }
    };

    template <typename rep_t, typename period_t>
    struct formatter<chrono::duration<rep_t, period_t>, char>
    {
        detail::format_spec_info sp;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            auto it = ctx.begin();
            auto end = ctx.end();
            while (it < end && *it != '}')
            {
                ++it;
            }
            return it;
        }

        auto format(
            chrono::duration<rep_t, period_t> const& d,
            format_context& ctx
        ) const -> format_context::iterator
        {
            char buf[64] =
            {
                0
            };
            auto r = to_chars(buf, buf + sizeof(buf), d.count());
            return detail::write_str(ctx.out(), string_view(buf, static_cast<size_t>(r.ptr - buf)));
        }
    };

    // === vformat / vformat_to / format / format_to / format_to_n / formatted_size ===

    namespace detail
    {
        inline void format_arg_dispatch(
            basic_format_arg<format_context> const& arg,
            string_view raw_spec,
            format_context& ctx
        )
        {
            if (!arg)
            {
                throw format_error("invalid format argument");
            }
            arg.visit([&](auto v)
            {
                using val_t = decltype(v);
                if constexpr (is_same_v<val_t, monostate>)
                {
                    throw format_error("invalid format argument");
                }
                else if constexpr (is_same_v<val_t, typename basic_format_arg<format_context>::handle>)
                {
                    format_parse_context pc(raw_spec, 32u);
                    v.format(pc, ctx);
                }
                else
                {
                    if (raw_spec.empty())
                    {
                        if constexpr (is_same_v<val_t, char>)
                        {
                            *ctx.out() = v;
                            return;
                        }
                        else if constexpr (is_same_v<val_t, bool>)
                        {
                            write_str(ctx.out(), v ? string_view("true") : string_view("false"));
                            return;
                        }
                        else if constexpr (is_integral_v<val_t>)
                        {
                            char digits[21];
                            char* const end = digits + sizeof(digits);
                            bool const negative = is_signed_v<val_t> && v < 0;
                            auto magnitude = static_cast<unsigned long long>(v);
                            if (negative) magnitude = 0ull - magnitude;
                            char* begin = decimal_digits(end, magnitude);
                            if (negative) *--begin = '-';
                            write_str(ctx.out(), string_view(begin, end - begin));
                            return;
                        }
                        else if constexpr (is_same_v<val_t, string_view>)
                        {
                            write_str(ctx.out(), v);
                            return;
                        }
                        else if constexpr (is_same_v<val_t, char const*>)
                        {
                            write_str(ctx.out(), v ? string_view(v) : string_view("(null)"));
                            return;
                        }
                    }
                    formatter<val_t, char> f;
                    size_t const max_args = is_same_v<val_t, bool> ? (ctx.arg(0u) ? 32u : 0u) : 32u;
                    format_parse_context pc(raw_spec, max_args);
                    (void)f.parse(pc);
                    ctx.advance_to(f.format(v, ctx));
                }
            });
        }

        template <typename... args_t>
        struct format_validator
        {
            template <typename t>
            static constexpr void validate_width(size_t current, size_t target)
            {
                using type = decay_t<t>;
                if constexpr (!is_integral_v<type> || is_same_v<type, bool> || is_same_v<type, char>)
                {
                    if (current == target)
                    {
                        luna::text_detail::fail_format("width or precision requires an integer");
                    }
                }
            }

            static constexpr void check_width(size_t target)
            {
                size_t current = 0u;
                (validate_width<args_t>(current++, target), ...);
            }

            static constexpr void check_field(
                size_t id,
                string_view spec,
                format_parse_context& base_ctx
            )
            {
                if (id >= sizeof...(args_t))
                {
                    luna::text_detail::fail_format("argument index out of range");
                }
                size_t cur = 0u;
                (validate_one<args_t>(cur++, id, spec, base_ctx), ...);
            }

            template <typename t>
            static constexpr void validate_one(
                size_t cur,
                size_t target,
                string_view spec,
                format_parse_context& base_ctx
            )
            {
                if (cur != target)
                {
                    return;
                }
                formatter<decay_t<t>, char> f;
                format_parse_context pc(spec, sizeof...(args_t));
                auto end_it = f.parse(pc);
                if (end_it != spec.data() + spec.size())
                {
                    luna::text_detail::fail_format("unparsed format specification");
                }
                (void)base_ctx;
            }
        };

        template <typename... args_t>
        constexpr void validate_format_string(string_view fmt)
        {
            format_parse_context pc(fmt, sizeof...(args_t));
            size_t i = 0u;
            size_t const n = fmt.size();
            while (i < n)
            {
                if (fmt[i] == '{')
                {
                    if (i + 1u < n && fmt[i + 1u] == '{')
                    {
                        i += 2u;
                        continue;
                    }
                    // Find matching '}' accounting for one level of nested '{}' for dynamic specs.
                    size_t close = i + 1u;
                    int depth = 1;
                    while (close < n && depth > 0)
                    {
                        if (fmt[close] == '{')
                        {
                            ++depth;
                        }
                        else if (fmt[close] == '}')
                        {
                            --depth;
                            if (depth == 0)
                            {
                                break;
                            }
                        }
                        ++close;
                    }
                    if (depth != 0 || close >= n)
                    {
                        luna::text_detail::fail_format("unclosed '{' in format string");
                    }
                    string_view inside = fmt.substr(i + 1u, close - (i + 1u));
                    size_t colon = inside.size();
                    for (size_t k = 0u; k < inside.size(); ++k)
                    {
                        if (inside[k] == ':')
                        {
                            colon = k;
                            break;
                        }
                    }
                    string_view id_part = inside.substr(0u, colon);
                    string_view spec_part = (colon < inside.size())
                        ? inside.substr(colon + 1u)
                        : string_view();
                    size_t arg_id = 0u;
                    if (id_part.empty())
                    {
                        arg_id = pc.next_arg_id();
                    }
                    else
                    {
                        char const* p = id_part.data();
                        int parsed = 0;
                        if (!parse_uint_field(p, p + id_part.size(), parsed)
                            || p != id_part.data() + id_part.size())
                        {
                            luna::text_detail::fail_format("invalid argument id");
                        }
                        arg_id = static_cast<size_t>(parsed);
                        pc.check_arg_id(arg_id);
                    }
                    // Also consume any nested '{}' in spec_part in the right order
                    for (size_t k = 0u; k < spec_part.size(); ++k)
                    {
                        if (spec_part[k] == '{')
                        {
                            size_t nc = k + 1u;
                            while (nc < spec_part.size() && spec_part[nc] != '}')
                            {
                                ++nc;
                            }
                            if (nc >= spec_part.size())
                            {
                                luna::text_detail::fail_format("unclosed nested '{'");
                            }
                            string_view sub_id = spec_part.substr(k + 1u, nc - (k + 1u));
                            if (sub_id.empty())
                            {
                                size_t width_id = pc.next_arg_id();
                                format_validator<args_t...>::check_width(width_id);
                            }
                            else
                            {
                                char const* sp_p = sub_id.data();
                                int sid = 0;
                                if (!parse_uint_field(sp_p, sp_p + sub_id.size(), sid)
                                    || sp_p != sub_id.data() + sub_id.size())
                                {
                                    luna::text_detail::fail_format("invalid nested argument id");
                                }
                                pc.check_arg_id(static_cast<size_t>(sid));
                                format_validator<args_t...>::check_width(static_cast<size_t>(sid));
                            }
                            k = nc;
                        }
                    }
                    format_validator<args_t...>::check_field(arg_id, spec_part, pc);
                    i = close + 1u;
                }
                else if (fmt[i] == '}')
                {
                    if (i + 1u < n && fmt[i + 1u] == '}')
                    {
                        i += 2u;
                        continue;
                    }
                    luna::text_detail::fail_format("unmatched '}' in format string");
                }
                else
                {
                    ++i;
                }
            }
        }
    }

    struct runtime_format_string_t
    {
        string_view str;
    };

    [[nodiscard]] inline auto runtime_format(string_view fmt) noexcept -> runtime_format_string_t
    {
        return runtime_format_string_t(fmt);
    }

    template <typename char_t, typename... args_t>
    struct basic_format_string
    {
        basic_string_view<char_t> str;

        template <typename t>
            requires is_convertible_v<t const&, basic_string_view<char_t>>
        consteval basic_format_string(t const& s)
            : str(s)
        {
            if constexpr (is_same_v<char_t, char>)
            {
                detail::validate_format_string<args_t...>(str);
            }
        }

        basic_format_string(runtime_format_string_t rt) noexcept
            : str(rt.str)
        {
        }

        [[nodiscard]] constexpr auto get() const noexcept -> basic_string_view<char_t>
        {
            return str;
        }
    };

    template <typename... args_t>
    using format_string = basic_format_string<char, type_identity_t<args_t>...>;

    template <typename... args_t>
    using wformat_string = basic_format_string<wchar_t, type_identity_t<args_t>...>;

    namespace detail
    {
        inline void render(format_sink_it sink, string_view fmt, format_args args)
        {
            format_context ctx(sink, args);
            size_t next_id = 0u;
            int indexing = 0;
            size_t i = 0u;
            size_t const n = fmt.size();
            char const* const data = fmt.data();

            while (i < n)
            {
                if (data[i] == '{')
                {
                    if (i + 1u < n && data[i + 1u] == '{')
                    {
                        *sink++ = '{';
                        i += 2u;
                        continue;
                    }
                    if (i + 1u < n && data[i + 1u] == '}')
                    {
                        if (indexing == 2) throw format_error("cannot mix automatic and manual indexing");
                        if (next_id >= args.size()) throw format_error("argument index out of range");
                        indexing = 1;
                        format_arg_dispatch(args.get(next_id++), string_view(), ctx);
                        i += 2u;
                        continue;
                    }
                    size_t close = i + 1u;
                    int depth = 1;
                    while (close < n && depth > 0)
                    {
                        if (data[close] == '{')
                        {
                            ++depth;
                        }
                        else if (data[close] == '}')
                        {
                            --depth;
                            if (depth == 0)
                            {
                                break;
                            }
                        }
                        ++close;
                    }
                    if (depth != 0 || close >= n)
                    {
                        throw format_error("unclosed '{' in format string");
                    }
                    string_view inside = fmt.substr(i + 1u, close - (i + 1u));
                    size_t colon = inside.size();
                    for (size_t k = 0u; k < inside.size(); ++k)
                    {
                        if (inside[k] == ':')
                        {
                            colon = k;
                            break;
                        }
                    }
                    string_view id_part = inside.substr(0u, colon);
                    string_view spec_part = (colon < inside.size()) ? inside.substr(colon + 1u) : string_view();

                    size_t arg_id = 0u;
                    if (id_part.empty())
                    {
                        if (indexing == 2)
                        {
                            throw format_error("cannot mix automatic and manual indexing");
                        }
                        indexing = 1;
                        arg_id = next_id++;
                    }
                    else
                    {
                        if (indexing == 1)
                        {
                            throw format_error("cannot mix automatic and manual indexing");
                        }
                        indexing = 2;
                        char const* p = id_part.data();
                        int parsed = 0;
                        if (!detail::parse_uint_field(p, p + id_part.size(), parsed)
                            || p != id_part.data() + id_part.size())
                        {
                            throw format_error("invalid argument index");
                        }
                        arg_id = static_cast<size_t>(parsed);
                    }

                    // Rewrite nested '{}' in spec_part to explicit indices if automatic indexing is used
                    string resolved_spec;
                    string_view eff_spec = spec_part;
                    if (indexing == 1)
                    {
                        bool has_nested = false;
                        for (size_t k = 0u; k < spec_part.size(); ++k)
                        {
                            if (spec_part[k] == '{')
                            {
                                has_nested = true;
                                break;
                            }
                        }
                        if (has_nested)
                        {
                            for (size_t k = 0u; k < spec_part.size(); ++k)
                            {
                                if (spec_part[k] == '{' && k + 1u < spec_part.size() && spec_part[k + 1u] == '}')
                                {
                                    resolved_spec.push_back('{');
                                    char nb[24] =
                                    {
                                        0
                                    };
                                    auto r = to_chars(nb, nb + sizeof(nb), next_id++);
                                    resolved_spec.append(string_view(nb, static_cast<size_t>(r.ptr - nb)));
                                    resolved_spec.push_back('}');
                                    ++k;
                                }
                                else
                                {
                                    resolved_spec.push_back(spec_part[k]);
                                }
                            }
                            eff_spec = string_view(resolved_spec);
                        }
                    }

                    if (arg_id >= args.size())
                    {
                        throw format_error("argument index out of range");
                    }
                    format_arg_dispatch(args.get(arg_id), eff_spec, ctx);
                    i = close + 1u;
                }
                else if (data[i] == '}')
                {
                    if (i + 1u < n && data[i + 1u] == '}')
                    {
                        *sink++ = '}';
                        i += 2u;
                        continue;
                    }
                    throw format_error("unmatched '}' in format string");
                }
                else
                {
                    size_t const start = i;
                    while (i < n && data[i] != '{' && data[i] != '}')
                    {
                        ++i;
                    }
                    ctx.advance_to(detail::write_str(ctx.out(), fmt.substr(start, i - start)));
                }
            }
        }
    }

    template <typename output_it_t>
    inline auto vformat_to(output_it_t out, string_view fmt, format_args args) -> output_it_t
    {
        struct sink_wrapper
        {
            output_it_t it;
        };
        sink_wrapper sw(out);
        format_sink_it sink;
        sink.ctx = &sw;
        sink.push_fn = [](void* p, char c)
        {
            auto* w = static_cast<sink_wrapper*>(p);
            *w->it++ = c;
        };
        detail::render(sink, fmt, args);
        return sw.it;
    }

    [[nodiscard]] inline auto vformat(string_view fmt, format_args args) -> string
    {
        string out;
        format_sink_it sink;
        sink.text = &out;
        detail::render(sink, fmt, args);
        return out;
    }

    template <typename... args_t>
    [[nodiscard]] inline auto format(format_string<args_t...> fmt, args_t&&... args) -> string
    {
        auto store = make_format_args(args...);
        return vformat(fmt.get(), store);
    }

    template <typename output_it_t, typename... args_t>
    inline auto format_to(output_it_t out, format_string<args_t...> fmt, args_t&&... args) -> output_it_t
    {
        auto store = make_format_args(args...);
        return vformat_to(move(out), fmt.get(), store);
    }

    template <typename output_it_t>
    struct format_to_n_result
    {
        output_it_t out;
        iter_difference_t<output_it_t> size = 0;
    };

    template <typename output_it_t, typename... args_t>
    inline auto format_to_n(
        output_it_t out,
        iter_difference_t<output_it_t> n,
        format_string<args_t...> fmt,
        args_t&&... args
    ) -> format_to_n_result<output_it_t>
    {
        string full = format(fmt, forward<args_t>(args)...);
        iter_difference_t<output_it_t> const total = static_cast<iter_difference_t<output_it_t>>(full.size());
        iter_difference_t<output_it_t> const lim = (n < 0) ? 0 : (n < total ? n : total);
        for (iter_difference_t<output_it_t> i = 0; i < lim; ++i)
        {
            *out++ = full[static_cast<size_t>(i)];
        }
        return format_to_n_result<output_it_t>(move(out), total);
    }

    template <typename... args_t>
    [[nodiscard]] inline auto formatted_size(format_string<args_t...> fmt, args_t&&... args) -> size_t
    {
        return format(fmt, forward<args_t>(args)...).size();
    }

    // === <print> (C++23/26 P3142) ===

    namespace detail
    {
        inline auto write_all(char const* data, size_t length) noexcept -> size_t
        {
            size_t used = 0u;
            while (used < length)
            {
                auto const n = luna::pal::console_write_stdout(data + used, length - used);
                if (!n) break;
                used += n;
            }
            return used;
        }

        struct stdout_buffer
        {
            luna::conc_detail::static_mutex gate;
            bool checked;
            bool buffered;
            size_t used;
            char bytes[8192];

            auto drain() noexcept -> bool
            {
                if (!used) return true;
                size_t const sent = write_all(bytes, used);
                used -= sent;
                if (used && sent) char_traits<char>::move(bytes, bytes + sent, used);
                return !used;
            }

            auto write(char const* data, size_t length) noexcept -> size_t
            {
                lock_guard<luna::conc_detail::static_mutex> hold(gate);
                if (!checked)
                {
                    if constexpr (luna::pal::config::is_linux)
                    {
                        buffered = luna::pal::stdout_is_regular_file();
                    }
                    checked = true;
                }
                if (!buffered) return write_all(data, length);
                if (length > sizeof(bytes) - used && !drain()) return 0;
                if (length >= sizeof(bytes)) return write_all(data, length);
                if (length) char_traits<char>::copy(bytes + used, data, length);
                used += length;
                return length;
            }

            auto flush() noexcept -> bool
            {
                lock_guard<luna::conc_detail::static_mutex> hold(gate);
                return drain();
            }
        };

        extern "C" inline stdout_buffer luna_stdout_buffer{};

        // Each linked object using stdout drains the same buffer on normal
        // termination. Later drains are harmless when another unit ran first.
        struct stdout_session
        {
            ~stdout_session()
            {
                (void)flush();
            }

            auto flush() noexcept -> bool
            {
                if constexpr (luna::pal::config::is_linux)
                    return luna_stdout_buffer.flush();
                return true;
            }

            auto write(char const* data, size_t size) noexcept -> size_t
            {
                if constexpr (luna::pal::config::is_linux)
                    return luna_stdout_buffer.write(data, size);
                return write_all(data, size);
            }
        };

        inline stdout_session console_output;

        inline void print_bytes(char const* data, size_t size, bool prompt = false)
        {
            if (console_output.write(data, size) != size || (prompt && !console_output.flush()))
                throw system_error(make_error_code(errc::io_error), "cannot write stdout");
        }
    }

    inline void vprint_unicode(string_view fmt, format_args args)
    {
        string out = vformat(fmt, args);
        detail::print_bytes(out.data(), out.size());
    }

    inline void vprint_nonunicode(string_view fmt, format_args args)
    {
        vprint_unicode(fmt, args);
    }

    template <typename... args_t>
    inline void print(format_string<args_t...> fmt, args_t&&... args)
    {
        auto store = make_format_args(args...);
        vprint_unicode(fmt.get(), store);
    }

    template <typename... args_t>
    inline void println(format_string<args_t...> fmt, args_t&&... args)
    {
        string out = format(fmt, forward<args_t>(args)...);
        out.push_back('\n');
        detail::print_bytes(out.data(), out.size());
    }

    inline void println()
    {
        char const nl = '\n';
        detail::print_bytes(&nl, 1u);
    }

    // === P1729 std::scan / std::input / std::prompt ===

    class scan_error
    {
      public:

        enum code : int
        {
            good = 0,
            end_of_range = 1,
            invalid_format_string = 2,
            invalid_scanned_value = 3,
            value_out_of_range = 4,
            end_of_input = end_of_range,
            invalid_literal = 5,
            invalid_fill = 6,
            length_too_short = 7,
            value_positive_overflow = 8,
            value_negative_overflow = 9,
            value_positive_underflow = 10,
            value_negative_underflow = 11
        };

        using code_type = code;

        constexpr scan_error() noexcept = default;

        constexpr scan_error(code c, char const* m) noexcept
            : c_(c)
            , msg_(m)
        {
        }

        [[nodiscard]] constexpr auto code() const noexcept -> code_type
        {
            return c_;
        }

        // Preserve the original SDK categories for existing callers.
        [[nodiscard]] constexpr auto error_code() const noexcept -> code_type
        {
            if (c_ == invalid_literal || c_ == invalid_fill || c_ == length_too_short)
            {
                return invalid_scanned_value;
            }
            return c_ >= value_positive_overflow ? value_out_of_range : c_;
        }

        [[nodiscard]] constexpr auto msg() const noexcept -> char const*
        {
            return msg_;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return c_ != good;
        }

      private:

        code_type c_ = good;
        char const* msg_ = "";
    };

    template <typename... ts>
    class scan_result
    {
      public:

        using range_type = string_view;
        using iterator = string_view::const_iterator;
        using sentinel = iterator;

        scan_result() = default;

        scan_result(tuple<ts...> v, string_view r, shared_ptr<string> owner)
            : owner_(move(owner))
            , vals_(move(v))
            , rest_(r)
        {
        }

        [[nodiscard]] constexpr auto values() & noexcept -> tuple<ts...>&
        {
            return vals_;
        }

        [[nodiscard]] constexpr auto values() const& noexcept -> tuple<ts...> const&
        {
            return vals_;
        }

        [[nodiscard]] constexpr auto values() && noexcept -> tuple<ts...>&&
        {
            return move(vals_);
        }

        [[nodiscard]] constexpr auto range() const noexcept -> range_type
        {
            return rest_;
        }

        [[nodiscard]] constexpr auto begin() const noexcept -> iterator
        {
            return rest_.begin();
        }

        [[nodiscard]] constexpr auto end() const noexcept -> sentinel
        {
            return rest_.end();
        }

        [[nodiscard]] constexpr auto value() & noexcept -> auto&
            requires (sizeof...(ts) == 1)
        {
            return get<0>(vals_);
        }

        [[nodiscard]] constexpr auto value() const& noexcept -> auto const&
            requires (sizeof...(ts) == 1)
        {
            return get<0>(vals_);
        }

        [[nodiscard]] constexpr auto value() && noexcept -> auto&&
            requires (sizeof...(ts) == 1)
        {
            return get<0>(move(vals_));
        }

        constexpr operator tuple_element_t<0, tuple<ts...>> const&() const noexcept
            requires (sizeof...(ts) == 1)
        {
            return get<0>(vals_);
        }

      private:

        // Input and temporary strings own the buffer shared by any views in vals_ and rest_.
        shared_ptr<string> owner_;
        tuple<ts...> vals_;
        string_view rest_;
    };

    namespace scan_detail
    {
        inline void skip_ws(string_view& s) noexcept
        {
            size_t i = 0u;
            while (i < s.size() && luna::text_detail::is_ascii_space(s[i]))
            {
                ++i;
            }
            s = s.substr(i);
        }

        inline auto invalid_spec() noexcept -> scan_error
        {
            return scan_error(scan_error::invalid_format_string, "invalid scan specifier for argument type");
        }

        inline auto failure(errc code, char const* expected, bool neg, bool underflow) noexcept -> scan_error
        {
            if (code == errc::result_out_of_range)
            {
                if (underflow)
                {
                    return scan_error(neg ? scan_error::value_negative_underflow : scan_error::value_positive_underflow,
                        "magnitude too small for the target type");
                }
                return scan_error(neg ? scan_error::value_negative_overflow : scan_error::value_positive_overflow,
                    "number outside the target range");
            }
            return scan_error(scan_error::invalid_scanned_value, expected);
        }

        inline auto numeric_type(char ch) noexcept -> bool
        {
            return ch == 'd' || ch == 'i' || ch == 'u' || ch == 'o' ||
                ch == 'b' || ch == 'B' || ch == 'x' || ch == 'X';
        }

        template <integral t>
        inline auto integer(string_view& src, char kind, t& out) -> scan_error
        {
            if (kind != 0 && !numeric_type(kind))
            {
                return invalid_spec();
            }
            bool const neg = src[0] == '-';
            if (neg && (kind == 'u' || !is_signed_v<t>))
            {
                return scan_error(scan_error::invalid_scanned_value, "expected an unsigned value");
            }
            size_t pos = neg || src[0] == '+' ? 1u : 0u;
            int base = 10;
            if (kind == 'x' || kind == 'X')
            {
                base = 16;
            }
            else if (kind == 'b' || kind == 'B')
            {
                base = 2;
            }
            else if (kind == 'o')
            {
                base = 8;
            }
            if (pos + 1u < src.size() && src[pos] == '0')
            {
                char const prefix = src[pos + 1u];
                bool const detect = kind == 'i' || kind == 'u';
                if ((detect || base == 16) && (prefix == 'x' || prefix == 'X'))
                {
                    base = 16;
                    pos += 2u;
                }
                else if ((detect || base == 2) && (prefix == 'b' || prefix == 'B'))
                {
                    base = 2;
                    pos += 2u;
                }
                else if (detect)
                {
                    base = 8;
                }
            }
            auto res = detail::read_digits(src.data(), src.data() + pos,
                src.data() + src.size(), out, base, neg);
            if (!res)
            {
                return failure(res.ec, "expected an integer", neg, false);
            }
            src = src.substr(static_cast<size_t>(res.ptr - src.data()));
            return scan_error();
        }

        inline auto boolean(string_view& src, char kind, bool& out) -> scan_error
        {
            if (kind == 0 || kind == 's')
            {
                if (src.substr(0u, 4u) == "true")
                {
                    out = true;
                    src = src.substr(4u);
                    return scan_error();
                }
                if (src.substr(0u, 5u) == "false")
                {
                    out = false;
                    src = src.substr(5u);
                    return scan_error();
                }
                if (kind == 's')
                {
                    return scan_error(scan_error::invalid_scanned_value, "expected true or false");
                }
            }
            unsigned int value = 0u;
            auto err = integer(src, kind, value);
            if (err)
            {
                return err;
            }
            if (value > 1u)
            {
                return scan_error(scan_error::invalid_scanned_value, "expected 0 or 1");
            }
            out = value == 1u;
            return scan_error();
        }

        template <floating_point t>
        inline auto floating(string_view& src, char kind, t& out) -> scan_error
        {
            chars_format mode = chars_format::general;
            if (kind == 'e' || kind == 'E')
            {
                mode = chars_format::scientific;
            }
            else if (kind == 'f' || kind == 'F')
            {
                mode = chars_format::fixed;
            }
            else if (kind == 'a' || kind == 'A')
            {
                mode = chars_format::hex;
            }
            else if (kind != 0 && kind != 'g' && kind != 'G')
            {
                return invalid_spec();
            }
            bool const neg = src[0] == '-';
            size_t pos = neg || src[0] == '+' ? 1u : 0u;
            if (mode == chars_format::hex && pos + 1u < src.size() && src[pos] == '0' &&
                (src[pos + 1u] == 'x' || src[pos + 1u] == 'X'))
            {
                pos += 2u;
            }
            if (pos >= src.size() || src[pos] == '-' || src[pos] == '+')
            {
                return scan_error(scan_error::invalid_scanned_value, "missing floating-point value");
            }
            bool underflow = false;
            auto res = detail::from_chars_float_impl(src.data() + pos, src.data() + src.size(),
                out, mode, &underflow);
            if (!res)
            {
                return failure(res.ec, "expected a floating-point number", neg, underflow);
            }
            if (neg)
            {
                out = -out;
            }
            src = src.substr(static_cast<size_t>(res.ptr - src.data()));
            return scan_error();
        }

        inline auto consume_literal(string_view& src, string_view& fmt) -> scan_error
        {
            while (!fmt.empty())
            {
                char const ch = fmt[0];
                if (luna::text_detail::is_ascii_space(ch))
                {
                    skip_ws(fmt);
                    skip_ws(src);
                    continue;
                }
                if (ch == '{' || ch == '}')
                {
                    if (fmt.size() < 2u || fmt[1] != ch)
                    {
                        if (ch == '{')
                        {
                            break;
                        }
                        return scan_error(scan_error::invalid_format_string, "unmatched '}'");
                    }
                    fmt = fmt.substr(1u);
                }
                if (src.empty())
                {
                    return scan_error(scan_error::end_of_range, "missing literal");
                }
                if (src[0] != ch)
                {
                    return scan_error(scan_error::invalid_literal, "literal mismatch");
                }
                fmt = fmt.substr(1u);
                src = src.substr(1u);
            }
            return scan_error();
        }

        inline auto read_number(string_view& text, size_t& value) noexcept -> bool
        {
            if (text.empty() || text[0] < '0' || text[0] > '9')
            {
                return false;
            }
            value = 0u;
            while (!text.empty() && text[0] >= '0' && text[0] <= '9')
            {
                size_t digit = static_cast<size_t>(text[0] - '0');
                if (value > (numeric_limits<size_t>::max() - digit) / 10u)
                {
                    return false;
                }
                value = value * 10u + digit;
                text = text.substr(1u);
            }
            return true;
        }

        struct field_spec
        {
            char kind = 0;
            char fill = ' ';
            char align = 0;
            size_t minimum = 0u;
            size_t maximum = string_view::npos;
        };

        inline auto alignment(char ch) noexcept -> bool
        {
            return ch == '<' || ch == '>' || ch == '^';
        }

        inline auto read_spec(string_view spec, field_spec& field) noexcept -> bool
        {
            if (spec.size() >= 2u && alignment(spec[1]))
            {
                if (spec[0] == '{' || spec[0] == '}')
                {
                    return false;
                }
                field.fill = spec[0];
                field.align = spec[1];
                spec = spec.substr(2u);
            }
            else if (!spec.empty() && alignment(spec[0]))
            {
                field.align = spec[0];
                spec = spec.substr(1u);
            }
            if (!spec.empty() && spec[0] >= '0' && spec[0] <= '9')
            {
                if (spec[0] == '0' || !read_number(spec, field.minimum))
                {
                    return false;
                }
            }
            if (!spec.empty() && spec[0] == '.')
            {
                spec = spec.substr(1u);
                if (!read_number(spec, field.maximum) || field.maximum < field.minimum)
                {
                    return false;
                }
            }
            if (spec.size() > 1u)
            {
                return false;
            }
            field.kind = spec.empty() ? 0 : spec[0];
            return true;
        }

        inline void skip_fill(string_view& src, char fill) noexcept
        {
            while (!src.empty() && src[0] == fill)
            {
                src = src.substr(1u);
            }
        }

        inline auto word(string_view& src, char kind, char next, string_view& out) -> scan_error
        {
            size_t n = 0u;
            if (kind == 'c')
            {
                n = src.size();
            }
            else if (kind == 0 || kind == 's')
            {
                while (n < src.size() && !luna::text_detail::is_ascii_space(src[n]) &&
                    (next == 0 || src[n] != next))
                {
                    ++n;
                }
            }
            else
            {
                return invalid_spec();
            }
            if (!n)
            {
                return scan_error(scan_error::invalid_scanned_value, "expected a string");
            }
            out = src.substr(0u, n);
            src = src.substr(n);
            return scan_error();
        }

        template <typename t>
        inline auto read_value(string_view& src, char kind, char next, t& out) -> scan_error
        {
            if constexpr (is_same_v<t, string_view>)
            {
                return word(src, kind, next, out);
            }
            else if constexpr (is_same_v<t, string>)
            {
                string_view token;
                auto err = word(src, kind, next, token);
                if (!err)
                {
                    out = string(token);
                }
                return err;
            }
            else if constexpr (is_same_v<t, bool>)
            {
                return boolean(src, kind, out);
            }
            else if constexpr (is_floating_point_v<t>)
            {
                return floating(src, kind, out);
            }
            else if constexpr (is_integral_v<t>)
            {
                if (kind == 'c' || (kind == 0 && is_same_v<t, char>))
                {
                    out = static_cast<t>(src[0]);
                    src = src.substr(1u);
                    return scan_error();
                }
                if constexpr (is_same_v<t, char>)
                {
                    unsigned char ch = 0;
                    auto err = integer(src, kind, ch);
                    out = static_cast<char>(ch);
                    return err;
                }
                else
                {
                    return integer(src, kind, out);
                }
            }
            else
            {
                static_assert(false, "no scanner for this type");
            }
        }

        template <typename t>
        inline auto parse_one(string_view& src, string_view spec, char next, t& out) -> scan_error
        {
            field_spec field;
            if (!read_spec(spec, field))
            {
                return invalid_spec();
            }
            if constexpr (is_same_v<t, string> || is_same_v<t, string_view>)
            {
                if (field.kind == 'c' && field.maximum == string_view::npos)
                {
                    return invalid_spec();
                }
            }
            if (field.kind != 'c' && !(field.kind == 0 && is_same_v<t, char>))
            {
                skip_ws(src);
            }
            string_view part = src.substr(0u, field.maximum);
            size_t const total = part.size();
            if (field.align == '>' || field.align == '^')
            {
                skip_fill(part, field.fill);
            }
            if (part.empty())
            {
                return scan_error(scan_error::end_of_range, "unexpected end of input");
            }
            auto err = read_value(part, field.kind, next, out);
            if (err)
            {
                return err;
            }
            if (field.align == '<' || field.align == '^')
            {
                skip_fill(part, field.fill);
            }
            size_t const consumed = total - part.size();
            if (consumed < field.minimum)
            {
                return scan_error(scan_error::length_too_short, "field shorter than minimum width");
            }
            src = src.substr(consumed);
            return scan_error();
        }

        template <size_t i, typename tuple_t>
        inline void scan_step(
            size_t index,
            string_view& src,
            string_view spec,
            char next,
            tuple_t& tup,
            scan_error& error
        )
        {
            if (index == i)
            {
                error = parse_one(src, spec, next, get<i>(tup));
            }
        }

        // A sequence of bare fields separated by whitespace is already in
        // tuple order. Validate the whole pattern before consuming any input.
        inline auto bare_fields(string_view fmt, size_t count, bool& trailing) noexcept -> bool
        {
            char const* p = fmt.data();
            if (fmt.size() < count * 3u - 1u) return false;
            char const* const end = p + fmt.size();
            for (size_t i = 0; i < count; ++i)
            {
                if (i)
                {
                    if (p == end || !luna::text_detail::is_ascii_space(*p)) return false;
                    do { ++p; } while (p != end && luna::text_detail::is_ascii_space(*p));
                }
                if (end - p < 2 || p[0] != '{' || p[1] != '}') return false;
                p += 2;
            }
            trailing = p != end;
            while (p != end && luna::text_detail::is_ascii_space(*p)) ++p;
            return p == end;
        }

        inline void spaces(char const*& p, char const* end) noexcept
        {
            while (p != end && (*p == ' ' || (*p >= '\t' && *p <= '\r'))) ++p;
        }

        template <typename t>
        inline void bare_value(char const*& p, char const* end, t& out, bool first, scan_error& err)
        {
            if (err) return;
            if (!first || !is_same_v<t, char>) spaces(p, end);
            if (p == end)
            {
                err = scan_error(scan_error::end_of_range, "unexpected end of input");
                return;
            }
            if constexpr (is_integral_v<t> && !is_same_v<t, bool> && !is_same_v<t, char>)
            {
                bool const neg = *p == '-';
                if (neg && !is_signed_v<t>)
                {
                    err = scan_error(scan_error::invalid_scanned_value, "expected an unsigned value");
                    return;
                }
                auto const start = p + (neg || *p == '+' ? 1 : 0);
                auto const res = detail::read_decimal(p, start, end, out, neg);
                if (!res) err = failure(res.ec, "expected an integer", neg, false);
                p = res.ptr;
            }
            else
            {
                string_view rest(p, end - p);
                err = read_value(rest, 0, 0, out);
                p = rest.data();
            }
        }

        template <size_t i, typename tuple_t>
        inline void bare_step(char const*& p, char const* end, tuple_t& tup, scan_error& err)
        {
            bare_value(p, end, get<i>(tup), i == 0u, err);
        }

        template <typename tuple_t, size_t... is>
        inline auto scan_all(
            string_view& src,
            string_view& fmt,
            tuple_t& tup,
            index_sequence<is...>,
            bool defaults
        ) -> scan_error
        {
            bool trailing = false;
            if (defaults || bare_fields(fmt, sizeof...(is), trailing))
            {
                scan_error err;
                char const* p = src.data();
                char const* const end = src.empty() ? p : p + src.size();
                (bare_step<is>(p, end, tup, err), ...);
                if (trailing) spaces(p, end);
                if (!err) src = string_view(p, end - p);
                return err;
            }
            bool seen[sizeof...(is)]{};
            bool manual = false;
            for (size_t field = 0u; field < sizeof...(is); ++field)
            {
                auto err = consume_literal(src, fmt);
                if (err)
                {
                    return err;
                }
                if (fmt.empty())
                {
                    return scan_error(scan_error::invalid_format_string, "too few fields");
                }
                fmt = fmt.substr(1u);
                size_t close = 0u;
                while (close < fmt.size() && fmt[close] != '}')
                {
                    ++close;
                }
                if (close == fmt.size())
                {
                    return scan_error(scan_error::invalid_format_string, "unclosed '{'");
                }
                auto inside = fmt.substr(0u, close);
                fmt = fmt.substr(close + 1u);
                bool const indexed = !inside.empty() && inside[0] != ':';
                if (field != 0u && manual != indexed)
                {
                    return scan_error(scan_error::invalid_format_string, "mixed field indexing");
                }
                manual = indexed;
                size_t index = field;
                if (indexed)
                {
                    if ((inside.size() > 1u && inside[0] == '0' && inside[1] != ':') ||
                        !read_number(inside, index) || index >= sizeof...(is) || seen[index])
                    {
                        return scan_error(scan_error::invalid_format_string, "invalid or repeated field index");
                    }
                }
                seen[index] = true;
                if (!inside.empty())
                {
                    if (inside[0] != ':')
                    {
                        return scan_error(scan_error::invalid_format_string, "expected ':' after field index");
                    }
                    inside = inside.substr(1u);
                }
                char next = 0;
                if (!fmt.empty() && (fmt[0] != '{' || (fmt.size() > 1u && fmt[1] == '{')))
                {
                    next = fmt[0];
                }
                (scan_step<is>(index, src, inside, next, tup, err), ...);
                if (err)
                {
                    return err;
                }
            }
            auto err = consume_literal(src, fmt);
            if (!err && !fmt.empty())
            {
                return scan_error(scan_error::invalid_format_string, "too many fields");
            }
            return err;
        }

        // All console readers share the unread suffix. Reserve one byte in
        // front so ungetc also works immediately after refilling the buffer.
        struct stdin_buffer
        {
            luna::conc_detail::static_mutex gate;
            char bytes[8193];
            size_t first;
            size_t last;

            auto ready() noexcept -> bool
            {
                if (first == last)
                {
                    first = 1u;
                    last = 1u + luna::pal::console_read_stdin(bytes + 1u, sizeof(bytes) - 1u);
                }
                return first != last;
            }

            auto push(int ch) noexcept -> int
            {
                lock_guard<luna::conc_detail::static_mutex> hold(gate);
                if (last == 0u) first = last = 1u;
                if (first == 0u) return -1;
                bytes[--first] = static_cast<char>(ch);
                return static_cast<unsigned char>(ch);
            }

            auto read(void* dest, size_t count) noexcept -> size_t
            {
                lock_guard<luna::conc_detail::static_mutex> hold(gate);
                auto* out = static_cast<char*>(dest);
                size_t used = 0u;
                while (used < count)
                {
                    if (first == last && count - used >= sizeof(bytes) - 1u)
                    {
                        auto const got = luna::pal::console_read_stdin(out + used, count - used);
                        if (!got) break;
                        used += got;
                        continue;
                    }
                    if (!ready()) break;
                    size_t take = last - first;
                    if (take > count - used) take = count - used;
                    char_traits<char>::copy(out + used, bytes + first, take);
                    first += take;
                    used += take;
                }
                return used;
            }

            auto line() -> string
            {
                lock_guard<luna::conc_detail::static_mutex> hold(gate);
                string out;
                while (ready())
                {
                    char const* const begin = bytes + first;
                    char const* const end = bytes + last;
                    char const* p = static_cast<char const*>(__builtin_memchr(begin, '\n', last - first));
                    if (!p) p = end;
                    if (p != begin) out.append(begin, p - begin);
                    first += p - begin;
                    if (p != end)
                    {
                        ++first;
                        if (!out.empty() && out.back() == '\r') out.pop_back();
                        break;
                    }
                }
                return out;
            }
        };

        extern "C" inline stdin_buffer luna_stdin_buffer{};

        [[nodiscard]] inline auto read_stdin_line() -> string
        {
            return luna_stdin_buffer.line();
        }

        template <typename... ts>
        [[nodiscard]] inline auto parse(
            string_view src,
            string_view fmt,
            shared_ptr<string> owner,
            string* temporary,
            bool defaults
        ) -> expected<scan_result<ts...>, scan_error>
        {
            tuple<ts...> vals;
            scan_error const err = scan_all(src, fmt, vals, make_index_sequence<sizeof...(ts)>(), defaults);
            if (err)
            {
                return unexpected<scan_error>(err);
            }
            // Only a view needs the source to outlive this call. Rebase the suffix
            // after moving a short string, whose characters live inside the object.
            if (temporary)
            {
                size_t const remaining = src.size();
                src = string_view();
                if (remaining != 0u)
                {
                    owner = make_shared<string>(move(*temporary));
                    src = string_view(owner->data() + owner->size() - remaining, remaining);
                }
            }
            return scan_result<ts...>(move(vals), src, move(owner));
        }

        template <typename... ts>
        [[nodiscard]] inline auto parse_owned(
            string& source,
            string_view fmt,
            bool defaults
        ) -> expected<scan_result<ts...>, scan_error>
        {
            if constexpr ((is_same_v<ts, string_view> || ...))
            {
                auto owner = make_shared<string>(move(source));
                string_view text(*owner);
                return parse<ts...>(text, fmt, move(owner), static_cast<string*>(nullptr), defaults);
            }
            else
            {
                return parse<ts...>(string_view(source), fmt, shared_ptr<string>(), &source, defaults);
            }
        }
    }

    template <typename... ts>
        requires (sizeof...(ts) > 0)
    [[nodiscard]] inline auto scan(
        string_view source,
        string_view fmt
    ) -> expected<scan_result<ts...>, scan_error>
    {
        return scan_detail::parse<ts...>(source, fmt, shared_ptr<string>(), static_cast<string*>(nullptr), false);
    }

    template <typename... ts>
        requires (sizeof...(ts) > 0)
    [[nodiscard]] inline auto scan(
        char const* source,
        string_view fmt
    ) -> expected<scan_result<ts...>, scan_error>
    {
        return scan<ts...>(string_view(source), fmt);
    }

    template <typename... ts>
        requires (sizeof...(ts) > 0)
    [[nodiscard]] inline auto scan(
        string&& source,
        string_view fmt
    ) -> expected<scan_result<ts...>, scan_error>
    {
        return scan_detail::parse_owned<ts...>(source, fmt, false);
    }

    template <typename... ts>
        requires (sizeof...(ts) > 0)
    [[nodiscard]] inline auto prompt(
        string_view prompt_str,
        string_view fmt = ""
    ) -> expected<scan_result<ts...>, scan_error>
    {
        if (!prompt_str.empty())
        {
            detail::print_bytes(prompt_str.data(), prompt_str.size(), true);
        }
        auto line = scan_detail::read_stdin_line();
        return scan_detail::parse_owned<ts...>(line, fmt, fmt.empty());
    }

    template <typename... ts>
        requires (sizeof...(ts) > 0)
    [[nodiscard]] inline auto input(
        string_view fmt_or_prompt = ""
    ) -> expected<scan_result<ts...>, scan_error>
    {
        for (size_t i = 0u; i < fmt_or_prompt.size(); ++i)
        {
            if (fmt_or_prompt[i] == '{')
            {
                return prompt<ts...>("", fmt_or_prompt);
            }
        }
        return prompt<ts...>(fmt_or_prompt);
    }

    [[nodiscard]] inline auto input() -> string
    {
        return scan_detail::read_stdin_line();
    }

    [[nodiscard]] inline auto input(string_view prompt_str) -> string
    {
        if (!prompt_str.empty())
        {
            detail::print_bytes(prompt_str.data(), prompt_str.size(), true);
        }
        return scan_detail::read_stdin_line();
    }

    // === <text_encoding> (C++26) ===

    class text_encoding
    {
      public:

        static constexpr size_t max_name_length = 63u;

        enum class id : int
        {
            unknown = 2,
            other = 1,
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            ASCII = 3,
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            ISOLatin1 = 4,
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            UTF8 = 106,
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            UTF16BE = 1013,
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            UTF16LE = 1014,
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            UTF16 = 1015,
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            UTF32BE = 1018,
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            UTF32LE = 1019,
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            UTF32 = 1017
        };

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr id ASCII = id::ASCII;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr id UTF8 = id::UTF8;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr id UTF16 = id::UTF16;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr id UTF32 = id::UTF32;

        constexpr text_encoding() noexcept = default;

        constexpr explicit text_encoding(id mib) noexcept
            : mib_(mib)
        {
            char const* src = name_for_id(mib);
            size_t i = 0u;
            while (src[i] != '\0' && i < max_name_length)
            {
                name_[i] = src[i];
                ++i;
            }
            name_[i] = '\0';
        }

        constexpr text_encoding(string_view enc_name) noexcept
        {
            size_t const len = enc_name.size() < max_name_length ? enc_name.size() : max_name_length;
            for (size_t i = 0u; i < len; ++i)
            {
                name_[i] = enc_name[i];
            }
            name_[len] = '\0';
            mib_ = lookup_id(enc_name);
        }

        [[nodiscard]] constexpr auto mib() const noexcept -> id
        {
            return mib_;
        }

        [[nodiscard]] constexpr auto name() const noexcept -> char const*
        {
            return name_;
        }

        [[nodiscard]] static consteval auto literal() noexcept -> text_encoding
        {
            return text_encoding(id::UTF8);
        }

        [[nodiscard]] static auto environment() noexcept -> text_encoding
        {
            return text_encoding(id::UTF8);
        }

        template <id enc_id>
        [[nodiscard]] static consteval auto environment_is() noexcept -> bool
        {
            return enc_id == id::UTF8;
        }

        [[nodiscard]] friend constexpr auto operator==(
            text_encoding const& a,
            text_encoding const& b
        ) noexcept -> bool
        {
            if (a.mib_ != id::other && b.mib_ != id::other)
            {
                return a.mib_ == b.mib_;
            }
            return string_view(a.name_) == string_view(b.name_);
        }

        [[nodiscard]] friend constexpr auto operator==(
            text_encoding const& a,
            id b
        ) noexcept -> bool
        {
            return a.mib_ == b;
        }

      private:

        [[nodiscard]] static constexpr auto name_for_id(id m) noexcept -> char const*
        {
            switch (m)
            {
                case id::ASCII:
                    return "US-ASCII";
                case id::ISOLatin1:
                    return "ISO-8859-1";
                case id::UTF8:
                    return "UTF-8";
                case id::UTF16:
                    return "UTF-16";
                case id::UTF16BE:
                    return "UTF-16BE";
                case id::UTF16LE:
                    return "UTF-16LE";
                case id::UTF32:
                    return "UTF-32";
                case id::UTF32BE:
                    return "UTF-32BE";
                case id::UTF32LE:
                    return "UTF-32LE";
                case id::unknown:
                    return "unknown";
                default:
                    return "";
            }
        }

        [[nodiscard]] static constexpr auto lookup_id(string_view s) noexcept -> id
        {
            if (s.empty())
            {
                return id::unknown;
            }
            if (luna::text_detail::ci_match(s.data(), s.data() + s.size(), "utf-8")
                || luna::text_detail::ci_match(s.data(), s.data() + s.size(), "utf8"))
            {
                return id::UTF8;
            }
            if (luna::text_detail::ci_match(s.data(), s.data() + s.size(), "us-ascii")
                || luna::text_detail::ci_match(s.data(), s.data() + s.size(), "ascii"))
            {
                return id::ASCII;
            }
            if (luna::text_detail::ci_match(s.data(), s.data() + s.size(), "utf-16"))
            {
                return id::UTF16;
            }
            if (luna::text_detail::ci_match(s.data(), s.data() + s.size(), "utf-32"))
            {
                return id::UTF32;
            }
            return id::other;
        }

        id mib_ = id::unknown;
        char name_[max_name_length + 1u] =
        {
            0
        };
    };

    // === <clocale> & <locale> ===

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int LC_ALL = 0;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int LC_COLLATE = 1;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int LC_CTYPE = 2;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int LC_MONETARY = 3;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int LC_NUMERIC = 4;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard identifier"
    inline constexpr int LC_TIME = 5;

    struct lconv
    {
        char* decimal_point = nullptr;
        char* thousands_sep = nullptr;
        char* grouping = nullptr;
        char* int_curr_symbol = nullptr;
        char* currency_symbol = nullptr;
        char* mon_decimal_point = nullptr;
        char* mon_thousands_sep = nullptr;
        char* mon_grouping = nullptr;
        char* positive_sign = nullptr;
        char* negative_sign = nullptr;
        char int_frac_digits = 127;
        char frac_digits = 127;
        char p_cs_precedes = 127;
        char p_sep_by_space = 127;
        char n_cs_precedes = 127;
        char n_sep_by_space = 127;
        char p_sign_posn = 127;
        char n_sign_posn = 127;
    };

    [[nodiscard]] inline auto localeconv() noexcept -> lconv*
    {
        static char dot_buf[2] =
        {
            '.', '\0'
        };
        static char empty_buf[1] =
        {
            '\0'
        };
        static lconv c_lconv = lconv(
            dot_buf,
            empty_buf,
            empty_buf,
            empty_buf,
            empty_buf,
            empty_buf,
            empty_buf,
            empty_buf,
            empty_buf,
            empty_buf
        );
        return &c_lconv;
    }

    inline auto setlocale(int, char const* loc) noexcept -> char*
    {
        static char c_name[2] =
        {
            'C', '\0'
        };
        if (!loc || loc[0] == '\0' || string_view(loc) == "C" || string_view(loc) == "POSIX")
        {
            return c_name;
        }
        return nullptr;
    }

    class locale
    {
      public:

        using category = int;
        static constexpr category none = 0;
        static constexpr category collate = 1;
        static constexpr category ctype = 2;
        static constexpr category monetary = 4;
        static constexpr category numeric = 8;
        static constexpr category time = 16;
        static constexpr category messages = 32;
        static constexpr category all = collate | ctype | monetary | numeric | time | messages;

        class id
        {
          public:

            id() noexcept = default;
            id(id const&) = delete;
            auto operator=(id const&) -> id& = delete;
        };

        class facet
        {
          public:

            virtual ~facet() = default;
            facet(facet const&) = delete;
            auto operator=(facet const&) -> facet& = delete;

          protected:

            explicit facet(size_t = 0u) noexcept
            {
            }
        };

        locale() noexcept = default;

        explicit locale(char const* std_name)
            : name_(std_name ? std_name : "C")
        {
        }

        explicit locale(string const& std_name)
            : name_(std_name)
        {
        }

        [[nodiscard]] auto name() const -> string
        {
            return name_;
        }

        [[nodiscard]] static auto classic() noexcept -> locale const&
        {
            static locale const c("C");
            return c;
        }

        [[nodiscard]] static auto global(locale const& loc) -> locale
        {
            static locale g("C");
            locale prev = g;
            g = loc;
            return prev;
        }

        [[nodiscard]] friend auto operator==(locale const& a, locale const& b) noexcept -> bool
        {
            return a.name_ == b.name_;
        }

      private:

        string name_ = string("C");
    };

    struct ctype_base
    {
        using mask = unsigned int;
        static constexpr mask space = 1u << 0u;
        static constexpr mask print = 1u << 1u;
        static constexpr mask cntrl = 1u << 2u;
        static constexpr mask upper = 1u << 3u;
        static constexpr mask lower = 1u << 4u;
        static constexpr mask alpha = 1u << 5u;
        static constexpr mask digit = 1u << 6u;
        static constexpr mask punct = 1u << 7u;
        static constexpr mask xdigit = 1u << 8u;
        static constexpr mask blank = 1u << 9u;
        static constexpr mask alnum = alpha | digit;
        static constexpr mask graph = alnum | punct;
    };

    template <typename char_t>
    class ctype : public locale::facet, public ctype_base
    {
      public:

        using char_type = char_t;
        using mask = ctype_base::mask;
        inline static locale::id id;

        explicit ctype(size_t refs = 0u)
            : locale::facet(refs)
        {
        }

        [[nodiscard]] auto is(mask m, char_t c) const -> bool
        {
            unsigned int const u = static_cast<unsigned int>(static_cast<unsigned char>(c));
            mask cm = 0u;
            if (u == ' ' || u == '\t' || u == '\n' || u == '\r' || u == '\v' || u == '\f')
            {
                cm |= space;
            }
            if (u == ' ' || u == '\t')
            {
                cm |= blank;
            }
            if (u >= '0' && u <= '9')
            {
                cm |= digit | xdigit;
            }
            if (u >= 'a' && u <= 'z')
            {
                cm |= lower | alpha;
            }
            if (u >= 'A' && u <= 'Z')
            {
                cm |= upper | alpha;
            }
            if ((u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F'))
            {
                cm |= xdigit;
            }
            if (u >= 0x20u && u <= 0x7Eu)
            {
                cm |= print;
            }
            if (u < 0x20u || u == 0x7Fu)
            {
                cm |= cntrl;
            }
            if (u >= 0x21u && u <= 0x7Eu && (cm & alnum) == 0u)
            {
                cm |= punct;
            }
            return (cm & m) != 0u;
        }

        [[nodiscard]] auto toupper(char_t c) const -> char_t
        {
            return (c >= char_t('a') && c <= char_t('z')) ? static_cast<char_t>(c - 'a' + 'A') : c;
        }

        [[nodiscard]] auto tolower(char_t c) const -> char_t
        {
            return (c >= char_t('A') && c <= char_t('Z')) ? static_cast<char_t>(c - 'A' + 'a') : c;
        }
    };

    // These are the two facets installed by the built-in locale.
    namespace detail
    {
        template <typename facet_t>
        inline constexpr bool installed_facet_v =
            is_same_v<facet_t, ctype<char>> || is_same_v<facet_t, ctype<wchar_t>>;
    }

    template <typename facet_t>
    [[nodiscard]] inline auto has_facet(locale const&) noexcept -> bool
    {
        return detail::installed_facet_v<facet_t>;
    }

    template <typename facet_t>
    [[nodiscard]] inline auto use_facet(locale const&) -> facet_t const&
    {
        if constexpr (detail::installed_facet_v<facet_t>)
        {
            static facet_t const instance;
            return instance;
        }
        else
        {
            throw bad_cast();
        }
    }

    template <typename char_t>
    [[nodiscard]] inline auto isspace(char_t c, locale const& loc) -> bool
    {
        return use_facet<ctype<char_t>>(loc).is(ctype_base::space, c);
    }

    template <typename char_t>
    [[nodiscard]] inline auto isdigit(char_t c, locale const& loc) -> bool
    {
        return use_facet<ctype<char_t>>(loc).is(ctype_base::digit, c);
    }

    template <typename char_t>
    [[nodiscard]] inline auto isalpha(char_t c, locale const& loc) -> bool
    {
        return use_facet<ctype<char_t>>(loc).is(ctype_base::alpha, c);
    }

    template <typename char_t>
    [[nodiscard]] inline auto isalnum(char_t c, locale const& loc) -> bool
    {
        return use_facet<ctype<char_t>>(loc).is(ctype_base::alnum, c);
    }

    template <typename char_t>
    [[nodiscard]] inline auto tolower(char_t c, locale const& loc) -> char_t
    {
        return use_facet<ctype<char_t>>(loc).tolower(c);
    }

    template <typename char_t>
    [[nodiscard]] inline auto toupper(char_t c, locale const& loc) -> char_t
    {
        return use_facet<ctype<char_t>>(loc).toupper(c);
    }

    // === <regex> (ECMAScript NFA/Backtracking Engine) ===

    namespace regex_constants
    {
        enum syntax_option_type : unsigned int
        {
            // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
            ECMAScript = 1u << 0u,
            icase = 1u << 1u,
            nosubs = 1u << 2u,
            optimize = 1u << 3u,
            collate = 1u << 4u,
            multiline = 1u << 5u
        };

        enum match_flag_type : unsigned int
        {
            match_default = 0u,
            match_not_bol = 1u << 0u,
            match_not_eol = 1u << 1u,
            match_not_bow = 1u << 2u,
            match_not_eow = 1u << 3u,
            match_any = 1u << 4u,
            match_not_null = 1u << 5u,
            match_continuous = 1u << 6u,
            format_default = 0u,
            format_sed = 1u << 8u,
            format_no_copy = 1u << 9u,
            format_first_only = 1u << 10u
        };

        enum error_type : int
        {
            error_collate = 1,
            error_ctype = 2,
            error_escape = 3,
            error_backref = 4,
            error_brack = 5,
            error_paren = 6,
            error_brace = 7,
            error_badbrace = 8,
            error_range = 9,
            error_space = 10,
            error_badrepeat = 11,
            error_complexity = 12,
            error_stack = 13
        };
    }

    class regex_error : public runtime_error
    {
      public:

        explicit regex_error(regex_constants::error_type ecode)
            : runtime_error("regex_error")
            , code_(ecode)
        {
        }

        [[nodiscard]] auto code() const noexcept -> regex_constants::error_type
        {
            return code_;
        }

      private:

        regex_constants::error_type code_ = regex_constants::error_paren;
    };

    template <typename bidir_it_t>
    class sub_match
    {
      public:

        using iterator = bidir_it_t;
        using value_type = iter_value_t<bidir_it_t>;
        using difference_type = iter_difference_t<bidir_it_t>;
        using string_type = basic_string<value_type>;

        bidir_it_t first = bidir_it_t();
        bidir_it_t second = bidir_it_t();
        bool matched = false;

        [[nodiscard]] auto length() const -> difference_type
        {
            return matched ? distance(first, second) : 0;
        }

        [[nodiscard]] auto str() const -> string_type
        {
            return matched ? string_type(first, second) : string_type();
        }

        [[nodiscard]] operator string_type() const
        {
            return str();
        }
    };

    using csub_match = sub_match<char const*>;
    using ssub_match = sub_match<string::const_iterator>;

    template <typename bidir_it_t>
    class match_results
    {
      public:

        using value_type = sub_match<bidir_it_t>;
        using size_type = size_t;
        using string_type = typename value_type::string_type;

        [[nodiscard]] auto ready() const noexcept -> bool
        {
            return ready_;
        }

        [[nodiscard]] auto empty() const noexcept -> bool
        {
            return subs_.empty();
        }

        [[nodiscard]] auto size() const noexcept -> size_type
        {
            return subs_.size();
        }

        [[nodiscard]] auto operator[](size_type n) const -> value_type const&
        {
            if (n < subs_.size())
            {
                return subs_[n];
            }
            return unmatched_;
        }

        [[nodiscard]] auto str(size_type n = 0u) const -> string_type
        {
            return (*this)[n].str();
        }

        [[nodiscard]] auto position(size_type n = 0u) const -> ptrdiff_t
        {
            if (n < subs_.size() && subs_[n].matched)
            {
                return distance(orig_begin_, subs_[n].first);
            }
            return -1;
        }

        [[nodiscard]] auto length(size_type n = 0u) const -> ptrdiff_t
        {
            return (*this)[n].length();
        }

        [[nodiscard]] auto prefix() const -> value_type const&
        {
            return prefix_;
        }

        [[nodiscard]] auto suffix() const -> value_type const&
        {
            return suffix_;
        }

        void reset(bidir_it_t b, bidir_it_t e, size_t n_groups)
        {
            ready_ = true;
            orig_begin_ = b;
            orig_end_ = e;
            subs_.clear();
            for (size_t i = 0u; i < n_groups; ++i)
            {
                value_type sm;
                sm.first = e;
                sm.second = e;
                sm.matched = false;
                subs_.push_back(sm);
            }
            prefix_.first = b;
            prefix_.second = b;
            prefix_.matched = false;
            suffix_.first = e;
            suffix_.second = e;
            suffix_.matched = false;
        }

        void finalize(bidir_it_t b, bidir_it_t e, bool ok)
        {
            if (!ok)
            {
                subs_.clear();
                return;
            }
            if (!subs_.empty() && subs_[0].matched)
            {
                prefix_.first = b;
                prefix_.second = subs_[0].first;
                prefix_.matched = (prefix_.first != prefix_.second);
                suffix_.first = subs_[0].second;
                suffix_.second = e;
                suffix_.matched = (suffix_.first != suffix_.second);
            }
        }

        vector<value_type> subs_;

      private:

        bool ready_ = false;
        bidir_it_t orig_begin_ = bidir_it_t();
        bidir_it_t orig_end_ = bidir_it_t();
        value_type prefix_;
        value_type suffix_;
        value_type unmatched_;
    };

    using cmatch = match_results<char const*>;
    using smatch = match_results<string::const_iterator>;

    namespace regex_detail
    {
        enum class op_kind : unsigned char
        {
            lit = 0,
            any = 1,
            bol = 2,
            eol = 3,
            cclass = 4,
            digit = 5,
            not_digit = 6,
            word = 7,
            not_word = 8,
            space = 9,
            not_space = 10,
            seq = 11,
            alt = 12,
            repeat = 13,
            group = 14
        };

        struct cclass_range
        {
            unsigned char lo = 0u;
            unsigned char hi = 0u;
        };

        struct ast_node
        {
            op_kind kind = op_kind::lit;
            char ch = 0;
            bool negated = false;
            size_t min_rep = 1u;
            size_t max_rep = 1u;
            size_t group_idx = 0u;
            vector<ast_node> children;
            vector<cclass_range> ranges;
        };

        struct parser
        {
            string_view pat;
            size_t pos = 0u;
            size_t next_group = 1u;

            [[nodiscard]] auto at_end() const noexcept -> bool
            {
                return pos >= pat.size();
            }

            [[nodiscard]] auto peek() const noexcept -> char
            {
                return at_end() ? '\0' : pat[pos];
            }

            auto parse_alt() -> ast_node
            {
                ast_node first = parse_seq();
                if (peek() != '|')
                {
                    return first;
                }
                ast_node alt_node;
                alt_node.kind = op_kind::alt;
                alt_node.children.push_back(move(first));
                while (peek() == '|')
                {
                    ++pos;
                    alt_node.children.push_back(parse_seq());
                }
                return alt_node;
            }

            auto parse_seq() -> ast_node
            {
                ast_node seq_node;
                seq_node.kind = op_kind::seq;
                while (!at_end() && peek() != '|' && peek() != ')')
                {
                    seq_node.children.push_back(parse_quantified());
                }
                return seq_node;
            }

            auto parse_quantified() -> ast_node
            {
                ast_node atom = parse_atom();
                while (!at_end())
                {
                    char const c = peek();
                    if (c == '*' || c == '+' || c == '?')
                    {
                        ++pos;
                        if (peek() == '?')
                        {
                            ++pos;
                        }
                        ast_node rep;
                        rep.kind = op_kind::repeat;
                        rep.min_rep = (c == '+') ? 1u : 0u;
                        rep.max_rep = (c == '?') ? 1u : static_cast<size_t>(-1);
                        rep.children.push_back(move(atom));
                        atom = move(rep);
                    }
                    else if (c == '{')
                    {
                        ++pos;
                        size_t min_r = 0u;
                        bool has_min = false;
                        while (!at_end() && pat[pos] >= '0' && pat[pos] <= '9')
                        {
                            has_min = true;
                            min_r = min_r * 10u + static_cast<size_t>(pat[pos] - '0');
                            ++pos;
                        }
                        if (!has_min)
                        {
                            throw regex_error(regex_constants::error_badbrace);
                        }
                        size_t max_r = min_r;
                        if (peek() == ',')
                        {
                            ++pos;
                            if (peek() == '}')
                            {
                                max_r = static_cast<size_t>(-1);
                            }
                            else
                            {
                                max_r = 0u;
                                bool has_max = false;
                                while (!at_end() && pat[pos] >= '0' && pat[pos] <= '9')
                                {
                                    has_max = true;
                                    max_r = max_r * 10u + static_cast<size_t>(pat[pos] - '0');
                                    ++pos;
                                }
                                if (!has_max || max_r < min_r)
                                {
                                    throw regex_error(regex_constants::error_badbrace);
                                }
                            }
                        }
                        if (peek() != '}')
                        {
                            throw regex_error(regex_constants::error_brace);
                        }
                        ++pos;
                        if (peek() == '?')
                        {
                            ++pos;
                        }
                        ast_node rep;
                        rep.kind = op_kind::repeat;
                        rep.min_rep = min_r;
                        rep.max_rep = max_r;
                        rep.children.push_back(move(atom));
                        atom = move(rep);
                    }
                    else
                    {
                        break;
                    }
                }
                return atom;
            }

            auto parse_atom() -> ast_node
            {
                char const c = peek();
                if (c == '*' || c == '+' || c == '?' || c == '{')
                {
                    throw regex_error(regex_constants::error_badrepeat);
                }
                if (c == '(')
                {
                    ++pos;
                    bool capture = true;
                    if (pos + 1u < pat.size() && pat[pos] == '?' && pat[pos + 1u] == ':')
                    {
                        pos += 2u;
                        capture = false;
                    }
                    size_t const gidx = capture ? next_group++ : 0u;
                    ast_node inner = parse_alt();
                    if (peek() != ')')
                    {
                        throw regex_error(regex_constants::error_paren);
                    }
                    ++pos;
                    if (!capture)
                    {
                        return inner;
                    }
                    ast_node grp;
                    grp.kind = op_kind::group;
                    grp.group_idx = gidx;
                    grp.children.push_back(move(inner));
                    return grp;
                }
                if (c == '[')
                {
                    ++pos;
                    ast_node cc;
                    cc.kind = op_kind::cclass;
                    if (peek() == '^')
                    {
                        cc.negated = true;
                        ++pos;
                    }
                    bool first = true;
                    while (!at_end() && (first || peek() != ']'))
                    {
                        first = false;
                        unsigned char lo = static_cast<unsigned char>(pat[pos++]);
                        if (lo == '\\' && !at_end())
                        {
                            lo = static_cast<unsigned char>(pat[pos++]);
                        }
                        if (pos + 1u < pat.size() && pat[pos] == '-' && pat[pos + 1u] != ']')
                        {
                            ++pos;
                            unsigned char hi = static_cast<unsigned char>(pat[pos++]);
                            if (hi < lo)
                            {
                                throw regex_error(regex_constants::error_range);
                            }
                            cc.ranges.push_back(cclass_range(lo, hi));
                        }
                        else
                        {
                            cc.ranges.push_back(cclass_range(lo, lo));
                        }
                    }
                    if (peek() != ']')
                    {
                        throw regex_error(regex_constants::error_brack);
                    }
                    ++pos;
                    return cc;
                }
                if (c == '.')
                {
                    ++pos;
                    ast_node n;
                    n.kind = op_kind::any;
                    return n;
                }
                if (c == '^')
                {
                    ++pos;
                    ast_node n;
                    n.kind = op_kind::bol;
                    return n;
                }
                if (c == '$')
                {
                    ++pos;
                    ast_node n;
                    n.kind = op_kind::eol;
                    return n;
                }
                if (c == '\\')
                {
                    ++pos;
                    if (at_end())
                    {
                        throw regex_error(regex_constants::error_escape);
                    }
                    char const ec = pat[pos++];
                    ast_node n;
                    if (ec == 'd')
                    {
                        n.kind = op_kind::digit;
                    }
                    else if (ec == 'D')
                    {
                        n.kind = op_kind::not_digit;
                    }
                    else if (ec == 'w')
                    {
                        n.kind = op_kind::word;
                    }
                    else if (ec == 'W')
                    {
                        n.kind = op_kind::not_word;
                    }
                    else if (ec == 's')
                    {
                        n.kind = op_kind::space;
                    }
                    else if (ec == 'S')
                    {
                        n.kind = op_kind::not_space;
                    }
                    else
                    {
                        n.kind = op_kind::lit;
                        n.ch = ec;
                    }
                    return n;
                }
                ++pos;
                ast_node n;
                n.kind = op_kind::lit;
                n.ch = c;
                return n;
            }
        };

        [[nodiscard]] inline auto is_word_char(char c) noexcept -> bool
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                || (c >= '0' && c <= '9') || c == '_';
        }

        [[nodiscard]] inline auto match_char_node(
            ast_node const& n,
            char c,
            bool icase
        ) noexcept -> bool
        {
            switch (n.kind)
            {
                case op_kind::lit:
                    if (icase)
                    {
                        return luna::text_detail::ascii_lower(c) == luna::text_detail::ascii_lower(n.ch);
                    }
                    return c == n.ch;
                case op_kind::any:
                    return c != '\n';
                case op_kind::digit:
                    return c >= '0' && c <= '9';
                case op_kind::not_digit:
                    return !(c >= '0' && c <= '9');
                case op_kind::word:
                    return is_word_char(c);
                case op_kind::not_word:
                    return !is_word_char(c);
                case op_kind::space:
                    return luna::text_detail::is_ascii_space(c);
                case op_kind::not_space:
                    return !luna::text_detail::is_ascii_space(c);
                case op_kind::cclass:
                {
                    unsigned char uc = static_cast<unsigned char>(
                        icase ? luna::text_detail::ascii_lower(c) : c
                    );
                    bool hit = false;
                    for (size_t i = 0u; i < n.ranges.size(); ++i)
                    {
                        unsigned char lo = icase
                            ? static_cast<unsigned char>(
                                luna::text_detail::ascii_lower(static_cast<char>(n.ranges[i].lo))
                            )
                            : n.ranges[i].lo;
                        unsigned char hi = icase
                            ? static_cast<unsigned char>(
                                luna::text_detail::ascii_lower(static_cast<char>(n.ranges[i].hi))
                            )
                            : n.ranges[i].hi;
                        if (uc >= lo && uc <= hi)
                        {
                            hit = true;
                            break;
                        }
                    }
                    return n.negated ? !hit : hit;
                }
                default:
                    return false;
            }
        }

        template <typename bidir_it_t>
        struct match_cont
        {
            void const* ctx = nullptr;
            bool (*fn)(void const*, bidir_it_t) = nullptr;

            [[nodiscard]] auto operator()(bidir_it_t pos) const -> bool
            {
                return fn(ctx, pos);
            }
        };

        template <typename bidir_it_t, typename fn_t>
        [[nodiscard]] inline auto make_match_cont(fn_t const& f) noexcept -> match_cont<bidir_it_t>
        {
            match_cont<bidir_it_t> mc;
            mc.ctx = static_cast<void const*>(addressof(f));
            mc.fn = [](void const* p, bidir_it_t pos) -> bool
            {
                return (*static_cast<fn_t const*>(p))(pos);
            };
            return mc;
        }

        template <typename bidir_it_t>
        inline auto match_seq(
            vector<ast_node> const& items,
            size_t idx,
            bidir_it_t begin,
            bidir_it_t cur,
            bidir_it_t end,
            bool icase,
            match_results<bidir_it_t>* mr,
            match_cont<bidir_it_t> cont
        ) -> bool;

        template <typename bidir_it_t>
        inline auto match_rep(
            ast_node const& rep,
            size_t count,
            bidir_it_t begin,
            bidir_it_t cur,
            bidir_it_t end,
            bool icase,
            match_results<bidir_it_t>* mr,
            match_cont<bidir_it_t> cont
        ) -> bool;

        template <typename bidir_it_t>
        inline auto match_node(
            ast_node const& n,
            bidir_it_t begin,
            bidir_it_t cur,
            bidir_it_t end,
            bool icase,
            match_results<bidir_it_t>* mr,
            match_cont<bidir_it_t> cont
        ) -> bool
        {
            switch (n.kind)
            {
                case op_kind::bol:
                    return (cur == begin) && cont(cur);
                case op_kind::eol:
                    return (cur == end) && cont(cur);
                case op_kind::seq:
                    return match_seq(n.children, 0u, begin, cur, end, icase, mr, cont);
                case op_kind::alt:
                {
                    for (size_t i = 0u; i < n.children.size(); ++i)
                    {
                        if (match_node(n.children[i], begin, cur, end, icase, mr, cont))
                        {
                            return true;
                        }
                    }
                    return false;
                }
                case op_kind::group:
                {
                    bidir_it_t const saved_f = mr && n.group_idx < mr->subs_.size()
                        ? mr->subs_[n.group_idx].first : cur;
                    bidir_it_t const saved_s = mr && n.group_idx < mr->subs_.size()
                        ? mr->subs_[n.group_idx].second : cur;
                    bool const saved_m = mr && n.group_idx < mr->subs_.size()
                        ? mr->subs_[n.group_idx].matched : false;
                    bidir_it_t const start_pos = cur;
                    auto group_cb = [&](bidir_it_t after) -> bool
                    {
                        if (mr && n.group_idx < mr->subs_.size())
                        {
                            mr->subs_[n.group_idx].first = start_pos;
                            mr->subs_[n.group_idx].second = after;
                            mr->subs_[n.group_idx].matched = true;
                        }
                        return cont(after);
                    };
                    bool const ok = match_node(
                        n.children[0],
                        begin,
                        cur,
                        end,
                        icase,
                        mr,
                        make_match_cont<bidir_it_t>(group_cb)
                    );
                    if (!ok && mr && n.group_idx < mr->subs_.size())
                    {
                        mr->subs_[n.group_idx].first = saved_f;
                        mr->subs_[n.group_idx].second = saved_s;
                        mr->subs_[n.group_idx].matched = saved_m;
                    }
                    return ok;
                }
                case op_kind::repeat:
                    return match_rep(n, 0u, begin, cur, end, icase, mr, cont);
                default:
                {
                    if (cur != end && match_char_node(n, static_cast<char>(*cur), icase))
                    {
                        bidir_it_t nxt = cur;
                        ++nxt;
                        return cont(nxt);
                    }
                    return false;
                }
            }
        }

        template <typename bidir_it_t>
        inline auto match_seq(
            vector<ast_node> const& items,
            size_t idx,
            bidir_it_t begin,
            bidir_it_t cur,
            bidir_it_t end,
            bool icase,
            match_results<bidir_it_t>* mr,
            match_cont<bidir_it_t> cont
        ) -> bool
        {
            if (idx >= items.size())
            {
                return cont(cur);
            }
            auto seq_cb = [&](bidir_it_t nxt) -> bool
            {
                return match_seq(items, idx + 1u, begin, nxt, end, icase, mr, cont);
            };
            return match_node(
                items[idx],
                begin,
                cur,
                end,
                icase,
                mr,
                make_match_cont<bidir_it_t>(seq_cb)
            );
        }

        template <typename bidir_it_t>
        inline auto match_rep(
            ast_node const& rep,
            size_t count,
            bidir_it_t begin,
            bidir_it_t cur,
            bidir_it_t end,
            bool icase,
            match_results<bidir_it_t>* mr,
            match_cont<bidir_it_t> cont
        ) -> bool
        {
            if (count < rep.min_rep)
            {
                auto rep_min_cb = [&](bidir_it_t nxt) -> bool
                {
                    return match_rep(rep, count + 1u, begin, nxt, end, icase, mr, cont);
                };
                return match_node(
                    rep.children[0],
                    begin,
                    cur,
                    end,
                    icase,
                    mr,
                    make_match_cont<bidir_it_t>(rep_min_cb)
                );
            }
            if (count < rep.max_rep)
            {
                auto rep_max_cb = [&](bidir_it_t nxt) -> bool
                {
                    if (nxt == cur)
                    {
                        return false;
                    }
                    return match_rep(rep, count + 1u, begin, nxt, end, icase, mr, cont);
                };
                if (match_node(
                    rep.children[0],
                    begin,
                    cur,
                    end,
                    icase,
                    mr,
                    make_match_cont<bidir_it_t>(rep_max_cb)
                ))
                {
                    return true;
                }
            }
            return cont(cur);
        }
    }

    template <typename char_t>
    class basic_regex
    {
      public:

        using value_type = char_t;
        using flag_type = regex_constants::syntax_option_type;

        basic_regex() = default;

        explicit basic_regex(
            char_t const* s,
            flag_type f = regex_constants::ECMAScript
        )
            : flags_(f)
        {
            compile(string_view(s ? s : ""));
        }

        explicit basic_regex(
            basic_string<char_t> const& s,
            flag_type f = regex_constants::ECMAScript
        )
            : flags_(f)
        {
            if constexpr (is_same_v<char_t, char>)
            {
                compile(string_view(s));
            }
        }

        [[nodiscard]] auto mark_count() const noexcept -> unsigned
        {
            return static_cast<unsigned>(group_count_ > 0u ? group_count_ - 1u : 0u);
        }

        [[nodiscard]] auto flags() const noexcept -> flag_type
        {
            return flags_;
        }

        [[nodiscard]] auto root() const noexcept -> regex_detail::ast_node const&
        {
            return root_;
        }

        [[nodiscard]] auto group_total() const noexcept -> size_t
        {
            return group_count_;
        }

      private:

        void compile(string_view pat)
        {
            regex_detail::parser p;
            p.pat = pat;
            root_ = p.parse_alt();
            if (!p.at_end())
            {
                throw regex_error(regex_constants::error_paren);
            }
            group_count_ = p.next_group;
        }

        flag_type flags_ = regex_constants::ECMAScript;
        regex_detail::ast_node root_;
        size_t group_count_ = 1u;
    };

    using regex = basic_regex<char>;
    using wregex = basic_regex<wchar_t>;

    template <typename bidir_it_t, typename char_t>
    inline auto regex_match(
        bidir_it_t first,
        bidir_it_t last,
        match_results<bidir_it_t>& m,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type = regex_constants::match_default
    ) -> bool
    {
        bool const ic = (re.flags() & regex_constants::icase) != 0u;
        m.reset(first, last, re.group_total());
        auto match_cb = [&](bidir_it_t end_it) noexcept -> bool
        {
            if (end_it == last)
            {
                m.subs_[0].first = first;
                m.subs_[0].second = end_it;
                m.subs_[0].matched = true;
                return true;
            }
            return false;
        };
        bool const ok = regex_detail::match_node(
            re.root(),
            first,
            first,
            last,
            ic,
            &m,
            regex_detail::make_match_cont<bidir_it_t>(match_cb)
        );
        m.finalize(first, last, ok);
        return ok;
    }

    template <typename bidir_it_t, typename char_t>
    inline auto regex_match(
        bidir_it_t first,
        bidir_it_t last,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type flags = regex_constants::match_default
    ) -> bool
    {
        match_results<bidir_it_t> m;
        return regex_match(first, last, m, re, flags);
    }

    template <typename char_t>
    inline auto regex_match(
        char_t const* s,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type flags = regex_constants::match_default
    ) -> bool
    {
        char_t const* end_s = s ? (s + luna::text_detail::cstr_len(s)) : s;
        return regex_match(s, end_s, re, flags);
    }

    template <typename char_t>
    inline auto regex_match(
        basic_string<char_t> const& s,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type flags = regex_constants::match_default
    ) -> bool
    {
        return regex_match(s.begin(), s.end(), re, flags);
    }

    template <typename char_t>
    inline auto regex_match(
        basic_string<char_t> const& s,
        match_results<typename basic_string<char_t>::const_iterator>& m,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type flags = regex_constants::match_default
    ) -> bool
    {
        return regex_match(s.begin(), s.end(), m, re, flags);
    }

    template <typename bidir_it_t, typename char_t>
    inline auto regex_search(
        bidir_it_t first,
        bidir_it_t last,
        match_results<bidir_it_t>& m,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type = regex_constants::match_default
    ) -> bool
    {
        bool const ic = (re.flags() & regex_constants::icase) != 0u;
        for (bidir_it_t pos = first;; ++pos)
        {
            m.reset(first, last, re.group_total());
            auto search_cb = [&](bidir_it_t end_it) noexcept -> bool
            {
                m.subs_[0].first = pos;
                m.subs_[0].second = end_it;
                m.subs_[0].matched = true;
                return true;
            };
            bool const ok = regex_detail::match_node(
                re.root(),
                first,
                pos,
                last,
                ic,
                &m,
                regex_detail::make_match_cont<bidir_it_t>(search_cb)
            );
            if (ok)
            {
                m.finalize(first, last, true);
                return true;
            }
            if (pos == last)
            {
                break;
            }
        }
        m.finalize(first, last, false);
        return false;
    }

    template <typename bidir_it_t, typename char_t>
    inline auto regex_search(
        bidir_it_t first,
        bidir_it_t last,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type flags = regex_constants::match_default
    ) -> bool
    {
        match_results<bidir_it_t> m;
        return regex_search(first, last, m, re, flags);
    }

    template <typename char_t>
    inline auto regex_search(
        char_t const* s,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type flags = regex_constants::match_default
    ) -> bool
    {
        char_t const* end_s = s ? (s + luna::text_detail::cstr_len(s)) : s;
        return regex_search(s, end_s, re, flags);
    }

    template <typename char_t>
    inline auto regex_search(
        basic_string<char_t> const& s,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type flags = regex_constants::match_default
    ) -> bool
    {
        return regex_search(s.begin(), s.end(), re, flags);
    }

    template <typename char_t>
    inline auto regex_search(
        basic_string<char_t> const& s,
        match_results<typename basic_string<char_t>::const_iterator>& m,
        basic_regex<char_t> const& re,
        regex_constants::match_flag_type flags = regex_constants::match_default
    ) -> bool
    {
        return regex_search(s.begin(), s.end(), m, re, flags);
    }

    template <typename char_t>
    [[nodiscard]] inline auto regex_replace(
        basic_string<char_t> const& s,
        basic_regex<char_t> const& re,
        char_t const* fmt,
        regex_constants::match_flag_type flags = regex_constants::match_default
    ) -> basic_string<char_t>
    {
        basic_string<char_t> out;
        auto cur = s.begin();
        auto const end_it = s.end();
        match_results<typename basic_string<char_t>::const_iterator> m;
        while (regex_search(cur, end_it, m, re, flags))
        {
            out.append(m.prefix().str());
            out.append(fmt ? fmt : "");
            if (m[0].second == cur)
            {
                if (cur == end_it)
                {
                    break;
                }
                out.push_back(*cur);
                ++cur;
            }
            else
            {
                cur = m[0].second;
            }
            if ((flags & regex_constants::format_first_only) != 0u)
            {
                break;
            }
        }
        out.append(basic_string<char_t>(cur, end_it));
        return out;
    }
}
