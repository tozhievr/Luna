import std.text;

extern "C" long long Fields(const char* data, unsigned long size, unsigned int n)
{
    std::string_view input(data, size);
    long long sum = 0;
    for (unsigned int i = 0; i < n; ++i)
    {
        auto result = std::scan<int, int>(input, "{} {}\n");
        if (!result) return -1;
        auto [left, right] = result->values();
        sum += 3LL * left + right;
        input = result->range();
    }
    return input.empty() ? sum : -1;
}
