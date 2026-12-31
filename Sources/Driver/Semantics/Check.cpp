/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Core.Session;

using namespace luna;

extern "C" int getchar();
extern "C" int putchar(int c);

Session session;

struct Output
{
    auto operator()(Text value) -> void
    {
        for (unsigned i = 0; i < value.size(); ++i)
        {
            putchar(static_cast<unsigned char>(value[i]));
        }
    }
};

auto main() -> int
{
    unsigned n = 0;
    int c = getchar();
    while (c != -1)
    {
        if (n == Session::sourceLimit) return 3;
        session.source[n++] = static_cast<char>(c);
        c = getchar();
    }
    Output output{};
    return session.Analyze(n, text("<stdin>"), output);
}
