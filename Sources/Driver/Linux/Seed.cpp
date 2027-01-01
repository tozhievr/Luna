/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

extern "C" long luna_read(long fd, void* data, unsigned long bytes)
{
    long result = read(fd, data, bytes);
    return result < 0 ? -errno : result;
}

extern "C" long luna_write(long fd, const void* data, unsigned long bytes)
{
    long result = write(fd, data, bytes);
    return result < 0 ? -errno : result;
}

extern "C" long luna_open(const char* path, long flags, long mode)
{
    int fd = open(path, flags, mode);
    return fd < 0 ? -errno : fd;
}

extern "C" long luna_close(long fd)
{
    return close(fd);
}

extern "C" long luna_rename(const char* from, const char* to)
{
    return std::rename(from, to);
}

extern "C" long luna_unlink(const char* path)
{
    return unlink(path);
}

extern "C" long luna_stat(const char* path, void* metadata)
{
    struct stat info{};
    if (stat(path, &info) != 0) return -errno;
    auto* words = static_cast<unsigned long long*>(metadata);
    words[0] = info.st_dev;
    words[1] = info.st_ino;
    return 0;
}

// The native stages lower these operations directly. The initial C++ host
// must inspect the same CPUID subleaf and OS-enabled register state.
struct CpuLeaf
{
    unsigned eax, ebx, ecx, edx;
};

static auto cpuid(unsigned leaf) -> CpuLeaf
{
    CpuLeaf value{};
    asm volatile("cpuid" : "=a"(value.eax), "=b"(value.ebx), "=c"(value.ecx), "=d"(value.edx)
        : "a"(leaf), "c"(0));
    return value;
}

extern "C" unsigned __luna_cpuid_eax(unsigned leaf) { return cpuid(leaf).eax; }
extern "C" unsigned __luna_cpuid_ebx(unsigned leaf) { return cpuid(leaf).ebx; }
extern "C" unsigned __luna_cpuid_ecx(unsigned leaf) { return cpuid(leaf).ecx; }

extern "C" unsigned long long __luna_xgetbv(unsigned index)
{
    unsigned low, high;
    asm volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(index));
    return (static_cast<unsigned long long>(high) << 32) | low;
}
