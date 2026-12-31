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
    opts.template_strings = true;
    auto source = text("t\"{{{x=:>{w}}}}\"_id  t\"{(a]}\"\nint");
    Lexer lexer(source, opts);
    Token t{};
    char out[8];
    Size n = 0;
    if (!lexer.Next(t) || t.type != Kind::ExperimentalTemplateStringBegin || t.end != 2) return 1;
    if (!lexer.Next(t) || DecodeText(t, source, opts, buffer(out), n) != DecodeResult::Ok
        || n != 3 || out[0] != '{' || out[1] != 'x' || out[2] != '=') return 2;
    if (!lexer.Next(t) || t.type != Kind::ExperimentalTemplateStringInterpolationBegin) return 3;
    if (!lexer.Next(t) || t.begin != t.end) return 4;
    if (DecodeText(t, source, opts, Buffer{}, n) != DecodeResult::NeedSpace || n != 6) return 5;
    if (DecodeText(t, source, opts, buffer(out), n) != DecodeResult::Ok
        || !Starts(written(buffer(out), n), 0, text("{:>{}}"))) return 6;
    unsigned expressions = 0;
    while (lexer.Next(t) && t.type != Kind::ExperimentalTemplateStringEnd)
    {
        if (t.type == Kind::ExperimentalTemplateStringExpressionBegin) ++expressions;
    }
    if (expressions != 2 || t.type != Kind::ExperimentalTemplateStringEnd) return 7;
    if (DecodeText(t, source, opts, buffer(out), n) != DecodeResult::Ok || n != 3) return 8;
    if (!lexer.Next(t) || t.code != Code::ExperimentalInvalidInterpolation) return 9;
    if (!lexer.Next(t) || t.type != Kind::KwInt || t.line != 2) return 10;
    return 0;
}
