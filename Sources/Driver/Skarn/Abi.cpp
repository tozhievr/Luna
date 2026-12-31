/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

extern "C" long sum(const long (&values)[128], long count);

long numbers[128];

auto main() -> int
{
    long expected = 0;
    if (sum(numbers, -1) != 0 || sum(numbers, 0) != 0) return 1;
    for (long i = 0; i < 128; ++i)
    {
        numbers[i] = i * i - 100;
        expected += numbers[i];
        if (sum(numbers, i + 1) != expected) return 2;
    }
    return 0;
}
