/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import std;

auto main() -> int
{
    std::inplace_vector<int, 3> values;
    int x = 5;
    values.push_back(x);
    values.push_back(7);
    values.emplace_back(11);
    if (values.size() != 3 || values[0] != 5 || values[1] != 7 || values[2] != 11)
    {
        return 1;
    }
    if (values.try_push_back(42) || values.size() != 3)
    {
        return 2;
    }
    values.pop_back();
    values.push_back(13);
    return values.back() == 13 ? 0 : 3;
}
