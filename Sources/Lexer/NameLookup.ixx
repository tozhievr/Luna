/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Common;
export import Lexer.UnicodeCore;

export namespace luna::lex
{
    [[nodiscard]] auto UnicodeName(Text key) noexcept -> unsigned
    {
        if (key.empty() || key.size() > 128) return 0x110000;
        return UnicodeByName(&key[0], static_cast<unsigned>(key.size()));
    }
}
