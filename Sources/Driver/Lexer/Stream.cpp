/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Lexer.Lexer;
using namespace luna;
using namespace luna::lex;
extern "C" int getchar();
extern "C" int putchar(int value);
void Emit(unsigned value)
{
    for (unsigned i = 0; i < 4; ++i)
    {
        putchar(static_cast<int>(value & 255u));
        value >>= 8u;
    }
}
int main()
{
    bool physical = getchar() == 48;
    char scratch[1048576];
    char bytes[1048576];
    Size len = 0;
    while (len < sizeof(bytes))
    {
        int c = getchar();
        if (c == -1) break;
        bytes[len++] = static_cast<char>(c);
    }
    Options options{};
    options.preserve_trivia = physical;
    options.template_strings = !physical;
    auto input = written(buffer(bytes), len);
    Lexer lexer(input, options);
    Token t{};
    while (lexer.Next(t))
    {
        Emit(static_cast<unsigned>(t.type));
        Emit(static_cast<unsigned>(t.end - t.begin));
        Emit(static_cast<unsigned>(t.line));
        Emit(static_cast<unsigned>(t.column));
        if (physical) continue;
        Size size = 0;
        auto status = DecodeText(t, input, options, buffer(scratch), size);
        if (status == DecodeResult::NeedSpace) return 1;
        if (status == DecodeResult::Ok)
        {
            Emit(4);
            Emit(static_cast<unsigned>(size));
            for (Size i = 0; i < size; ++i) putchar(static_cast<unsigned char>(scratch[i]));
        }
        else if (t.has_integer || t.has_floating)
        {
            bool boolean = t.type == Kind::KwTrue || t.type == Kind::KwFalse;
            Emit(boolean ? 3 : t.has_floating ? 2 : 1);
            auto bits = t.integer;
            if (t.has_floating) bits = __builtin_bit_cast(std::uint64_t, t.floating);
            Emit(static_cast<unsigned>(bits));
            Emit(static_cast<unsigned>(bits >> 32));
        }
        else Emit(0);
    }
    return 0;
}
