/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.identity;
import std.types;
import std.traits;

export namespace std::platform
{
    /*
        Luna Compiler ABIv1
        Platform Type Layout: 8 bits (1 byte)
    */
    [[luna_comptime]] enum class platform_type : uint8_t
    {
        unknown = 0,
        windows = 1,
        linux   = 2,
        macos   = 3,
        android = 4,
        ios     = 5,
        nextos  = 6,
    };

    /*
        Luna Compiler ABIv1
        Architecture Type Layout: 8 bits (1 byte)
    */
    [[luna_comptime]] enum class architecture_type : uint8_t
    {
        unknown = 0,
        x86     = 1,
        x64     = 2,
        arm     = 3,
        arm64   = 4,
    };

    /*
        Luna Compiler ABIv1
        Platform Info Layout: 16 bits (2 bytes)
    */
    [[luna_comptime, luna_always_inline]] struct platform_info
    {
        platform_type type;
        architecture_type arch;

        static [[luna_comptime]] platform_info current() noexcept
        {
            return platform_info();
        }

    private:
        constexpr platform_info() noexcept
        {
            this->type = __luna_platform_type();
            this->arch = __luna_architecture_type();
        }
    };

    static_assert(sizeof(platform_info)  == 2, "platform_info must be packed");
    static_assert(alignof(platform_info) == 1, "platform_info must be packed");

    __luna_consteval_context
    {
        struct platform_linux_t     {};
        struct platform_windows_t   {};
        struct platform_macos_t     {};
        struct platform_android_t   {};
        struct platform_ios_t       {};
        struct platform_nextos_t    {};

        struct arch_x86_t     {};
        struct arch_x64_t     {};
        struct arch_arm_t     {};
        struct arch_arm64_t   {};

        using current_platform_t = conditional_t<platform_info::current().type == platform_type::linux, platform_linux_t,
            conditional_t<platform_info::current().type == platform_type::windows, platform_windows_t,
            conditional_t<platform_info::current().type == platform_type::macos, platform_macos_t,
            conditional_t<platform_info::current().type == platform_type::android, platform_android_t,
            conditional_t<platform_info::current().type == platform_type::ios, platform_ios_t,
            conditional_t<platform_info::current().type == platform_type::nextos, platform_nextos_t,
            void>>>>>>;

        using current_arch_t = conditional_t<platform_info::current().arch == architecture_type::x86, arch_x86_t,
            conditional_t<platform_info::current().arch == architecture_type::x64, arch_x64_t,
            conditional_t<platform_info::current().arch == architecture_type::arm, arch_arm_t,
            conditional_t<platform_info::current().arch == architecture_type::arm64, arch_arm64_t,
            void>>>>;
    }
} // namespace std::platform
