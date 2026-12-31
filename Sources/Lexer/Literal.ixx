/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Identifier;
export import Lexer.Trivia;

export namespace luna::lex
{
    auto Escape(Text s, Size& p, unsigned bits, const Options& opts, Token& token) noexcept -> unsigned
    {
        if (Ucn(s, p))
        {
            return Universal(s, p, token);
        }
        ++p;
        if (p == s.size())
        {
            token.Report(Code::LexerInvalidEscape);
            return 0;
        }
        char c = s[p++];
        if (c == 'a') return 7;
        if (c == 'b') return 8;
        if (c == 'f') return 12;
        if (c == 'n') return 10;
        if (c == 'r') return 13;
        if (c == 't') return 9;
        if (c == 'v') return 11;
        if (c == '\\' || c == 39 || c == '"' || c == '?') return static_cast<unsigned>(c);
        bool octal = c >= '0' && c <= '7';
        if (!octal && c != 'x' && c != 'o')
        {
            if (!opts.allow_conditional_escapes || Digit(c) || c < 33 || c > 126) token.Report(Code::LexerInvalidEscape);
            return static_cast<unsigned>(c);
        }
        bool braces = !octal && At(s, p) == '{';
        if (c == 'o' && !braces)
        {
            token.Report(Code::LexerInvalidEscape);
            return 0;
        }
        if (octal) --p;
        if (braces) ++p;
        unsigned base = c == 'x' ? 16 : 8;
        Size start = p;
        std::uint64_t value = 0;
        while (HexDigit(At(s, p)) < base && (!octal || p - start < 3))
        {
            if (value <= 0xffffffffull) value = value * base + HexDigit(s[p]);
            ++p;
        }
        if (p == start || (braces && At(s, p) != '}')) token.Report(Code::LexerInvalidEscape);
        if (braces && At(s, p) == '}') ++p;
        if (value >= (1ull << bits)) token.Report(Code::LexerEscapeOutOfRange);
        return static_cast<unsigned>(value);
    }

    auto RawBody(Text s, Size& p, const Options& opts, Token& token) noexcept -> bool
    {
        Size start = p;
        while (p < s.size() && s[p] != '(' && s[p] != ')' && s[p] != '\\'
               && Byte(s, p) > 32 && Byte(s, p) < 127) ++p;
        if (p - start > 16 || At(s, p) != '(')
        {
            token.Report(p - start > 16 ? Code::LexerRawDelimiterTooLong : Code::LexerInvalidRawDelimiter);
            p = start;
            while (p < s.size() && !Newline(s[p]) && s[p] != '"') ++p;
            if (At(s, p) == '"') ++p;
            return false;
        }
        auto delimiter = s.sub(start, p - start);
        ++p;
        token.form = TextForm::Raw;
        token.value_begin = p;
        while (p < s.size())
        {
            if (s[p] == ')' && Starts(s, p + 1, delimiter) && At(s, p + 1 + delimiter.size()) == '"')
            {
                token.value_end = p;
                p += 2 + delimiter.size();
                return true;
            }
            auto c = Decode(s, p);
            if (!Scalar(c)) token.Report(Code::LexerInvalidUtf8);
            if (opts.warn_bidi_controls && Bidi(c)) token.Report(Code::LexerBidirectionalControl, true);
        }
        token.Report(Code::LexerUnterminatedRawString);
        return false;
    }

    auto Literal(Text s, const Options& opts, Token& token) noexcept -> bool
    {
        Size p = token.begin;
        unsigned encoding = 0;
        if (s[p] == 'u' && At(s, p + 1) == '8') encoding = 1;
        else if (s[p] == 'u') encoding = 2;
        else if (s[p] == 'U') encoding = 3;
        else if (s[p] == 'L') encoding = 4;
        if (encoding) p += encoding == 1 ? 2 : 1;
        bool raw = At(s, p) == 'R';
        if (raw) ++p;
        char quote = At(s, p);
        bool character = quote == 39;
        if (quote != '"' && (!character || raw)) return false;
        ++p;
        Kind base = raw ? Kind::RawStringLiteral : character ? Kind::CharacterLiteral : Kind::StringLiteral;
        token.type = static_cast<Kind>(static_cast<unsigned>(base) + encoding);
        bool closed = false;
        if (raw) closed = RawBody(s, p, opts, token);
        else
        {
            unsigned bits = encoding < 2 ? 8 : encoding == 2 ? 16 : encoding == 3 ? 32
                          : opts.wchar_bits == 16 ? 16 : 32;
            if (!character)
            {
                token.form = TextForm::Quoted;
                token.value_begin = p;
            }
            Size count = 0;
            while (p < s.size() && !Newline(s[p]))
            {
                if (s[p] == quote)
                {
                    ++p;
                    if (!character) token.value_end = p - 1;
                    closed = true;
                    break;
                }
                if (s[p] == '\\')
                {
                    auto n = Splice(s, p);
                    if (n)
                    {
                        p += n;
                        continue;
                    }
                    bool unicode = Ucn(s, p);
                    auto value = Escape(s, p, bits, opts, token);
                    if (character)
                    {
                        token.integer = value;
                        if (unicode && ((bits == 8 && value >= 128) || (bits == 16 && value >= 65536)))
                            token.Report(Code::LexerUnencodableCharacter);
                    }
                }
                else
                {
                    auto c = Decode(s, p);
                    if (character) token.integer = c;
                    if (!Scalar(c)) token.Report(Code::LexerInvalidUtf8);
                    if (opts.warn_bidi_controls && Bidi(c)) token.Report(Code::LexerBidirectionalControl, true);
                    if (character && ((bits == 8 && c >= 128) || (bits == 16 && c >= 65536)))
                        token.Report(Code::LexerUnencodableCharacter);
                }
                ++count;
            }
            if (!closed) token.Report(character ? Code::LexerUnterminatedCharacter : Code::LexerUnterminatedString);
            token.has_integer = character && count == 1 && closed;
            if (character && !count) token.Report(Code::LexerEmptyCharacterLiteral);
            if (character && count > 1)
            {
                if (encoding || !opts.allow_ordinary_multicharacter) token.Report(Code::LexerMulticharacterLiteral);
                else if (opts.warn_multicharacter_literals) token.Report(Code::LexerMulticharacterLiteral, true);
            }
        }
        if (closed && p < s.size() && (Alpha(s[p]) || Byte(s, p) >= 128 || Ucn(s, p)
            || (opts.dollar_identifiers && s[p] == '$')))
        {
            Token id{};
            auto end = Identifier(s, p, opts, id);
            if (end > p && id.type != Kind::ExperimentalUnicodeOperator)
            {
                if (id.code != Code::Unknown) token.Report(id.code, id.warning);
                token.type = character ? Kind::UserDefinedCharacterLiteral : Kind::UserDefinedStringLiteral;
                p = end;
            }
        }
        token.end = p;
        return true;
    }
}
