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
    opts.preserve_trivia = true;
    opts.template_strings = true;
    auto source = text("/* a */\r\nt\"a{{b}}{x + 1}\" R\"x(a)x\"_tag");
    Lexer lexer(source, opts);
    Token t{};
    if (!lexer.Next(t) || t.type != Kind::BlockComment) return 1;
    if (!lexer.Next(t) || t.type != Kind::NewLine || t.end - t.begin != 2) return 2;
    if (!lexer.Next(t) || t.type != Kind::ExperimentalTemplateStringBegin || t.column != 1) return 3;
    if (!lexer.Next(t) || t.type != Kind::Whitespace) return 4;
    if (!lexer.Next(t) || t.type != Kind::UserDefinedStringLiteral) return 5;

    char data[3];
    data[0] = static_cast<char>(255);
    data[1] = ';';
    data[2] = 0;
    Lexer broken(written(buffer(data), 3), opts);
    if (!broken.Next(t) || t.code != Code::LexerInvalidUtf8 || t.end != 1) return 6;
    if (!broken.Next(t) || t.type == Kind::Invalid || t.end != 2) return 7;
    if (!broken.Next(t) || t.code != Code::LexerNullCharacter || t.end != 3) return 8;
    if (!broken.Next(t) || t.type != Kind::EndOfFile || broken.Next(t)) return 9;
    return 0;
}
