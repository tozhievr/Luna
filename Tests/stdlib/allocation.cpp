/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.heap;
import pal.stdlib;

auto main() -> int
{
    auto data = std::malloc(8);
    if (!data) return 1;
    auto resized = std::realloc(data, 32);
    if (!resized) return 2;
    std::free(resized);
    auto zero = static_cast<unsigned*>(std::calloc(4, sizeof(unsigned)));
    if (!zero || zero[3]) return 3;
    std::free(zero);
    auto other = luna::pal::heap_alloc(4, 16);
    if (!other) return 4;
    luna::pal::heap_free(other);
    return 0;
}
