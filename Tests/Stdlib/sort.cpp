/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import std.algorithm;

struct Greater
{
    constexpr auto operator()(int a, int b) const noexcept -> bool
    {
        return a > b;
    }
};

auto main() -> int
{
    int values[20];
    for (int i = 0; i < 20; ++i)
    {
        values[i] = i;
    }
    std::sort(values, values + 20, Greater{});
    for (int i = 0; i < 20; ++i)
    {
        if (values[i] != 19 - i)
        {
            return 1;
        }
    }
    return 0;
}
