/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Literal;

export namespace luna::lex
{
    struct TextWriter
    {
        Buffer output;
        Size size = 0;

        auto Put(char c) noexcept -> void
        {
            if (size < output.size()) output[size] = c;
            ++size;
        }

        auto Utf8(unsigned c) noexcept -> void
        {
            if (c < 128)
            {
                Put(static_cast<char>(c));
                return;
            }
            if (c < 2048) Put(static_cast<char>(192 | (c >> 6)));
            else
            {
                if (c < 65536) Put(static_cast<char>(224 | (c >> 12)));
                else
                {
                    Put(static_cast<char>(240 | (c >> 18)));
                    Put(static_cast<char>(128 | ((c >> 12) & 63)));
                }
                Put(static_cast<char>(128 | ((c >> 6) & 63)));
            }
            Put(static_cast<char>(128 | (c & 63)));
        }

        auto Escaped(Text s, Size& p, unsigned bits, const Options& opts, Token& issue) noexcept -> bool
        {
            bool unicode = Ucn(s, p);
            unsigned value = Escape(s, p, bits, opts, issue);
            if (issue.code != Code::Unknown && !issue.warning) return false;
            if (bits == 8 && !unicode) Put(static_cast<char>(value));
            else if (Scalar(value)) Utf8(value);
            else return false;
            return true;
        }

        auto Append(Text s, TextForm form, unsigned bits, const Options& opts) noexcept -> bool
        {
            Size p = 0;
            Token issue{};
            while (p < s.size())
            {
                char c = s[p];
                if (c == '\\' && form != TextForm::Raw && form != TextForm::Name)
                {
                    auto skip = Splice(s, p);
                    if (skip) p += skip;
                    else if (!Escaped(s, p, bits, opts, issue)) return false;
                    continue;
                }
                ++p;
                if (form == TextForm::Raw && c == '\r')
                {
                    if (At(s, p) == '\n') ++p;
                    c = '\n';
                }
                if (form == TextForm::Segment && (c == '{' || c == '}') && At(s, p) == c) ++p;
                Put(c);
            }
            return true;
        }
    };

    enum class DecodeResult : unsigned { Ok, NoValue, NeedSpace };
}
