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
