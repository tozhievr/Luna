/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Lower;
using namespace luna;
using namespace luna::skarn;

LowerDriver driver;
Function f;

auto Prepare(Text source) -> bool
{
    Reader reader{};
    if (reader.Read(source, f) != Error::Ok) return false;
    return driver.Prepare(f, Tier::T3) == Error::Ok;
}

int main()
{
    auto& m = driver.selected;
    auto& a = driver.allocated;
    if (!Prepare(text("fn @across(%x:i64,%y:i64)->i64{^b:%z=xor %x,%y jump ^mid(%x) ^mid(%a:i64):%t=mul %a,%a jump ^end(%t) ^end(%p:i64):ret (add %p,%z)}"))) return 1;
    if (a.slots || m.flow.incoming[2] != (Bit(1) | Bit(2)) || m.flow.outgoing[2] != (Bit(0) | Bit(1))) return 2;
    if (a.locations[3] != a.locations[0] || a.locations[5] != a.locations[4]) return 3;
    a.locations[4] = a.locations[2];
    if (a.Verify(f, m)) return 4;
    if (!Prepare(text("fn @middle(%x:i64,%y:i64,%m:mem<0>)->i64{^b:%z=add %x,%y %r,%m2=call.i64 @other(%x,%y),%m ret (add %z,%r),%m2}"))) return 5;
    if (a.slots != 1 || a.frames.width != 1 || a.locations[3] >= registers || a.locations[4] >= registers) return 6;
    a.frames.masks[0] = 0;
    if (a.Verify(f, m)) return 7;
    if (!Prepare(text("fn @permute(%x:i64,%y:i64,%m:mem<0>)->i64{^b:%r,%m2=call.i64 @other(%y,%x),%m ret %r,%m2}"))) return 8;
    if (a.locations[0] < registers || a.locations[1] != 4) return 9;
    a.locations[0] = 5;
    a.slots = 0;
    if (a.Verify(f, m)) return 10;
    if (!Prepare(text("fn @literal(%x:i64,%m:mem<0>)->i64{^b:%c=iconst.i64 23 %r,%n=call.i64 @other(%x),%m ret (xor %c,%r),%n}"))) return 11;
    if (a.slots || a.remats != 1 || a.locations[2] != remat_base + 2) return 12;
    m.ops[2].immediate = 2147483648ull;
    if (a.Verify(f, m)) return 13;
    return 0;
}
