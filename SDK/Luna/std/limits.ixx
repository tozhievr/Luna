/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.traits;

namespace luna::limits_detail
{
    template <class t>
    struct int_limits_base
    {
        static constexpr bool is_specialized = true;
        static constexpr bool is_signed = std::is_signed_v<t>;
        static constexpr bool is_integer = true;
        static constexpr bool is_exact = true;
        static constexpr bool has_infinity = false;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_quiet_NaN = false;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_signaling_NaN = false;
        static constexpr int has_denorm = 0;
        static constexpr bool has_denorm_loss = false;
        static constexpr int round_style = 0;
        static constexpr bool is_iec559 = false;
        static constexpr bool is_bounded = true;
        static constexpr bool is_modulo = !is_signed;
        static constexpr int digits = static_cast<int>(sizeof(t) * 8) - (is_signed ? 1 : 0);
        static constexpr int digits10 = (digits * 301) / 1000;
        static constexpr int max_digits10 = 0;
        static constexpr int radix = 2;
        static constexpr int min_exponent = 0;
        static constexpr int min_exponent10 = 0;
        static constexpr int max_exponent = 0;
        static constexpr int max_exponent10 = 0;
        static constexpr bool traps = true;
        static constexpr bool tinyness_before = false;

        [[nodiscard]] static constexpr auto max() noexcept -> t
        {
            if constexpr (std::is_same_v<t, bool>)
            {
                return true;
            }
            else if constexpr (is_signed)
            {
                using u = std::make_unsigned_t<t>;
                return static_cast<t>(static_cast<u>(~u(0)) >> 1);
            }
            else
            {
                return static_cast<t>(~t(0));
            }
        }

        [[nodiscard]] static constexpr auto min() noexcept -> t
        {
            if constexpr (std::is_same_v<t, bool>)
            {
                return false;
            }
            else if constexpr (is_signed)
            {
                return static_cast<t>(-max() - 1);
            }
            else
            {
                return t(0);
            }
        }

        [[nodiscard]] static constexpr auto lowest() noexcept -> t
        {
            return min();
        }

        [[nodiscard]] static constexpr auto epsilon() noexcept -> t
        {
            return t(0);
        }

        [[nodiscard]] static constexpr auto round_error() noexcept -> t
        {
            return t(0);
        }

        [[nodiscard]] static constexpr auto infinity() noexcept -> t
        {
            return t(0);
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto quiet_NaN() noexcept -> t
        {
            return t(0);
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto signaling_NaN() noexcept -> t
        {
            return t(0);
        }

        [[nodiscard]] static constexpr auto denorm_min() noexcept -> t
        {
            return t(0);
        }
    };

    [[nodiscard]] constexpr auto abs_i64(long long v) noexcept -> long long
    {
        return v < 0 ? -v : v;
    }

    [[nodiscard]] constexpr auto gcd_i64(long long a, long long b) noexcept -> long long
    {
        long long x = abs_i64(a);
        long long y = abs_i64(b);
        while (y != 0)
        {
            long long r = x % y;
            x = y;
            y = r;
        }
        return x == 0 ? 1 : x;
    }
}

export namespace std
{
    enum float_round_style
    {
        round_indeterminate = -1,
        round_toward_zero = 0,
        round_to_nearest = 1,
        round_toward_infinity = 2,
        round_toward_neg_infinity = 3
    };

    enum float_denorm_style
    {
        denorm_indeterminate = -1,
        denorm_absent = 0,
        denorm_present = 1
    };

