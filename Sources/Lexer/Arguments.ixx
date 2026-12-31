/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Common;

export namespace luna::lex
{
    auto DiagnosticArguments(const Token& token, Text source, Text& first, Text& second) noexcept -> void
    {
        auto value = token.Spelling(source);
        if (token.code == Code::LexerInvalidDigit || token.code == Code::LexerInvalidOctalDigit)
        {
            bool binary = token.code == Code::LexerInvalidDigit;
            second = binary ? text("2") : text("8");
            for (Size i = 0; i < value.size(); ++i)
            {
                if (Digit(value[i]) && value[i] >= (binary ? '2' : '8'))
                {
                    value = value.sub(i, 1);
                    break;
                }
            }
        }
        if (token.code == Code::LexerUnknownUnicodeName)
        {
            for (Size i = 0; i < value.size(); ++i)
            {
                if (!Starts(value, i, text("\\N{"))) continue;
                Size j = i + 3;
                while (j < value.size() && value[j] != '}') ++j;
                value = value.sub(i + 3, j - i - 3);
                break;
            }
        }
        first = value;
    }
}
