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

    [[nodiscard]] auto Bidi(unsigned value) noexcept -> bool
    {
        return value == 0x61c || value == 0x200e || value == 0x200f
            || (value >= 0x202a && value <= 0x202e)
            || (value >= 0x2066 && value <= 0x2069);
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
