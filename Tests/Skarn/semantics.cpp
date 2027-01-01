/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Lower;

using namespace luna;
using namespace luna::skarn;

Function f;
Machine machine;
LowerDriver driver;

auto evaluate_program(Text source) -> Error
{
    Reader reader{};
    auto status = reader.Read(source, f);
    if (status != Error::Ok) return status;
    return machine.Run(f, slice<Word>{}, slice<Word>{});
}

auto main() -> int
{
    if (evaluate_program(text("fn @a()->i64{^b:ret (add.nsw (iconst.i64 9223372036854775807),(iconst.i64 1))}")) != Error::Poison) return 1;
    if (evaluate_program(text("fn @a()->i64{^b:ret (mul.nsw (iconst.i64 -9223372036854775808),(iconst.i64 -1))}")) != Error::Poison) return 2;
    if (evaluate_program(text("fn @a()->i64{^b:ret (freeze (poison.i64))}")) != Error::Ok || machine.result.poison) return 3;
    if (evaluate_program(text("fn @a()->i64{^b:ret (erroneous.i64)}")) != Error::Ok || !machine.result.erroneous) return 4;
    if (driver.Prepare(f, Tier::T0) != Error::Unsupported) return 5;
    if (evaluate_program(text("fn @a()->i64{^b:ret (ashr (iconst.i64 -8),(iconst.i64 2))}")) != Error::Ok
        || machine.result.bits != 0xfffffffffffffffeull) return 6;
    if (evaluate_program(text("fn @a()->i64{^b:ret (udiv (iconst.i64 1),(iconst.i64 0))}")) != Error::Trap) return 7;
    if (evaluate_program(text("fn @a()->i64{^b:ret (iconst.i64 18446744073709551616)}")) != Error::Limit) return 8;
    if (evaluate_program(text("fn @a()->i64{^b:ret (shl (iconst.i64 1),(iconst.i64 64))}")) != Error::Poison) return 9;
    if (evaluate_program(text("fn @a()->i64{^b:ret (add (iconst.i64 -1),(iconst.i64 2))}")) != Error::Ok
        || machine.result.bits != 1) return 10;
    if (driver.Prepare(f, Tier::T2) != Error::Ok || driver.version.rules[2] != Rule::Constant) return 11;
    if (evaluate_program(text("fn @a()->i64{^b:ret (freeze (erroneous.i64))}")) != Error::Ok
        || !machine.result.erroneous || driver.Prepare(f, Tier::T3) != Error::Unsupported) return 12;
    if (evaluate_program(text("fn @a()->i64{^b:ret (freeze (udiv (iconst.i64 3),(iconst.i64 0)))}")) != Error::Trap) return 13;
    if (driver.Prepare(f, Tier::T3) != Error::Unsupported) return 14;
    if (evaluate_program(text("fn @a()->i64{^b:ret (freeze (poison.i64))}")) != Error::Ok) return 15;
    if (driver.Prepare(f, Tier::T0) != Error::Ok || driver.version.bits[1] || driver.version.live[0]) return 16;
    if (evaluate_program(text("fn @a()->i64{^b:ret (add.nuw (iconst.i64 -1),(iconst.i64 1))}")) != Error::Poison) return 17;
    if (evaluate_program(text("fn @a()->i64{^b:ret (sub.nuw (iconst.i64 0),(iconst.i64 1))}")) != Error::Poison) return 18;
    if (evaluate_program(text("fn @a()->i64{^b:ret (mul.nuw (iconst.i64 -1),(iconst.i64 2))}")) != Error::Poison) return 19;
    if (evaluate_program(text("fn @a()->i64{^b:ret (shl.nuw (iconst.i64 1),(iconst.i64 63))}")) != Error::Ok) return 20;
    if (evaluate_program(text("fn @a()->i64{^b:ret (shl.nsw (iconst.i64 1),(iconst.i64 63))}")) != Error::Poison) return 21;
    if (evaluate_program(text("fn @a()->i64{^b:ret (shl.nsw (iconst.i64 -1),(iconst.i64 63))}")) != Error::Ok) return 22;
    if (evaluate_program(text("fn @a()->i64{^b:ret (add.nuw.nsw (iconst.i64 9223372036854775807),(iconst.i64 1))}")) != Error::Poison) return 23;
    if (evaluate_program(text("fn @a()->i64{^b:ret (add.nsw.nuw (iconst.i64 2),(iconst.i64 3))}")) != Error::Ok) return 24;
    if (evaluate_program(text("fn @a()->i64{^b:ret (ashr.exact (iconst.i64 -3),(iconst.i64 1))}")) != Error::Poison) return 25;
    if (evaluate_program(text("fn @a()->i64{^b:ret (lshr.exact (iconst.i64 -4),(iconst.i64 2))}")) != Error::Ok) return 26;
    if (evaluate_program(text("fn @a()->i64{^b:ret (udiv.exact (iconst.i64 12),(iconst.i64 5))}")) != Error::Poison) return 27;
    if (evaluate_program(text("fn @a()->i64{^b:ret (udiv.exact (iconst.i64 1),(iconst.i64 0))}")) != Error::Trap) return 28;
    if (evaluate_program(text("fn @a()->i64{^b:ret (mul.exact (iconst.i64 1),(iconst.i64 0))}")) != Error::Unsupported) return 29;
    if (evaluate_program(text("fn @a()->i64{^b:ret (sub.nuw.nuw (iconst.i64 2),(iconst.i64 1))}")) != Error::Syntax) return 30;
    if (evaluate_program(text("fn @a()->i64{^b:ret (sadd_sat.nsw (iconst.i64 1),(iconst.i64 2))}")) != Error::Unsupported) return 31;
    return 0;
}
