/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.config;
import std.math.fused;
import pal.clock;
import std.types;
import std.traits;
import std.utility;
export import std.limits;
import std.exception;
import std.memory;
import std.vocab;
import std.functional;
import std.iterator;
import std.ranges;
import std.algorithm;

namespace luna::math::detail
{
    inline constexpr double pi = 3.14159265358979323846;
    inline constexpr double half_pi = 1.57079632679489661923;
    inline constexpr double two_pi = 6.28318530717958647693;
    inline constexpr double inv_two_pi = 0.15915494309189533577;
    inline constexpr double ln2 = 0.69314718055994530942;
    inline constexpr double inv_ln2 = 1.44269504088896340736;
    inline constexpr double ln10 = 2.30258509299404568402;
    inline constexpr double inv_ln10 = 0.43429448190325182765;
    inline constexpr double log10_2 = 0.30102999566398119521;
    inline constexpr double sqrt_pi = 1.77245385090551602730;
    inline constexpr double sqrt2 = 1.41421356237309504880;

    [[nodiscard]] constexpr auto d_abs(double x) noexcept -> double
    {
        return x < 0.0 ? -x : x;
    }

    [[nodiscard]] constexpr auto d_sqrt_const(double x) noexcept -> double
    {
        if (x < 0.0)
        {
            return __builtin_nan("");
        }
        if (x == 0.0 || __builtin_isinf(x) || __builtin_isnan(x))
        {
            return x;
        }
        double g = x > 1.0 ? x * 0.5 : 1.0;
        for (int i = 0; i < 64; ++i)
        {
            double next_g = 0.5 * (g + (x / g));
            if (next_g == g)
            {
                break;
            }
            g = next_g;
        }
        return g;
    }

    [[nodiscard]] constexpr auto d_floor_const(double x) noexcept -> double
    {
        if (__builtin_isnan(x) || __builtin_isinf(x))
        {
            return x;
        }
        if (d_abs(x) >= 4503599627370496.0)
        {
            return x;
        }
        long long i = static_cast<long long>(x);
        double d = static_cast<double>(i);
        return (d > x) ? (d - 1.0) : d;
    }

    [[nodiscard]] constexpr auto d_ceil_const(double x) noexcept -> double
    {
        if (__builtin_isnan(x) || __builtin_isinf(x))
        {
            return x;
        }
        if (d_abs(x) >= 4503599627370496.0)
        {
            return x;
        }
        long long i = static_cast<long long>(x);
        double d = static_cast<double>(i);
        return (d < x) ? (d + 1.0) : d;
    }

    [[nodiscard]] constexpr auto d_trunc_const(double x) noexcept -> double
    {
        if (__builtin_isnan(x) || __builtin_isinf(x))
        {
            return x;
        }
        if (d_abs(x) >= 4503599627370496.0)
        {
            return x;
        }
        return static_cast<double>(static_cast<long long>(x));
    }

    [[nodiscard]] constexpr auto d_round_const(double x) noexcept -> double
    {
        if (__builtin_isnan(x) || __builtin_isinf(x))
        {
            return x;
        }
        if (d_abs(x) >= 4503599627370496.0)
        {
            return x;
        }
        double t = d_trunc_const(x);
        double frac = x - t;
        if (x >= 0.0)
        {
            return frac >= 0.5 ? (t + 1.0) : t;
        }
        return frac <= -0.5 ? (t - 1.0) : t;
    }

    [[nodiscard]] constexpr auto d_ldexp(double x, int exp) noexcept -> double
    {
        if (x == 0.0 || __builtin_isnan(x) || __builtin_isinf(x) || exp == 0)
        {
            return x;
        }
        while (exp > 0)
        {
            int const step = exp > 60 ? 60 : exp;
            x *= static_cast<double>(1ull << step);
            exp -= step;
        }
        while (exp < 0)
        {
            int const step = (-exp) > 60 ? 60 : (-exp);
            x /= static_cast<double>(1ull << step);
            exp += step;
        }
        return x;
    }

    [[nodiscard]] constexpr auto d_frexp(double x, int* exp) noexcept -> double
    {
        *exp = 0;
        if (x == 0.0 || __builtin_isnan(x) || __builtin_isinf(x))
        {
            return x;
        }
        luna::pal::u64 bits = __builtin_bit_cast(luna::pal::u64, x);
        luna::pal::u64 const sign = bits & (1ull << 63u);
        int e = static_cast<int>((bits >> 52u) & 0x7ffull);
        if (e == 0)
        {
            x *= static_cast<double>(1ull << 54u);
            bits = __builtin_bit_cast(luna::pal::u64, x);
            e = static_cast<int>((bits >> 52u) & 0x7ffull) - 54;
        }
        *exp = e - 1022;
        bits = (bits & 0x000fffffffffffffull) | sign | (0x3feull << 52u);
        return __builtin_bit_cast(double, bits);
    }

    [[nodiscard]] constexpr auto d_log2(double x) noexcept -> double
    {
        if (x < 0.0)
        {
            return __builtin_nan("");
        }
        if (x == 0.0)
        {
            return -__builtin_huge_val();
        }
        if (__builtin_isnan(x) || __builtin_isinf(x))
        {
            return x;
        }
        int e = 0;
        double m = d_frexp(x, &e);
        m *= 2.0;
        e -= 1;
        double const y = (m - 1.0) / (m + 1.0);
        double const y2 = y * y;
        double s = y;
        double p = y * y2;
        for (int k = 3; k <= 23; k += 2)
        {
            s += p / static_cast<double>(k);
            p *= y2;
        }
        return static_cast<double>(e) + (s * (2.0 * inv_ln2));
    }

    [[nodiscard]] constexpr auto d_exp2(double x) noexcept -> double
    {
        if (__builtin_isnan(x))
        {
            return x;
        }
        if (x > 1024.0)
        {
            return __builtin_huge_val();
        }
        if (x < -1075.0)
        {
            return 0.0;
        }
        double const fl = d_floor_const(x);
        int const i = static_cast<int>(fl);
        double const f = (x - fl) * ln2;
        double s = 1.0;
        double t = 1.0;
        for (int k = 1; k <= 20; ++k)
        {
            t *= f / static_cast<double>(k);
            s += t;
        }
        return d_ldexp(s, i);
    }

    [[nodiscard]] constexpr auto reduce_half_pi(double x, int& quad) noexcept -> double
    {
        double const k = d_round_const(x / half_pi);
        quad = static_cast<int>(static_cast<long long>(k)) & 3;
        constexpr double hp1 = 1.5707963267948966;
        constexpr double hp2 = 6.123233995736766e-17;
        return (x - (k * hp1)) - (k * hp2);
    }

    [[nodiscard]] constexpr auto sin_poly(double r) noexcept -> double
    {
        double const r2 = r * r;
        double term = r;
        double sum = r;
        for (int k = 1; k <= 10; ++k)
        {
            double const d1 = static_cast<double>(2 * k);
            double const d2 = static_cast<double>(2 * k + 1);
            term = -term * r2 / (d1 * d2);
            sum += term;
        }
        return sum;
    }

    [[nodiscard]] constexpr auto cos_poly(double r) noexcept -> double
    {
        double const r2 = r * r;
        double term = 1.0;
        double sum = 1.0;
        for (int k = 1; k <= 10; ++k)
        {
            double const d1 = static_cast<double>(2 * k - 1);
            double const d2 = static_cast<double>(2 * k);
            term = -term * r2 / (d1 * d2);
            sum += term;
        }
        return sum;
    }

    [[nodiscard]] constexpr auto d_sin(double x) noexcept -> double
    {
        if (__builtin_isnan(x) || __builtin_isinf(x))
        {
            return __builtin_nan("");
        }
        if (x == 0.0)
        {
            return x;
        }
        int quad = 0;
        double const r = reduce_half_pi(x, quad);
        if (quad == 0)
        {
            return sin_poly(r);
        }
        if (quad == 1)
        {
            return cos_poly(r);
        }
        if (quad == 2)
        {
            return -sin_poly(r);
        }
        return -cos_poly(r);
    }

    [[nodiscard]] constexpr auto d_cos(double x) noexcept -> double
    {
        if (__builtin_isnan(x) || __builtin_isinf(x))
        {
            return __builtin_nan("");
        }
        int quad = 0;
        double const r = reduce_half_pi(x, quad);
        if (quad == 0)
        {
            return cos_poly(r);
        }
        if (quad == 1)
        {
            return -sin_poly(r);
        }
        if (quad == 2)
        {
            return -cos_poly(r);
        }
        return sin_poly(r);
    }

    [[nodiscard]] constexpr auto d_atan_unit(double x) noexcept -> double
    {
        if (x > 0.41421356237309505)
        {
            double const y = (x - 1.0) / (x + 1.0);
            double const y2 = y * y;
            double s = y;
            double p = y * y2;
            for (int k = 3; k <= 25; k += 2)
            {
                s += ((k & 2) != 0 ? -p : p) / static_cast<double>(k);
                p *= y2;
            }
            return (half_pi * 0.5) + s;
        }
        double const x2 = x * x;
        double s = x;
        double p = x * x2;
        for (int k = 3; k <= 25; k += 2)
        {
            s += ((k & 2) != 0 ? -p : p) / static_cast<double>(k);
            p *= x2;
        }
        return s;
    }

    [[nodiscard]] constexpr auto d_atan(double x) noexcept -> double
    {
        if (__builtin_isnan(x))
        {
            return x;
        }
        bool const neg = x < 0.0;
        double const ax = neg ? -x : x;
        if (__builtin_isinf(ax))
        {
            return neg ? -half_pi : half_pi;
        }
        double res = 0.0;
        if (ax > 1.0)
        {
            res = half_pi - d_atan_unit(1.0 / ax);
        }
        else
        {
            res = d_atan_unit(ax);
        }
        return neg ? -res : res;
    }
}

export namespace std
{
    using float_t = float;
    using double_t = double;

    inline constexpr int fp_nan = 0;
    inline constexpr int fp_infinite = 1;
    inline constexpr int fp_zero = 2;
    inline constexpr int fp_subnormal = 3;
    inline constexpr int fp_normal = 4;

    template <typename t>
        requires is_floating_point_v<t>
    [[nodiscard]] constexpr auto isnan(t x) noexcept -> bool
    {
        return __builtin_isnan(x);
    }

    template <typename t>
        requires is_integral_v<t>
    [[nodiscard]] constexpr auto isnan(t) noexcept -> bool
    {
        return false;
    }

    template <typename t>
        requires is_floating_point_v<t>
    [[nodiscard]] constexpr auto isinf(t x) noexcept -> bool
    {
        return __builtin_isinf(x);
    }

    template <typename t>
        requires is_integral_v<t>
    [[nodiscard]] constexpr auto isinf(t) noexcept -> bool
    {
        return false;
    }

    template <typename t>
        requires is_floating_point_v<t>
    [[nodiscard]] constexpr auto isfinite(t x) noexcept -> bool
    {
        return __builtin_isfinite(x);
    }

    template <typename t>
        requires is_integral_v<t>
    [[nodiscard]] constexpr auto isfinite(t) noexcept -> bool
    {
        return true;
    }

    template <typename t>
        requires is_floating_point_v<t>
    [[nodiscard]] constexpr auto isnormal(t x) noexcept -> bool
    {
        return __builtin_isnormal(x);
    }

    template <typename t>
        requires is_integral_v<t>
    [[nodiscard]] constexpr auto isnormal(t x) noexcept -> bool
    {
        return x != 0;
    }

    template <typename t>
        requires is_floating_point_v<t>
    [[nodiscard]] constexpr auto signbit(t x) noexcept -> bool
    {
        return __builtin_signbit(x) != 0;
    }

    template <typename t>
        requires is_integral_v<t>
    [[nodiscard]] constexpr auto signbit(t x) noexcept -> bool
    {
        if constexpr (is_signed_v<t>)
        {
            return x < 0;
        }
        return false;
    }

    template <typename t>
        requires is_floating_point_v<t>
    [[nodiscard]] constexpr auto fpclassify(t x) noexcept -> int
    {
        if (__builtin_isnan(x))
        {
            return fp_nan;
        }
        if (__builtin_isinf(x))
        {
            return fp_infinite;
        }
        if (x == t(0))
        {
            return fp_zero;
        }
        if (__builtin_isnormal(x))
        {
            return fp_normal;
        }
        return fp_subnormal;
    }

    [[nodiscard]] constexpr auto fabs(double x) noexcept -> double
    {
        return __builtin_fabs(x);
    }

    [[nodiscard]] constexpr auto fabs(float x) noexcept -> float
    {
        return __builtin_fabsf(x);
    }

