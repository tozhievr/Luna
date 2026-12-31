/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Lexer.Lexer;
using namespace luna;
using namespace luna::lex;

auto main() -> int
{
    Options options{};
    auto source = text("int x = 0o17;\r\n// abc\nreturn x;");
    Lexer lexer(source, options);
    Token token{};
    if (!lexer.Next(token) || token.type != Kind::KwInt || token.end != 3) return 1;
    if (!lexer.Next(token) || token.type != Kind::Identifier) return 2;
    if (!lexer.Next(token) || token.type != Kind::Assign) return 3;
    if (!lexer.Next(token) || token.type != Kind::IntegerLiteralOctalExplicit || token.integer != 15) return 4;
    if (!lexer.Next(token) || token.end != 13) return 5;
    if (!lexer.Next(token) || token.type != Kind::KwReturn || token.line != 3 || token.column != 1) return 6;
    if (!lexer.Next(token) || token.type != Kind::Identifier) return 7;
    if (!lexer.Next(token) || token.end != source.size()) return 8;
    if (!lexer.Next(token) || token.type != Kind::EndOfFile || lexer.Next(token)) return 9;
    return 0;
}
