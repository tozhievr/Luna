/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Calling;

export namespace luna::skarn
{
    auto Aapcs64Argument(Index index) noexcept -> Argument
    {
        if (index < 8) return Argument{Register::Argument, index, 0, index < 6 ? 5u - index : none};
        return StackArgument(index, 8, 0);
    }
}
