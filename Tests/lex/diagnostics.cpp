/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Lexer.Lexer;
import Lexer.Diagnostics;

using namespace luna;
using namespace luna::lex;
using namespace luna::diag;

struct Sink
{
    auto operator()(const Event& event, const Request& request) const -> bool
    {
        if (event.severity != Severity::Error) return false;
        if (request.code == Code::LexerMulticharacterLiteral) return true;
        return request.primary.begin == 1 && request.primary.end == 6
            && request.primary.line == 2 && request.primary.column == 1
            && EqualText(event.message, text("Digit 2 is invalid for base 2."));
    }
};

auto main() -> int
{
    auto input = text("\n0b102 'ab' u'ab' int");
    Options opts{};
    Lexer lexer(input, opts);
    Token token{};
    Broker broker{};
    broker.policy.warnings_enabled = false;
    Sink sink{};
    char scratch[128];
    for (unsigned i = 0; i < 3; ++i)
    {
        if (!lexer.Next(token)) return 1;
        auto result = Diagnose(token, input, text("file.cpp"), Language::English, broker, buffer(scratch), sink);
        if (result != (i == 1 ? Delivery::Suppressed : Delivery::Emitted)) return 2;
    }
    if (!lexer.Next(token) || token.type != Kind::KwInt) return 3;
    return broker.stats.errors == 2 ? 0 : 4;
}
