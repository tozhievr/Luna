/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Search;
using namespace luna::skarn;

Search search;

auto enumerate(Index mask, Index pos) -> Index
{
    if (pos == search.size) return 0;
    Index best = none;
    for (Index i = 0; i < search.size; ++i)
    {
        Index bit = 1u << i;
        if ((mask & bit) || (search.dependencies[i] & ~mask)) continue;
        Index score = search.Step(mask | bit, i, pos) + enumerate(mask | bit, pos + 1);
        if (score < best) best = score;
    }
    return best;
}

int main()
{
    for (Index n = 3; n <= 24; ++n)
    {
        search.size = n;
        for (Index i = 0; i < n; ++i)
        {
            search.priority[i] = (i * 7 + 9) % 13;
            search.dependencies[i] = 0;
            search.users[i] = 0;
            if (i >= 3)
            {
                search.dependencies[i] = 1u << (i - 3);
                search.users[i - 3] |= 1u << i;
            }
        }
        search.budget = 32768;
        Index cost = search.Solve();
        if (cost == none || (n <= 10 && enumerate(0, 0) != cost)) return 1;
        Index mask = 0;
        Index actual = 0;
        for (Index pos = 0; pos < n; ++pos)
        {
            Index i = search.answer[pos];
            if (i >= n || (mask & (1u << i)) || (search.dependencies[i] & ~mask)) return 2;
            mask |= 1u << i;
            actual += search.Step(mask, i, pos);
        }
        if (actual != cost) return 3;
        search.budget = 1;
        if (search.Solve() != none) return 4;
    }
    return 0;
}