    [[nodiscard]] constexpr auto fabs(long double x) noexcept -> long double
    {
        return __builtin_fabsl(x);
    }

    [[nodiscard]] constexpr auto fabsf(float x) noexcept -> float
    {
        return __builtin_fabsf(x);
    }

    [[nodiscard]] constexpr auto fabsl(long double x) noexcept -> long double
    {
        return __builtin_fabsl(x);
    }

    [[nodiscard]] constexpr auto abs(float x) noexcept -> float
    {
        return __builtin_fabsf(x);
    }

    [[nodiscard]] constexpr auto abs(double x) noexcept -> double
    {
        return __builtin_fabs(x);
    }

    [[nodiscard]] constexpr auto abs(long double x) noexcept -> long double
    {
        return __builtin_fabsl(x);
    }

    [[nodiscard]] constexpr auto copysign(double x, double y) noexcept -> double
    {
        return __builtin_copysign(x, y);
    }

    [[nodiscard]] constexpr auto copysign(float x, float y) noexcept -> float
    {
        return __builtin_copysignf(x, y);
    }

    [[nodiscard]] constexpr auto copysign(long double x, long double y) noexcept -> long double
    {
        return __builtin_copysignl(x, y);
    }

    [[nodiscard]] constexpr auto copysignf(float x, float y) noexcept -> float
    {
        return __builtin_copysignf(x, y);
    }

