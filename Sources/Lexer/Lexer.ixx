/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Expansion;

export namespace luna::lex
{
    auto Scan(Text source, const Options& opts, Token& token) noexcept -> bool
    {
        Size p = token.begin;
        if (p >= source.size())
        {
            token.type = Kind::EndOfFile;
            token.begin = source.size();
            token.end = token.begin;
            return false;
        }
        if (!opts.template_strings || !Starts(source, p, text("t\""))) return Ordinary(source, opts, token);
        TemplateString(source, opts, token, 0);
        return false;
    }

    class Lexer
    {
        Text source_;
        Options options_;
        Size pos_ = 0;
        Size line_ = 1;
        Size column_ = 1;
        bool finished_ = false;
        Expansion expansion_;

    public:
        Lexer(Text source, const Options& opts, Size begin = 0, Size line = 1) noexcept
            : source_(source), options_(opts), pos_(begin), line_(line)
        {
            if (pos_ > source_.size()) pos_ = source_.size();
        }

        [[nodiscard]] auto Next(Token& result) noexcept -> bool
        {
            if (expansion_.Active()) return expansion_.Next(source_, options_, result);
            while (!finished_)
            {
                Token token{};
                token.begin = pos_;
                token.line = line_;
                token.column = column_;
                if (pos_ == source_.size())
                {
                    finished_ = true;
                    token.type = Kind::EndOfFile;
                    token.end = pos_;
                    result = token;
                    return true;
                }
                bool skip = Scan(source_, options_, token);
                if (token.end <= pos_ || token.end > source_.size())
                {
                    token.end = pos_ + 1;
                    token.Report(Code::LexerInvalidCharacter);
                }
                if (token.code != Code::Unknown && !token.warning)
                {
                    token.type = Kind::Invalid;
                    token.form = TextForm::None;
                    token.has_integer = false;
                    token.has_floating = false;
                }
                while (pos_ < token.end)
                {
                    char c = source_[pos_++];
                    if (c == '\r' || (c == '\n' && (pos_ == 1 || source_[pos_ - 2] != '\r')))
                    {
                        ++line_;
                        column_ = 1;
                    }
                    else if (c != '\n') ++column_;
                }
                if (skip && !options_.preserve_trivia && token.code == Code::Unknown) continue;
                if (!options_.preserve_trivia && token.type == Kind::ExperimentalTemplateStringBegin)
                    expansion_.Start(token);
                result = token;
                return true;
            }
            return false;
        }
    };
}
