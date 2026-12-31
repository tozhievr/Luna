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
    Options opts{};
    Lexer lexer(text("0x1.fp3 1.25e-1f 0.1 1e9999 2.0L 0e1 U'\\u03c0' '\\n'"), opts);
    Token t{};
    if (!lexer.Next(t) || !t.has_floating || t.floating != 15.5) return 1;
    if (!lexer.Next(t) || !t.has_floating || t.floating != 0.125) return 2;
    if (!lexer.Next(t) || t.floating != 0.1) return 3;
    if (!lexer.Next(t) || t.has_floating) return 4;
    if (!lexer.Next(t) || t.has_floating) return 5;
    if (!lexer.Next(t) || !t.has_floating || t.floating != 0.0) return 6;
    if (!lexer.Next(t) || !t.has_integer || t.integer != 960) return 7;
    if (!lexer.Next(t) || !t.has_integer || t.integer != 10) return 8;
    return 0;
}
