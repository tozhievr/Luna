/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.stdout;

namespace luna::printing
{
    inline void emit(char const* data, unsigned long long size)
    {
        while (size != 0)
        {
            auto n = luna::pal::write_stdout(data, size);
            if (n == 0 || n > size)
            {
                return;
            }
            data += n;
            size -= n;
        }
    }

    inline bool digit(char c)
    {
        return c >= '0' && c <= '9';
    }

    inline bool alignment(char c)
    {
        return c == '<' || c == '>' || c == '^';
    }

    inline void pad(char c, int count)
    {
        char block[32];
        for (int i = 0; i < 32; ++i)
        {
            block[i] = c;
        }
        while (count > 0)
        {
            int n = count > 32 ? 32 : count;
            emit(block, n);
            count -= n;
        }
    }

    inline void field(
        char const* text,
        int         len,
        char const* spec,
        bool        numeric,
        int         prefix
    )
    {
        char fill  = ' ';
        char align = numeric ? '>' : '<';
        if (*spec != '}' && alignment(spec[1]))
        {
            fill = *spec;
            ++spec;
        }
        bool aligned = alignment(*spec);
        if (aligned)
        {
            align = *spec;
            ++spec;
        }
        if (*spec == '+')
        {
            ++spec;
        }
        if (*spec == '#')
        {
            ++spec;
        }
        bool zero  = numeric && !aligned && *spec == '0';
        int  width = 0;
        while (digit(*spec))
        {
            if (width < 100'000)
            {
                width = width * 10 + (*spec - '0');
            }
            ++spec;
        }
        if (!numeric && *spec == '.')
        {
            ++spec;
            int limit = 0;
            while (digit(*spec))
            {
                if (limit < 100'000)
                {
                    limit = limit * 10 + (*spec - '0');
                }
                ++spec;
            }
            if (limit < len)
            {
                len = limit;
            }
        }
        int extra = width > len ? width - len : 0;
        if (zero)
        {
            emit(text, prefix);
            pad('0', extra);
            emit(text + prefix, len - prefix);
            return;
        }
        int left = align == '<' ? 0 : (align == '^' ? extra / 2 : extra);
        pad(fill, left);
        emit(text, len);
        pad(fill, extra - left);
    }

    inline void value(char const* text, char const* spec)
    {
        int n = 0;
        while (text[n])
        {
            ++n;
        }
        field(text, n, spec, false, 0);
    }

    inline void number(unsigned long long n, bool negative, char const* spec)
    {
        char const* p = spec;
        if (*p != '}' && alignment(p[1]))
        {
            ++p;
        }
        if (alignment(*p))
        {
            ++p;
        }
        bool plus = *p == '+';
        if (plus)
        {
            ++p;
        }
        bool alt = *p == '#';
        if (alt)
        {
            ++p;
        }
        while (digit(*p))
        {
            ++p;
        }
        char               type = *p;
        unsigned long long base = 10;
        if (type == 'x' || type == 'X')
        {
            base = 16;
        }
        if (type == 'b' || type == 'B')
        {
            base = 2;
        }
        if (type == 'o')
        {
            base = 8;
        }
        char digits[68];
        int  i       = 68;
        bool nonzero = n != 0;
        do
        {
            int d = static_cast<int>(n % base);
            --i;
            digits[i] = static_cast<char>(
                d < 10 ? '0' + d : (type == 'X' ? 'A' : 'a') + d - 10
            );
            n /= base;
        }
        while (n);
        int start = i;
        if (alt && base != 10 && (base != 8 || nonzero))
        {
            if (base != 8)
            {
                --i;
                digits[i] = type;
            }
            --i;
            digits[i] = '0';
        }
        if (negative || plus)
        {
            --i;
            digits[i] = negative ? '-' : '+';
        }
        field(digits + i, 68 - i, spec, true, start - i);
    }

    inline void value(long long n, char const* s)
    {
        auto u = static_cast<unsigned long long>(n);
        number(n < 0 ? 0ull - u : u, n < 0, s);
    }

    inline void value(unsigned long long n, char const* s)
    {
        number(n, false, s);
    }

    inline void value(unsigned long n, char const* s)
    {
        number(n, false, s);
    }

    inline void value(long n, char const* s)
    {
        value(static_cast<long long>(n), s);
    }

    inline void value(int n, char const* s)
    {
        value(static_cast<long long>(n), s);
    }

    inline void value(unsigned n, char const* s)
    {
        number(n, false, s);
    }

    inline void value(bool b, char const* s)
    {
        value(b ? "true" : "false", s);
    }

    inline void value(char c, char const* s)
    {
        field(&c, 1, s, false, 0);
    }

    inline void value(double x, char const* spec)
    {
        char const* p = spec;
        if (*p != '}' && alignment(p[1]))
        {
            ++p;
        }
        if (alignment(*p))
        {
            ++p;
        }
        bool plus = *p == '+';
        if (plus)
        {
            ++p;
        }
        if (*p == '#')
        {
            ++p;
        }
        while (digit(*p))
        {
            ++p;
        }
        bool fixed     = *p == '.' || *p == 'f';
        int  precision = 6;
        if (*p == '.')
        {
            ++p;
            precision = 0;
            while (digit(*p))
            {
                if (precision <= 15)
                {
                    precision = precision * 10 + (*p - '0');
                }
                ++p;
            }
        }
        if (precision > 15)
        {
            precision = 15;
        }
        if (x != x)
        {
            value("nan", spec);
            return;
        }
        bool negative = x < 0.0;
        if (negative)
        {
            x = -x;
        }
        if (x >= 9223372036854775808.0)
        {
            value(negative ? "-overflow" : "overflow", spec);
            return;
        }
        auto      whole = static_cast<long long>(x);
        long long scale = 1;
        for (int i = 0; i < precision; ++i)
        {
            scale *= 10;
        }
        auto frac = static_cast<long long>(
            (x - static_cast<double>(whole)) * static_cast<double>(scale) + 0.5
        );
        if (frac == scale)
        {
            ++whole;
            frac = 0;
        }
        char buf[48];
        int  pos = 48;
        if (!fixed)
        {
            while (precision > 0 && frac % 10 == 0)
            {
                frac /= 10;
                --precision;
            }
        }
        if (precision)
        {
            while (precision > 0)
            {
                --pos;
                buf[pos] = static_cast<char>('0' + frac % 10);
                frac /= 10;
                --precision;
            }
            --pos;
            buf[pos] = '.';
        }
        do
        {
            --pos;
            buf[pos] = static_cast<char>('0' + whole % 10);
            whole /= 10;
        }
        while (whole);
        if (negative || plus)
        {
            --pos;
            buf[pos] = negative ? '-' : '+';
        }
        field(buf + pos, 48 - pos, spec, true, (negative || plus) ? 1 : 0);
    }

    inline void value(float x, char const* spec)
    {
        value(static_cast<double>(x), spec);
    }

    template <typename T>
    inline int select(int index, T arg, char const* spec)
    {
        if (index == 0)
        {
            value(arg, spec);
        }
        return index - 1;
    }

    inline char const* literal(char const* p)
    {
        while (*p)
        {
            int n = 0;
            while (p[n] && p[n] != '{' && p[n] != '}')
            {
                ++n;
            }
            emit(p, n);
            p += n;
            if (!*p || p[1] != *p)
            {
                break;
            }
            emit(p, 1);
            p += 2;
        }
        return p;
    }
}  // namespace luna::printing

export namespace std
{
    template <typename... Args>
    inline void print(char const* fmt, Args... args)
    {
        int automatic = 0;
        while (*fmt)
        {
            fmt = luna::printing::literal(fmt);
            if (*fmt != '{')
            {
                break;
            }
            ++fmt;
            int index = 0;
            if (luna::printing::digit(*fmt))
            {
                while (luna::printing::digit(*fmt))
                {
                    if (index < 100'000)
                    {
                        index = index * 10 + (*fmt - '0');
                    }
                    ++fmt;
                }
            }
            else
            {
                index = automatic++;
            }
            if (*fmt == ':')
            {
                ++fmt;
            }
            auto spec = fmt;
            while (*fmt && *fmt != '}')
            {
                ++fmt;
            }
            if (!*fmt)
            {
                break;
            }
            ((index = luna::printing::select(index, args, spec)), ...);
            ++fmt;
        }
    }

    template <typename... Args>
    inline void println(char const* fmt, Args... args)
    {
        print(fmt, args...);
        luna::printing::emit("\n", 1);
    }

    inline void println()
    {
        luna::printing::emit("\n", 1);
    }
}  // namespace std
