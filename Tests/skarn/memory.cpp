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

struct Handler
{
    auto operator()(Text name, slice<Word> args, slice<Word> memory, Word& result) const noexcept -> Error
    {
        if (!Equal(name, text("exchange")) || args.size() != 2) return Error::Unsupported;
        memory[0] = args[1];
        memory[1] = args[0];
        result = args[0] + args[1];
        return Error::Ok;
    }
};

auto Check(Text input) -> Error
{
    Reader r{};
    auto status = r.Read(input, f);
    if (status != Error::Ok) return status;
    return driver.Prepare(f, Tier::T3);
}

int main()
{
    auto source = text("fn @test(%p:ptr,%q:ptr,%a:mem<3>,%b:mem<7>)->i64{^e:%r,%n,%m=call.i64 @exchange((load.i64 %a,%p),(load.i64 %b,%q)),%b,%a ret (add %r,(load.i64 %m,%p)),%n,%m}");
    if (Check(source) != Error::Ok) return 1;
    Word data[2] = {7, 13};
    Word input[2] = {0, 8};
    slice<Word> args;
    slice<Word> memory;
    args.bind(input);
    memory.bind(data);
    Handler host{};
    if (machine.Execute(f, args, memory, host) != Error::Ok) return 2;
    if (machine.result.bits != 33 || data[0] != 13 || data[1] != 7) return 3;
    if (Check(text("fn @a(%m:mem<1>,%n:mem<1>)->i64{^b:ret (iconst.i64 0),%m,%n}")) != Error::Token) return 4;
    if (Check(text("fn @a(%m:mem<0>,%n:mem<4>)->i64{^b:ret (iconst.i64 0),%m,%m}")) != Error::Token) return 5;
    if (Check(text("fn @a(%m:mem<1>,%n:mem<2>)->i64{^b:%v,%s=call.i64 @f(),%m ret %v,%s,%n}")) != Error::Token) return 6;
    if (Check(text("fn @a(%m:mem<1>,%n:mem<2>)->i64{^b:%v,%s,%t=call.i64 @f(),%m,%n ret %v,%s,%n}")) != Error::Token) return 7;
    if (Check(text("fn @a(%m:mem<1>,%n:mem<2>)->i64{^b:jump ^c(%m) ^c(%z:mem<2>):ret (iconst.i64 0),%m,%z}")) != Error::Token) return 8;
    if (Check(text("fn @a(%m:mem<8>)->i64{^b:ret (iconst.i64 0),%m}")) != Error::Limit) return 9;
    if (Check(text("fn @a(%x:i64)->ptr{^b:ret %x}")) != Error::TypeMismatch) return 10;
    if (Check(text("fn @a(%x:i64,%m:mem<0>)->i64{^b:%v,%n=call.i64 @f(%x),%m %r,%s=call.ptr @f(%x),%n ret %v,%s}")) != Error::TypeMismatch) return 11;
    if (Check(text("fn @a(%x:i64,%m:mem<0>)->i64{^b:%v,%n=call.i64 @a(),%m ret %v,%n}")) != Error::TypeMismatch) return 12;
    return 0;
}
