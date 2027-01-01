/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Types;

export namespace luna::native
{
    // The same names and ordinals apply at compile time and at run time.
    auto AtomicOrder(Workspace& w) noexcept -> Id
    {
        if (Eat(w, "__ATOMIC_RELAXED")) return 0;
        if (Eat(w, "__ATOMIC_CONSUME")) return 1;
        if (Eat(w, "__ATOMIC_ACQUIRE")) return 2;
        if (Eat(w, "__ATOMIC_RELEASE")) return 3;
        if (Eat(w, "__ATOMIC_ACQ_REL")) return 4;
        if (Eat(w, "__ATOMIC_SEQ_CST")) return 5;
        return 6;
    }

    // Luna ABI v1 ordinals describe the target, including during a cross-build.
    auto TargetQuery(Workspace& w) noexcept -> Id
    {
        if (Eat(w, "__luna_vector_bits"))
        {
            Need(w, '(');
            Need(w, ')');
            return w.VectorBits ? w.VectorBits : 128;
        }
        bool platform = Eat(w, "__luna_platform_type");
        if (!platform && !Eat(w, "__luna_architecture_type")) return 0;
        Need(w, '(');
        Need(w, ')');
        if (!platform) return 2; // x86-64
        if (w.Options & WindowsHost) return 1;
        if (w.Options & NextOSHost) return 6;
        return w.Options & DarwinHost ? 3 : 2;
    }

    auto Hex(char c) noexcept -> Id
    {
        if (Digit(c)) return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return 16;
    }

    // Constant evaluation uses symbolic pointers. Their targets acquire
    // an address in the read-only section only if runtime code needs one.
    constexpr Word StaticPointerTag = 0x5354415400000000ull;

    auto StaticTarget(Workspace& w, Word pointer) noexcept -> Id
    {
        Word id = pointer - StaticPointerTag;
        return id && id <= w.StaticCount ? static_cast<Id>(id) : 0;
    }

    auto StaticWords(Workspace& w, Id count) noexcept -> Id
    {
        if (count > SymbolLimit - w.StaticWords) return Limit(w, "constant data storage exhausted");
        Id first = w.StaticWords;
        w.StaticWords += count;
        return first;
    }

    auto StaticPointer(Workspace& w, Id type, Id first, Id count) noexcept -> Word
    {
        if (w.Status) return 0;
        for (Id i = 1; i <= w.StaticCount; ++i)
        {
            const auto& item = w.StaticObjects[i];
            if (item.TypeId != type || item.Count != count) continue;
            Id n = 0;
            while (n < count && w.StaticData[first + n] == w.StaticData[item.First + n]) ++n;
            if (n != count) continue;
            if (first + count == w.StaticWords) w.StaticWords = first;
            return StaticPointerTag + i;
        }
        if (w.StaticCount + 1 >= TypeLimit) return Limit(w, "too many static objects");
        auto& item = w.StaticObjects[++w.StaticCount];
        item.TypeId = type;
        item.First = first;
        item.Count = count;
        return StaticPointerTag + w.StaticCount;
    }

    auto StaticElement(Workspace& w, Id id, Word index, Id* resultType) noexcept -> Word
    {
        const auto& item = w.StaticObjects[id];
        if (!id || index >= item.Count) return Fail(w, "constant object index out of bounds");
        if (resultType) *resultType = item.TypeId;
        return w.StaticData[item.First + static_cast<Id>(index)];
    }

