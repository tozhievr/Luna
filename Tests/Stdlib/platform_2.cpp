/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import std.types;
import std.platform;

auto main() -> int
{
    if constexpr (std::is_same_v<std::platform::current_platform_t, std::platform::platform_linux_t>)
    {
        static_assert(std::is_same_v<
            std::platform::current_arch_t,
            std::platform::arch_x64_t>,
            "Architecture type must be x86_64");
    }
    else
    {
        static_assert(false, "Platform type must be linux");
    }
    return 0;
}