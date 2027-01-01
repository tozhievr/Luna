import std;

extern "C" long long Fields(const char* data, unsigned long size, unsigned int n)
{
    const char* end = data + size;
    long long sum = 0;
    for (unsigned int i = 0; i < n; ++i)
    {
        int left = 0;
        int right = 0;
        auto a = std::from_chars(data, end, left);
        if (a.ec != std::errc() || a.ptr == end || *a.ptr != ' ') return -1;
        auto b = std::from_chars(a.ptr + 1, end, right);
        if (b.ec != std::errc() || b.ptr == end || *b.ptr != '\n') return -1;
        sum += 3LL * left + right;
        data = b.ptr + 1;
    }
    return data == end ? sum : -1;
}
