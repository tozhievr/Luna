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
Profile sample;
Word args[1];

auto main() -> int
{
    Reader reader{};
    auto t = text("fn @choose(%x:i64)->i64{^b:br (icmp.sgt %x,(iconst.i64 0)),^a,^c ^a:ret %x ^c:ret (iconst.i64 0)}");
    if (reader.Read(t, f) != Error::Ok) return 1;
    slice<Word> a;
    a.bind(args);
    args[0] = 0;
    if (machine.Run(f, a, slice<Word>{}) != Error::Ok) return 2;
    if (!sample.Capture(f, machine) || !driver.profile.Capture(f, machine)) return 3;
    if (!driver.profile.Merge(sample)) return 4;
    if (driver.Prepare(f, Tier::T2) != Error::Ok || !driver.layout.matched) return 5;
    if (!driver.layout.invert[0] || driver.layout.probability[0].mean != 21845) return 6;
    sample.edges[0].hits = 9;
    if (driver.profile.Merge(sample) || driver.profile.edges[0].total != 2) return 7;
    f.info[1].immediate = 4;
    if (driver.Prepare(f, Tier::T2) != Error::Ok || driver.layout.matched || driver.layout.invert[0]) return 8;
    return 0;
}
