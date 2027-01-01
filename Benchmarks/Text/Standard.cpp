import std;

extern "C" long long Read(unsigned int n)
{
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::string line;
    long long sum = 0;
    for (unsigned int i = 0; i < n; ++i)
    {
        if (!std::getline(std::cin, line)) return -1;
        const char* end = line.data() + line.size();
        int left = 0;
        int right = 0;
        auto a = std::from_chars(line.data(), end, left);
        if (a.ec != std::errc() || a.ptr == end || *a.ptr != ' ') return -1;
        auto b = std::from_chars(a.ptr + 1, end, right);
        if (b.ec != std::errc() || b.ptr != end) return -1;
        sum += 3LL * left + right;
    }
    return sum;
}
