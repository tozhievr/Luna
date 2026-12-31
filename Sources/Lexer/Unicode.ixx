/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Common;
import Lexer.UnicodeData;
export import Lexer.NameLookup;

export namespace luna::lex
{
    using namespace unicode_data;

    [[nodiscard]] auto Scalar(unsigned value) noexcept -> bool
    {
        return value <= 0x10ffff && (value < 0xd800 || value > 0xdfff);
    }

    [[nodiscard]] auto Byte(Text s, Size i) noexcept -> unsigned
    {
        return static_cast<unsigned char>(At(s, i));
    }

    // Consume one bad byte so a malformed sequence never swallows a delimiter.
    auto Decode(Text s, Size& pos) noexcept -> unsigned
    {
        unsigned first = Byte(s, pos++);
        if (first < 128) return first;
        if (first < 194 || first > 244) return 0x110000;
        unsigned n = first < 224 ? 1 : first < 240 ? 2 : 3;
        unsigned value = first & (63u >> n);
        for (unsigned i = 0; i < n; ++i)
        {
            auto c = Byte(s, pos + i);
            if ((c & 192u) != 128u) return 0x110000;
            value = (value << 6u) | (c & 63u);
        }
        if (!Scalar(value) || (n == 2 && value < 2048) || (n == 3 && value < 65536))
            return 0x110000;
        pos += n;
        return value;
    }

    template <class Table>
    [[nodiscard]] auto InRanges(const Table& table, unsigned value) noexcept -> bool
    {
        Size lo = 0;
        Size hi = sizeof(table) / sizeof(unsigned) / 2;
        while (lo < hi)
        {
            auto mid = (lo + hi) / 2;
            if (value < table[mid * 2]) hi = mid;
            else if (value > table[mid * 2 + 1]) lo = mid + 1;
            else return true;
        }
        return false;
    }

    [[nodiscard]] auto Bidi(unsigned value) noexcept -> bool
    {
        return value == 0x61c || value == 0x200e || value == 0x200f
            || (value >= 0x202a && value <= 0x202e)
            || (value >= 0x2066 && value <= 0x2069);
    }

    [[nodiscard]] auto Combining(unsigned value) noexcept -> unsigned
    {
        if (value < 768) return 0;
        Size lo = 0;
        Size hi = sizeof(kCombining) / sizeof(unsigned) / 2;
        while (lo < hi)
        {
            auto mid = (lo + hi) / 2;
            if (kCombining[2 * mid] == value) return kCombining[2 * mid + 1];
            if (kCombining[2 * mid] < value) lo = mid + 1;
            else hi = mid;
        }
        return 0;
    }

    [[nodiscard]] auto Composes(unsigned a, unsigned b) noexcept -> bool
    {
        if (a >= 0x1100 && a < 0x1113 && b >= 0x1161 && b < 0x1176) return true;
        if (a >= 0xac00 && a <= 0xd7a3 && (a - 0xac00) % 28 == 0 && b > 0x11a7 && b < 0x11c3)
            return true;
        Size lo = 0;
        Size hi = sizeof(kComposition) / sizeof(unsigned) / 3;
        while (lo < hi)
        {
            auto mid = (lo + hi) / 2;
            unsigned first = kComposition[mid * 3];
            unsigned second = kComposition[mid * 3 + 1];
            if (first == a && second == b) return true;
            if (first < a || (first == a && second < b)) lo = mid + 1;
            else hi = mid;
        }
        return false;
    }

    [[nodiscard]] auto Ucn(Text s, Size p) noexcept -> bool
    {
        auto c = At(s, p + 1);
        return At(s, p) == '\\' && (c == 'u' || c == 'U' || c == 'N');
    }

    auto Universal(Text s, Size& pos, Token& token) noexcept -> unsigned
    {
        char kind = s[pos + 1];
        pos += 2;
        bool braces = kind != 'U' && At(s, pos) == '{';
        if (braces) ++pos;
        Size start = pos;
        if (kind == 'N')
        {
            if (braces)
            {
                while (pos < s.size() && s[pos] != '}' && !Newline(s[pos])
                       && s[pos] != '"' && s[pos] != 39) ++pos;
                if (At(s, pos) == '}')
                {
                    ++pos;
                    auto value = UnicodeName(s.sub(start, pos - start - 1));
                    if (Scalar(value)) return value;
                    token.Report(Code::LexerUnknownUnicodeName);
                    return 0x110000;
                }
            }
            token.Report(Code::LexerInvalidUniversalCharacter);
            return 0x110000;
        }
        unsigned width = kind == 'U' ? 8 : 4;
        unsigned value = 0;
        while (HexDigit(At(s, pos)) < 16 && (braces || pos - start < width))
        {
            if (value <= 0x10ffff) value = value * 16 + HexDigit(s[pos]);
            ++pos;
        }
        bool valid = braces ? pos > start && At(s, pos) == '}' : pos - start == width;
        if (braces && At(s, pos) == '}') ++pos;
        if (valid && Scalar(value)) return value;
        token.Report(Code::LexerInvalidUniversalCharacter);
        return 0x110000;
    }
}
