/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Promotion;
using namespace luna::skarn;

int main()
{
    PromotionTest faster{};
    PromotionTest slower{};
    PromotionTest noise{};
    PromotionTest invalid{};
    for (Index i = 0; i < 512; ++i)
    {
        faster.Observe(5000000000ull, 2500000000ull);
        slower.Observe(100, 200);
        noise.Observe(1234, 1234);
        if (i < 511 && noise.verdict != PromotionResult::Pending) return 1;
    }
    if (faster.verdict != PromotionResult::Promote || faster.trials != 24) return 2;
    if (slower.verdict != PromotionResult::Rollback || slower.trials != 24) return 3;
    if (noise.verdict != PromotionResult::Rollback) return 4;
    if (invalid.Observe(0, 10) != PromotionResult::Invalid) return 5;
    return 0;
}
