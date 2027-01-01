import std;

extern "C" long long Format(unsigned int n)
{
    long long sum = 0;
    for (unsigned int i = 0; i < n; ++i)
    {
        int left = static_cast<int>(i % 20001u) - 10000;
        int right = static_cast<int>((i * 73u + 19u) % 100003u);
        auto text = std::format("{} {}", left, right);
        sum += static_cast<long long>(text.size()) * 257 + text.back();
    }
    return sum;
}

extern "C" void Print(unsigned int n)
{
    for (unsigned int i = 0; i < n; ++i)
    {
        int left = static_cast<int>(i % 20001u) - 10000;
        int right = static_cast<int>((i * 73u + 19u) % 100003u);
        std::println("{} {}", left, right);
    }
}
