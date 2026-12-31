/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import std;

auto main() -> int
{
    std::vector<int> values;
    values.push_back(7);
    values.push_back(2);
    values.push_back(5);
    std::sort(values.begin(), values.end());
    return values.size() == 3 && values[0] == 2 && values[2] == 7 ? 0 : 1;
}
