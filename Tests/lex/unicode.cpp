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
    if (UnicodeName(text("ABACUS")) != 0x1f9ee) return 1;
    if (UnicodeName(text("GREEK SMALL LETTER PI")) != 0x3c0) return 2;
    if (UnicodeName(text("CJK UNIFIED IDEOGRAPH-4E00")) != 0x4e00) return 3;
    if (UnicodeName(text("HANGUL SYLLABLE GA")) != 0xac00) return 4;
    if (Scalar(UnicodeName(text("CJK UNIFIED IDEOGRAPH-4e00")))) return 5;
    Options opts{};
    auto input = text("\\N{GREEK SMALL LETTER PI} \\N{BAD NAME} e\\u0301 x");
    Lexer lexer(input, opts);
    Token t{};
    if (!lexer.Next(t) || t.type != Kind::Identifier || t.end != 25) return 6;
    if (!lexer.Next(t) || t.code != Code::LexerUnknownUnicodeName) return 7;
    if (!lexer.Next(t) || t.code != Code::LexerNonNormalizedIdentifier) return 8;
    if (!lexer.Next(t) || t.type != Kind::Identifier) return 9;
    return 0;
}
