import std;
import light.lexer.rules;

void emit(unsigned value)
{
    for (unsigned i = 0; i < 4; ++i)
    {
        std::putchar(static_cast<int>(value & 255u));
        value >>= 8u;
    }
}

auto main() -> int
{
    using namespace light::lexer;
    bool physical = std::getchar() == '0';
    LexerRuleOptions opts;
    opts.version = LexerLanguageVersion::Cpp29Draft;
    opts.template_strings = !physical;
    LightLexer lexer({.preserve_trivia = physical}, opts);
    std::string source(std::istreambuf_iterator<char>(std::cin), {});
    for (const auto& token : lexer.process(source))
    {
        emit(static_cast<unsigned>(token.type));
        emit(token.lexeme.size());
        emit(token.pos & 0xffffffffull);
        emit(token.pos >> 32);
        if (physical) continue;
        emit(token.val.index());
        if (token.val.index() == 4)
        {
            const auto& value = std::get<4>(token.val);
            emit(value.size());
            for (unsigned char c : value) std::putchar(c);
        }
        else if (token.val.index())
        {
            std::uint64_t bits = 0;
            if (token.val.index() == 1) bits = std::get<1>(token.val);
            if (token.val.index() == 2) bits = std::bit_cast<std::uint64_t>(std::get<2>(token.val));
            if (token.val.index() == 3) bits = std::get<3>(token.val);
            emit(bits);
            emit(bits >> 32);
        }
    }
}
