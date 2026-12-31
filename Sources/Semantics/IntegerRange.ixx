/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Types;

export namespace luna::sema
{
    auto FitsInteger(Type type, long long value) noexcept -> bool
    {
        switch (type)
        {
            case Type::Bool: return value == 0 || value == 1;
            case Type::Char:
            case Type::SChar: return value >= -128 && value <= 127;
            case Type::UChar: return value >= 0 && value <= 255;
            case Type::Short: return value >= -32768 && value <= 32767;
            case Type::UShort: return value >= 0 && value <= 65535;
            case Type::UInt: return value >= 0 && value <= 4294967295ll;
            case Type::ULong:
            case Type::ULongLong: return value >= 0;
            case Type::Int: return value >= -2147483648ll && value <= 2147483647;
            default: return true;
        }
    }
}
