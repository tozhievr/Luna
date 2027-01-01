/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Learn;
using namespace luna::skarn;

auto main() -> int
{
    OnlineRidge learner{};
    Features x{};
    x.count[1] = 10;
    if (learner.Observe(x, 45, 15, 0)) return 1;
    for (unsigned i = 0; i < 20; ++i)
        if (!learner.Observe(x, 45, 15)) return 2;
    auto frozen = learner.Freeze();
    if (frozen.samples != 20 || frozen.weight[1] < 760 || frozen.weight[1] > 768) return 3;
    auto before = frozen.Predict(x);
    if (before.mean < 29 || before.mean > 30) return 4;
    if (!learner.Observe(x, 20, 15, 1000)) return 5;
    if (learner.Freeze().Predict(x).mean >= before.mean) return 6;
    if (frozen.Predict(x).mean != before.mean) return 7;
    return 0;
}
