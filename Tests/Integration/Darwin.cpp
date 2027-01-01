/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

extern "C" long luna_close(long fd);
extern "C" long luna_write(long fd, const void* data, unsigned long count);

int main()
{
    if (luna_close(-1) != -9) return 1; // EBADF
    if (luna_write(1, "Darwin\n", 7) != 7) return 2;
    if (luna_write(-1, "x", 1) != -9) return 3;
    return 0;
}
