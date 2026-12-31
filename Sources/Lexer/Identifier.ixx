/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Trivia;
export import Lexer.Lookup;
import Lexer.UnicodeData;

export namespace luna::lex
{
    auto Identifier(Text s, Size start, const Options& opts, Token& token) noexcept -> Size
    {
        Size pos = start;
        unsigned starter = 0;
        unsigned previous = 0;
        bool reserved = false;
        bool ascii = true;
        bool joined = false;
        while (pos < s.size())
        {
            Size next = pos;
            if (pos != start)
            {
                while (Splice(s, next)) next += Splice(s, next);
                if (next == s.size()) break;
                if (next != pos) joined = true;
            }
            bool escaped = Ucn(s, next);
            unsigned value = escaped ? Universal(s, next, token) : Decode(s, next);
            if (escaped && (!Scalar(value) || value < 0xa0))
            {
                token.Report(Code::LexerInvalidUniversalCharacter);
                pos = next;
                continue;
            }
            if (!Scalar(value))
            {
                if (pos == start)
                {
                    token.Report(Code::LexerInvalidUtf8);
                    pos = next;
                }
                break;
            }
            bool valid = false;
            if (value < 128)
            {
                char c = static_cast<char>(value);
                valid = Alpha(c) || (pos != start && Digit(c)) || (c == '$' && opts.dollar_identifiers);
                if (c == '_' && (At(s, next) == '_' || (pos == start && At(s, next) >= 'A' && At(s, next) <= 'Z')))
                    reserved = true;
            }
            else
            {
                ascii = false;
                if (pos == start && opts.unicode_operators && InRanges(unicode_data::kMathOperators, value))
                {
                    token.type = Kind::ExperimentalUnicodeOperator;
                    token.integer = value;
                    token.has_integer = true;
                    return next;
                }
                valid = pos == start ? InRanges(unicode_data::kStart, value)
                                     : InRanges(unicode_data::kContinue, value);
            }
            if (!valid)
            {
                if (escaped || pos == start)
                {
                    token.Report(escaped ? Code::LexerInvalidIdentifier : Code::LexerInvalidCharacter);
                    pos = next;
                    if (escaped) continue;
                }
                break;
            }
            unsigned current = Combining(value);
            if (value >= 128 && (InRanges(unicode_data::kNfcNo, value)
                || (current && previous > current)
                || ((previous == 0 || previous < current) && Composes(starter, value))))
                token.Report(Code::LexerNonNormalizedIdentifier);
            if (!current) starter = value;
            previous = current;
            pos = next;
        }
        if (pos == start || token.type != Kind::Invalid) return pos;
        token.type = Kind::Identifier;
        if (ascii && joined)
        {
            // Keep physical source offsets, but compare the logical keyword.
            char word[32];
            Size n = 0;
            Size p = start;
            while (p < pos && n < sizeof(word))
            {
                auto width = Splice(s, p);
                if (width) p += width;
                else word[n++] = s[p++];
            }
            if (p == pos) token.type = Lookup(written(buffer(word), n), opts);
        }
        else if (ascii) token.type = Lookup(s.sub(start, pos - start), opts);
        if (token.type == Kind::Invalid) token.type = Kind::Identifier;
        if (token.type == Kind::Identifier)
        {
            token.form = TextForm::Identifier;
            token.value_begin = start;
            token.value_end = pos;
        }
        if (token.type == Kind::KwTrue || token.type == Kind::KwFalse)
        {
            token.integer = token.type == Kind::KwTrue ? 1 : 0;
            token.has_integer = true;
        }
        if (opts.warn_reserved_identifiers && reserved && token.type == Kind::Identifier)
            token.Report(Code::LexerReservedIdentifier, true);
        return pos;
    }
}