    auto Escape(Workspace& w, Id& index, Id end) noexcept -> Byte
    {
        Byte c = w.Source[index++];
        if (c != '\\') return c;
        if (index >= end) return Fail(w, "incomplete character escape");
        c = w.Source[index++];
        if (c == 'n') return 10;
        if (c == 'r') return 13;
        if (c == 't') return 9;
        if (c == 'f') return 12;
        if (c == 'v') return 11;
        if (c == 'a') return 7;
        if (c == 'b') return 8;
        if (c == 'x')
        {
            if (index >= end || Hex(w.Source[index]) >= 16) return Fail(w, "invalid hex escape");
            Id value = 0;
            while (index < end && Hex(w.Source[index]) < 16)
                value = value * 16 + Hex(w.Source[index++]);
            if (value > 255) return Fail(w, "hex escape too large");
            return static_cast<Byte>(value);
        }
        if (c >= '0' && c <= '7')
        {
            Id value = c - '0';
            for (Id count = 1; count < 3 && index < end && Hex(w.Source[index]) < 8; ++count)
                value = value * 8 + Hex(w.Source[index++]);
            return static_cast<Byte>(value);
        }
        return c;
    }

    auto Real(Workspace& w, Id first, Id end, Id& type, bool hex = false) noexcept -> Word
    {
        double value = 0.0;
        int power = 0;
        bool fraction = false;
        while (first < end)
        {
            char c = w.Source[first];
            if (c == '\'' && first + 1 < end && Hex(w.Source[first + 1]) < (hex ? 16 : 10))
            {
                ++first;
                continue;
            }
            if (c == '.' && !fraction) fraction = true;
            else if (Digit(c) || (hex && Hex(c) < 16))
            {
                value = value * (hex ? 16.0 : 10.0) + static_cast<double>(Hex(c));
                if (fraction) power -= hex ? 4 : 1;
            }
            else break;
            ++first;
        }
        if (first < end && (hex ? w.Source[first] == 'p' || w.Source[first] == 'P'
                               : w.Source[first] == 'e' || w.Source[first] == 'E'))
        {
            ++first;
            bool negative = w.Source[first] == '-';
            if (negative || w.Source[first] == '+') ++first;
            if (!Digit(w.Source[first])) return Fail(w, "expected decimal exponent");
            int exponent = 0;
            while (first < end && Digit(w.Source[first]))
            {
                if (exponent > 500) return Fail(w, "floating exponent out of range");
                exponent = exponent * 10 + w.Source[first++] - '0';
            }
            power += negative ? -exponent : exponent;
        }
        else if (hex) return Fail(w, "hexadecimal floating literal requires a binary exponent");
        else if (hex) return Fail(w, "missing binary exponent");
        type = Double;
        if (first < end && (w.Source[first] == 'f' || w.Source[first] == 'F'))
        {
            type = Float;
            ++first;
        }
        if (first != end || power < -4096 || power > 4096) return Fail(w, "invalid floating literal");
        while (power > 0)
        {
            value *= hex ? 2.0 : 10.0;
            --power;
        }
        while (power < 0)
        {
            value /= hex ? 2.0 : 10.0;
            ++power;
        }
        if (type == Float) return __builtin_bit_cast(unsigned, static_cast<float>(value));
        return __builtin_bit_cast(Word, value);
    }

