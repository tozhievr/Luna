/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Fabric;

export namespace luna::skarn
{
    enum class Target : unsigned { X86_64, AArch64, RV64, Win64 };
    enum class Register : unsigned { None, Rdi, Rsi, Rdx, Rcx, R8, R9, Argument, Stack };

    auto GetX86(Target target) noexcept -> bool
    {
        return target == Target::X86_64 || target == Target::Win64;
    }

    struct Argument
    {
        Register reg = Register::None;
        unsigned index = 0;
        // Byte displacement from the caller's SP immediately before call.
        unsigned offset = 0;
        Index color = none;
    };

    auto StackArgument(Index index, Index first, Index home) noexcept -> Argument
    {
        return Argument{Register::Stack, index, home + 8 * (index - first), none};
    }
}
