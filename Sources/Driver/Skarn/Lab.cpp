/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

using Word = unsigned long long;
extern "C" Word skarn_lab_kernel(Word x, Word y);

// Only direct calls to a verified scalar kernel. The result is consumed
// outside the timing interval and compared between variants.
extern "C" Word skarn_lab_batch(unsigned count, Word x, Word y, unsigned latency)
{
    if (latency)
    {
        for (unsigned i = 0; i < count; ++i) x = skarn_lab_kernel(x, y);
        return x;
    }
    Word result = 0;
    for (unsigned i = 0; i < count; ++i) result += skarn_lab_kernel(x + i, y);
    return result;
}
