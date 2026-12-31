/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Calling;

export namespace luna::skarn
{
    auto Win64Argument(Index index) noexcept -> Argument
    {
        if (index == 0) return Argument{Register::Rcx, index, 0, none};
        if (index == 1) return Argument{Register::Rdx, index, 0, none};
        if (index == 2) return Argument{Register::R8, index, 0, 0};
        if (index == 3) return Argument{Register::R9, index, 0, 1};
        return StackArgument(index, 4, 32);
    }
}
