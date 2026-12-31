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
    opts.cpp29 = false;
    auto input = text("i\\\nnt x\\\r\ny \\u0041 0o17 1e+ 0x1.fp3 0b101'010 \"bad\n/*");
    Lexer lexer(input, opts);
    Token t{};
    if (!lexer.Next(t) || t.type != Kind::KwInt || t.end != 5) return 1;
    if (!lexer.Next(t) || t.type != Kind::Identifier || t.end - t.begin != 5) return 2;
    if (!lexer.Next(t) || t.code != Code::LexerInvalidUniversalCharacter || t.line != 3) return 3;
    if (!lexer.Next(t) || t.code != Code::LexerOctalPrefixRequiresCpp29 || t.has_integer) return 4;
    if (!lexer.Next(t) || t.code != Code::LexerMissingExponentDigits) return 5;
    if (!lexer.Next(t) || t.type != Kind::FloatingLiteralHexadecimal) return 6;
    if (!lexer.Next(t) || !t.has_integer || t.integer != 42) return 7;
    if (!lexer.Next(t) || t.code != Code::LexerUnterminatedString) return 8;
    if (!lexer.Next(t) || t.code != Code::LexerUnterminatedComment) return 9;
    if (!lexer.Next(t) || t.type != Kind::EndOfFile || lexer.Next(t)) return 10;
    return 0;
}
