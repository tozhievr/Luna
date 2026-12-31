/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Reader;
import Skarn.Interpreter;
using namespace luna;
using namespace luna::skarn;

Function f;
Machine m;
Word args[2];
Word data[4];

auto main() -> int
{
    Reader reader{};
    auto source = text("fn @sum(%p:ptr,%n:i64,%m:mem<0>)->i64{^b: %z=iconst.i64 0 br (icmp.sgt %n,%z),^l(%z,%z),^e(%z) ^l(%i:i64,%s:i64): %a=gep.inbounds %p,%i,8 %x=load.i64 %m,%a %t=add %s,%x %j=add.nsw %i,(iconst.i64 1) br (icmp.slt %j,%n),^l(%j,%t),^e(%t) ^e(%r:i64):ret %r,%m}");
    if (reader.Read(source, f) != Error::Ok) return 1;
    slice<Word> input;
    slice<Word> memory;
    input.bind(args);
    memory.bind(data);
    args[0] = 0;
    args[1] = 4;
    for (unsigned i = 0; i < 4; ++i) data[i] = i + 1;
    if (m.Run(f, input, memory) != Error::Ok || m.result.bits != 10 || m.visits[1] != 4) return 2;
    if (m.Run(f, input, memory, 5) != Error::Budget) return 3;
    args[1] = 5;
    if (m.Run(f, input, memory) != Error::Trap) return 4;
    args[1] = 0;
    if (m.Run(f, input, memory) != Error::Ok || m.result.bits) return 5;
    return 0;
}
