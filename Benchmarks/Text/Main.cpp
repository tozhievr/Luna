/*
    Measure the public interfaces in separate translation units, without LTO.
    A single Linux driver supplies the same input and checksums to each library.
*/

extern "C" long read(int, void*, unsigned long);
extern "C" int printf(const char*, ...);
extern "C" long long Fields(const char*, unsigned long, unsigned int);
extern "C" long long Read(unsigned int);
extern "C" long long Format(unsigned int);
extern "C" void Print(unsigned int);

static char bytes[16 * 1024 * 1024];

int main(int argc, char** argv)
{
    if (argc != 3) return 2;
    unsigned int n = 0;
    for (const char* p = argv[2]; *p; ++p) n = 10u * n + (*p - '0');
    long long checksum = 0;
    switch (argv[1][0])
    {
        case 'p':
            Print(n);
            return 0;
        case 'f':
            checksum = Format(n);
            break;
        case 'r':
            checksum = Read(n);
            break;
        case 's':
        {
            unsigned long size = 0;
            for (;;)
            {
                if (size == sizeof(bytes)) return 3;
                long got = read(0, bytes + size, sizeof(bytes) - size);
                if (got < 0) return 4;
                if (!got) break;
                size += static_cast<unsigned long>(got);
            }
            checksum = Fields(bytes, size, n);
            break;
        }
        default:
            return 5;
    }
    printf("%lld\n", checksum);
}
