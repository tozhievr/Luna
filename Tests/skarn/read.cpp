/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Reader;
import Skarn.Verify;
using namespace luna;
using namespace luna::skarn;

Function f;
Analysis analysis;

auto Check(Text t) -> Error
{
    Reader r{};
    auto status = r.Read(t, f);
    if (status != Error::Ok) return status;
    return analysis.Verify(f);
}

auto main() -> int
{
    if (Check(text("fn @add(%x:i64)->i64{^b: ret (add %x, (iconst.i64 1))}")) != Error::Ok) return 1;
    if (Check(text("fn @a()->i64{^b: ret %x}")) != Error::Undefined) return 2;
    if (Check(text("fn @a(%x:i64)->i64{^b: br %x, ^a, ^a ^a: ret %x}")) != Error::TypeMismatch) return 3;
    if (Check(text("fn @a(%p:ptr,%m:mem<0>)->i64{^b: %s = store.i64 %m,%p,(iconst.i64 2) ret (load.i64 %m,%p),%s}")) != Error::Token) return 4;
    if (Check(text("fn @a(%x:secret i64)->i64{^b: br (icmp.eq %x,%x),^a,^a ^a: ret %x}")) != Error::Secret) return 5;
    if (Check(text("fn @a(%x:i1)->i64{^b: br %x,^a,^c ^a: %v = iconst.i64 1 jump ^c ^c: ret %v}")) != Error::Dominance) return 6;
    return 0;
}
