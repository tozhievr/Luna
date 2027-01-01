/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Lower;
using namespace luna;
using namespace luna::skarn;

Function f;
LowerDriver driver;
Machine machine;

auto Prepare(Text source) -> Error
{
    Reader reader{};
    auto error = reader.Read(source, f);
    if (error != Error::Ok) return error;
    return driver.Prepare(f, Tier::T3);
}

int main()
{
    if (Prepare(text("fn @cancel(%x:i64,%y:i64)->i64{^b: ret (sub (add %x,%y),%y)}")) != Error::Ok) return 1;
    if (driver.version.rep[3] != 0 || driver.version.rules[3] != Rule::Symbolic) return 2;
    auto& sym = driver.version.symbolic;
    if (sym.Refines(2, 0) != Verdict::Unsat || sym.Refines(3, 0) != Verdict::Sat) return 3;
    sym.Build(f, driver.analysis, 0);
    if (sym.Refines(3, 0) != Verdict::Unknown) return 4;
    if (Prepare(text("fn @nowrap(%x:i64,%y:i64)->i64{^b: ret (sub (add.nsw %x,%y),%y)}")) != Error::Ok) return 5;
    if (sym.Refines(3, 0) != Verdict::Unknown || driver.version.rep[3] != 3) return 6;
    if (Prepare(text("fn @zero(%x:i64)->i64{^b: ret (sub %x,%x)}")) != Error::Ok) return 7;
    if (!driver.version.known[1] || driver.version.bits[1]) return 8;
    if (Prepare(text("fn @private(%x:secret i64)->i64{^b: ret (sub %x,%x)}")) != Error::Ok) return 9;
    if (sym.forms[1].valid || driver.version.known[1]) return 10;
    if (Prepare(text("fn @even(%x:i64)->i64{^b: br (icmp.eq (mul %x,(iconst.i64 6)),(iconst.i64 14)),^t,^f ^t:ret (iconst.i64 1) ^f:ret (iconst.i64 0)}")) != Error::Ok) return 11;
    const auto& test = f.nodes[f.cfg[0].value];
    InputSet sample{};
    if (sym.InputsFor(test, true, sample) != Verdict::Sat) return 12;
    slice<Word> args;
    args.bind(sample.args);
    if (machine.Run(f, args.sub(0, 1), slice<Word>{}) != Error::Ok || !machine.result.bits) return 13;
    if (sym.InputsFor(test, false, sample) != Verdict::Sat || sample.args[0]) return 14;
    sym.remaining = 3;
    if (sym.InputsFor(test, true, sample) != Verdict::Unknown) return 15;
    if (Prepare(text("fn @odd(%x:i64)->i64{^b: br (icmp.eq (mul %x,(iconst.i64 2)),(iconst.i64 9)),^t,^f ^t:ret (iconst.i64 1) ^f:ret (iconst.i64 0)}")) != Error::Ok) return 16;
    if (sym.InputsFor(f.nodes[f.cfg[0].value], true, sample) != Verdict::Unsat) return 17;
    return 0;
}
