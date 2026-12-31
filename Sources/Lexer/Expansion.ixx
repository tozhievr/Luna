/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.TemplateString;

export namespace luna::lex
{
    // Metadata uses source ranges, so a token can be decoded after next().
    [[nodiscard]] auto DecodeText(const Token& token, Text s, const Options& opts,
                                   Buffer out, Size& length) noexcept -> DecodeResult
    {
        length = 0;
        if (token.form == TextForm::None || token.type == Kind::Invalid || token.begin > token.end
            || token.end > s.size() || token.value_begin > token.value_end || token.value_end > s.size())
            return DecodeResult::NoValue;
        TextWriter writer{};
        writer.output = out;
        if (token.form == TextForm::Format)
        {
            Token issue{};
            Size p = token.value_begin;
            if (!FormatField(s, p, opts, 2, writer, issue)) return DecodeResult::NoValue;
        }
        else
        {
            if (token.form == TextForm::Segment && !writer.Append(token.Spelling(s), token.form, 8, opts))
                return DecodeResult::NoValue;
            auto form = token.form == TextForm::Segment ? TextForm::Name : token.form;
            unsigned bits = 8;
            if (form == TextForm::Quoted && token.end > token.begin)
            {
                char prefix = s[token.begin];
                if (prefix == 'u' && At(s, token.begin + 1) != '8') bits = 16;
                if (prefix == 'U') bits = 32;
                if (prefix == 'L') bits = opts.wchar_bits == 16 ? 16 : 32;
            }
            auto value = s.sub(token.value_begin, token.value_end - token.value_begin);
            if (!writer.Append(value, form, bits, opts)) return DecodeResult::NoValue;
        }
        length = writer.size;
        return length <= out.size() ? DecodeResult::Ok : DecodeResult::NeedSpace;
    }

    enum class Phase : unsigned
    {
        Text, Open, Format, Comma, Name, Begin, Expression, Next, Close
    };

    struct Frame
    {
        Phase phase;
        Size pos;
        Size opening;
        Field field;
        FormatCursor cursor;
    };

    class Expansion
    {
        // Each nested template consumes three levels of grammar depth.
        Frame frames_[86];
        unsigned count_ = 0;
        Size base_ = 0;
        Size line_ = 1;
        Size column_ = 1;

        auto Push(Size start) noexcept -> void
        {
            auto& frame = frames_[count_++];
            frame.phase = Phase::Text;
            frame.pos = start + 2;
        }

    public:
        auto Start(Token& token) noexcept -> void
        {
            base_ = token.begin;
            line_ = token.line;
            column_ = token.column;
            Push(base_);
            token.end = base_ + 2;
        }

        auto Active() const noexcept -> bool { return count_ != 0; }

        // Only called for a complete, validated envelope.
        auto Next(Text s, const Options& opts, Token& result) noexcept -> bool
        {
            while (count_)
            {
                auto& f = frames_[count_ - 1];
                Token t{};
                Token issue{};
                t.begin = f.pos;
                t.end = f.pos;
                if (f.phase == Phase::Text)
                {
                    t.type = Kind::StringLiteral;
                    t.form = TextForm::Segment;
                    if (!Segment(s, f.pos, opts, issue)) return false;
                    t.end = f.pos;
                    if (s[f.pos] == '"') f.phase = Phase::Close;
                    else
                    {
                        f.opening = f.pos++;
                        Field field{};
                        if (!GetExpression(s, f.pos, opts, field, issue, 2)) return false;
                        f.field = field;
                        t.value_begin = field.begin;
                        t.value_end = field.debug_end;
                        f.cursor.pos = f.pos;
                        f.cursor.level = 0;
                        f.cursor.done = false;
                        f.phase = Phase::Open;
                    }
                }
                else if (f.phase == Phase::Close)
                {
                    t.type = Kind::ExperimentalTemplateStringEnd;
                    Size p = f.pos + 1;
                    if (Alpha(At(s, p)) || Ucn(s, p) || Byte(s, p) >= 128 || (opts.dollar_identifiers && At(s, p) == '$'))
                    {
                        t.form = TextForm::Identifier;
                        t.value_begin = p;
                        p = Identifier(s, p, opts, issue);
                        t.value_end = p;
                    }
                    t.end = p;
                    --count_;
                    if (count_) frames_[count_ - 1].pos = p;
                }
                else if (f.phase == Phase::Open)
                {
                    t.type = Kind::ExperimentalTemplateStringInterpolationBegin;
                    t.begin = f.opening;
                    t.end = t.begin + 1;
                    f.phase = Phase::Format;
                }
                else if (f.phase == Phase::Format)
                {
                    t.type = Kind::StringLiteral;
                    t.begin = f.opening;
                    t.end = t.begin;
                    t.form = TextForm::Format;
                    t.value_begin = f.cursor.pos;
                    t.value_end = t.value_begin;
                    f.phase = Phase::Comma;
                }
                else if (f.phase == Phase::Comma)
                {
                    t.type = Kind::Comma;
                    t.begin = f.opening;
                    t.end = t.begin;
                    f.phase = Phase::Name;
                }
                else if (f.phase == Phase::Name)
                {
                    t.type = Kind::StringLiteral;
                    t.begin = f.field.begin;
                    t.end = t.begin;
                    t.form = f.field.name;
                    t.value_begin = f.field.first;
                    t.value_end = f.field.last;
                    f.phase = Phase::Begin;
                }
                else if (f.phase == Phase::Begin)
                {
                    t.type = Kind::ExperimentalTemplateStringExpressionBegin;
                    f.pos = f.field.begin;
                    t.begin = f.pos;
                    t.end = f.pos;
                    f.phase = Phase::Expression;
                }
                else if (f.phase == Phase::Expression)
                {
                    if (f.pos == f.field.end)
                    {
                        t.type = Kind::ExperimentalTemplateStringExpressionEnd;
                        f.phase = Phase::Next;
                    }
                    else if (Starts(s, f.pos, text("t\"")))
                    {
                        if (count_ == 86) return false;
                        t.type = Kind::ExperimentalTemplateStringBegin;
                        t.end = f.pos + 2;
                        Push(f.pos);
                    }
                    else
                    {
                        bool skip = Ordinary(s, opts, t);
                        if (t.end <= f.pos || t.end > f.field.end) return false;
                        f.pos = t.end;
                        if (skip) continue;
                    }
                }
                else
                {
                    TextWriter discard{};
                    if (!f.cursor.Advance(s, opts, 2, f.field, discard, issue)) return false;
                    if (!f.cursor.done)
                    {
                        f.phase = Phase::Begin;
                        continue;
                    }
                    t.type = Kind::ExperimentalTemplateStringInterpolationEnd;
                    t.begin = f.cursor.pos;
                    t.end = t.begin + 1;
                    f.pos = t.end;
                    f.phase = Phase::Text;
                }
                t.line = line_;
                t.column = column_ + (t.begin - base_);
                result = t;
                return true;
            }
            return false;
        }
    };
}
