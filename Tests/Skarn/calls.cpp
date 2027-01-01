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
Word input[2];
Word data[1];

struct Host
{
    auto operator()(Text symbol, slice<Word> args, slice<Word> memory, Word& result) const noexcept -> Error
    {
        if (!Equal(symbol, text("combine")) || args.size() != 8) return Error::Unsupported;
        for (unsigned i = 0; i < args.size(); ++i) result += args[i];
        ++memory[0];
        return Error::Ok;
    }
};

auto main() -> int
{
    Reader reader{};
    auto source = text("fn @caller(%x:i64,%y:i64,%m:mem<0>)->i64{^entry:%z=add %x,%y %r,%n=call.i64 @combine(%x,%y,%x,%y,%x,%y,%x,%z),%m %s,%l=call.i64 @combine(%r,%y,%x,%y,%x,%y,%x,%z),%n ret (add %s,%z),%l}");
    if (reader.Read(source, f) != Error::Ok) return 1;
    input[0] = 7;
    input[1] = 13;
    slice<Word> args;
    slice<Word> memory;
    args.bind(input);
    memory.bind(data);
    if (machine.Run(f, args, memory) != Error::Unsupported) return 2;
    Host host{};
    if (machine.Execute(f, args, memory, host) != Error::Ok) return 3;
    if (machine.result.bits != 187 || data[0] != 2) return 4;
    if (driver.Prepare(f, Tier::T3) != Error::Ok) return 5;
    f.nodes[6].a = 2;
    if (driver.Prepare(f, Tier::T3) != Error::Token) return 6;
    f.nodes[6].a = 5;
    f.sites[0].args[2] = 8;
    if (driver.Prepare(f, Tier::T3) != Error::Dominance) return 7;
    f.sites[0].args[2] = 0;
    f.info[0].secret = true;
    if (driver.Prepare(f, Tier::T3) != Error::Secret) return 8;
    return 0;
}
