/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export namespace luna::math::detail
{
    using binary_word = unsigned long long;

    [[nodiscard]] constexpr auto increment_magnitude(
        int mode, bool negative, bool halfway, bool tail, bool odd) noexcept -> bool
    {
        if (mode == 0) return halfway && (tail || odd);
        return (halfway || tail) && (negative ? mode == 1 : mode == 2);
    }

    // Compute x*y+z exactly through cancellation. A binary64 product has
    // at most 106 significant bits. Two words leave room for a carry,
    // a guard bit and a sticky bit even when the exponents are far apart.
    [[nodiscard]] constexpr auto fused_bits(
        binary_word x, binary_word y, binary_word z, int fraction, int limit, int mode) noexcept -> binary_word
    {
        binary_word unit = 1ull << fraction;
        binary_word sign = (static_cast<binary_word>(limit) + 1) << fraction;
        binary_word infinity = sign - unit;
        binary_word quiet = unit >> 1;
        binary_word product_sign = (x ^ y) & sign;
        binary_word z_sign = z & sign;
        binary_word a = x & (sign - 1);
        binary_word b = y & (sign - 1);
        binary_word c = z & (sign - 1);
        if (a > infinity) return x | quiet;
        if (b > infinity) return y | quiet;
        if (c > infinity) return z | quiet;
        if (a == infinity || b == infinity)
        {
            if (!a || !b || (c == infinity && product_sign != z_sign)) return infinity | quiet;
            return product_sign | infinity;
        }
        if (c == infinity) return z;
        if (!a || !b)
        {
            if (c || z_sign == product_sign) return z;
            return mode == 1 ? sign : 0ull;
        }

        int bias = limit >> 1;
        int ea = static_cast<int>(a >> fraction);
        int eb = static_cast<int>(b >> fraction);
        int ec = static_cast<int>(c >> fraction);
        a = (a & (unit - 1)) | (ea ? unit : 0ull);
        b = (b & (unit - 1)) | (eb ? unit : 0ull);
        c = (c & (unit - 1)) | (ec ? unit : 0ull);
        if (!ea) ea = 1;
        if (!eb) eb = 1;
        if (!ec) ec = 1;

        // The cross terms fit in 54 bits. Normalize both significands so
        // their leading one occupies bit 126, with bit 127 free for carry.
        binary_word mask = 0xffffffffull;
        binary_word cross = (a >> 32) * (b & mask) + (b >> 32) * (a & mask);
        binary_word lower = (a & mask) * (b & mask);
        binary_word high = (a >> 32) * (b >> 32) + ((cross + (lower >> 32)) >> 32);
        binary_word low = a * b;
        binary_word top = 1ull << 62;
        int exponent = ea + eb - 2 * (bias + fraction) + 126;
        int other = ec - bias - fraction + 62;
        while (high < top)
        {
            high = (high << 1) | (low >> 63);
            low <<= 1;
            --exponent;
        }
        while (c && c < top)
        {
            c <<= 1;
            --other;
        }

        binary_word small_high = c;
        binary_word small_low = 0;
        binary_word result_sign = product_sign;
        int distance = exponent - other;
        if (c && (distance < 0 || (distance == 0 && c > high)))
        {
            small_high = high;
            small_low = low;
            high = c;
            low = 0;
            result_sign = z_sign;
            exponent = other;
            distance = -distance;
        }
        // Jam all discarded bits into the least significant retained bit.
        // Shifts by a full word are handled separately.
        if (c && distance > 0)
        {
            if (distance >= 128)
            {
                small_high = 0;
                small_low = 1;
            }
            else
            {
                if (distance >= 64)
                {
                    small_low = small_high | static_cast<binary_word>(small_low != 0);
                    small_high = 0;
                    distance -= 64;
                }
                if (distance)
                {
                    binary_word lost = small_low << (64 - distance);
                    small_low = (small_low >> distance) | (small_high << (64 - distance));
                    small_low |= static_cast<binary_word>(lost != 0);
                    small_high >>= distance;
                }
            }
        }
        if (product_sign == z_sign)
        {
            low += small_low;
            high += small_high + static_cast<binary_word>(low < small_low);
            if (high >> 63)
            {
                low = (high << 63) | (low >> 1) | (low & 1);
                high >>= 1;
                ++exponent;
            }
        }
        else
        {
            high -= small_high + static_cast<binary_word>(low < small_low);
            low -= small_low;
            if (!high && !low) return mode == 1 ? sign : 0ull;
            while (high < top)
            {
                high = (high << 1) | (low >> 63);
                low <<= 1;
                --exponent;
            }
        }

        // Round just once, with the smaller precision of a subnormal result.
        exponent += bias;
        bool negative = result_sign != 0;
        if (exponent >= limit)
        {
            bool overflow = mode == 0 || (negative ? mode == 1 : mode == 2);
            return result_sign | (overflow ? infinity : infinity - 1);
        }
        if (exponent < -fraction)
            return result_sign | static_cast<binary_word>(negative ? mode == 1 : mode == 2);
        int drop = 62 - fraction;
        if (exponent <= 0) drop += 1 - exponent;
        binary_word halfway = 1ull << (drop - 1);
        binary_word kept = high >> drop;
        bool tail = low != 0 || (high & (halfway - 1)) != 0;
        if (increment_magnitude(mode, negative, (high & halfway) != 0, tail, (kept & 1) != 0)) ++kept;
        if (exponent > 0) kept += static_cast<binary_word>(exponent - 1) << fraction;
        return result_sign | kept;
    }

    [[nodiscard]] constexpr auto software_fma(double x, double y, double z, int mode) noexcept -> double
    {
        using bits = unsigned long long;
        auto result = fused_bits(
            __builtin_bit_cast(bits, x), __builtin_bit_cast(bits, y), __builtin_bit_cast(bits, z),
            52, 2047, mode);
        return __builtin_bit_cast(double, static_cast<bits>(result));
    }

    [[nodiscard]] constexpr auto software_fma(float x, float y, float z, int mode) noexcept -> float
    {
        using bits = unsigned;
        auto result = fused_bits(
            __builtin_bit_cast(bits, x), __builtin_bit_cast(bits, y), __builtin_bit_cast(bits, z),
            23, 255, mode);
        return __builtin_bit_cast(float, static_cast<bits>(result));
    }
}
