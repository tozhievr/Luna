/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Identifier;
import Lexer.Floating;

export namespace luna::lex
{
    [[nodiscard]] auto IntegerSuffix(Text s) noexcept -> bool
    {
        if (s.empty()) return true;
        Size a = 0;
        Size b = s.size();
        if (s[0] == 'u' || s[0] == 'U') ++a;
        else if (s[b - 1] == 'u' || s[b - 1] == 'U') --b;
        if (a == b) return true;
        char c = s[a];
        if (c == 'z' || c == 'Z') return b - a == 1;
        return (c == 'l' || c == 'L') && (b - a == 1 || (b - a == 2 && s[a + 1] == c));
    }

    [[nodiscard]] auto FloatingSuffix(Text s) noexcept -> bool
    {
        if (s.empty()) return true;
        if (s.size() == 1) return s[0] == 'f' || s[0] == 'F' || s[0] == 'l' || s[0] == 'L';
        if (s.size() == 4 && (Starts(s, 0, text("bf16")) || Starts(s, 0, text("BF16")))) return true;
        if (s[0] != 'F' && s[0] != 'f') return false;
        if (s.size() == 4) return Starts(s, 1, text("128"));
        return s.size() == 3 && (Starts(s, 1, text("16")) || Starts(s, 1, text("32")) || Starts(s, 1, text("64")));
    }

    auto Digits(Text s, Size& pos, unsigned base, Token& token) noexcept -> Size
    {
        Size count = 0;
        bool prev = false;
        while (pos < s.size())
        {
            char c = s[pos];
            if (c == 39)
            {
                if (!prev || HexDigit(At(s, pos + 1)) >= base) token.Report(Code::LexerInvalidDigitSeparator);
                prev = false;
            }
            else
            {
                if (HexDigit(c) >= base)
                {
                    if (!Digit(c)) break;
                    token.Report(base == 8 ? Code::LexerInvalidOctalDigit : Code::LexerInvalidDigit);
                }
                ++count;
                prev = true;
            }
            ++pos;
        }
        return count;
    }

    auto Number(Text s, const Options& opts, Token& token) noexcept -> void
    {
        Size p = token.begin;
        unsigned base = 10;
        char prefix = At(s, p + 1);
        if (s[p] == '0')
        {
            if (prefix == 'x' || prefix == 'X') base = 16;
            if (prefix == 'b' || prefix == 'B') base = 2;
            if (prefix == 'o' || prefix == 'O') base = 8;
        }
        bool explicit_octal = base == 8;
        if (explicit_octal && !opts.cpp29) token.Report(Code::LexerOctalPrefixRequiresCpp29);
        if (base != 10) p += 2;
        Size start = p;
        auto count = Digits(s, p, base, token);
        bool floating = false;
        if ((base == 10 || base == 16) && At(s, p) == '.')
        {
            floating = true;
            ++p;
            count += Digits(s, p, base, token);
        }
        if (!count) token.Report(explicit_octal ? Code::LexerMissingOctalDigits : Code::LexerInvalidNumberLiteral);
        char e = At(s, p);
        if ((base == 10 && (e == 'e' || e == 'E')) || (base == 16 && (e == 'p' || e == 'P')))
        {
            floating = true;
            ++p;
            if (At(s, p) == '+' || At(s, p) == '-') ++p;
            if (!Digits(s, p, 10, token)) token.Report(Code::LexerMissingExponentDigits);
        }
        else if (base == 16 && floating) token.Report(Code::LexerMissingHexExponent);
        if (!floating && base == 10 && s[start] == '0') base = 8;

        token.type = floating ? (base == 16 ? Kind::FloatingLiteralHexadecimal : Kind::FloatingLiteralDecimal)
                   : explicit_octal ? Kind::IntegerLiteralOctalExplicit
                   : base == 16 ? Kind::IntegerLiteralHexadecimal
                   : base == 8 ? Kind::IntegerLiteralOctal
                   : base == 2 ? Kind::IntegerLiteralBinary : Kind::IntegerLiteralDecimal;
        if (!floating)
        {
            token.has_integer = true;
            for (Size i = start; i < p; ++i)
            {
                if (s[i] == 39) continue;
                unsigned value = HexDigit(s[i]);
                if (base == 8 && value >= 8) token.Report(Code::LexerInvalidOctalDigit);
                if (token.integer > (0x7fffffffffffffffull - value) / base) token.has_integer = false;
                if (token.has_integer) token.integer = token.integer * base + value;
            }
        }
        Size end = p;
        while (end < s.size())
        {
            char c = s[end];
            char last = s[end - 1];
            bool sign = (c == '+' || c == '-') && (last == 'e' || last == 'E' || last == 'p' || last == 'P');
            if (Alpha(c) || Digit(c) || c == 39 || c == '.' || sign || (c == '$' && opts.dollar_identifiers))
                ++end;
            else if (Byte(s, end) >= 128 || Ucn(s, end))
            {
                Token suffix{};
                auto next = Identifier(s, end, opts, suffix);
                if (next == end || suffix.type == Kind::ExperimentalUnicodeOperator) break;
                end = next;
            }
            else break;
        }
        token.end = end;
        auto suffix = s.sub(p, end - p);
        if (floating && token.code == Code::Unknown
            && (suffix.empty() || (suffix.size() == 1 && (suffix[0] == 'f' || suffix[0] == 'F'))))
            conversion::Cache(s.sub(start, p - start), base, token);
        if (floating ? FloatingSuffix(suffix) : IntegerSuffix(suffix)) return;
        Token id{};
        Size length = Identifier(suffix, 0, opts, id);
        if (length != suffix.size()) token.Report(floating ? Code::LexerInvalidFloatingSuffix : Code::LexerInvalidIntegerSuffix);
        else if (id.code != Code::Unknown && !id.warning) token.Report(id.code);
        else token.type = floating ? Kind::UserDefinedFloatingLiteral : Kind::UserDefinedIntegerLiteral;
        token.has_integer = false;
    }
}
