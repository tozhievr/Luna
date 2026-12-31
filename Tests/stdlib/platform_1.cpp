/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import std.types;
import std.platform;

constexpr auto test_platform_info() -> void
{
    constexpr auto info = std::platform::platform_info::current();
    constexpr int type = static_cast<std::uint8_t>(info.type);
    constexpr int arch = static_cast<std::uint8_t>(info.arch);

    static_assert(type == 2, "Platform type must be linux");
    static_assert(arch == 2, "Architecture type must be x86_64");
};

auto main() -> int
{
    test_platform_info();
    return 0;
}