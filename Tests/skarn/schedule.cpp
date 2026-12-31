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

auto Read(Text source) -> bool
{
    Reader reader{};
    return reader.Read(source, f) == Error::Ok;
}

auto main() -> int
{
    auto source = text("fn @load(%p:ptr,%i:i64,%m:mem<0>)->i64{^b:%a=gep.inbounds %p,%i,8 %v=load.i64 %m,%a ret (add %v,%i),%m}");
    if (!Read(source)) return 1;
    const auto& order = driver.selected.order;
    if (driver.Prepare(f, Tier::T2) != Error::Ok || order.folded != 1 || order.fused_reads != 1) return 2;
    if (driver.Prepare(f, Tier::T2, Target::AArch64) != Error::Ok || order.folded != 1 || order.fused_reads) return 3;
    if (driver.Prepare(f, Tier::T2, Target::RV64) != Error::Ok || order.folded || order.fused_reads) return 4;
    if (driver.Prepare(f, Tier::T0) != Error::Ok || order.folded || order.moved || order.fused_reads) return 5;
    if (!Read(text("fn @twice(%p:ptr,%m:mem<0>)->i64{^b:%a=gep.inbounds %p,(iconst.i64 0),8 %v=load.i64 %m,%a %z=load.i64 %m,%a ret (add %v,%z),%m}"))) return 6;
    if (driver.Prepare(f, Tier::T3) != Error::Ok || order.folded || order.fused_reads != 1) return 7;
    if (!Read(text("fn @memory(%p:ptr,%x:i64,%m:mem<0>)->i64{^b:%old=load.i64 %m,%p %s=store.i64 %m,%p,%x %q=udiv %old,%x %new=load.i64 %s,%p ret (add %new,%q),%s}"))) return 8;
    if (driver.Prepare(f, Tier::T3) != Error::Ok) return 9;
    for (Index i = 3; i < 7; ++i) if (order.ids[i] != i) return 10;
    if (!Read(text("fn @both(%x:i64,%y:i64)->i64{^b:%c=icmp.slt %x,%y br %c,^a(%c),^d ^a(%ok:i1):ret %x ^d:ret %y}"))) return 11;
    if (driver.Prepare(f, Tier::T3) != Error::Ok || order.fused_tests) return 12;
    if (!Read(text("fn @tworefs(%p:ptr,%m:mem<0>)->i64{^b:%v=load.i64 %m,%p ret (add %v,%v),%m}"))) return 13;
    if (driver.Prepare(f, Tier::T2) != Error::Ok || order.fused_reads) return 14;
    if (!Read(text("fn @chain(%x:i64,%y:i64)->i64{^b:%a=add %x,%y %b=mul %x,%y %c=mul %b,%b ret (sub %a,%c)}"))) return 15;
    if (driver.Prepare(f, Tier::T2) != Error::Ok || !order.moved || order.ids[2] != 3) return 16;
    driver.selected.order.ids[2] = 4;
    if (driver.allocated.Verify(f, driver.selected)) return 17;
    return 0;
}