    template <class t>
    struct numeric_limits
    {
        static constexpr bool is_specialized = false;
        static constexpr bool is_signed = false;
        static constexpr bool is_integer = false;
        static constexpr bool is_exact = false;
        static constexpr bool has_infinity = false;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_quiet_NaN = false;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_signaling_NaN = false;
        static constexpr float_denorm_style has_denorm = denorm_absent;
        static constexpr bool has_denorm_loss = false;
        static constexpr float_round_style round_style = round_toward_zero;
        static constexpr bool is_iec559 = false;
        static constexpr bool is_bounded = false;
        static constexpr bool is_modulo = false;
        static constexpr int digits = 0;
        static constexpr int digits10 = 0;
        static constexpr int max_digits10 = 0;
        static constexpr int radix = 0;
        static constexpr int min_exponent = 0;
        static constexpr int min_exponent10 = 0;
        static constexpr int max_exponent = 0;
        static constexpr int max_exponent10 = 0;
        static constexpr bool traps = false;
        static constexpr bool tinyness_before = false;

        [[nodiscard]] static constexpr auto min() noexcept -> t
        {
            return t();
        }

        [[nodiscard]] static constexpr auto max() noexcept -> t
        {
            return t();
        }

        [[nodiscard]] static constexpr auto lowest() noexcept -> t
        {
            return t();
        }

        [[nodiscard]] static constexpr auto epsilon() noexcept -> t
        {
            return t();
        }

        [[nodiscard]] static constexpr auto round_error() noexcept -> t
        {
            return t();
        }

