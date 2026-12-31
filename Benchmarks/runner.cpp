#include <cstdio>
#include <cstdlib>
#include <ctime>

using Word = unsigned long;
#ifdef ARRAY
using Input = Word*;
using Count = long;
#else
using Input = Word;
using Count = Word;
#endif

extern "C" Word Luna(Input, Count);
extern "C" Word Clang(Input, Count);
extern "C" Word Reference(Input, Count);

Word data[65537];
Word state = 411;
volatile Word sink;

auto Now() -> Word
{
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC_RAW, &time);
    return time.tv_sec * 1000000000ul + time.tv_nsec;
}

auto Random() -> Word
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

template<auto Function>
auto Measure(int loops, int size) -> Word
{
    Word result = 5;
    Word start = Now();
    for (int i = 0; i < loops; ++i)
    {
#ifdef ARRAY
        result += Function(data, size);
#else
        result = Function(result, i);
#endif
    }
    Word elapsed = Now() - start;
    sink = result;
    return elapsed;
}

int main()
{
#ifdef ARRAY
    constexpr int size = 4096;
#else
    constexpr int size = 1;
#endif
    for (auto& element : data) element = Random();
    for (int i = 0; i < 4096; ++i)
    {
#ifdef ARRAY
        Input x = data + (i == 128 ? 0 : i % 3);
        Count y = i < 128 ? i : (i == 128 ? 65536 : (i == 129 ? -1 : long(Random() % 1024)));
#else
        Input x = i < 4 ? Word(i - 2) : Random();
        Count y = Random();
#endif
        Word expected = Reference(x, y);
        if (Luna(x, y) != expected || Clang(x, y) != expected)
        {
            std::fprintf(stderr, "mismatch on input %d\n", i);
            return 1;
        }
    }

    int loops = 1;
    while (loops < (1 << 26))
    {
        Word a = Measure<Luna>(loops, size);
        Word b = Measure<Clang>(loops, size);
        if (a >= 2000000 && b >= 2000000) break;
        loops *= 2;
    }
    for (int i = 0; i < 33; ++i)
    {
        Word a, b;
        if (i & 1)
        {
            b = Measure<Clang>(loops, size);
            a = Measure<Luna>(loops, size);
        }
        else
        {
            a = Measure<Luna>(loops, size);
            b = Measure<Clang>(loops, size);
        }
        std::printf("%lu %lu %lu\n", a, b, Word(loops) * size);
    }
}