    auto Number(Workspace& w, Id& type) noexcept -> Word
    {
        const auto& token = w.Stream[w.Position++];
        Id index = token.Begin;
        Id end = index + token.Length;
        if (token.Kind == Character)
        {
            type = token.Link == 2 ? UShort : token.Link == 4 ? UInt : Char;
            ++index;
            Id value = 0;
            if (token.Link && w.Source[index] == 92 &&
                (w.Source[index + 1] == 'u' || w.Source[index + 1] == 'U'))
            {
                Id digits = w.Source[index + 1] == 'u' ? 4 : 8;
                index += 2;
                while (digits--)
                {
                    if (index + 1 >= end || Hex(w.Source[index]) >= 16)
                        return Fail(w, "incomplete Unicode escape");
                    value = value * 16 + Hex(w.Source[index++]);
                }
            }
            else if (token.Link && static_cast<Byte>(w.Source[index]) >= 128)
            {
                Id first = static_cast<Byte>(w.Source[index++]);
                Id count = first < 224 ? 1 : first < 240 ? 2 : 3;
                value = first & (63u >> count);
                for (Id n = 0; n < count; ++n)
                {
                    if (index + 1 >= end || (w.Source[index] & 192) != 128)
                        return Fail(w, "invalid UTF-8 character");
                    value = (value << 6) | (w.Source[index++] & 63);
                }
                if (first < 194 || first > 244 || (count == 2 && value < 2048)
                    || (count == 3 && value < 65536)) return Fail(w, "invalid UTF-8 character");
            }
            else value = Escape(w, index, end - 1);
            if (index + 1 != end || (type == UShort && value > 65535)
                || (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff)
                return Fail(w, "expected one character");
            return Truncate(w, value, type);
        }
        if (w.Source[index + 1] != 'x' && w.Source[index + 1] != 'X')
        {
            for (Id i = index; i < end; ++i)
            {
                char c = w.Source[i];
                if (c == '.' || c == 'e' || c == 'E') return Real(w, index, end, type);
            }
        }
        else
        {
            for (Id i = index + 2; i < end; ++i)
                if (w.Source[i] == 'p' || w.Source[i] == 'P' || w.Source[i] == '.')
                    return Real(w, index + 2, end, type, true);
        }
        Id base = 10;
        if (w.Source[index] == '0' && index + 1 < end)
        {
            char c = w.Source[index + 1];
            if (c == 'x' || c == 'X') base = 16;
            else if (c == 'b' || c == 'B') base = 2;
            else if (c == 'o' || c == 'O')
            {
                if (!archives.Draft) return Fail(w, "explicit octal literal requires C++29");
                base = 8;
            }
            else base = 8;
            if (base != 8 || c == 'o' || c == 'O')
            {
                index += 2;
                if (index >= end || Hex(w.Source[index]) >= base)
                    return Fail(w, "expected digit after integer prefix");
            }
        }
        Word value = 0;
        while (index < end)
        {
            if (w.Source[index] == '\'')
            {
                if (index + 1 >= end || Hex(w.Source[index + 1]) >= base)
                    return Fail(w, "expected digit after separator");
                ++index;
                continue;
            }
            Id digit = Hex(w.Source[index]);
            if (digit >= base) break;
            value = value * base + digit;
            ++index;
        }
        bool positive = false;
        Id longs = 0;
        bool sizeType = false;
        while (index < end)
        {
            char c = w.Source[index++];
            if (c == 'u' || c == 'U') positive = true;
            else if (c == 'l' || c == 'L') ++longs;
            else if (c == 'z' || c == 'Z') sizeType = true;
            else return Fail(w, "unsupported number suffix");
        }
        if (longs > 2 || (longs && sizeType)) return Fail(w, "unsupported number suffix");
        bool large = value > 0xffffffffull || (base == 10 && !positive && value > 0x7fffffffull);
        bool llp64 = w.Options & WindowsHost;
        if (longs == 2 || (llp64 && (large || sizeType)))
            type = positive || value > 0x7fffffffffffffffull ? ULong : Long;
        else if (longs || large || sizeType)
            type = positive || value > (llp64 ? 0x7fffffffull : 0x7fffffffffffffffull) ? CULong : CLong;
        else type = positive || value > 0x7fffffffull ? UInt : Int;
        return value;
    }

    // Constant values occupy one machine word, with IEEE bits for floating
    // types. Truncating an integer to four bytes does not convert it to float.
    auto AsReal(Workspace& w, Word bits, Id type) noexcept -> double
    {
        if (type == Float)
            return static_cast<double>(__builtin_bit_cast(float, static_cast<unsigned>(bits)));
        if (Floating(type)) return __builtin_bit_cast(double, bits);
        if (IsSigned(w, type)) return static_cast<double>(static_cast<Signed>(bits));
        if (bits >> 63)
            return static_cast<double>(static_cast<Signed>((bits >> 1) | (bits & 1))) * 2.0;
        return static_cast<double>(bits);
    }

    auto RealBits(double value, Id type) noexcept -> Word
    {
        if (type == Float) return __builtin_bit_cast(unsigned, static_cast<float>(value));
        return __builtin_bit_cast(Word, value);
    }

    auto ConstantCast(Workspace& w, Word bits, Id from, Id to) noexcept -> Word
    {
        if (from == to || to == Auto) return bits;
        if (Floating(to)) return RealBits(AsReal(w, bits, from), to);
        if (!Floating(from)) return Truncate(w, bits, to);
        double value = AsReal(w, bits, from);
        if (to == Boolean) return value != 0.0;
        bool sign = IsSigned(w, to);
        if (value != value || value < (sign ? -9223372036854775808.0 : -1.0) ||
            value >= (sign ? 9223372036854775808.0 : 18446744073709551616.0) ||
            (!sign && value <= -1.0)) return Fail(w, "floating constant outside integer range");
        Word result = 0;
        if (value >= 9223372036854775808.0)
            result = static_cast<Word>(static_cast<Signed>(value - 9223372036854775808.0)) | (1ull << 63);
        else result = static_cast<Word>(static_cast<Signed>(value));
        Word reduced = Truncate(w, result, to);
        if (result != reduced) return Fail(w, "floating constant outside destination range");
        return reduced;
    }

    auto FoldReal(Workspace& w, Id op, Word a, Word b, Id type) noexcept -> Word
    {
        auto x = AsReal(w, a, type);
        auto y = AsReal(w, b, type);
        if (op == Equal) return x == y;
        if (op == Different) return x != y;
        if (op == '<') return x < y;
        if (op == '>') return x > y;
        if (op == AtMost) return x <= y;
        if (op == AtLeast) return x >= y;
        if (op == '+') return RealBits(x + y, type);
        if (op == '-') return RealBits(x - y, type);
        if (op == '*') return RealBits(x * y, type);
        if (op == '/' && y != 0.0) return RealBits(x / y, type);
        return Fail(w, "invalid floating constant operation");
    }

    auto Precedence(Id op) noexcept -> Id
    {
        if (op == '=' || op >= Compound) return 1;
        if (op == '?') return 2;
        if (op == Either) return 3;
        if (op == Both) return 4;
        if (op == '|') return 5;
        if (op == '^') return 6;
        if (op == '&') return 7;
        if (op == Equal || op == Different) return 8;
        if (op == '<' || op == '>' || op == AtMost || op == AtLeast) return 9;
        if (op == ShiftLeft || op == ShiftRight) return 10;
        if (op == '+' || op == '-') return 11;
        if (op == '*' || op == '/' || op == '%') return 12;
        return 0;
    }

    auto Fold(Workspace& w, Id op, Word a, Word b, bool sign) noexcept -> Word
    {
        Signed x = static_cast<Signed>(a);
        Signed y = static_cast<Signed>(b);
        if (op == '+') return a + b;
        if (op == '-') return a - b;
        if (op == '*') return a * b;
        if (op == '|') return a | b;
        if (op == '&') return a & b;
        if (op == '^') return a ^ b;
        if (op == ShiftLeft && b < 64) return a << b;
        if (op == ShiftRight && b < 64)
        {
            if (sign) return x >> b;
            return a >> b;
        }
        if (op == Both) return a && b;
        if (op == Either) return a || b;
        if (op == Equal) return a == b;
        if (op == Different) return a != b;
        if (op == '<') return sign ? x < y : a < b;
        if (op == '>') return sign ? x > y : a > b;
        if (op == AtMost) return sign ? x <= y : a <= b;
        if (op == AtLeast) return sign ? x >= y : a >= b;
        if (b && !(sign && a == 0x8000000000000000ull && y == -1))
        {
            if (op == '/') return sign ? static_cast<Word>(x / y) : a / b;
            if (op == '%') return sign ? static_cast<Word>(x % y) : a % b;
        }
        return Fail(w, "invalid constant operation");
    }

}