        [[nodiscard]] static constexpr auto infinity() noexcept -> t
        {
            return t();
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto quiet_NaN() noexcept -> t
        {
            return t();
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto signaling_NaN() noexcept -> t
        {
            return t();
        }

        [[nodiscard]] static constexpr auto denorm_min() noexcept -> t
        {
            return t();
        }
    };

    template <class t>
    struct numeric_limits<t const> : numeric_limits<t>
    {
    };

    template <class t>
    struct numeric_limits<t volatile> : numeric_limits<t>
    {
    };

    template <class t>
    struct numeric_limits<t const volatile> : numeric_limits<t>
    {
    };

    template <>
    struct numeric_limits<bool> : luna::limits_detail::int_limits_base<bool>
    {
        static constexpr int digits = 1;
        static constexpr int digits10 = 0;
        static constexpr bool is_modulo = false;
    };

    template <>
    struct numeric_limits<char> : luna::limits_detail::int_limits_base<char>
    {
    };

    template <>
    struct numeric_limits<signed char> : luna::limits_detail::int_limits_base<signed char>
    {
    };

    template <>
    struct numeric_limits<unsigned char> : luna::limits_detail::int_limits_base<unsigned char>
    {
    };

    template <>
    struct numeric_limits<char8_t> : luna::limits_detail::int_limits_base<char8_t>
    {
    };

    template <>
    struct numeric_limits<char16_t> : luna::limits_detail::int_limits_base<char16_t>
    {
    };

    template <>
    struct numeric_limits<char32_t> : luna::limits_detail::int_limits_base<char32_t>
    {
    };

    template <>
    struct numeric_limits<wchar_t> : luna::limits_detail::int_limits_base<wchar_t>
    {
    };

    template <>
    struct numeric_limits<short> : luna::limits_detail::int_limits_base<short>
    {
    };

    template <>
    struct numeric_limits<unsigned short> : luna::limits_detail::int_limits_base<unsigned short>
    {
    };

    template <>
    struct numeric_limits<int> : luna::limits_detail::int_limits_base<int>
    {
    };

    template <>
    struct numeric_limits<unsigned int> : luna::limits_detail::int_limits_base<unsigned int>
    {
    };

    template <>
    struct numeric_limits<long> : luna::limits_detail::int_limits_base<long>
    {
    };

    template <>
    struct numeric_limits<unsigned long> : luna::limits_detail::int_limits_base<unsigned long>
    {
    };

    template <>
    struct numeric_limits<long long> : luna::limits_detail::int_limits_base<long long>
    {
    };

    template <>
    struct numeric_limits<unsigned long long> : luna::limits_detail::int_limits_base<unsigned long long>
    {
    };

    template <>
    struct numeric_limits<float>
    {
        static constexpr bool is_specialized = true;
        static constexpr bool is_signed = true;
        static constexpr bool is_integer = false;
        static constexpr bool is_exact = false;
        static constexpr bool has_infinity = true;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_quiet_NaN = true;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_signaling_NaN = true;
        static constexpr float_denorm_style has_denorm = denorm_present;
        static constexpr bool has_denorm_loss = false;
        static constexpr float_round_style round_style = round_to_nearest;
        static constexpr bool is_iec559 = true;
        static constexpr bool is_bounded = true;
        static constexpr bool is_modulo = false;
        static constexpr int digits = 24;
        static constexpr int digits10 = 6;
        static constexpr int max_digits10 = 9;
        static constexpr int radix = 2;
        static constexpr int min_exponent = -125;
        static constexpr int min_exponent10 = -37;
        static constexpr int max_exponent = 128;
        static constexpr int max_exponent10 = 38;
        static constexpr bool traps = false;
        static constexpr bool tinyness_before = false;

        [[nodiscard]] static constexpr auto min() noexcept -> float
        {
            return 1.17549435e-38f;
        }

        [[nodiscard]] static constexpr auto max() noexcept -> float
        {
            return 3.40282347e+38f;
        }

        [[nodiscard]] static constexpr auto lowest() noexcept -> float
        {
            return -3.40282347e+38f;
        }

        [[nodiscard]] static constexpr auto epsilon() noexcept -> float
        {
            return 1.19209290e-7f;
        }

        [[nodiscard]] static constexpr auto round_error() noexcept -> float
        {
            return 0.5f;
        }

        [[nodiscard]] static constexpr auto infinity() noexcept -> float
        {
            return __builtin_huge_valf();
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto quiet_NaN() noexcept -> float
        {
            return __builtin_nanf("");
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto signaling_NaN() noexcept -> float
        {
            return __builtin_bit_cast(float, 0x7FA00000u);
        }

        [[nodiscard]] static constexpr auto denorm_min() noexcept -> float
        {
            return 1.40129846e-45f;
        }
    };

    template <>
    struct numeric_limits<double>
    {
        static constexpr bool is_specialized = true;
        static constexpr bool is_signed = true;
        static constexpr bool is_integer = false;
        static constexpr bool is_exact = false;
        static constexpr bool has_infinity = true;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_quiet_NaN = true;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_signaling_NaN = true;
        static constexpr float_denorm_style has_denorm = denorm_present;
        static constexpr bool has_denorm_loss = false;
        static constexpr float_round_style round_style = round_to_nearest;
        static constexpr bool is_iec559 = true;
        static constexpr bool is_bounded = true;
        static constexpr bool is_modulo = false;
        static constexpr int digits = 53;
        static constexpr int digits10 = 15;
        static constexpr int max_digits10 = 17;
        static constexpr int radix = 2;
        static constexpr int min_exponent = -1021;
        static constexpr int min_exponent10 = -307;
        static constexpr int max_exponent = 1024;
        static constexpr int max_exponent10 = 308;
        static constexpr bool traps = false;
        static constexpr bool tinyness_before = false;

        [[nodiscard]] static constexpr auto min() noexcept -> double
        {
            return 2.2250738585072014e-308;
        }

        [[nodiscard]] static constexpr auto max() noexcept -> double
        {
            return 1.7976931348623157e+308;
        }

        [[nodiscard]] static constexpr auto lowest() noexcept -> double
        {
            return -1.7976931348623157e+308;
        }

        [[nodiscard]] static constexpr auto epsilon() noexcept -> double
        {
            return 2.2204460492503131e-16;
        }

        [[nodiscard]] static constexpr auto round_error() noexcept -> double
        {
            return 0.5;
        }

        [[nodiscard]] static constexpr auto infinity() noexcept -> double
        {
            return __builtin_huge_val();
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto quiet_NaN() noexcept -> double
        {
            return __builtin_nan("");
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto signaling_NaN() noexcept -> double
        {
            return __builtin_bit_cast(double, 0x7FF4000000000000ull);
        }

        [[nodiscard]] static constexpr auto denorm_min() noexcept -> double
        {
            return 4.9406564584124654e-324;
        }
    };

    template <>
    struct numeric_limits<long double>
    {
        static constexpr bool is_specialized = true;
        static constexpr bool is_signed = true;
        static constexpr bool is_integer = false;
        static constexpr bool is_exact = false;
        static constexpr bool has_infinity = true;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_quiet_NaN = true;
        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        static constexpr bool has_signaling_NaN = true;
        static constexpr float_denorm_style has_denorm = denorm_present;
        static constexpr bool has_denorm_loss = false;
        static constexpr float_round_style round_style = round_to_nearest;
        static constexpr bool is_iec559 = true;
        static constexpr bool is_bounded = true;
        static constexpr bool is_modulo = false;
        static constexpr int digits = 53;
        static constexpr int digits10 = 15;
        static constexpr int max_digits10 = 17;
        static constexpr int radix = 2;
        static constexpr int min_exponent = -1021;
        static constexpr int min_exponent10 = -307;
        static constexpr int max_exponent = 1024;
        static constexpr int max_exponent10 = 308;
        static constexpr bool traps = false;
        static constexpr bool tinyness_before = false;

        [[nodiscard]] static constexpr auto min() noexcept -> long double
        {
            return static_cast<long double>(2.2250738585072014e-308);
        }

        [[nodiscard]] static constexpr auto max() noexcept -> long double
        {
            return static_cast<long double>(1.7976931348623157e+308);
        }

        [[nodiscard]] static constexpr auto lowest() noexcept -> long double
        {
            return static_cast<long double>(-1.7976931348623157e+308);
        }

        [[nodiscard]] static constexpr auto epsilon() noexcept -> long double
        {
            return static_cast<long double>(2.2204460492503131e-16);
        }

        [[nodiscard]] static constexpr auto round_error() noexcept -> long double
        {
            return static_cast<long double>(0.5);
        }

        [[nodiscard]] static constexpr auto infinity() noexcept -> long double
        {
            return static_cast<long double>(__builtin_huge_val());
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto quiet_NaN() noexcept -> long double
        {
            return static_cast<long double>(__builtin_nan(""));
        }

        // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto signaling_NaN() noexcept -> long double
        {
            return static_cast<long double>(__builtin_bit_cast(double, 0x7FF4000000000000ull));
        }

        [[nodiscard]] static constexpr auto denorm_min() noexcept -> long double
        {
            return static_cast<long double>(4.9406564584124654e-324);
        }
    };

    enum class endian
    {
        little = __ORDER_LITTLE_ENDIAN__,
        big = __ORDER_BIG_ENDIAN__,
        native = __BYTE_ORDER__
    };

    template <class to, class from>
        requires (sizeof(to) == sizeof(from))
            && is_trivially_copyable_v<to>
            && is_trivially_copyable_v<from>
    [[nodiscard]] constexpr auto bit_cast(from const& src) noexcept -> to
    {
        return __builtin_bit_cast(to, src);
    }

    template <integral t>
    [[nodiscard]] constexpr auto byteswap(t val) noexcept -> t
    {
        if constexpr (sizeof(t) == 1)
        {
            return val;
        }
        else if constexpr (sizeof(t) == 2)
        {
            return static_cast<t>(__builtin_bswap16(static_cast<uint16_t>(val)));
        }
        else if constexpr (sizeof(t) == 4)
        {
            return static_cast<t>(__builtin_bswap32(static_cast<uint32_t>(val)));
        }
        else if constexpr (sizeof(t) == 8)
        {
            return static_cast<t>(__builtin_bswap64(static_cast<uint64_t>(val)));
        }
        else
        {
            return val;
        }
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto countl_zero(t x) noexcept -> int
    {
        constexpr int bits = static_cast<int>(sizeof(t) * 8);
        if (x == 0)
        {
            return bits;
        }
        if constexpr (sizeof(t) == 8)
        {
            return __builtin_clzll(static_cast<unsigned long long>(x));
        }
        else if constexpr (sizeof(t) == 4)
        {
            return __builtin_clz(static_cast<unsigned int>(x));
        }
        else
        {
            return __builtin_clz(static_cast<unsigned int>(x)) - (32 - bits);
        }
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto countl_one(t x) noexcept -> int
    {
        return countl_zero(static_cast<t>(~x));
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto countr_zero(t x) noexcept -> int
    {
        constexpr int bits = static_cast<int>(sizeof(t) * 8);
        if (x == 0)
        {
            return bits;
        }
        if constexpr (sizeof(t) == 8)
        {
            return __builtin_ctzll(static_cast<unsigned long long>(x));
        }
        else
        {
            return __builtin_ctz(static_cast<unsigned int>(x));
        }
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto countr_one(t x) noexcept -> int
    {
        return countr_zero(static_cast<t>(~x));
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto popcount(t x) noexcept -> int
    {
        if constexpr (sizeof(t) == 8)
        {
            return __builtin_popcountll(static_cast<unsigned long long>(x));
        }
        else
        {
            return __builtin_popcount(static_cast<unsigned int>(x));
        }
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto has_single_bit(t x) noexcept -> bool
    {
        return x != 0 && (x & (x - 1)) == 0;
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto bit_width(t x) noexcept -> int
    {
        return static_cast<int>(sizeof(t) * 8) - countl_zero(x);
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto bit_floor(t x) noexcept -> t
    {
        if (x == 0)
        {
            return 0;
        }
        return static_cast<t>(t(1) << (bit_width(x) - 1));
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto bit_ceil(t x) noexcept -> t
    {
        if (x <= 1)
        {
            return 1;
        }
        return static_cast<t>(t(1) << bit_width(static_cast<t>(x - 1)));
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto rotl(t x, int s) noexcept -> t
    {
        constexpr int n = static_cast<int>(sizeof(t) * 8);
        int r = s % n;
        if (r == 0)
        {
            return x;
        }
        if (r < 0)
        {
            r += n;
        }
        return static_cast<t>((x << r) | (x >> (n - r)));
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto rotr(t x, int s) noexcept -> t
    {
        constexpr int n = static_cast<int>(sizeof(t) * 8);
        int r = s % n;
        if (r == 0)
        {
            return x;
        }
        if (r < 0)
        {
            r += n;
        }
        return static_cast<t>((x >> r) | (x << (n - r)));
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto bit_compress(t val, t mask) noexcept -> t
    {
        constexpr int bits = static_cast<int>(sizeof(t) * 8);
        t res = 0;
        int out_bit = 0;
        for (int i = 0; i < bits; ++i)
        {
            t m = static_cast<t>(t(1) << i);
            if ((mask & m) != 0)
            {
                if ((val & m) != 0)
                {
                    res = static_cast<t>(res | (t(1) << out_bit));
                }
                ++out_bit;
            }
        }
        return res;
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto bit_expand(t val, t mask) noexcept -> t
    {
        constexpr int bits = static_cast<int>(sizeof(t) * 8);
        t res = 0;
        int in_bit = 0;
        for (int i = 0; i < bits; ++i)
        {
            t m = static_cast<t>(t(1) << i);
            if ((mask & m) != 0)
            {
                if ((val & static_cast<t>(t(1) << in_bit)) != 0)
                {
                    res = static_cast<t>(res | m);
                }
                ++in_bit;
            }
        }
        return res;
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto bit_reverse(t val) noexcept -> t
    {
        constexpr int bits = static_cast<int>(sizeof(t) * 8);
        t res = 0;
        for (int i = 0; i < bits; ++i)
        {
            if ((val & static_cast<t>(t(1) << i)) != 0)
            {
                res = static_cast<t>(res | static_cast<t>(t(1) << (bits - 1 - i)));
            }
        }
        return res;
    }

    template <unsigned_integral t>
    [[nodiscard]] constexpr auto carryless_mul(t a, t b) noexcept -> t
    {
        constexpr int bits = static_cast<int>(sizeof(t) * 8);
        t res = 0;
        for (int i = 0; i < bits; ++i)
        {
            if ((b & static_cast<t>(t(1) << i)) != 0)
            {
                res = static_cast<t>(res ^ static_cast<t>(a << i));
            }
        }
        return res;
    }

    template <intmax_t n, intmax_t d = 1>
    struct ratio
    {
        static_assert(d != 0, "ratio denominator cannot be zero");

        static constexpr intmax_t sign_val = (d < 0) ? -1 : 1;
        static constexpr intmax_t abs_g = luna::limits_detail::gcd_i64(n, d);
        static constexpr intmax_t num = sign_val * (n / abs_g);
        static constexpr intmax_t den = (d < 0 ? -d : d) / abs_g;
        using type = ratio<num, den>;
    };

    template <class r1, class r2>
    struct ratio_add_impl
    {
        static constexpr intmax_t g = luna::limits_detail::gcd_i64(r1::den, r2::den);
        using type = typename ratio<
            (r1::num * (r2::den / g)) + (r2::num * (r1::den / g)),
            r1::den * (r2::den / g)
        >::type;
    };

    template <class r1, class r2>
    using ratio_add = typename ratio_add_impl<r1, r2>::type;

    template <class r1, class r2>
    using ratio_subtract = typename ratio_add_impl<r1, ratio<-r2::num, r2::den>>::type;

    template <class r1, class r2>
    struct ratio_mul_impl
    {
        static constexpr intmax_t g1 = luna::limits_detail::gcd_i64(r1::num, r2::den);
        static constexpr intmax_t g2 = luna::limits_detail::gcd_i64(r2::num, r1::den);
        using type = typename ratio<
            (r1::num / g1) * (r2::num / g2),
            (r1::den / g2) * (r2::den / g1)
        >::type;
    };

    template <class r1, class r2>
    using ratio_multiply = typename ratio_mul_impl<r1, r2>::type;

    template <class r1, class r2>
    using ratio_divide = typename ratio_mul_impl<r1, ratio<r2::den, r2::num>>::type;

    template <class r1, class r2>
    struct ratio_equal : bool_constant<(r1::num == r2::num) && (r1::den == r2::den)>
    {
    };

    template <class r1, class r2>
    inline constexpr bool ratio_equal_v = ratio_equal<r1, r2>::value;

    template <class r1, class r2>
    struct ratio_not_equal : bool_constant<!ratio_equal_v<r1, r2>>
    {
    };

    template <class r1, class r2>
    inline constexpr bool ratio_not_equal_v = ratio_not_equal<r1, r2>::value;

    template <class r1, class r2>
    struct ratio_less : bool_constant<(r1::num * r2::den) < (r2::num * r1::den)>
    {
    };

    template <class r1, class r2>
    inline constexpr bool ratio_less_v = ratio_less<r1, r2>::value;

    template <class r1, class r2>
    struct ratio_less_equal : bool_constant<!ratio_less_v<r2, r1>>
    {
    };

    template <class r1, class r2>
    inline constexpr bool ratio_less_equal_v = ratio_less_equal<r1, r2>::value;

    template <class r1, class r2>
    struct ratio_greater : bool_constant<ratio_less_v<r2, r1>>
    {
    };

    template <class r1, class r2>
    inline constexpr bool ratio_greater_v = ratio_greater<r1, r2>::value;

    template <class r1, class r2>
    struct ratio_greater_equal : bool_constant<!ratio_less_v<r1, r2>>
    {
    };

    template <class r1, class r2>
    inline constexpr bool ratio_greater_equal_v = ratio_greater_equal<r1, r2>::value;

    using atto = ratio<1, 1000000000000000000LL>;
    using femto = ratio<1, 1000000000000000LL>;
    using pico = ratio<1, 1000000000000LL>;
    using nano = ratio<1, 1000000000LL>;
    using micro = ratio<1, 1000000LL>;
    using milli = ratio<1, 1000LL>;
    using centi = ratio<1, 100LL>;
    using deci = ratio<1, 10LL>;
    using deca = ratio<10LL, 1>;
    using hecto = ratio<100LL, 1>;
    using kilo = ratio<1000LL, 1>;
    using mega = ratio<1000000LL, 1>;
    using giga = ratio<1000000000LL, 1>;
    using tera = ratio<1000000000000LL, 1>;
    using peta = ratio<1000000000000000LL, 1>;
    using exa = ratio<1000000000000000000LL, 1>;
}

export namespace std::numbers
{
    template <floating_point t>
    inline constexpr t e_v = static_cast<t>(2.718281828459045235360287471352662498);

    template <floating_point t>
    inline constexpr t log2e_v = static_cast<t>(1.442695040888963407359924681001892137);

    template <floating_point t>
    inline constexpr t log10e_v = static_cast<t>(0.434294481903251827651128918916605082);

    template <floating_point t>
    inline constexpr t pi_v = static_cast<t>(3.141592653589793238462643383279502884);

    template <floating_point t>
    inline constexpr t inv_pi_v = static_cast<t>(0.318309886183790671537767526745028724);

    template <floating_point t>
    inline constexpr t inv_sqrtpi_v = static_cast<t>(0.564189583547756286948079451560772586);

    template <floating_point t>
    inline constexpr t ln2_v = static_cast<t>(0.693147180559945309417232121458176568);

    template <floating_point t>
    inline constexpr t ln10_v = static_cast<t>(2.302585092994045684017991454684364208);

    template <floating_point t>
    inline constexpr t sqrt2_v = static_cast<t>(1.414213562373095048801688724209698079);

    template <floating_point t>
    inline constexpr t sqrt3_v = static_cast<t>(1.732050807568877293527446341505872367);

    template <floating_point t>
    inline constexpr t inv_sqrt3_v = static_cast<t>(0.577350269189625764509148780501957456);

    template <floating_point t>
    inline constexpr t egamma_v = static_cast<t>(0.577215664901532860606512090082402431);

    template <floating_point t>
    inline constexpr t phi_v = static_cast<t>(1.618033988749894848204586834365638118);

    inline constexpr double e = e_v<double>;
    inline constexpr double log2e = log2e_v<double>;
    inline constexpr double log10e = log10e_v<double>;
    inline constexpr double pi = pi_v<double>;
    inline constexpr double inv_pi = inv_pi_v<double>;
    inline constexpr double inv_sqrtpi = inv_sqrtpi_v<double>;
    inline constexpr double ln2 = ln2_v<double>;
    inline constexpr double ln10 = ln10_v<double>;
    inline constexpr double sqrt2 = sqrt2_v<double>;
    inline constexpr double sqrt3 = sqrt3_v<double>;
    inline constexpr double inv_sqrt3 = inv_sqrt3_v<double>;
    inline constexpr double egamma = egamma_v<double>;
    inline constexpr double phi = phi_v<double>;
}

export namespace luna
{
    using std::bit_cast;
    using std::bit_ceil;
    using std::bit_compress;
    using std::bit_expand;
    using std::bit_floor;
    using std::bit_reverse;
    using std::bit_width;
    using std::byteswap;
    using std::carryless_mul;
    using std::countl_one;
    using std::countl_zero;
    using std::countr_one;
    using std::countr_zero;
    using std::endian;
    using std::has_single_bit;
    using std::numeric_limits;
    using std::popcount;
    using std::ratio;
    using std::ratio_add;
    using std::ratio_divide;
    using std::ratio_equal;
    using std::ratio_equal_v;
    using std::ratio_greater;
    using std::ratio_greater_equal;
    using std::ratio_less;
    using std::ratio_less_equal;
    using std::ratio_multiply;
    using std::ratio_not_equal;
    using std::ratio_subtract;
    using std::rotl;
    using std::rotr;
}
