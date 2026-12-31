/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Value;
export import Lexer.Number;

export namespace luna::lex
{
    auto Ordinary(Text s, const Options& opts, Token& token) noexcept -> bool
    {
        Size p = token.begin;
        if (Trivia(s, opts, token)) return true;
        char c = s[p];
        if (Literal(s, opts, token)) return false;
        if (Digit(c) || (c == '.' && Digit(At(s, p + 1)))) Number(s, opts, token);
        else if (Alpha(c) || Byte(s, p) >= 128 || Ucn(s, p) || (c == '$' && opts.dollar_identifiers))
            token.end = Identifier(s, p, opts, token);
        else Punctuation(s, opts, token);
        return false;
    }

    struct Field
    {
        Size begin = 0;
        Size end = 0;
        Size debug_end = 0;
        TextForm name = TextForm::Name;
        Size first = 0;
        Size last = 0;
        bool any = false;
    };

    auto TemplateString(Text s, const Options& opts, Token& token, unsigned depth) noexcept -> void;

    auto GetExpression(Text s, Size& p, const Options& opts, Field& field, Token& issue, unsigned depth) noexcept -> bool
    {
        if (depth >= opts.max_interpolation_depth || depth >= 256) return false;
        field.begin = p;
        Kind stack[4096];
        Size level = 0;
        Kind last = Kind::Invalid;
        Size offset = p;
        bool decltype_paren = false;
        while (p < s.size() && !Newline(s[p]))
        {
            if (!level && (s[p] == '}' || s[p] == ';'
                || (s[p] == ':' && (At(s, p + 1) != ':' || (last == Kind::RightParen && !decltype_paren))))) break;
            Token part{};
            part.begin = p;
            bool skip = false;
            if (Starts(s, p, text("t\""))) TemplateString(s, opts, part, depth + 1);
            else skip = Ordinary(s, opts, part);
            if (part.code != Code::Unknown) issue.Report(part.code, part.warning);
            if (part.end <= p || (part.code != Code::Unknown && !part.warning)) return false;
            for (Size i = p; i < part.end; ++i)
                if (Newline(s[i])) return false;
            p = part.end;
            if (skip) continue;
            auto k = part.type;
            bool tick = k == Kind::ExperimentalBacktick;
            if (k == Kind::LeftParen || k == Kind::LeftBracket || k == Kind::LeftBrace
                || k == Kind::SpliceBegin || (tick && (!level || stack[level - 1] != k)))
            {
                if (level == 4096) return false;
                if (!level) decltype_paren = k == Kind::LeftParen && last == Kind::KwDecltype;
                stack[level++] = k;
            }
            else if (k == Kind::RightParen || k == Kind::RightBracket || k == Kind::RightBrace
                     || k == Kind::SpliceEnd || tick)
            {
                auto want = tick ? k : k == Kind::RightParen ? Kind::LeftParen
                    : k == Kind::RightBracket ? Kind::LeftBracket
                    : k == Kind::RightBrace ? Kind::LeftBrace : Kind::SpliceBegin;
                if (!level || stack[--level] != want) return false;
            }
            last = k;
            offset = part.begin;
        }
        if (level) return false;
        field.end = last == Kind::Assign ? offset : p;
        field.debug_end = last == Kind::Assign ? p : field.begin;
        field.first = field.begin;
        field.last = field.end;
        while (field.first < field.last && Horizontal(s[field.first])) ++field.first;
        while (field.last > field.first && Horizontal(s[field.last - 1])) --field.last;
        field.any = last != Kind::Invalid && field.first != field.last;
        if (At(s, p) == ';')
        {
            if (!field.any) return false;
            ++p;
            while (Horizontal(At(s, p))) ++p;
            if (At(s, p) != '"' && !Starts(s, p, text("R\""))) return false;
            Token label{};
            label.begin = p;
            if (!Literal(s, opts, label) || label.type == Kind::UserDefinedStringLiteral) return false;
            if (label.code != Code::Unknown) issue.Report(label.code, label.warning);
            if (label.code != Code::Unknown && !label.warning) return false;
            field.name = label.form;
            field.first = label.value_begin;
            field.last = label.value_end;
            p = label.end;
            while (Horizontal(At(s, p))) ++p;
        }
        return At(s, p) == '}' || At(s, p) == ':';
    }

