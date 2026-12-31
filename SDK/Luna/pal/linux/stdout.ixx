/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

// A console write does not require the filesystem or thread runtime.
extern "C" long write(
    int                fd,
    void const*        buf,
    unsigned long long count
) noexcept;

export namespace luna::pal
{
    inline auto write_stdout(void const* data, unsigned long long len) noexcept
        -> unsigned long long
    {
        long n = ::write(1, data, len);
        return n > 0 ? static_cast<unsigned long long>(n) : 0ull;
    }
}  // namespace luna::pal
