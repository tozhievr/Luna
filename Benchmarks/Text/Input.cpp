import std.text;

extern "C" long long Read(unsigned int n)
{
    long long sum = 0;
    for (unsigned int i = 0; i < n; ++i)
    {
        auto result = std::input<int, int>();
        if (!result || !result->range().empty()) return -1;
        auto [left, right] = result->values();
        sum += 3LL * left + right;
    }
    return sum;
}
