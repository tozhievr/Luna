/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Tuning;
using namespace luna;
using namespace luna::skarn;

auto main() -> int
{
    Tuning t{};
    if (!t.Configure(text("SKL"), 2) || t.Bmi(Code::Shl)) return 1;
    auto imul = t.Get(Form::IMul);
    if (imul.latency != 3 || imul.throughput != 100 || imul.micro_ops != 1 || imul.mask != 2) return 2;
    if (t.Latency(Code::Div) != 90 || t.Latency(Code::Add) != 1) return 3;
    if (!t.Configure(text("SKL"), 3) || !t.Bmi(Code::Shl)) return 4;
    if (t.Configure(text("missing"), 4) || t.Configure(text("SKL"), 7)) return 5;
    Pressure p{};
    p.Add(imul);
    p.Add(imul);
    if (p.peak != 2 || p.work != 2) return 6;
    for (unsigned i = 1; i <= uops::cpus; ++i)
    {
        if (!t.Configure(uops::Name(i), 2) || t.cpu != i) return 7;
        if (!t.Latency(Code::Read) || t.Bmi(Code::Shr)) return 8;
    }
    return 0;
}
