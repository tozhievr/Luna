/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Unicode;

export namespace luna::lex
{
    [[nodiscard]] auto LineBreak(Text s, Size pos) noexcept -> Size
    {
        if (At(s, pos) == '\r' && At(s, pos + 1) == '\n') return 2;
        return Newline(At(s, pos)) ? 1 : 0;
    }

    [[nodiscard]] auto Splice(Text s, Size pos) noexcept -> Size
    {
        if (At(s, pos) != '\\') return 0;
        Size p = pos + 1;
        auto n = LineBreak(s, p);
        return n ? p - pos + n : 0;
    }

    auto Trivia(Text s, const Options& opts, Token& token) noexcept -> bool
    {
        Size start = token.begin;
        Size p = start;
        if (Newline(s[p]))
        {
            token.type = Kind::NewLine;
            token.end = p + LineBreak(s, p);
            return true;
        }
        if (!p && Byte(s, 0) == 239 && Byte(s, 1) == 187 && Byte(s, 2) == 191) p = 3;
        while (p < s.size())
        {
            if (Horizontal(s[p])) ++p;
            else
            {
                auto n = Splice(s, p);
                if (!n) break;
                p += n;
            }
        }
        if (p != start)
        {
            token.type = Kind::Whitespace;
            token.end = p;
            return true;
        }
        if (s[p] != '/' || (At(s, p + 1) != '/' && At(s, p + 1) != '*')) return false;
        bool block = s[p + 1] == '*';
        token.type = block ? Kind::BlockComment : Kind::LineComment;
        p += 2;
        while (p < s.size())
        {
            if (block && s[p] == '*' && At(s, p + 1) == '/')
            {
                token.end = p + 2;
                return true;
            }
            if (!block)
            {
                if (Newline(s[p])) break;
                auto n = Splice(s, p);
                if (n)
                {
                    p += n;
                    continue;
                }
            }
            auto c = Decode(s, p);
            if (!Scalar(c)) token.Report(Code::LexerInvalidUtf8);
            if (!c) token.Report(Code::LexerNullCharacter, true);
            if (opts.warn_bidi_controls && Bidi(c)) token.Report(Code::LexerBidirectionalControl, true);
        }
        if (block) token.Report(Code::LexerUnterminatedComment);
        token.end = p;
        return true;
    }
}
