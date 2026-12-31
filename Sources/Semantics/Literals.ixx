/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Types;
import Lexer.Common;

export namespace luna::sema
{
    // The lexer validates separators and suffixes. Keep the unsigned range
    // here because lex::Token caches only signed 64-bit magnitudes.
    auto IntegerType(Text token, bool long32) noexcept -> Type
    {
        if (token.empty()) return Type::Invalid;
        unsigned base = 10;
        Id pos = 0;
        if (token.size() > 1 && token[0] == '0')
        {
            char c = token[1];
            if (c == 'x' || c == 'X') base = 16;
            else if (c == 'b' || c == 'B') base = 2;
            else base = 8;
            if (base != 8 || c == 'o' || c == 'O') pos = 2;
        }
        unsigned long long value = 0;
        for (; pos < token.size(); ++pos)
        {
            if (token[pos] == 39) continue;
            unsigned digit = lex::HexDigit(token[pos]);
            if (digit >= base) break;
            if (value > (0xffffffffffffffffull - digit) / base) return Type::Invalid;
            value = value * base + digit;
        }
        bool u = false;
        bool size = false;
        unsigned width = 0;
        for (; pos < token.size(); ++pos)
        {
            char c = token[pos];
            if (c == 'u' || c == 'U') u = true;
            else if (c == 'z' || c == 'Z') size = true;
            else if (c == 'l' || c == 'L') ++width;
            else return Type::Invalid;
        }
        bool either = u || base != 10;
        bool signed64 = !u && value <= 0x7fffffffffffffffull;
        if (size)
        {
            if (signed64) return long32 ? Type::LongLong : Type::Long;
            if (!either) return Type::Invalid;
            return long32 ? Type::ULongLong : Type::ULong;
        }
        if (!width && !u && value <= 0x7fffffff) return Type::Int;
        if (!width && either && value <= 0xffffffffull) return Type::UInt;
        if (width < 2)
        {
            if (signed64 && (!long32 || value <= 0x7fffffff)) return Type::Long;
            if (either && (!long32 || value <= 0xffffffffull)) return Type::ULong;
        }
        if (signed64) return Type::LongLong;
        return either ? Type::ULongLong : Type::Invalid;
    }
}
