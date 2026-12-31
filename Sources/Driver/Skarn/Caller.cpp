/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

extern "C" long caller(long x, long y);

auto main() -> int
{
    for (long x = -10; x <= 10; ++x)
        for (long y = -12; y <= 12; ++y)
            if (caller(x, y) != 10 * x + 9 * y) return 1;
    return 0;
}
