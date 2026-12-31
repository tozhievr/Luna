/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Fabric;

export namespace luna::skarn
{
    enum class PromotionResult : unsigned { Pending, Promote, Rollback, Invalid };

    // One trial compares the same batch of live inputs in random order.
    // Under E[(base - candidate)/max(base,candidate) | past] <= 0,
    // multiplying by 1 + delta/2 gives a nonnegative supermartingale.
    // Rounding down preserves the bound. Ville's inequality permits
    // inspection after any pair, with error <= 1/200 per direction.
    struct PromotionTest
    {
        Word gain = 1000000;
        Word loss = 1000000;
        Index trials = 0;
        PromotionResult verdict = PromotionResult::Pending;

        auto Observe(Word base, Word candidate) noexcept -> PromotionResult
        {
            if (verdict != PromotionResult::Pending) return verdict;
            if (!base || !candidate || base > 5000000000ull || candidate > 5000000000ull)
                return verdict = PromotionResult::Invalid;
            Word scale = 2 * (base > candidate ? base : candidate);
            gain = gain * (scale + base - candidate) / scale;
            loss = loss * (scale + candidate - base) / scale;
            ++trials;
            if (gain >= 200000000) verdict = PromotionResult::Promote;
            else if (loss >= 200000000 || trials >= 512) verdict = PromotionResult::Rollback;
            return verdict;
        }
    };
}
