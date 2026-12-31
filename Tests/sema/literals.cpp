/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Semantics.Literals;

using namespace luna;
using namespace luna::sema;

auto main() -> int
{
    if (IntegerType(text("2147483647"), false) != Type::Int) return 1;
    if (IntegerType(text("2147483648"), false) != Type::Long) return 2;
    if (IntegerType(text("2147483648"), true) != Type::LongLong) return 3;
    if (IntegerType(text("0xFFFF'FFFF"), false) != Type::UInt) return 4;
    if (IntegerType(text("18446744073709551615ULL"), false) != Type::ULongLong) return 5;
    if (IntegerType(text("18446744073709551616ULL"), false) != Type::Invalid) return 6;
    if (IntegerType(text("0o77uL"), true) != Type::ULong) return 7;
    if (IntegerType(text("0b111Z"), true) != Type::LongLong) return 8;
    if (Common(Type::LongLong, Type::ULong, false) != Type::ULongLong) return 9;
    if (Common(Type::LongLong, Type::ULong, true) != Type::LongLong) return 10;
    if (Common(Type::Long, Type::UInt, true) != Type::ULong) return 11;
    if (GetConversion(Type::UShort, Type::Int) != Rank::Promotion) return 12;
    return 0;
}
