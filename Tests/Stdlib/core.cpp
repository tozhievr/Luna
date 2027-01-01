/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import std.traits;
import std.utility;
import std.platform;

static_assert(std::is_same_v<std::remove_cvref_t<const int&>, int>);
static_assert(std::is_integral_v<const unsigned long long>);
static_assert(std::is_floating_point_v<volatile double>);
static_assert(!std::is_integral_v<float>);
static_assert(std::is_same_v<std::conditional_t<false, int, double>, double>);
static_assert(sizeof(std::uint64_t) == 8);
static_assert(std::to_integer<int>(std::byte{42}) == 42);

auto main() -> int
{
    int x = 10;
    int y = 20;
    std::swap(x, y);
    return x == 20 && y == 10 ? 0 : 1;
}
