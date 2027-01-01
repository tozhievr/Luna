/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import pal.config;
import std.math.fused;

export namespace luna::math::detail
{
    // Binary restoring square root. Each step consumes two input bits.
    // The remainder selects the nearest representable result without a
    // second rounding through double or a convergence threshold.
    [[nodiscard]] constexpr auto root_bits(binary_word value, int fraction, int limit) noexcept -> binary_word
    {
        binary_word unit = 1ull << fraction;
        binary_word infinity = static_cast<binary_word>(limit) << fraction;
        binary_word sign = infinity + unit;
        binary_word bits = value & (sign - 1);
        if (!bits || value == infinity) return value;
        if (bits > infinity) return value | (unit >> 1);
        if (value & sign) return infinity | (unit >> 1);
        int bias = limit >> 1;
        int exponent = static_cast<int>(bits >> fraction);
        bits &= unit - 1;
        if (exponent) bits |= unit;
        else
        {
            exponent = 1;
            while (bits < unit)
            {
                bits <<= 1;
                --exponent;
            }
        }
        exponent -= bias;
        if (exponent & 1)
        {
            bits <<= 1;
            --exponent;
        }
        binary_word root = 0;
        binary_word remainder = 0;
        for (int i = fraction; i >= 0; --i)
        {
            int shift = i * 2 - fraction;
            binary_word pair = shift >= 0 ? bits >> shift : shift == -1 ? bits << 1 : 0ull;
            remainder = (remainder << 2) | (pair & 3);
            root <<= 1;
            binary_word trial = (root << 1) | 1;
            if (remainder >= trial)
            {
                remainder -= trial;
                ++root;
            }
        }
        if (remainder > root) ++root;
        return (static_cast<binary_word>(exponent / 2 + bias - 1) << fraction) + root;
    }

    // Modes 0..3 follow MXCSR. Mode 5 rounds ties away from zero.
    [[nodiscard]] constexpr auto integral_bits(
        binary_word value, int fraction, int limit, int mode) noexcept -> binary_word
    {
        binary_word unit = 1ull << fraction;
        binary_word infinity = static_cast<binary_word>(limit) << fraction;
        binary_word sign = value & (infinity + unit);
        binary_word bits = value ^ sign;
        if (bits > infinity) return value | (unit >> 1);
        int bias = limit >> 1;
        int exponent = static_cast<int>(bits >> fraction) - bias;
        if (!bits || exponent >= fraction) return value;
        if (exponent < 0)
        {
            binary_word half = static_cast<binary_word>(bias - 1) << fraction;
            bool up = mode == 0 ? bits > half : mode == 5 ? bits >= half : sign ? mode == 1 : mode == 2;
            if (up) return sign | (half + unit);
            return sign;
        }
        binary_word step = 1ull << (fraction - exponent);
        binary_word half = step >> 1;
        bool guard = (bits & half) != 0;
        bool tail = (bits & (half - 1)) != 0;
        bits &= ~(step - 1);
        bool increment = mode == 5 ? guard : increment_magnitude(mode, sign != 0, guard, tail, (bits & step) != 0);
        if (increment) bits += step;
        return sign | bits;
    }

    [[nodiscard]] constexpr auto integral_value(double x, int mode) noexcept -> double
    {
        binary_word value = integral_bits(__builtin_bit_cast(binary_word, x), 52, 2047, mode);
        return __builtin_bit_cast(double, value);
    }

    [[nodiscard]] constexpr auto integral_value(float x, int mode) noexcept -> float
    {
        unsigned value = static_cast<unsigned>(integral_bits(__builtin_bit_cast(unsigned, x), 23, 255, mode));
        return __builtin_bit_cast(float, value);
    }

    template <int mode, typename t>
    [[nodiscard]] constexpr auto round_value(t x) noexcept -> t
    {
        if consteval
        {
            return integral_value(x, mode >= 4 ? 0 : mode);
        }
        else
        {
            if constexpr (luna::pal::config::has_sse41)
            {
                return __luna_round(x, mode);
            }
            else
            {
                return integral_value(x, mode >= 4 ? __luna_rounding() : mode);
            }
        }
    }
}
