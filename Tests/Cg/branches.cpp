/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Codegen.Branches;
using namespace luna;
using namespace luna::skarn;

BranchFixups plan;
char bytes[256];

auto Check(Index cc, bool backward, Index gap, bool small) -> bool
{
    Writer out{};
    out.bytes.bind(bytes);
    plan.Reset();
    for (Index pass = 0; pass < 2; ++pass)
    {
        out.size = backward ? gap : 0;
        plan.count = 0;
        plan.Emit(out, 0, cc);
        plan.labels[0] = backward ? 0u : out.size + gap;
        if (plan.Resolve(out, pass) != Error::Ok) return false;
        if (!plan.retry) break;
    }
    if (plan.retry || plan.compact[0] != small) return false;
    if (!small) return out.size == (backward ? gap : 0u) + (cc == none ? 5u : 6u);
    unsigned offset = static_cast<unsigned>(bytes[plan.jumps[0]]) & 255u;
    return offset == (backward ? 256 - gap - 2 : gap);
}

int main()
{
    for (Index i = 0; i < 2; ++i)
    {
        Index cc = i ? 5u : none;
        if (!Check(cc, true, 126, true)) return 1;
        if (!Check(cc, true, 127, false)) return 2;
        if (!Check(cc, false, 127, true)) return 3;
        if (!Check(cc, false, 128, false)) return 4;
    }
    Writer out{};
    plan.Reset();
    plan.Emit(out, 0, none);
    if (plan.Resolve(out, 0) != Error::Limit) return 5;
    return 0;
}
