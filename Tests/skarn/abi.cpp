/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Lower;
using namespace luna;
using namespace luna::skarn;

Function function;
LowerDriver driver;

int main()
{
    Reader reader{};
    auto source = text("fn @wide(%p:ptr,%m:mem<0>,%x:i64,%b:i1)->i64{^entry:%r,%n=call.i64 @select(%p,%b,%x,%x,%p,%b,%x,%x,%p,%b,%x,%x,%p,%b,%x,%x),%m ret %r,%n}");
    if (reader.Read(source, function) != Error::Ok) return 1;
    for (Index id = 0; id < 4; ++id)
    {
        Target target = static_cast<Target>(id);
        if (driver.Prepare(function, Tier::T3, target) != Error::Ok) return 2;
        const auto& abi = driver.abi;
        if (abi.inputs[1].reg != Register::None || abi.inputs[2].index != 1) return 3;
        Index first = target == Target::Win64 ? 4u : target == Target::X86_64 ? 6u : 8u;
        Index home = target == Target::Win64 ? 32u : 0u;
        if (abi.outgoing != home + (16 - first) * 8 || abi.GetFrame(3) != abi.outgoing + 32) return 4;
        for (Index i = 0; i < 16; ++i)
        {
            const auto& place = abi.arguments[i];
            if (i < first && place.reg == Register::Stack) return 5;
            if (i >= first && (place.reg != Register::Stack || place.offset != home + (i - first) * 8)) return 6;
        }
    }
    function.sites[0].args[14] = 1;
    if (driver.Prepare(function, Tier::T2) != Error::TypeMismatch) return 7;
    function.sites[0].count = 17;
    if (driver.abi.Build(function, Target::X86_64)) return 8;
    return 0;
}
