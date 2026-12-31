/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Runtime;

export namespace luna::io
{
    auto Write(const char* text, unsigned long size) noexcept -> bool
    {
        unsigned long sent = 0;
        while (sent < size)
        {
            long count = luna_write(1, text + sent, size - sent);
            if (count <= 0) return false;
            sent += static_cast<unsigned long>(count);
        }
        return true;
    }

    auto Print(const char* text) noexcept -> bool
    {
        unsigned long n = 0;
        while (text[n]) ++n;
        return Write(text, n);
    }

    auto Number(unsigned long value) noexcept -> bool
    {
        char digits[20];
        unsigned at = 20;
        do
        {
            --at;
            digits[at] = static_cast<char>('0' + value % 10);
            value /= 10;
        }
        while (value);
        return Write(digits + at, 20 - at);
    }
}
