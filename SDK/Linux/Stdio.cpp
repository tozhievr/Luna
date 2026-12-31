/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import Luna.IO;

namespace luna::io
{
    unsigned char input[4096];
    unsigned position;
    unsigned available;
}

extern "C" int getchar()
{
    using namespace luna::io;
    while (position == available)
    {
        long size = luna_read(0, input, sizeof(input));
        if (size == -4) continue;
        if (size <= 0) return -1;
        position = 0;
        available = static_cast<unsigned>(size);
    }
    return input[position++];
}

extern "C" int putchar(int value)
{
    char byte = static_cast<char>(value);
    if (!luna::io::Write(&byte, 1)) return -1;
    return static_cast<unsigned char>(byte);
}