    // Stop at the next dynamic width/precision expression, or the closing brace.
    struct FormatCursor
    {
        Size pos = 0;
        unsigned level = 0;
        bool done = false;

        auto Advance(Text s, const Options& opts, unsigned depth, Field& field,
                     TextWriter& writer, Token& issue) noexcept -> bool
        {
            while (pos < s.size() && !Newline(s[pos]))
            {
                char c = s[pos];
                if (c == '"') return false;
                if (c == '}')
                {
                    if (!level)
                    {
                        done = true;
                        return true;
                    }
                    --level;
                }
                if (c == '{')
                {
                    writer.Put('{');
                    ++pos;
                    ++level;
                    Field next{};
                    if (!GetExpression(s, pos, opts, next, issue, depth + level)) return false;
                    if (next.any)
                    {
                        field = next;
                        return true;
                    }
                    continue;
                }
                if (c == '\\')
                {
                    if (!writer.Escaped(s, pos, 8, opts, issue)) return false;
                }
                else
                {
                    auto value = Decode(s, pos);
                    if (!Scalar(value))
                    {
                        issue.Report(Code::LexerInvalidUtf8);
                        return false;
                    }
                    writer.Utf8(value);
                }
            }
            return false;
        }
    };

    auto FormatField(Text s, Size& p, const Options& opts, unsigned depth,
                      TextWriter& writer, Token& issue) noexcept -> bool
    {
        FormatCursor cursor{};
        cursor.pos = p;
        writer.Put('{');
        Field field{};
        while (!cursor.done)
            if (!cursor.Advance(s, opts, depth, field, writer, issue)) return false;
        writer.Put('}');
        p = cursor.pos;
        return true;
    }

    auto Segment(Text s, Size& p, const Options& opts, Token& issue) noexcept -> bool
    {
        while (p < s.size() && !Newline(s[p]))
        {
            char c = s[p];
            if ((c == '{' || c == '}') && At(s, p + 1) == c) p += 2;
            else if (c == '}') return false;
            else if (c == '"' || c == '{') return true;
            else if (c == '\\')
            {
                Escape(s, p, 8, opts, issue);
                if (issue.code != Code::Unknown && !issue.warning) return false;
            }
            else if (!Scalar(Decode(s, p)))
            {
                issue.Report(Code::LexerInvalidUtf8);
                return false;
            }
        }
        return false;
    }

    auto TemplateString(Text s, const Options& opts, Token& token, unsigned depth) noexcept -> void
    {
        Size p = token.begin + 2;
        token.type = Kind::ExperimentalTemplateStringBegin;
        while (depth < opts.max_interpolation_depth && depth < 256 && Segment(s, p, opts, token))
        {
            if (s[p++] == '"')
            {
                Token suffix{};
                if (Alpha(At(s, p)) || Ucn(s, p) || Byte(s, p) >= 128 || (opts.dollar_identifiers && At(s, p) == '$'))
                {
                    p = Identifier(s, p, opts, suffix);
                    if (suffix.code != Code::Unknown) token.Report(suffix.code, suffix.warning);
                }
                token.end = p;
                return;
            }
            Field field{};
            if (!GetExpression(s, p, opts, field, token, depth + 2) || !field.any) break;
            TextWriter discard{};
            if (!FormatField(s, p, opts, depth + 2, discard, token)) break;
            ++p;
        }
        while (p < s.size() && !Newline(s[p])) ++p;
        token.end = p;
        token.Report(Code::ExperimentalInvalidInterpolation);
    }
}
