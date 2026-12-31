/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Common;

export namespace luna::lex::conversion
{
    // 800 significant decimal digits cover even the longest binary64
    // rounding midpoint. Keep a sticky bit for the remaining digits.
    struct Natural
    {
        unsigned words[128];
        Size size = 1;

        auto Multiply(unsigned base, unsigned carry) noexcept -> void
        {
            std::uint64_t value = carry;
            for (Size i = 0; i < size; ++i)
            {
                value += static_cast<std::uint64_t>(words[i]) * base;
                words[i] = static_cast<unsigned>(value);
                value >>= 32;
            }
            if (value)
            {
                if (size >= 128) __builtin_trap();
                words[size++] = static_cast<unsigned>(value);
            }
        }

        auto Compare(const Natural& other) const noexcept -> int
        {
            if (size != other.size) return size < other.size ? -1 : 1;
            for (Size i = size; i; --i)
            {
                if (words[i - 1] != other.words[i - 1])
                    return words[i - 1] < other.words[i - 1] ? -1 : 1;
            }
            return 0;
        }

        auto Subtract(const Natural& other) noexcept -> void
        {
            std::uint64_t borrow = 0;
            for (Size i = 0; i < size; ++i)
            {
                if (i < other.size) borrow += other.words[i];
                auto value = static_cast<std::uint64_t>(words[i]);
                words[i] = static_cast<unsigned>(value - borrow);
                borrow = value < borrow ? 1 : 0;
            }
            while (size > 1 && !words[size - 1]) --size;
        }
    };

    auto Cache(Text core, unsigned base, Token& token) noexcept -> void
    {
        Natural top{};
        Natural bottom{};
        top.words[0] = 0;
        bottom.words[0] = 1;
        Size p = 0;
        int digits = 0;
        int step = base == 16 ? 4 : 1;
        std::int64_t power = 0;
        bool point = false;
        bool sticky = false;
        while (p < core.size())
        {
            char c = core[p++];
            if (c == 39) continue;
            if (c == '.')
            {
                point = true;
                continue;
            }
            unsigned d = HexDigit(c);
            if (d >= base) break;
            if (point) power -= step;
            if (!d && !digits) continue;
            if (digits < (base == 16 ? 32 : 800))
            {
                top.Multiply(base, d);
                ++digits;
            }
            else
            {
                power += step;
                if (d) sticky = true;
            }
        }
        if (!digits)
        {
            token.has_floating = true;
            return;
        }
        bool negative = At(core, p) == '-';
        if (negative || At(core, p) == '+') ++p;
        std::int64_t exponent = 0;
        for (; p < core.size(); ++p)
        {
            if (core[p] == 39) continue;
            if (exponent > 100000000000000000ll) return;
            exponent = exponent * 10 + HexDigit(core[p]);
        }
        power += negative ? -exponent : exponent;
        if (base == 10)
        {
            if (power + digits > 309 || power + digits < -323) return;
            while (power > 0)
            {
                top.Multiply(10, 0);
                --power;
            }
            while (power < 0)
            {
                bottom.Multiply(10, 0);
                ++power;
            }
        }
        if (power > 1023 || power < -1203) return;
        while (top.Compare(bottom) >= 0)
        {
            bottom.Multiply(2, 0);
            ++power;
        }
        while (top.Compare(bottom) < 0)
        {
            top.Multiply(2, 0);
            --power;
        }
        if (power < -1075 || power > 1023) return;

        // Extract significand bits, rounding ties to an even low bit.
        int bits = power < -1022 ? static_cast<int>(power + 1075) : 53;
        std::uint64_t mantissa = 0;
        for (int i = 0; i < bits; ++i)
        {
            mantissa <<= 1;
            if (top.Compare(bottom) >= 0)
            {
                top.Subtract(bottom);
                ++mantissa;
            }
            top.Multiply(2, 0);
        }
        int cmp = top.Compare(bottom);
        if (cmp > 0 || (cmp == 0 && (sticky || (mantissa & 1)))) ++mantissa;
        if (!mantissa || (power == 1023 && mantissa == (1ull << 53))) return;
        double value = static_cast<double>(static_cast<std::int64_t>(mantissa));
        power -= bits - 1;
        while (power > 0)
        {
            value *= 2.0;
            --power;
        }
        while (power < 0)
        {
            value *= 0.5;
            ++power;
        }
        token.floating = value;
        token.has_floating = true;
    }
}
