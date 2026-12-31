/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.io;

export namespace luna::pal
{
    inline auto write_stdout(void const* data, unsigned long long len) noexcept
        -> unsigned long long
    {
        return console_write_stdout(data, len);
    }
}  // namespace luna::pal
