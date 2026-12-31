/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Calling;

export namespace luna::skarn
{
    auto SysvArgument(Index index) noexcept -> Argument
    {
        if (index == 0) return Argument{Register::Rdi, index, 0, 5};
        if (index == 1) return Argument{Register::Rsi, index, 0, 4};
        if (index == 2) return Argument{Register::Rdx, index, 0, none};
        if (index == 3) return Argument{Register::Rcx, index, 0, none};
        if (index == 4) return Argument{Register::R8, index, 0, 0};
        if (index == 5) return Argument{Register::R9, index, 0, 1};
        return StackArgument(index, 6, 0);
    }
}