    [[nodiscard]] constexpr auto sqrt(double x) noexcept -> double
    {
        if consteval
        {
            return luna::math::detail::d_sqrt_const(x);
        }
        else
        {
            if (x < 0.0)
            {
                return __builtin_nan("");
            }
            double out = 0.0;
            __asm__ volatile("vsqrtsd %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto sqrt(float x) noexcept -> float
    {
        if consteval
        {
            return static_cast<float>(luna::math::detail::d_sqrt_const(static_cast<double>(x)));
        }
        else
        {
            if (x < 0.0f)
            {
                return __builtin_nanf("");
            }
            float out = 0.0f;
            __asm__ volatile("vsqrtss %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto sqrt(long double x) noexcept -> long double
    {
        return static_cast<long double>(std::sqrt(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto sqrtf(float x) noexcept -> float
    {
        return std::sqrt(x);
    }

    template <integral t>
    [[nodiscard]] constexpr auto sqrt(t x) noexcept -> double
    {
        return std::sqrt(static_cast<double>(x));
    }

    [[nodiscard]] constexpr auto floor(double x) noexcept -> double
    {
        if consteval
        {
            return luna::math::detail::d_floor_const(x);
        }
        else
        {
            double out = 0.0;
            __asm__ volatile("vroundsd $1, %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto floor(float x) noexcept -> float
    {
        if consteval
        {
            return static_cast<float>(luna::math::detail::d_floor_const(static_cast<double>(x)));
        }
        else
        {
            float out = 0.0f;
            __asm__ volatile("vroundss $1, %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto floor(long double x) noexcept -> long double
    {
        return static_cast<long double>(std::floor(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto floorf(float x) noexcept -> float
    {
        return std::floor(x);
    }

    [[nodiscard]] constexpr auto ceil(double x) noexcept -> double
    {
        if consteval
        {
            return luna::math::detail::d_ceil_const(x);
        }
        else
        {
            double out = 0.0;
            __asm__ volatile("vroundsd $2, %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto ceil(float x) noexcept -> float
    {
        if consteval
        {
            return static_cast<float>(luna::math::detail::d_ceil_const(static_cast<double>(x)));
        }
        else
        {
            float out = 0.0f;
            __asm__ volatile("vroundss $2, %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto ceil(long double x) noexcept -> long double
    {
        return static_cast<long double>(std::ceil(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto ceilf(float x) noexcept -> float
    {
        return std::ceil(x);
    }

    [[nodiscard]] constexpr auto trunc(double x) noexcept -> double
    {
        if consteval
        {
            return luna::math::detail::d_trunc_const(x);
        }
        else
        {
            double out = 0.0;
            __asm__ volatile("vroundsd $3, %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto trunc(float x) noexcept -> float
    {
        if consteval
        {
            return static_cast<float>(luna::math::detail::d_trunc_const(static_cast<double>(x)));
        }
        else
        {
            float out = 0.0f;
            __asm__ volatile("vroundss $3, %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto trunc(long double x) noexcept -> long double
    {
        return static_cast<long double>(std::trunc(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto truncf(float x) noexcept -> float
    {
        return std::trunc(x);
    }

    [[nodiscard]] constexpr auto rint(double x) noexcept -> double
    {
        if consteval
        {
            return luna::math::detail::d_round_const(x);
        }
        else
        {
            double out = 0.0;
            __asm__ volatile("vroundsd $4, %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto rint(float x) noexcept -> float
    {
        if consteval
        {
            return static_cast<float>(luna::math::detail::d_round_const(static_cast<double>(x)));
        }
        else
        {
            float out = 0.0f;
            __asm__ volatile("vroundss $4, %1, %1, %0" : "=x"(out) : "x"(x));
            return out;
        }
    }

    [[nodiscard]] constexpr auto rint(long double x) noexcept -> long double
    {
        return static_cast<long double>(std::rint(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto nearbyint(double x) noexcept -> double
    {
        return std::rint(x);
    }

    [[nodiscard]] constexpr auto nearbyint(float x) noexcept -> float
    {
        return std::rint(x);
    }

    [[nodiscard]] constexpr auto nearbyint(long double x) noexcept -> long double
    {
        return std::rint(x);
    }

    [[nodiscard]] constexpr auto round(double x) noexcept -> double
    {
        if (__builtin_isnan(x) || __builtin_isinf(x))
        {
            return x;
        }
        if (fabs(x) >= 4503599627370496.0)
        {
            return x;
        }
        double const t = std::trunc(x);
        double const frac = x - t;
        if (x >= 0.0)
        {
            return frac >= 0.5 ? (t + 1.0) : t;
        }
        return frac <= -0.5 ? (t - 1.0) : t;
    }

    [[nodiscard]] constexpr auto round(float x) noexcept -> float
    {
        if (__builtin_isnan(x) || __builtin_isinf(x))
        {
            return x;
        }
        if (fabs(x) >= 8388608.0f)
        {
            return x;
        }
        float const t = std::trunc(x);
        float const frac = x - t;
        if (x >= 0.0f)
        {
            return frac >= 0.5f ? (t + 1.0f) : t;
        }
        return frac <= -0.5f ? (t - 1.0f) : t;
    }

    [[nodiscard]] constexpr auto round(long double x) noexcept -> long double
    {
        return static_cast<long double>(std::round(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto roundf(float x) noexcept -> float
    {
        return std::round(x);
    }

    [[nodiscard]] constexpr auto lround(double x) noexcept -> long
    {
        return static_cast<long>(std::round(x));
    }

    [[nodiscard]] constexpr auto lround(float x) noexcept -> long
    {
        return static_cast<long>(std::round(x));
    }

    [[nodiscard]] constexpr auto llround(double x) noexcept -> long long
    {
        return static_cast<long long>(std::round(x));
    }

    [[nodiscard]] constexpr auto llround(float x) noexcept -> long long
    {
        return static_cast<long long>(std::round(x));
    }

    [[nodiscard]] constexpr auto lrint(double x) noexcept -> long
    {
        return static_cast<long>(std::rint(x));
    }

    [[nodiscard]] constexpr auto llrint(double x) noexcept -> long long
    {
        return static_cast<long long>(std::rint(x));
    }

    [[nodiscard]] constexpr auto fma(double x, double y, double z) noexcept -> double
    {
        if consteval
        {
            return luna::math::detail::software_fma(x, y, z, 0);
        }
        else
        {
            if constexpr (luna::pal::config::has_fma)
            {
                return __luna_fma(x, y, z);
            }
            else
            {
                return luna::math::detail::software_fma(x, y, z, __luna_rounding());
            }
        }
    }

    [[nodiscard]] constexpr auto fma(float x, float y, float z) noexcept -> float
    {
        if consteval
        {
            return luna::math::detail::software_fma(x, y, z, 0);
        }
        else
        {
            if constexpr (luna::pal::config::has_fma)
            {
                return __luna_fma(x, y, z);
            }
            else
            {
                return luna::math::detail::software_fma(x, y, z, __luna_rounding());
            }
        }
    }

    [[nodiscard]] constexpr auto fma(long double x, long double y, long double z) noexcept -> long double
    {
        return static_cast<long double>(std::fma(
            static_cast<double>(x),
            static_cast<double>(y),
            static_cast<double>(z)
        ));
    }

    [[nodiscard]] constexpr auto fmod(double x, double y) noexcept -> double
    {
        if (y == 0.0 || isnan(x) || isnan(y) || isinf(x))
        {
            return __builtin_nan("");
        }
        if (isinf(y))
        {
            return x;
        }
        double const q = std::trunc(x / y);
        return x - (q * y);
    }

    [[nodiscard]] constexpr auto fmod(float x, float y) noexcept -> float
    {
        return static_cast<float>(std::fmod(static_cast<double>(x), static_cast<double>(y)));
    }

    [[nodiscard]] constexpr auto fmod(long double x, long double y) noexcept -> long double
    {
        return static_cast<long double>(std::fmod(static_cast<double>(x), static_cast<double>(y)));
    }

    [[nodiscard]] constexpr auto fmodf(float x, float y) noexcept -> float
    {
        return std::fmod(x, y);
    }

    [[nodiscard]] constexpr auto remquo(double x, double y, int* quo) noexcept -> double
    {
        if (y == 0.0 || isnan(x) || isnan(y) || isinf(x))
        {
            *quo = 0;
            return __builtin_nan("");
        }
        if (isinf(y))
        {
            *quo = 0;
            return x;
        }
        double const n = std::rint(x / y);
        *quo = static_cast<int>(static_cast<long long>(n));
        return x - (n * y);
    }

    [[nodiscard]] constexpr auto remquo(float x, float y, int* quo) noexcept -> float
    {
        return static_cast<float>(std::remquo(static_cast<double>(x), static_cast<double>(y), quo));
    }

    [[nodiscard]] constexpr auto remainder(double x, double y) noexcept -> double
    {
        int q = 0;
        return std::remquo(x, y, &q);
    }

    [[nodiscard]] constexpr auto remainder(float x, float y) noexcept -> float
    {
        int q = 0;
        return std::remquo(x, y, &q);
    }

    [[nodiscard]] constexpr auto remainder(long double x, long double y) noexcept -> long double
    {
        int q = 0;
        return static_cast<long double>(std::remquo(
            static_cast<double>(x),
            static_cast<double>(y),
            &q
        ));
    }

    constexpr auto modf(double x, double* iptr) noexcept -> double
    {
        if (isinf(x))
        {
            *iptr = x;
            return std::copysign(0.0, x);
        }
        double const i = std::trunc(x);
        *iptr = i;
        return std::copysign(x - i, x);
    }

    constexpr auto modf(float x, float* iptr) noexcept -> float
    {
        double i = 0.0;
        double const f = std::modf(static_cast<double>(x), &i);
        *iptr = static_cast<float>(i);
        return static_cast<float>(f);
    }

    [[nodiscard]] constexpr auto fmin(double x, double y) noexcept -> double
    {
        if (isnan(x))
        {
            return y;
        }
        if (isnan(y))
        {
            return x;
        }
        return x < y ? x : y;
    }

    [[nodiscard]] constexpr auto fmin(float x, float y) noexcept -> float
    {
        if (isnan(x))
        {
            return y;
        }
        if (isnan(y))
        {
            return x;
        }
        return x < y ? x : y;
    }

    [[nodiscard]] constexpr auto fmax(double x, double y) noexcept -> double
    {
        if (isnan(x))
        {
            return y;
        }
        if (isnan(y))
        {
            return x;
        }
        return x > y ? x : y;
    }

    [[nodiscard]] constexpr auto fmax(float x, float y) noexcept -> float
    {
        if (isnan(x))
        {
            return y;
        }
        if (isnan(y))
        {
            return x;
        }
        return x > y ? x : y;
    }

    [[nodiscard]] constexpr auto fdim(double x, double y) noexcept -> double
    {
        if (isnan(x) || isnan(y))
        {
            return __builtin_nan("");
        }
        return x > y ? (x - y) : 0.0;
    }

    [[nodiscard]] constexpr auto fdim(float x, float y) noexcept -> float
    {
        if (isnan(x) || isnan(y))
        {
            return __builtin_nanf("");
        }
        return x > y ? (x - y) : 0.0f;
    }

    [[nodiscard]] constexpr auto ldexp(double x, int exp) noexcept -> double
    {
        return luna::math::detail::d_ldexp(x, exp);
    }

    [[nodiscard]] constexpr auto ldexp(float x, int exp) noexcept -> float
    {
        return static_cast<float>(luna::math::detail::d_ldexp(static_cast<double>(x), exp));
    }

    [[nodiscard]] constexpr auto scalbn(double x, int n) noexcept -> double
    {
        return std::ldexp(x, n);
    }

    [[nodiscard]] constexpr auto scalbn(float x, int n) noexcept -> float
    {
        return std::ldexp(x, n);
    }

    [[nodiscard]] constexpr auto frexp(double x, int* exp) noexcept -> double
    {
        return luna::math::detail::d_frexp(x, exp);
    }

    [[nodiscard]] constexpr auto frexp(float x, int* exp) noexcept -> float
    {
        return static_cast<float>(luna::math::detail::d_frexp(static_cast<double>(x), exp));
    }

    [[nodiscard]] constexpr auto ilogb(double x) noexcept -> int
    {
        int e = 0;
        (void)std::frexp(x, &e);
        return e - 1;
    }

    [[nodiscard]] constexpr auto logb(double x) noexcept -> double
    {
        return static_cast<double>(std::ilogb(x));
    }

    [[nodiscard]] constexpr auto nextafter(double from, double to) noexcept -> double
    {
        if (isnan(from) || isnan(to))
        {
            return from + to;
        }
        if (from == to)
        {
            return to;
        }
        if (from == 0.0)
        {
            luna::pal::u64 const bits = (to < 0.0 ? (1ull << 63u) : 0ull) | 1ull;
            return __builtin_bit_cast(double, bits);
        }
        luna::pal::u64 bits = __builtin_bit_cast(luna::pal::u64, from);
        if ((from < to) == (from > 0.0))
        {
            ++bits;
        }
        else
        {
            --bits;
        }
        return __builtin_bit_cast(double, bits);
    }

    [[nodiscard]] constexpr auto nextafter(float from, float to) noexcept -> float
    {
        if (isnan(from) || isnan(to))
        {
            return from + to;
        }
        if (from == to)
        {
            return to;
        }
        if (from == 0.0f)
        {
            luna::pal::u32 const bits = (to < 0.0f ? (1u << 31u) : 0u) | 1u;
            return __builtin_bit_cast(float, bits);
        }
        luna::pal::u32 bits = __builtin_bit_cast(luna::pal::u32, from);
        if ((from < to) == (from > 0.0f))
        {
            ++bits;
        }
        else
        {
            --bits;
        }
        return __builtin_bit_cast(float, bits);
    }

    [[nodiscard]] constexpr auto lerp(double a, double b, double t) noexcept -> double
    {
        if ((a <= 0.0 && b >= 0.0) || (a >= 0.0 && b <= 0.0))
        {
            return (t * b) + ((1.0 - t) * a);
        }
        if (t == 1.0)
        {
            return b;
        }
        double const x = a + (t * (b - a));
        if ((t > 1.0) == (b > a))
        {
            return b < x ? x : b;
        }
        return x < b ? x : b;
    }

    [[nodiscard]] constexpr auto lerp(float a, float b, float t) noexcept -> float
    {
        return static_cast<float>(std::lerp(
            static_cast<double>(a),
            static_cast<double>(b),
            static_cast<double>(t)
        ));
    }

    [[nodiscard]] constexpr auto log2(double x) noexcept -> double
    {
        return luna::math::detail::d_log2(x);
    }

    [[nodiscard]] constexpr auto log2(float x) noexcept -> float
    {
        return static_cast<float>(luna::math::detail::d_log2(static_cast<double>(x)));
    }

    template <integral t>
    [[nodiscard]] constexpr auto log2(t x) noexcept -> double
    {
        return luna::math::detail::d_log2(static_cast<double>(x));
    }

    [[nodiscard]] constexpr auto log(double x) noexcept -> double
    {
        return luna::math::detail::d_log2(x) * luna::math::detail::ln2;
    }

    [[nodiscard]] constexpr auto log(float x) noexcept -> float
    {
        return static_cast<float>(std::log(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto log(long double x) noexcept -> long double
    {
        return static_cast<long double>(std::log(static_cast<double>(x)));
    }

    template <integral t>
    [[nodiscard]] constexpr auto log(t x) noexcept -> double
    {
        return std::log(static_cast<double>(x));
    }

    [[nodiscard]] constexpr auto log10(double x) noexcept -> double
    {
        return luna::math::detail::d_log2(x) * luna::math::detail::log10_2;
    }

    [[nodiscard]] constexpr auto log10(float x) noexcept -> float
    {
        return static_cast<float>(std::log10(static_cast<double>(x)));
    }

    template <integral t>
    [[nodiscard]] constexpr auto log10(t x) noexcept -> double
    {
        return std::log10(static_cast<double>(x));
    }

    [[nodiscard]] constexpr auto log1p(double x) noexcept -> double
    {
        if (fabs(x) < 1e-4)
        {
            double const x2 = x * x;
            return x - (0.5 * x2) + ((x2 * x) / 3.0) - ((x2 * x2) * 0.25);
        }
        return std::log(1.0 + x);
    }

    [[nodiscard]] constexpr auto log1p(float x) noexcept -> float
    {
        return static_cast<float>(std::log1p(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto exp2(double x) noexcept -> double
    {
        return luna::math::detail::d_exp2(x);
    }

    [[nodiscard]] constexpr auto exp2(float x) noexcept -> float
    {
        return static_cast<float>(luna::math::detail::d_exp2(static_cast<double>(x)));
    }

    template <integral t>
    [[nodiscard]] constexpr auto exp2(t x) noexcept -> double
    {
        return luna::math::detail::d_exp2(static_cast<double>(x));
    }

    [[nodiscard]] constexpr auto exp(double x) noexcept -> double
    {
        return luna::math::detail::d_exp2(x * luna::math::detail::inv_ln2);
    }

    [[nodiscard]] constexpr auto exp(float x) noexcept -> float
    {
        return static_cast<float>(std::exp(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto exp(long double x) noexcept -> long double
    {
        return static_cast<long double>(std::exp(static_cast<double>(x)));
    }

    template <integral t>
    [[nodiscard]] constexpr auto exp(t x) noexcept -> double
    {
        return std::exp(static_cast<double>(x));
    }

    [[nodiscard]] constexpr auto expm1(double x) noexcept -> double
    {
        if (fabs(x) < 1e-4)
        {
            double const x2 = x * x;
            return x + (0.5 * x2) + ((x2 * x) / 6.0) + ((x2 * x2) / 24.0);
        }
        return std::exp(x) - 1.0;
    }

    [[nodiscard]] constexpr auto expm1(float x) noexcept -> float
    {
        return static_cast<float>(std::expm1(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto pow(double base, double exponent) noexcept -> double
    {
        if (exponent == 0.0 || base == 1.0)
        {
            return 1.0;
        }
        if (isnan(base) || isnan(exponent))
        {
            return __builtin_nan("");
        }
        if (base == 0.0)
        {
            return exponent > 0.0 ? 0.0 : __builtin_huge_val();
        }
        double const int_exp = std::trunc(exponent);
        if (exponent == int_exp && fabs(int_exp) < 2147483647.0)
        {
            long long e = static_cast<long long>(int_exp);
            bool const neg = e < 0;
            if (neg)
            {
                e = -e;
            }
            double res = 1.0;
            double b = base;
            while (e > 0)
            {
                if ((e & 1ll) != 0ll)
                {
                    res *= b;
                }
                b *= b;
                e >>= 1;
            }
            return neg ? (1.0 / res) : res;
        }
        return luna::math::detail::d_exp2(exponent * luna::math::detail::d_log2(base));
    }

    [[nodiscard]] constexpr auto pow(float base, float exponent) noexcept -> float
    {
        return static_cast<float>(std::pow(static_cast<double>(base), static_cast<double>(exponent)));
    }

    [[nodiscard]] constexpr auto pow(long double base, long double exponent) noexcept -> long double
    {
        return static_cast<long double>(std::pow(
            static_cast<double>(base),
            static_cast<double>(exponent)
        ));
    }

    template <typename t1, typename t2>
        requires is_arithmetic_v<t1> && is_arithmetic_v<t2>
        && (!(is_same_v<t1, double> && is_same_v<t2, double>))
        && (!(is_same_v<t1, float> && is_same_v<t2, float>))
        && (!(is_same_v<t1, long double> && is_same_v<t2, long double>))
    [[nodiscard]] constexpr auto pow(t1 base, t2 exponent) noexcept -> double
    {
        return std::pow(static_cast<double>(base), static_cast<double>(exponent));
    }

    [[nodiscard]] constexpr auto cbrt(double x) noexcept -> double
    {
        if (x == 0.0 || isnan(x) || isinf(x))
        {
            return x;
        }
        bool const neg = x < 0.0;
        double const ax = neg ? -x : x;
        double y = std::exp(std::log(ax) / 3.0);
        for (int i = 0; i < 4; ++i)
        {
            y = ((2.0 * y) + (ax / (y * y))) / 3.0;
        }
        return neg ? -y : y;
    }

    [[nodiscard]] constexpr auto cbrt(float x) noexcept -> float
    {
        return static_cast<float>(std::cbrt(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto hypot(double x, double y) noexcept -> double
    {
        x = fabs(x);
        y = fabs(y);
        if (isinf(x) || isinf(y))
        {
            return __builtin_huge_val();
        }
        if (isnan(x) || isnan(y))
        {
            return __builtin_nan("");
        }
        double const hi = x > y ? x : y;
        double const lo = x > y ? y : x;
        if (hi == 0.0)
        {
            return 0.0;
        }
        double const r = lo / hi;
        return hi * std::sqrt(1.0 + (r * r));
    }

    [[nodiscard]] constexpr auto hypot(float x, float y) noexcept -> float
    {
        return static_cast<float>(std::hypot(static_cast<double>(x), static_cast<double>(y)));
    }

    [[nodiscard]] constexpr auto hypot(double x, double y, double z) noexcept -> double
    {
        x = fabs(x);
        y = fabs(y);
        z = fabs(z);
        double hi = x > y ? x : y;
        if (z > hi)
        {
            hi = z;
        }
        if (hi == 0.0)
        {
            return 0.0;
        }
        double const a = x / hi;
        double const b = y / hi;
        double const c = z / hi;
        return hi * std::sqrt((a * a) + (b * b) + (c * c));
    }

    [[nodiscard]] constexpr auto sin(double x) noexcept -> double
    {
        return luna::math::detail::d_sin(x);
    }

    [[nodiscard]] constexpr auto sin(float x) noexcept -> float
    {
        return static_cast<float>(luna::math::detail::d_sin(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto sin(long double x) noexcept -> long double
    {
        return static_cast<long double>(luna::math::detail::d_sin(static_cast<double>(x)));
    }

    template <integral t>
    [[nodiscard]] constexpr auto sin(t x) noexcept -> double
    {
        return luna::math::detail::d_sin(static_cast<double>(x));
    }

    [[nodiscard]] constexpr auto cos(double x) noexcept -> double
    {
        return luna::math::detail::d_cos(x);
    }

    [[nodiscard]] constexpr auto cos(float x) noexcept -> float
    {
        return static_cast<float>(luna::math::detail::d_cos(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto cos(long double x) noexcept -> long double
    {
        return static_cast<long double>(luna::math::detail::d_cos(static_cast<double>(x)));
    }

    template <integral t>
    [[nodiscard]] constexpr auto cos(t x) noexcept -> double
    {
        return luna::math::detail::d_cos(static_cast<double>(x));
    }

    [[nodiscard]] constexpr auto tan(double x) noexcept -> double
    {
        return std::sin(x) / std::cos(x);
    }

    [[nodiscard]] constexpr auto tan(float x) noexcept -> float
    {
        return static_cast<float>(std::tan(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto tan(long double x) noexcept -> long double
    {
        return static_cast<long double>(std::tan(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto atan(double x) noexcept -> double
    {
        return luna::math::detail::d_atan(x);
    }

    [[nodiscard]] constexpr auto atan(float x) noexcept -> float
    {
        return static_cast<float>(luna::math::detail::d_atan(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto atan2(double y, double x) noexcept -> double
    {
        if (isnan(x) || isnan(y))
        {
            return __builtin_nan("");
        }
        if (x > 0.0)
        {
            return std::atan(y / x);
        }
        if (x < 0.0)
        {
            return y >= 0.0
                ? (std::atan(y / x) + luna::math::detail::pi)
                : (std::atan(y / x) - luna::math::detail::pi);
        }
        if (y > 0.0)
        {
            return luna::math::detail::half_pi;
        }
        if (y < 0.0)
        {
            return -luna::math::detail::half_pi;
        }
        return 0.0;
    }

    [[nodiscard]] constexpr auto atan2(float y, float x) noexcept -> float
    {
        return static_cast<float>(std::atan2(static_cast<double>(y), static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto asin(double x) noexcept -> double
    {
        if (fabs(x) > 1.0)
        {
            return __builtin_nan("");
        }
        if (x == 1.0)
        {
            return luna::math::detail::half_pi;
        }
        if (x == -1.0)
        {
            return -luna::math::detail::half_pi;
        }
        return std::atan(x / std::sqrt(1.0 - (x * x)));
    }

    [[nodiscard]] constexpr auto asin(float x) noexcept -> float
    {
        return static_cast<float>(std::asin(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto acos(double x) noexcept -> double
    {
        if (fabs(x) > 1.0)
        {
            return __builtin_nan("");
        }
        return luna::math::detail::half_pi - std::asin(x);
    }

    [[nodiscard]] constexpr auto acos(float x) noexcept -> float
    {
        return static_cast<float>(std::acos(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto sinh(double x) noexcept -> double
    {
        return 0.5 * (std::exp(x) - std::exp(-x));
    }

    [[nodiscard]] constexpr auto sinh(float x) noexcept -> float
    {
        return static_cast<float>(std::sinh(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto cosh(double x) noexcept -> double
    {
        return 0.5 * (std::exp(x) + std::exp(-x));
    }

    [[nodiscard]] constexpr auto cosh(float x) noexcept -> float
    {
        return static_cast<float>(std::cosh(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto tanh(double x) noexcept -> double
    {
        if (x > 20.0)
        {
            return 1.0;
        }
        if (x < -20.0)
        {
            return -1.0;
        }
        double const e2 = std::exp(2.0 * x);
        return (e2 - 1.0) / (e2 + 1.0);
    }

    [[nodiscard]] constexpr auto tanh(float x) noexcept -> float
    {
        return static_cast<float>(std::tanh(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto asinh(double x) noexcept -> double
    {
        return std::log(x + std::sqrt((x * x) + 1.0));
    }

    [[nodiscard]] constexpr auto acosh(double x) noexcept -> double
    {
        if (x < 1.0)
        {
            return __builtin_nan("");
        }
        return std::log(x + std::sqrt((x * x) - 1.0));
    }

    [[nodiscard]] constexpr auto atanh(double x) noexcept -> double
    {
        return 0.5 * std::log((1.0 + x) / (1.0 - x));
    }

    [[nodiscard]] constexpr auto erf(double x) noexcept -> double
    {
        bool const neg = x < 0.0;
        double const ax = neg ? -x : x;
        if (ax >= 6.0)
        {
            return neg ? -1.0 : 1.0;
        }
        double const t = 1.0 / (1.0 + (0.3275911 * ax));
        double const poly = t * (0.254829592
            + t * (-0.284496736
                + t * (1.421413741
                    + t * (-1.453152027 + (t * 1.061405429)))));
        double const res = 1.0 - (poly * std::exp(-ax * ax));
        return neg ? -res : res;
    }

    [[nodiscard]] constexpr auto erf(float x) noexcept -> float
    {
        return static_cast<float>(std::erf(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto erfc(double x) noexcept -> double
    {
        return 1.0 - std::erf(x);
    }

    [[nodiscard]] constexpr auto erfc(float x) noexcept -> float
    {
        return static_cast<float>(std::erfc(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto lgamma(double x) noexcept -> double
    {
        if (x <= 0.0 && x == std::floor(x))
        {
            return __builtin_huge_val();
        }
        if (x < 0.5)
        {
            double const s = fabs(std::sin(luna::math::detail::pi * x));
            return std::log(luna::math::detail::pi / s) - std::lgamma(1.0 - x);
        }
        double const z = x - 1.0;
        double a = 0.99999999999980993;
        a += 676.5203681218851 / (z + 1.0);
        a += -1259.1392167224028 / (z + 2.0);
        a += 771.32342877765313 / (z + 3.0);
        a += -176.61502916214059 / (z + 4.0);
        a += 12.507343278686905 / (z + 5.0);
        a += -0.13857109526572012 / (z + 6.0);
        a += 9.9843695780195716e-6 / (z + 7.0);
        a += 1.5056327351493116e-7 / (z + 8.0);
        double const t = z + 7.5;
        return 0.5 * std::log(2.0 * luna::math::detail::pi)
            + (z + 0.5) * std::log(t)
            - t
            + std::log(a);
    }

    [[nodiscard]] constexpr auto tgamma(double x) noexcept -> double
    {
        if (x < 0.5)
        {
            return luna::math::detail::pi / (std::sin(luna::math::detail::pi * x) * std::tgamma(1.0 - x));
        }
        return std::exp(std::lgamma(x));
    }

    [[nodiscard]] constexpr auto tgamma(float x) noexcept -> float
    {
        return static_cast<float>(std::tgamma(static_cast<double>(x)));
    }

    [[nodiscard]] constexpr auto lgamma(float x) noexcept -> float
    {
        return static_cast<float>(std::lgamma(static_cast<double>(x)));
    }

    template <typename t = double>
    class complex
    {
      public:

        using value_type = t;

        constexpr complex(t re = t(), t im = t()) noexcept
            : re_(re)
            , im_(im)
        {
        }

        template <typename u>
        constexpr complex(complex<u> const& other) noexcept
            : re_(static_cast<t>(other.real()))
            , im_(static_cast<t>(other.imag()))
        {
        }

        [[nodiscard]] constexpr auto real() const noexcept -> t
        {
            return re_;
        }

        [[nodiscard]] constexpr auto imag() const noexcept -> t
        {
            return im_;
        }

        constexpr void real(t val) noexcept
        {
            re_ = val;
        }

        constexpr void imag(t val) noexcept
        {
            im_ = val;
        }

        constexpr auto operator=(t val) noexcept -> complex&
        {
            re_ = val;
            im_ = t();
            return *this;
        }

        constexpr auto operator+=(t val) noexcept -> complex&
        {
            re_ += val;
            return *this;
        }

        constexpr auto operator-=(t val) noexcept -> complex&
        {
            re_ -= val;
            return *this;
        }

        constexpr auto operator*=(t val) noexcept -> complex&
        {
            re_ *= val;
            im_ *= val;
            return *this;
        }

        constexpr auto operator/=(t val) noexcept -> complex&
        {
            re_ /= val;
            im_ /= val;
            return *this;
        }

        template <typename u>
        constexpr auto operator+=(complex<u> const& rhs) noexcept -> complex&
        {
            re_ += static_cast<t>(rhs.real());
            im_ += static_cast<t>(rhs.imag());
            return *this;
        }

        template <typename u>
        constexpr auto operator-=(complex<u> const& rhs) noexcept -> complex&
        {
            re_ -= static_cast<t>(rhs.real());
            im_ -= static_cast<t>(rhs.imag());
            return *this;
        }

        template <typename u>
        constexpr auto operator*=(complex<u> const& rhs) noexcept -> complex&
        {
            t const r = static_cast<t>(rhs.real());
            t const i = static_cast<t>(rhs.imag());
            t const nr = (re_ * r) - (im_ * i);
            t const ni = (re_ * i) + (im_ * r);
            re_ = nr;
            im_ = ni;
            return *this;
        }

        template <typename u>
        constexpr auto operator/=(complex<u> const& rhs) noexcept -> complex&
        {
            t const r = static_cast<t>(rhs.real());
            t const i = static_cast<t>(rhs.imag());
            t const d = (r * r) + (i * i);
            t const nr = ((re_ * r) + (im_ * i)) / d;
            t const ni = ((im_ * r) - (re_ * i)) / d;
            re_ = nr;
            im_ = ni;
            return *this;
        }

        template <size_t idx>
        friend constexpr auto get(complex& z) noexcept -> t&
        {
            if constexpr (idx == 0u)
            {
                return z.re_;
            }
            else
            {
                return z.im_;
            }
        }

        template <size_t idx>
        friend constexpr auto get(complex const& z) noexcept -> t const&
        {
            if constexpr (idx == 0u)
            {
                return z.re_;
            }
            else
            {
                return z.im_;
            }
        }

        template <size_t idx>
        friend constexpr auto get(complex&& z) noexcept -> t&&
        {
            if constexpr (idx == 0u)
            {
                return move(z.re_);
            }
            else
            {
                return move(z.im_);
            }
        }

      private:

        t re_;
        t im_;
    };

    template <typename t>
    struct tuple_size<complex<t>> : integral_constant<size_t, 2u>
    {
    };

    template <size_t idx, typename t>
        requires (idx < 2u)
    struct tuple_element<idx, complex<t>>
    {
        using type = t;
    };

    template <typename t>
    [[nodiscard]] constexpr auto operator+(complex<t> const& a) noexcept -> complex<t>
    {
        return a;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator-(complex<t> const& a) noexcept -> complex<t>
    {
        return complex<t>(-a.real(), -a.imag());
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator+(complex<t> a, complex<t> const& b) noexcept -> complex<t>
    {
        return a += b;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator+(complex<t> a, t const& b) noexcept -> complex<t>
    {
        return a += b;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator+(t const& a, complex<t> const& b) noexcept -> complex<t>
    {
        return complex<t>(a + b.real(), b.imag());
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator-(complex<t> a, complex<t> const& b) noexcept -> complex<t>
    {
        return a -= b;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator-(complex<t> a, t const& b) noexcept -> complex<t>
    {
        return a -= b;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator-(t const& a, complex<t> const& b) noexcept -> complex<t>
    {
        return complex<t>(a - b.real(), -b.imag());
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator*(complex<t> a, complex<t> const& b) noexcept -> complex<t>
    {
        return a *= b;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator*(complex<t> a, t const& b) noexcept -> complex<t>
    {
        return a *= b;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator*(t const& a, complex<t> b) noexcept -> complex<t>
    {
        return b *= a;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator/(complex<t> a, complex<t> const& b) noexcept -> complex<t>
    {
        return a /= b;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator/(complex<t> a, t const& b) noexcept -> complex<t>
    {
        return a /= b;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator/(t const& a, complex<t> const& b) noexcept -> complex<t>
    {
        return complex<t>(a) /= b;
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator==(complex<t> const& a, complex<t> const& b) noexcept -> bool
    {
        return a.real() == b.real() && a.imag() == b.imag();
    }

    template <typename t>
    [[nodiscard]] constexpr auto operator!=(complex<t> const& a, complex<t> const& b) noexcept -> bool
    {
        return !(a == b);
    }

    template <typename t>
    [[nodiscard]] constexpr auto real(complex<t> const& z) noexcept -> t
    {
        return z.real();
    }

    template <typename t>
    [[nodiscard]] constexpr auto imag(complex<t> const& z) noexcept -> t
    {
        return z.imag();
    }

    template <typename t>
    [[nodiscard]] constexpr auto norm(complex<t> const& z) noexcept -> t
    {
        return (z.real() * z.real()) + (z.imag() * z.imag());
    }

    template <typename t>
    [[nodiscard]] constexpr auto abs(complex<t> const& z) noexcept -> t
    {
        return static_cast<t>(std::hypot(
            static_cast<double>(z.real()),
            static_cast<double>(z.imag())
        ));
    }

    template <typename t>
    [[nodiscard]] constexpr auto arg(complex<t> const& z) noexcept -> t
    {
        return static_cast<t>(std::atan2(
            static_cast<double>(z.imag()),
            static_cast<double>(z.real())
        ));
    }

    template <typename t>
    [[nodiscard]] constexpr auto conj(complex<t> const& z) noexcept -> complex<t>
    {
        return complex<t>(z.real(), -z.imag());
    }

    template <typename t>
    [[nodiscard]] constexpr auto polar(t const& rho, t const& theta = t()) noexcept -> complex<t>
    {
        return complex<t>(
            static_cast<t>(rho * std::cos(static_cast<double>(theta))),
            static_cast<t>(rho * std::sin(static_cast<double>(theta)))
        );
    }

    template <typename t>
    [[nodiscard]] constexpr auto exp(complex<t> const& z) noexcept -> complex<t>
    {
        t const e = static_cast<t>(std::exp(static_cast<double>(z.real())));
        return complex<t>(
            static_cast<t>(e * std::cos(static_cast<double>(z.imag()))),
            static_cast<t>(e * std::sin(static_cast<double>(z.imag())))
        );
    }

    template <typename t>
    [[nodiscard]] constexpr auto log(complex<t> const& z) noexcept -> complex<t>
    {
        return complex<t>(
            static_cast<t>(std::log(static_cast<double>(std::abs(z)))),
            std::arg(z)
        );
    }

    template <typename t>
    [[nodiscard]] constexpr auto sqrt(complex<t> const& z) noexcept -> complex<t>
    {
        t const r = std::abs(z);
        if (r == t(0))
        {
            return complex<t>(t(0), t(0));
        }
        t const u = static_cast<t>(std::sqrt(static_cast<double>((r + z.real()) * t(0.5))));
        t const v = static_cast<t>(std::sqrt(static_cast<double>((r - z.real()) * t(0.5))));
        return complex<t>(u, z.imag() < t(0) ? -v : v);
    }

    template <typename t>
    [[nodiscard]] constexpr auto sin(complex<t> const& z) noexcept -> complex<t>
    {
        return complex<t>(
            static_cast<t>(std::sin(static_cast<double>(z.real()))
                * std::cosh(static_cast<double>(z.imag()))),
            static_cast<t>(std::cos(static_cast<double>(z.real()))
                * std::sinh(static_cast<double>(z.imag())))
        );
    }

    template <typename t>
    [[nodiscard]] constexpr auto cos(complex<t> const& z) noexcept -> complex<t>
    {
        return complex<t>(
            static_cast<t>(std::cos(static_cast<double>(z.real()))
                * std::cosh(static_cast<double>(z.imag()))),
            static_cast<t>(-std::sin(static_cast<double>(z.real()))
                * std::sinh(static_cast<double>(z.imag())))
        );
    }

    template <typename char_t, typename traits_t, typename t>
    auto operator<<(basic_ostream<char_t, traits_t>& os, complex<t> const& z)
        -> basic_ostream<char_t, traits_t>&
    {
        return os << '(' << z.real() << ',' << z.imag() << ')';
    }

    class slice
    {
      public:

        constexpr slice() noexcept = default;

        constexpr slice(size_t start, size_t len, size_t stride) noexcept
            : start_(start)
            , size_(len)
            , stride_(stride)
        {
        }

        [[nodiscard]] constexpr auto start() const noexcept -> size_t
        {
            return start_;
        }

        [[nodiscard]] constexpr auto size() const noexcept -> size_t
        {
            return size_;
        }

        [[nodiscard]] constexpr auto stride() const noexcept -> size_t
        {
            return stride_;
        }

      private:

        size_t start_ = 0u;
        size_t size_ = 0u;
        size_t stride_ = 0u;
    };

    template <typename t>
    class valarray;

    template <typename t>
    class slice_array
    {
      public:

        using value_type = t;

        void operator=(t const& val) const
        {
            for (size_t i = 0u; i < size_; ++i)
            {
                ptr_[i * stride_] = val;
            }
        }

        void operator=(valarray<t> const& rhs) const;

        slice_array(slice_array const&) = default;

      private:

        friend class valarray<t>;

        slice_array(t* ptr, size_t sz, size_t stride) noexcept
            : ptr_(ptr)
            , size_(sz)
            , stride_(stride)
        {
        }

        t* ptr_ = nullptr;
        size_t size_ = 0u;
        size_t stride_ = 0u;
    };

    template <typename t>
    class valarray
    {
      public:

        using value_type = t;

        valarray() noexcept = default;

        explicit valarray(size_t count)
            : size_(count)
        {
            if (size_ > 0u)
            {
                data_ = new t[size_]();
            }
        }

        valarray(t const& val, size_t count)
            : size_(count)
        {
            if (size_ > 0u)
            {
                data_ = new t[size_];
                for (size_t i = 0u; i < size_; ++i)
                {
                    data_[i] = val;
                }
            }
        }

        valarray(t const* vals, size_t count)
            : size_(count)
        {
            if (size_ > 0u)
            {
                data_ = new t[size_];
                for (size_t i = 0u; i < size_; ++i)
                {
                    data_[i] = vals[i];
                }
            }
        }

        valarray(initializer_list<t> il)
            : size_(il.size())
        {
            if (size_ > 0u)
            {
                data_ = new t[size_];
                size_t i = 0u;
                for (t const& v : il)
                {
                    data_[i++] = v;
                }
            }
        }

        valarray(valarray const& other)
            : size_(other.size_)
        {
            if (size_ > 0u)
            {
                data_ = new t[size_];
                for (size_t i = 0u; i < size_; ++i)
                {
                    data_[i] = other.data_[i];
                }
            }
        }

        valarray(valarray&& other) noexcept
            : data_(exchange(other.data_, nullptr))
            , size_(exchange(other.size_, 0u))
        {
        }

        ~valarray()
        {
            delete[] data_;
        }

        auto operator=(valarray const& other) -> valarray&
        {
            if (this != &other)
            {
                valarray tmp(other);
                swap(data_, tmp.data_);
                swap(size_, tmp.size_);
            }
            return *this;
        }

        auto operator=(valarray&& other) noexcept -> valarray&
        {
            if (this != &other)
            {
                delete[] data_;
                data_ = exchange(other.data_, nullptr);
                size_ = exchange(other.size_, 0u);
            }
            return *this;
        }

        auto operator=(t const& val) -> valarray&
        {
            for (size_t i = 0u; i < size_; ++i)
            {
                data_[i] = val;
            }
            return *this;
        }

        [[nodiscard]] auto operator[](size_t i) const -> t
        {
            return data_[i];
        }

        [[nodiscard]] auto operator[](size_t i) -> t&
        {
            return data_[i];
        }

        [[nodiscard]] auto operator[](slice s) const -> valarray
        {
            valarray out(s.size());
            for (size_t i = 0u; i < s.size(); ++i)
            {
                out.data_[i] = data_[s.start() + (i * s.stride())];
            }
            return out;
        }

        [[nodiscard]] auto operator[](slice s) -> slice_array<t>
        {
            return slice_array<t>(data_ + s.start(), s.size(), s.stride());
        }

        [[nodiscard]] auto size() const noexcept -> size_t
        {
            return size_;
        }

        void resize(size_t new_size, t val = t())
        {
            delete[] data_;
            size_ = new_size;
            data_ = size_ > 0u ? new t[size_] : nullptr;
            for (size_t i = 0u; i < size_; ++i)
            {
                data_[i] = val;
            }
        }

        [[nodiscard]] auto sum() const -> t
        {
            t acc = t();
            for (size_t i = 0u; i < size_; ++i)
            {
                acc += data_[i];
            }
            return acc;
        }

        [[nodiscard]] auto min() const -> t
        {
            t best = data_[0u];
            for (size_t i = 1u; i < size_; ++i)
            {
                if (data_[i] < best)
                {
                    best = data_[i];
                }
            }
            return best;
        }

        [[nodiscard]] auto max() const -> t
        {
            t best = data_[0u];
            for (size_t i = 1u; i < size_; ++i)
            {
                if (best < data_[i])
                {
                    best = data_[i];
                }
            }
            return best;
        }

        [[nodiscard]] auto operator+() const -> valarray
        {
            return *this;
        }

        [[nodiscard]] auto operator-() const -> valarray
        {
            valarray out(size_);
            for (size_t i = 0u; i < size_; ++i)
            {
                out.data_[i] = -data_[i];
            }
            return out;
        }

        auto operator+=(valarray const& rhs) -> valarray&
        {
            for (size_t i = 0u; i < size_; ++i)
            {
                data_[i] += rhs.data_[i];
            }
            return *this;
        }

        auto operator-=(valarray const& rhs) -> valarray&
        {
            for (size_t i = 0u; i < size_; ++i)
            {
                data_[i] -= rhs.data_[i];
            }
            return *this;
        }

        auto operator*=(valarray const& rhs) -> valarray&
        {
            for (size_t i = 0u; i < size_; ++i)
            {
                data_[i] *= rhs.data_[i];
            }
            return *this;
        }

        auto operator/=(valarray const& rhs) -> valarray&
        {
            for (size_t i = 0u; i < size_; ++i)
            {
                data_[i] /= rhs.data_[i];
            }
            return *this;
        }

        template <typename fn_t>
        [[nodiscard]] auto apply(fn_t fn) const -> valarray
        {
            valarray out(size_);
            for (size_t i = 0u; i < size_; ++i)
            {
                out.data_[i] = fn(data_[i]);
            }
            return out;
        }

        [[nodiscard]] auto begin() noexcept -> t*
        {
            return data_;
        }

        [[nodiscard]] auto end() noexcept -> t*
        {
            return data_ + size_;
        }

        [[nodiscard]] auto begin() const noexcept -> t const*
        {
            return data_;
        }

        [[nodiscard]] auto end() const noexcept -> t const*
        {
            return data_ + size_;
        }

      private:

        t* data_ = nullptr;
        size_t size_ = 0u;
    };

    template <typename t>
    void slice_array<t>::operator=(valarray<t> const& rhs) const
    {
        for (size_t i = 0u; i < size_; ++i)
        {
            ptr_[i * stride_] = rhs[i];
        }
    }

    template <typename t>
    [[nodiscard]] auto operator+(valarray<t> a, valarray<t> const& b) -> valarray<t>
    {
        return a += b;
    }

    template <typename t>
    [[nodiscard]] auto operator-(valarray<t> a, valarray<t> const& b) -> valarray<t>
    {
        return a -= b;
    }

    template <typename t>
    [[nodiscard]] auto operator*(valarray<t> a, valarray<t> const& b) -> valarray<t>
    {
        return a *= b;
    }

    template <typename t>
    [[nodiscard]] auto operator/(valarray<t> a, valarray<t> const& b) -> valarray<t>
    {
        return a /= b;
    }

    template <typename t>
    [[nodiscard]] auto begin(valarray<t>& v) noexcept -> t*
    {
        return v.begin();
    }

    template <typename t>
    [[nodiscard]] auto end(valarray<t>& v) noexcept -> t*
    {
        return v.end();
    }

    template <typename t>
    [[nodiscard]] auto begin(valarray<t> const& v) noexcept -> t const*
    {
        return v.begin();
    }

    template <typename t>
    [[nodiscard]] auto end(valarray<t> const& v) noexcept -> t const*
    {
        return v.end();
    }

    class seed_seq
    {
      public:

        using result_type = uint32_t;

        seed_seq() noexcept = default;

        template <typename in_it>
        seed_seq(in_it first, in_it last)
        {
            size_t cnt = 0u;
            for (in_it it = first; it != last; ++it)
            {
                ++cnt;
            }
            if (cnt > 0u)
            {
                vals_ = new uint32_t[cnt];
                len_ = cnt;
                size_t i = 0u;
                for (in_it it = first; it != last; ++it)
                {
                    vals_[i++] = static_cast<uint32_t>(*it);
                }
            }
        }

        seed_seq(initializer_list<uint32_t> il)
            : seed_seq(il.begin(), il.end())
        {
        }

        seed_seq(seed_seq const&) = delete;
        auto operator=(seed_seq const&) -> seed_seq& = delete;

        ~seed_seq()
        {
            delete[] vals_;
        }

        template <typename rand_it>
        void generate(rand_it first, rand_it last) const
        {
            if (first == last)
            {
                return;
            }
            size_t const n = static_cast<size_t>(last - first);
            for (size_t k = 0u; k < n; ++k)
            {
                uint32_t v = len_ > 0u ? vals_[k % len_] : 0x8b8b8b8bu;
                v ^= static_cast<uint32_t>(k * 0x9e3779b9u);
                v *= 0x85ebca6bu;
                v ^= v >> 13u;
                first[static_cast<ptrdiff_t>(k)] = v;
            }
        }

        [[nodiscard]] auto size() const noexcept -> size_t
        {
            return len_;
        }

      private:

        uint32_t* vals_ = nullptr;
        size_t len_ = 0u;
    };

    template <typename uint_t, uint_t a, uint_t c, uint_t m>
    class linear_congruential_engine
    {
      public:

        using result_type = uint_t;

        static constexpr uint_t multiplier = a;
        static constexpr uint_t increment = c;
        static constexpr uint_t modulus = m;
        static constexpr uint_t default_seed = 1u;

        static constexpr auto min() noexcept -> result_type
        {
            return c == 0u ? uint_t(1) : uint_t(0);
        }

        static constexpr auto max() noexcept -> result_type
        {
            return m - uint_t(1);
        }

        constexpr linear_congruential_engine() noexcept
        {
            seed(default_seed);
        }

        constexpr explicit linear_congruential_engine(result_type s) noexcept
        {
            seed(s);
        }

        constexpr void seed(result_type s = default_seed) noexcept
        {
            if (c == 0u && (s % m) == 0u)
            {
                state_ = 1u;
            }
            else
            {
                state_ = s % m;
            }
        }

        constexpr auto operator()() noexcept -> result_type
        {
            uint64_t const prod = (static_cast<uint64_t>(a) * state_) + c;
            state_ = static_cast<uint_t>(prod % m);
            return state_;
        }

        constexpr void discard(unsigned long long z) noexcept
        {
            for (unsigned long long i = 0ull; i < z; ++i)
            {
                (void)(*this)();
            }
        }

        friend constexpr auto operator==(
            linear_congruential_engine const& x,
            linear_congruential_engine const& y
        ) noexcept -> bool
        {
            return x.state_ == y.state_;
        }

        template <typename char_t, typename traits_t>
        friend auto operator<<(
            basic_ostream<char_t, traits_t>& os,
            linear_congruential_engine const& e
        ) -> basic_ostream<char_t, traits_t>&
        {
            return os << e.state_;
        }

        template <typename char_t, typename traits_t>
        friend auto operator>>(
            basic_istream<char_t, traits_t>& is,
            linear_congruential_engine& e
        ) -> basic_istream<char_t, traits_t>&
        {
            return is >> e.state_;
        }

      private:

        result_type state_ = default_seed;
    };

    using minstd_rand0 = linear_congruential_engine<uint_fast32_t, 16807u, 0u, 2147483647u>;
    using minstd_rand = linear_congruential_engine<uint_fast32_t, 48271u, 0u, 2147483647u>;

    template <
        typename uint_t,
        size_t w,
        size_t n,
        size_t m,
        size_t r,
        uint_t a,
        size_t u,
        uint_t d,
        size_t s,
        uint_t b,
        size_t t,
        uint_t c,
        size_t l,
        uint_t f
    >
    class mersenne_twister_engine
    {
      public:

        using result_type = uint_t;

        static constexpr size_t word_size = w;
        static constexpr size_t state_size = n;
        static constexpr size_t shift_size = m;
        static constexpr size_t mask_bits = r;
        static constexpr uint_t xor_mask = a;
        static constexpr size_t tempering_u = u;
        static constexpr uint_t tempering_d = d;
        static constexpr size_t tempering_s = s;
        static constexpr uint_t tempering_b = b;
        static constexpr size_t tempering_t = t;
        static constexpr uint_t tempering_c = c;
        static constexpr size_t tempering_l = l;
        static constexpr uint_t initialization_multiplier = f;
        static constexpr result_type default_seed = 5489u;

        static constexpr auto min() noexcept -> result_type
        {
            return result_type(0);
        }

        static constexpr auto max() noexcept -> result_type
        {
            if constexpr (w >= sizeof(result_type) * 8u)
            {
                return ~result_type(0);
            }
            else
            {
                return (result_type(1) << w) - result_type(1);
            }
        }

        constexpr mersenne_twister_engine() noexcept
            : state_()
        {
            seed(default_seed);
        }

        constexpr explicit mersenne_twister_engine(result_type val) noexcept
            : state_()
        {
            seed(val);
        }

        constexpr void seed(result_type val = default_seed) noexcept
        {
            result_type const mask = max();
            state_[0u] = val & mask;
            for (size_t i = 1u; i < n; ++i)
            {
                result_type const prev = state_[i - 1u];
                state_[i] = ((f * (prev ^ (prev >> (w - 2u)))) + static_cast<result_type>(i)) & mask;
            }
            idx_ = n;
        }

        constexpr auto operator()() noexcept -> result_type
        {
            if (idx_ >= n)
            {
                twist();
            }
            result_type y = state_[idx_++];
            y ^= (y >> u) & d;
            y ^= (y << s) & b;
            y ^= (y << t) & c;
            y ^= (y >> l);
            return y & max();
        }

        constexpr void discard(unsigned long long z) noexcept
        {
            for (unsigned long long i = 0ull; i < z; ++i)
            {
                (void)(*this)();
            }
        }

        friend constexpr auto operator==(
            mersenne_twister_engine const& x,
            mersenne_twister_engine const& y
        ) noexcept -> bool
        {
            if (x.idx_ != y.idx_)
            {
                return false;
            }
            for (size_t i = 0u; i < n; ++i)
            {
                if (x.state_[i] != y.state_[i])
                {
                    return false;
                }
            }
            return true;
        }

        template <typename char_t, typename traits_t>
        friend auto operator<<(
            basic_ostream<char_t, traits_t>& os,
            mersenne_twister_engine const& e
        ) -> basic_ostream<char_t, traits_t>&
        {
            for (size_t i = 0u; i < n; ++i)
            {
                if (i > 0u)
                {
                    os << ' ';
                }
                os << e.state_[i];
            }
            os << ' ' << e.idx_;
            return os;
        }

        template <typename char_t, typename traits_t>
        friend auto operator>>(
            basic_istream<char_t, traits_t>& is,
            mersenne_twister_engine& e
        ) -> basic_istream<char_t, traits_t>&
        {
            for (size_t i = 0u; i < n; ++i)
            {
                is >> e.state_[i];
            }
            is >> e.idx_;
            return is;
        }

      private:

        constexpr void twist() noexcept
        {
            result_type const lower_mask = (r < w) ? ((result_type(1) << r) - result_type(1)) : max();
            result_type const upper_mask = (~lower_mask) & max();
            for (size_t i = 0u; i < n; ++i)
            {
                result_type const x = (state_[i] & upper_mask)
                    | (state_[(i + 1u) % n] & lower_mask);
                result_type x_a = x >> 1u;
                if ((x & result_type(1)) != result_type(0))
                {
                    x_a ^= a;
                }
                state_[i] = state_[(i + m) % n] ^ x_a;
            }
            idx_ = 0u;
        }

        result_type state_[n];
        size_t idx_ = n;
    };

    using mt19937 = mersenne_twister_engine<
        uint_fast32_t,
        32u,
        624u,
        397u,
        31u,
        0x9908b0dfu,
        11u,
        0xffffffffu,
        7u,
        0x9d2c5680u,
        15u,
        0xefc60000u,
        18u,
        1812433253u
    >;

    using mt19937_64 = mersenne_twister_engine<
        uint_fast64_t,
        64u,
        312u,
        156u,
        31u,
        0xb5026f5aa96619e9ull,
        29u,
        0x5555555555555555ull,
        17u,
        0x71d67fffeda60000ull,
        37u,
        0xfff7eee000000000ull,
        43u,
        6364136223846793005ull
    >;

    template <typename uint_t, size_t w, size_t s, size_t r>
    class subtract_with_carry_engine
    {
      public:

        using result_type = uint_t;

        static constexpr size_t word_size = w;
        static constexpr size_t short_lag = s;
        static constexpr size_t long_lag = r;
        static constexpr result_type default_seed = 19780503u;

        static constexpr auto min() noexcept -> result_type
        {
            return result_type(0);
        }

        static constexpr auto max() noexcept -> result_type
        {
            if constexpr (w >= sizeof(result_type) * 8u)
            {
                return ~result_type(0);
            }
            else
            {
                return (result_type(1) << w) - result_type(1);
            }
        }

        constexpr subtract_with_carry_engine() noexcept
            : state_()
        {
            seed(default_seed);
        }

        constexpr explicit subtract_with_carry_engine(result_type val) noexcept
            : state_()
        {
            seed(val);
        }

        constexpr void seed(result_type val = default_seed) noexcept
        {
            linear_congruential_engine<uint32_t, 40014u, 0u, 2147483563u> lcg(
                val == 0u ? static_cast<uint32_t>(default_seed) : static_cast<uint32_t>(val)
            );
            result_type const mod = max() + result_type(1);
            for (size_t i = 0u; i < r; ++i)
            {
                state_[i] = static_cast<result_type>(lcg()) & max();
            }
            (void)mod;
            carry_ = (state_[r - 1u] == 0u) ? 1u : 0u;
            idx_ = 0u;
        }

        constexpr auto operator()() noexcept -> result_type
        {
            size_t const i_s = (idx_ + r - s) % r;
            size_t const i_r = idx_;
            result_type const xs = state_[i_s];
            result_type const xr = state_[i_r];
            result_type res = result_type(0);
            if (xs >= xr + carry_)
            {
                res = xs - xr - carry_;
                carry_ = 0u;
            }
            else
            {
                res = (max() - xr - carry_ + result_type(1)) + xs;
                carry_ = 1u;
            }
            res &= max();
            state_[idx_] = res;
            idx_ = (idx_ + 1u) % r;
            return res;
        }

        constexpr void discard(unsigned long long z) noexcept
        {
            for (unsigned long long i = 0ull; i < z; ++i)
            {
                (void)(*this)();
            }
        }

        friend constexpr auto operator==(
            subtract_with_carry_engine const& x,
            subtract_with_carry_engine const& y
        ) noexcept -> bool
        {
            if (x.carry_ != y.carry_ || x.idx_ != y.idx_)
            {
                return false;
            }
            for (size_t i = 0u; i < r; ++i)
            {
                if (x.state_[i] != y.state_[i])
                {
                    return false;
                }
            }
            return true;
        }

      private:

        result_type state_[r];
        result_type carry_ = 0u;
        size_t idx_ = 0u;
    };

    using ranlux24_base = subtract_with_carry_engine<uint_fast32_t, 24u, 10u, 24u>;
    using ranlux48_base = subtract_with_carry_engine<uint_fast64_t, 48u, 5u, 12u>;

    template <typename engine_t, size_t p, size_t r>
    class discard_block_engine
    {
      public:

        using result_type = typename engine_t::result_type;

        static constexpr size_t block_size = p;
        static constexpr size_t used_block = r;

        static constexpr auto min() noexcept -> result_type
        {
            return engine_t::min();
        }

        static constexpr auto max() noexcept -> result_type
        {
            return engine_t::max();
        }

        constexpr discard_block_engine() noexcept = default;

        constexpr explicit discard_block_engine(result_type s) noexcept
            : eng_(s)
        {
        }

        constexpr explicit discard_block_engine(engine_t const& e) noexcept
            : eng_(e)
        {
        }

        constexpr void seed(result_type s) noexcept
        {
            eng_.seed(s);
            n_ = 0u;
        }

        constexpr auto operator()() noexcept -> result_type
        {
            if (n_ >= r)
            {
                eng_.discard(p - r);
                n_ = 0u;
            }
            ++n_;
            return eng_();
        }

        constexpr void discard(unsigned long long z) noexcept
        {
            for (unsigned long long i = 0ull; i < z; ++i)
            {
                (void)(*this)();
            }
        }

        [[nodiscard]] constexpr auto base() const noexcept -> engine_t const&
        {
            return eng_;
        }

        friend constexpr auto operator==(
            discard_block_engine const& x,
            discard_block_engine const& y
        ) noexcept -> bool
        {
            return x.eng_ == y.eng_ && x.n_ == y.n_;
        }

      private:

        engine_t eng_;
        size_t n_ = 0u;
    };

    using ranlux24 = discard_block_engine<ranlux24_base, 223u, 23u>;
    using ranlux48 = discard_block_engine<ranlux48_base, 389u, 11u>;

    template <typename engine_t, size_t w, typename uint_t>
    class independent_bits_engine
    {
      public:

        using result_type = uint_t;

        static constexpr auto min() noexcept -> result_type
        {
            return result_type(0);
        }

        static constexpr auto max() noexcept -> result_type
        {
            if constexpr (w >= sizeof(result_type) * 8u)
            {
                return ~result_type(0);
            }
            else
            {
                return (result_type(1) << w) - result_type(1);
            }
        }

        constexpr independent_bits_engine() noexcept = default;

        constexpr explicit independent_bits_engine(result_type s) noexcept
            : eng_(static_cast<typename engine_t::result_type>(s))
        {
        }

        constexpr explicit independent_bits_engine(engine_t const& e) noexcept
            : eng_(e)
        {
        }

        constexpr void seed(result_type s) noexcept
        {
            eng_.seed(static_cast<typename engine_t::result_type>(s));
        }

        constexpr auto operator()() noexcept -> result_type
        {
            result_type res = result_type(0);
            size_t generated = 0u;
            while (generated < w)
            {
                typename engine_t::result_type const r = eng_();
                res = (res << 1u) | static_cast<result_type>(r & 1u);
                ++generated;
            }
            return res & max();
        }

        constexpr void discard(unsigned long long z) noexcept
        {
            for (unsigned long long i = 0ull; i < z; ++i)
            {
                (void)(*this)();
            }
        }

        [[nodiscard]] constexpr auto base() const noexcept -> engine_t const&
        {
            return eng_;
        }

      private:

        engine_t eng_;
    };

    template <typename engine_t, size_t k>
    class shuffle_order_engine
    {
      public:

        using result_type = typename engine_t::result_type;

        static constexpr size_t table_size = k;

        static constexpr auto min() noexcept -> result_type
        {
            return engine_t::min();
        }

        static constexpr auto max() noexcept -> result_type
        {
            return engine_t::max();
        }

        constexpr shuffle_order_engine() noexcept
            : v_()
        {
            init();
        }

        constexpr explicit shuffle_order_engine(result_type s) noexcept
            : eng_(s)
            , v_()
        {
            init();
        }

        constexpr void seed(result_type s) noexcept
        {
            eng_.seed(s);
            init();
        }

        constexpr auto operator()() noexcept -> result_type
        {
            result_type const r = eng_.max() - eng_.min();
            size_t const j = static_cast<size_t>(
                (static_cast<uint64_t>(y_ - eng_.min()) * k) / (static_cast<uint64_t>(r) + 1ull)
            );
            y_ = v_[j];
            v_[j] = eng_();
            return y_;
        }

        constexpr void discard(unsigned long long z) noexcept
        {
            for (unsigned long long i = 0ull; i < z; ++i)
            {
                (void)(*this)();
            }
        }

        [[nodiscard]] constexpr auto base() const noexcept -> engine_t const&
        {
            return eng_;
        }

        friend constexpr auto operator==(
            shuffle_order_engine const& x,
            shuffle_order_engine const& y
        ) noexcept -> bool
        {
            return x.eng_ == y.eng_ && x.y_ == y.y_;
        }

      private:

        constexpr void init() noexcept
        {
            for (size_t i = 0u; i < k; ++i)
            {
                v_[i] = eng_();
            }
            y_ = eng_();
        }

        engine_t eng_;
        result_type v_[k];
        result_type y_ = result_type(0);
    };

    using knuth_b = shuffle_order_engine<minstd_rand0, 256u>;

    template <typename uint_t, size_t w, size_t n, size_t r, uint_t... consts>
    class philox_engine
    {
      public:

        using result_type = uint_t;

        static constexpr size_t word_size = w;
        static constexpr size_t word_count = n;
        static constexpr size_t round_count = r;
        static constexpr result_type default_seed = 20111115u;

        static constexpr auto min() noexcept -> result_type
        {
            return result_type(0);
        }

        static constexpr auto max() noexcept -> result_type
        {
            if constexpr (w >= sizeof(result_type) * 8u)
            {
                return ~result_type(0);
            }
            else
            {
                return (result_type(1) << w) - result_type(1);
            }
        }

        constexpr philox_engine() noexcept
            : x_()
            , k_()
            , y_()
        {
            seed(default_seed);
        }

        constexpr explicit philox_engine(result_type val) noexcept
            : x_()
            , k_()
            , y_()
        {
            seed(val);
        }

        constexpr void seed(result_type val = default_seed) noexcept
        {
            for (size_t i = 0u; i < n; ++i)
            {
                x_[i] = result_type(0);
            }
            for (size_t i = 0u; i < n / 2u; ++i)
            {
                k_[i] = result_type(0);
            }
            k_[0u] = val;
            pos_ = n;
        }

        constexpr auto operator()() noexcept -> result_type
        {
            if (pos_ >= n)
            {
                generate_block();
                increment_counter();
                pos_ = 0u;
            }
            return y_[pos_++];
        }

        constexpr void discard(unsigned long long z) noexcept
        {
            for (unsigned long long i = 0ull; i < z; ++i)
            {
                (void)(*this)();
            }
        }

        friend constexpr auto operator==(
            philox_engine const& a,
            philox_engine const& b
        ) noexcept -> bool
        {
            if (a.pos_ != b.pos_)
            {
                return false;
            }
            for (size_t i = 0u; i < n; ++i)
            {
                if (a.x_[i] != b.x_[i] || a.y_[i] != b.y_[i])
                {
                    return false;
                }
            }
            return true;
        }

      private:

        constexpr void increment_counter() noexcept
        {
            for (size_t i = 0u; i < n; ++i)
            {
                ++x_[i];
                if (x_[i] != result_type(0))
                {
                    break;
                }
            }
        }

        constexpr void generate_block() noexcept
        {
            result_type const c_arr[sizeof...(consts) > 0u ? sizeof...(consts) : 1u] =
            {
                consts...
            };
            result_type ctr[n];
            result_type key[n / 2u];
            for (size_t i = 0u; i < n; ++i)
            {
                ctr[i] = x_[i];
            }
            for (size_t i = 0u; i < n / 2u; ++i)
            {
                key[i] = k_[i];
            }
            for (size_t round = 0u; round < r; ++round)
            {
                if constexpr (n == 4u && sizeof(result_type) == 4u)
                {
                    uint64_t const m0 = 0xd2511f53ull;
                    uint64_t const m1 = 0xcd9e8d57ull;
                    uint64_t const p0 = m0 * ctr[0u];
                    uint64_t const p1 = m1 * ctr[2u];
                    uint32_t const hi0 = static_cast<uint32_t>(p0 >> 32u);
                    uint32_t const lo0 = static_cast<uint32_t>(p0);
                    uint32_t const hi1 = static_cast<uint32_t>(p1 >> 32u);
                    uint32_t const lo1 = static_cast<uint32_t>(p1);
                    ctr[0u] = hi1 ^ ctr[1u] ^ key[0u];
                    ctr[1u] = lo1;
                    ctr[2u] = hi0 ^ ctr[3u] ^ key[1u];
                    ctr[3u] = lo0;
                    key[0u] += c_arr[1u];
                    key[1u] += c_arr[3u];
                }
                else
                {
                    for (size_t i = 0u; i < n; ++i)
                    {
                        ctr[i] ^= key[i % (n / 2u)] + static_cast<result_type>(round);
                    }
                }
            }
            for (size_t i = 0u; i < n; ++i)
            {
                y_[i] = ctr[i];
            }
        }

        result_type x_[n];
        result_type k_[n / 2u > 0u ? n / 2u : 1u];
        result_type y_[n];
        size_t pos_ = n;
    };

    using philox4x32 = philox_engine<
        uint_fast32_t,
        32u,
        4u,
        10u,
        0xd2511f53u,
        0x9e3779b9u,
        0xcd9e8d57u,
        0xbb67ae85u
    >;

    using philox4x64 = philox_engine<
        uint_fast64_t,
        64u,
        4u,
        10u,
        0xd2e7470ee14c6c93ull,
        0x9e3779b97f4a7c15ull,
        0xca5a826395121157ull,
        0xbb67ae8584caa73bull
    >;

    using default_random_engine = mt19937;

    class random_device
    {
      public:

        using result_type = unsigned int;

        static constexpr auto min() noexcept -> result_type
        {
            return 0u;
        }

        static constexpr auto max() noexcept -> result_type
        {
            return ~0u;
        }

        random_device() = default;
        random_device(random_device const&) = delete;
        auto operator=(random_device const&) -> random_device& = delete;

        [[nodiscard]] auto entropy() const noexcept -> double
        {
            return 32.0;
        }

        auto operator()() -> result_type
        {
            result_type val = 0u;
            (void)luna::pal::entropy_bytes(&val, sizeof(val));
            return val;
        }
    };

    template <typename real_t, size_t bits, typename urbg_t>
    [[nodiscard]] auto generate_canonical(urbg_t& g) -> real_t
    {
        double const range = static_cast<double>(g.max() - g.min()) + 1.0;
        double const u = static_cast<double>(g() - g.min()) / range;
        return static_cast<real_t>(u >= 1.0 ? 0.9999999999999999 : u);
    }

    template <typename int_t = int>
    class uniform_int_distribution
    {
      public:

        using result_type = int_t;

        struct param_type
        {
            using distribution_type = uniform_int_distribution;
            int_t a = 0;
            int_t b = numeric_limits<int_t>::max();

            constexpr auto a_val() const noexcept -> int_t
            {
                return a;
            }

            constexpr auto b_val() const noexcept -> int_t
            {
                return b;
            }

            friend constexpr auto operator==(
                param_type const& x,
                param_type const& y
            ) noexcept -> bool
            {
                return x.a == y.a && x.b == y.b;
            }
        };

        constexpr uniform_int_distribution() noexcept = default;

        constexpr explicit uniform_int_distribution(
            int_t a,
            int_t b = numeric_limits<int_t>::max()
        ) noexcept
            : param_()
        {
            param_.a = a;
            param_.b = b;
        }

        constexpr explicit uniform_int_distribution(param_type const& p) noexcept
            : param_(p)
        {
        }

        constexpr void reset() noexcept
        {
        }

        [[nodiscard]] constexpr auto a() const noexcept -> int_t
        {
            return param_.a;
        }

        [[nodiscard]] constexpr auto b() const noexcept -> int_t
        {
            return param_.b;
        }

        [[nodiscard]] constexpr auto min() const noexcept -> int_t
        {
            return param_.a;
        }

        [[nodiscard]] constexpr auto max() const noexcept -> int_t
        {
            return param_.b;
        }

        [[nodiscard]] constexpr auto param() const noexcept -> param_type
        {
            return param_;
        }

        constexpr void param(param_type const& p) noexcept
        {
            param_ = p;
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> result_type
        {
            return (*this)(g, param_);
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g, param_type const& p) -> result_type
        {
            using u_t = make_unsigned_t<int_t>;
            u_t const span = static_cast<u_t>(p.b) - static_cast<u_t>(p.a);
            if (span == u_t(0))
            {
                return p.a;
            }
            uint64_t const range = static_cast<uint64_t>(span) + 1ull;
            uint64_t const limit = (~0ull) - ((~0ull) % range);
            while (true)
            {
                uint64_t const r = (static_cast<uint64_t>(g()) << 32u)
                    ^ static_cast<uint64_t>(g());
                if (r < limit)
                {
                    return static_cast<int_t>(static_cast<u_t>(p.a) + static_cast<u_t>(r % range));
                }
            }
        }

      private:

        param_type param_;
    };

    template <typename real_t = double>
    class uniform_real_distribution
    {
      public:

        using result_type = real_t;

        struct param_type
        {
            using distribution_type = uniform_real_distribution;
            real_t a = real_t(0);
            real_t b = real_t(1);
        };

        constexpr uniform_real_distribution() noexcept = default;

        constexpr explicit uniform_real_distribution(real_t a, real_t b = real_t(1)) noexcept
            : param_()
        {
            param_.a = a;
            param_.b = b;
        }

        constexpr void reset() noexcept
        {
        }

        [[nodiscard]] constexpr auto a() const noexcept -> real_t
        {
            return param_.a;
        }

        [[nodiscard]] constexpr auto b() const noexcept -> real_t
        {
            return param_.b;
        }

        [[nodiscard]] constexpr auto min() const noexcept -> real_t
        {
            return param_.a;
        }

        [[nodiscard]] constexpr auto max() const noexcept -> real_t
        {
            return param_.b;
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> result_type
        {
            real_t const u = std::generate_canonical<real_t, 53u>(g);
            return param_.a + (u * (param_.b - param_.a));
        }

      private:

        param_type param_;
    };

    class bernoulli_distribution
    {
      public:

        using result_type = bool;

        struct param_type
        {
            using distribution_type = bernoulli_distribution;
            double p = 0.5;
        };

        constexpr bernoulli_distribution() noexcept = default;

        constexpr explicit bernoulli_distribution(double p) noexcept
            : param_()
        {
            param_.p = p;
        }

        constexpr void reset() noexcept
        {
        }

        [[nodiscard]] constexpr auto p() const noexcept -> double
        {
            return param_.p;
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> bool
        {
            if (param_.p <= 0.0)
            {
                return false;
            }
            if (param_.p >= 1.0)
            {
                return true;
            }
            return std::generate_canonical<double, 53u>(g) < param_.p;
        }

      private:

        param_type param_;
    };

    template <typename real_t = double>
    class exponential_distribution
    {
      public:

        using result_type = real_t;

        explicit exponential_distribution(real_t lambda = real_t(1)) noexcept
            : lambda_(lambda)
        {
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            double const u = 1.0 - std::generate_canonical<double, 53u>(g);
            return static_cast<real_t>(-std::log(u) / static_cast<double>(lambda_));
        }

      private:

        real_t lambda_ = real_t(1);
    };

    template <typename real_t = double>
    class normal_distribution
    {
      public:

        using result_type = real_t;

        explicit normal_distribution(real_t mean = real_t(0), real_t stddev = real_t(1)) noexcept
            : mean_(mean)
            , stddev_(stddev)
        {
        }

        void reset() noexcept
        {
            has_spare_ = false;
        }

        [[nodiscard]] constexpr auto mean() const noexcept -> real_t
        {
            return mean_;
        }

        [[nodiscard]] constexpr auto stddev() const noexcept -> real_t
        {
            return stddev_;
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            if (has_spare_)
            {
                has_spare_ = false;
                return mean_ + (stddev_ * spare_);
            }
            double u1 = 0.0;
            double u2 = 0.0;
            double s = 0.0;
            do
            {
                u1 = (2.0 * std::generate_canonical<double, 53u>(g)) - 1.0;
                u2 = (2.0 * std::generate_canonical<double, 53u>(g)) - 1.0;
                s = (u1 * u1) + (u2 * u2);
            }
            while (s >= 1.0 || s == 0.0);
            double const mul = std::sqrt(-2.0 * std::log(s) / s);
            spare_ = static_cast<real_t>(u2 * mul);
            has_spare_ = true;
            return mean_ + (stddev_ * static_cast<real_t>(u1 * mul));
        }

      private:

        real_t mean_ = real_t(0);
        real_t stddev_ = real_t(1);
        real_t spare_ = real_t(0);
        bool has_spare_ = false;
    };

    template <typename int_t = int>
    class poisson_distribution
    {
      public:

        using result_type = int_t;

        explicit poisson_distribution(double mean = 1.0) noexcept
            : mean_(mean)
        {
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> int_t
        {
            double const l = std::exp(-mean_);
            int_t k = 0;
            double p = 1.0;
            do
            {
                ++k;
                p *= std::generate_canonical<double, 53u>(g);
            }
            while (p > l);
            return k - 1;
        }

      private:

        double mean_ = 1.0;
    };

    template <typename int_t = int>
    class geometric_distribution
    {
      public:

        using result_type = int_t;

        explicit geometric_distribution(double p = 0.5) noexcept
            : p_(p)
        {
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> int_t
        {
            bernoulli_distribution b(p_);
            int_t k = 0;
            while (!b(g))
            {
                ++k;
            }
            return k;
        }

      private:

        double p_ = 0.5;
    };

    template <typename int_t = int>
    class binomial_distribution
    {
      public:

        using result_type = int_t;

        explicit binomial_distribution(int_t t = 1, double p = 0.5) noexcept
            : t_(t)
            , p_(p)
        {
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> int_t
        {
            bernoulli_distribution b(p_);
            int_t cnt = 0;
            for (int_t i = 0; i < t_; ++i)
            {
                if (b(g))
                {
                    ++cnt;
                }
            }
            return cnt;
        }

      private:

        int_t t_ = 1;
        double p_ = 0.5;
    };

    template <typename int_t = int>
    class negative_binomial_distribution
    {
      public:

        using result_type = int_t;

        explicit negative_binomial_distribution(int_t k = 1, double p = 0.5) noexcept
            : k_(k)
            , p_(p)
        {
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> int_t
        {
            geometric_distribution<int_t> gd(p_);
            int_t sum = 0;
            for (int_t i = 0; i < k_; ++i)
            {
                sum += gd(g);
            }
            return sum;
        }

      private:

        int_t k_ = 1;
        double p_ = 0.5;
    };

    template <typename real_t = double>
    class gamma_distribution
    {
      public:

        using result_type = real_t;

        explicit gamma_distribution(real_t alpha = real_t(1), real_t beta = real_t(1)) noexcept
            : alpha_(alpha)
            , beta_(beta)
        {
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            if (alpha_ < real_t(1))
            {
                double const u = 1.0 - std::generate_canonical<double, 53u>(g);
                gamma_distribution<real_t> gd(alpha_ + real_t(1), beta_);
                return static_cast<real_t>(
                    gd(g) * std::pow(u, 1.0 / static_cast<double>(alpha_))
                );
            }
            double const d = static_cast<double>(alpha_) - (1.0 / 3.0);
            double const c = 1.0 / std::sqrt(9.0 * d);
            normal_distribution<double> nd(0.0, 1.0);
            while (true)
            {
                double x = nd(g);
                double v = 1.0 + (c * x);
                if (v <= 0.0)
                {
                    continue;
                }
                v = v * v * v;
                double const u = std::generate_canonical<double, 53u>(g);
                if (u < 1.0 - (0.0331 * x * x * x * x))
                {
                    return static_cast<real_t>(d * v * static_cast<double>(beta_));
                }
                if (std::log(u) < (0.5 * x * x) + (d * (1.0 - v + std::log(v))))
                {
                    return static_cast<real_t>(d * v * static_cast<double>(beta_));
                }
            }
        }

      private:

        real_t alpha_ = real_t(1);
        real_t beta_ = real_t(1);
    };

    template <typename real_t = double>
    class weibull_distribution
    {
      public:

        using result_type = real_t;

        explicit weibull_distribution(real_t a = real_t(1), real_t b = real_t(1)) noexcept
            : a_(a)
            , b_(b)
        {
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            double const u = 1.0 - std::generate_canonical<double, 53u>(g);
            return static_cast<real_t>(
                static_cast<double>(b_) * std::pow(-std::log(u), 1.0 / static_cast<double>(a_))
            );
        }

      private:

        real_t a_ = real_t(1);
        real_t b_ = real_t(1);
    };

    template <typename real_t = double>
    class extreme_value_distribution
    {
      public:

        using result_type = real_t;

        explicit extreme_value_distribution(
            real_t a = real_t(0),
            real_t b = real_t(1)
        ) noexcept
            : a_(a)
            , b_(b)
        {
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            double const u = 1.0 - std::generate_canonical<double, 53u>(g);
            return static_cast<real_t>(
                static_cast<double>(a_) - (static_cast<double>(b_) * std::log(-std::log(u)))
            );
        }

      private:

        real_t a_ = real_t(0);
        real_t b_ = real_t(1);
    };

    template <typename real_t = double>
    class lognormal_distribution
    {
      public:

        using result_type = real_t;

        explicit lognormal_distribution(real_t m = real_t(0), real_t s = real_t(1)) noexcept
            : nd_(m, s)
        {
        }

        void reset() noexcept
        {
            nd_.reset();
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            return static_cast<real_t>(std::exp(static_cast<double>(nd_(g))));
        }

      private:

        normal_distribution<real_t> nd_;
    };

    template <typename real_t = double>
    class chi_squared_distribution
    {
      public:

        using result_type = real_t;

        explicit chi_squared_distribution(real_t n = real_t(1)) noexcept
            : gd_(n * real_t(0.5), real_t(2))
        {
        }

        void reset() noexcept
        {
            gd_.reset();
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            return gd_(g);
        }

      private:

        gamma_distribution<real_t> gd_;
    };

    template <typename real_t = double>
    class cauchy_distribution
    {
      public:

        using result_type = real_t;

        explicit cauchy_distribution(real_t a = real_t(0), real_t b = real_t(1)) noexcept
            : a_(a)
            , b_(b)
        {
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            double const u = std::generate_canonical<double, 53u>(g);
            return static_cast<real_t>(
                static_cast<double>(a_)
                + (static_cast<double>(b_) * std::tan(luna::math::detail::pi * (u - 0.5)))
            );
        }

      private:

        real_t a_ = real_t(0);
        real_t b_ = real_t(1);
    };

    template <typename real_t = double>
    class fisher_f_distribution
    {
      public:

        using result_type = real_t;

        explicit fisher_f_distribution(real_t m = real_t(1), real_t n = real_t(1)) noexcept
            : m_(m)
            , n_(n)
            , c1_(m)
            , c2_(n)
        {
        }

        void reset() noexcept
        {
            c1_.reset();
            c2_.reset();
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            return (c1_(g) * n_) / (c2_(g) * m_);
        }

      private:

        real_t m_ = real_t(1);
        real_t n_ = real_t(1);
        chi_squared_distribution<real_t> c1_;
        chi_squared_distribution<real_t> c2_;
    };

    template <typename real_t = double>
    class student_t_distribution
    {
      public:

        using result_type = real_t;

        explicit student_t_distribution(real_t n = real_t(1)) noexcept
            : n_(n)
            , nd_(real_t(0), real_t(1))
            , chi_(n)
        {
        }

        void reset() noexcept
        {
            nd_.reset();
            chi_.reset();
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            return static_cast<real_t>(
                static_cast<double>(nd_(g))
                / std::sqrt(static_cast<double>(chi_(g)) / static_cast<double>(n_))
            );
        }

      private:

        real_t n_ = real_t(1);
        normal_distribution<real_t> nd_;
        chi_squared_distribution<real_t> chi_;
    };

    template <typename int_t = int>
    class discrete_distribution
    {
      public:

        using result_type = int_t;

        discrete_distribution() = default;

        template <typename in_it>
        discrete_distribution(in_it first, in_it last)
        {
            init_weights(first, last);
        }

        discrete_distribution(initializer_list<double> il)
        {
            init_weights(il.begin(), il.end());
        }

        discrete_distribution(discrete_distribution const& other)
            : count_(other.count_)
        {
            if (count_ > 0u)
            {
                cdf_ = new double[count_];
                for (size_t i = 0u; i < count_; ++i)
                {
                    cdf_[i] = other.cdf_[i];
                }
            }
        }

        ~discrete_distribution()
        {
            delete[] cdf_;
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> int_t
        {
            if (count_ == 0u)
            {
                return int_t(0);
            }
            double const u = std::generate_canonical<double, 53u>(g);
            for (size_t i = 0u; i < count_; ++i)
            {
                if (u < cdf_[i])
                {
                    return static_cast<int_t>(i);
                }
            }
            return static_cast<int_t>(count_ - 1u);
        }

      private:

        template <typename in_it>
        void init_weights(in_it first, in_it last)
        {
            size_t n = 0u;
            double total = 0.0;
            for (in_it it = first; it != last; ++it)
            {
                total += static_cast<double>(*it);
                ++n;
            }
            if (n > 0u && total > 0.0)
            {
                cdf_ = new double[n];
                count_ = n;
                double acc = 0.0;
                size_t i = 0u;
                for (in_it it = first; it != last; ++it)
                {
                    acc += static_cast<double>(*it);
                    cdf_[i++] = acc / total;
                }
            }
        }

        double* cdf_ = nullptr;
        size_t count_ = 0u;
    };

    template <typename real_t = double>
    class piecewise_constant_distribution
    {
      public:

        using result_type = real_t;

        piecewise_constant_distribution() = default;

        template <typename in_it1, typename in_it2>
        piecewise_constant_distribution(in_it1 first_b, in_it1 last_b, in_it2 first_w)
        {
            size_t n = 0u;
            for (in_it1 it = first_b; it != last_b; ++it)
            {
                ++n;
            }
            if (n >= 2u)
            {
                bounds_ = new real_t[n];
                size_t i = 0u;
                for (in_it1 it = first_b; it != last_b; ++it)
                {
                    bounds_[i++] = static_cast<real_t>(*it);
                }
                intervals_ = n - 1u;
                cdf_ = new double[intervals_];
                double total = 0.0;
                in_it2 w_it = first_w;
                for (size_t k = 0u; k < intervals_; ++k, ++w_it)
                {
                    double const area = static_cast<double>(*w_it)
                        * static_cast<double>(bounds_[k + 1u] - bounds_[k]);
                    total += area;
                    cdf_[k] = total;
                }
                if (total > 0.0)
                {
                    for (size_t k = 0u; k < intervals_; ++k)
                    {
                        cdf_[k] /= total;
                    }
                }
            }
        }

        ~piecewise_constant_distribution()
        {
            delete[] bounds_;
            delete[] cdf_;
        }

        void reset() noexcept
        {
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            if (intervals_ == 0u)
            {
                return std::generate_canonical<real_t, 53u>(g);
            }
            double const u = std::generate_canonical<double, 53u>(g);
            for (size_t i = 0u; i < intervals_; ++i)
            {
                if (u <= cdf_[i] || i + 1u == intervals_)
                {
                    double const prev_c = i > 0u ? cdf_[i - 1u] : 0.0;
                    double const span = cdf_[i] - prev_c;
                    double const frac = span > 0.0 ? ((u - prev_c) / span) : 0.0;
                    return static_cast<real_t>(
                        static_cast<double>(bounds_[i])
                        + (frac * static_cast<double>(bounds_[i + 1u] - bounds_[i]))
                    );
                }
            }
            return bounds_[0u];
        }

      private:

        real_t* bounds_ = nullptr;
        double* cdf_ = nullptr;
        size_t intervals_ = 0u;
    };

    template <typename real_t = double>
    class piecewise_linear_distribution
    {
      public:

        using result_type = real_t;

        piecewise_linear_distribution() = default;

        template <typename in_it1, typename in_it2>
        piecewise_linear_distribution(in_it1 first_b, in_it1 last_b, in_it2 first_w)
            : pcd_(first_b, last_b, first_w)
        {
        }

        void reset() noexcept
        {
            pcd_.reset();
        }

        template <typename urbg_t>
        auto operator()(urbg_t& g) -> real_t
        {
            return pcd_(g);
        }

      private:

        piecewise_constant_distribution<real_t> pcd_;
    };
}
