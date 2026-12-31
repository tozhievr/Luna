/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Promotion;
export import Skarn.Lab;
export import Skarn.Rewrite;

export namespace luna::skarn
{
    // The restricted region is pure and acyclic. All version transitions
    // occur before entry, with the original i64 arguments still available.
    struct EntryPlan
    {
        Tier tier;
        Index calls;
        bool instrument;

        auto Select(const Profile& p) noexcept -> void
        {
            Word seen = p.blocks ? p.edges[0].total : 0ull;
            instrument = seen < 256;
            if (seen < 8)
            {
                tier = Tier::T0;
                calls = static_cast<Index>(8 - seen);
            }
            else if (seen < 64)
            {
                tier = Tier::T1;
                calls = static_cast<Index>(64 - seen);
            }
            else if (seen < 256)
            {
                tier = Tier::T2;
                calls = static_cast<Index>(256 - seen);
            }
            else
            {
                tier = Tier::T3;
                calls = none;
            }
        }
    };
}
