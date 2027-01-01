/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Lexer.UnicodeData;
import Lexer.Names;

export namespace luna::lex
{
    using namespace unicode_data;

    [[nodiscard]] auto Scalar(unsigned value) noexcept -> bool
    {
        return value <= 0x10ffff && (value < 0xd800 || value > 0xdfff);
    }

    template <class Table>
    [[nodiscard]] auto InRanges(const Table& table, unsigned value) noexcept -> bool
    {
        unsigned lo = 0;
        unsigned hi = sizeof(table) / sizeof(unsigned) / 2;
        while (lo < hi)
        {
            auto mid = (lo + hi) / 2;
            if (value < table[mid * 2]) hi = mid;
            else if (value > table[mid * 2 + 1]) lo = mid + 1;
            else return true;
        }
        return false;
    }

    [[nodiscard]] auto Combining(unsigned value) noexcept -> unsigned
    {
        if (value < 768) return 0;
        unsigned lo = 0;
        unsigned hi = sizeof(kCombining) / sizeof(unsigned) / 2;
        while (lo < hi)
        {
            auto mid = (lo + hi) / 2;
            if (kCombining[2 * mid] == value) return kCombining[2 * mid + 1];
            if (kCombining[2 * mid] < value) lo = mid + 1;
            else hi = mid;
        }
        return 0;
    }

    [[nodiscard]] auto Composes(unsigned a, unsigned b) noexcept -> bool
    {
        if (a >= 0x1100 && a < 0x1113 && b >= 0x1161 && b < 0x1176) return true;
        if (a >= 0xac00 && a <= 0xd7a3 && (a - 0xac00) % 28 == 0 && b > 0x11a7 && b < 0x11c3)
            return true;
        unsigned lo = 0;
        unsigned hi = sizeof(kComposition) / sizeof(unsigned) / 3;
        while (lo < hi)
        {
            auto mid = (lo + hi) / 2;
            unsigned first = kComposition[mid * 3];
            unsigned second = kComposition[mid * 3 + 1];
            if (first == a && second == b) return true;
            if (first < a || (first == a && second < b)) lo = mid + 1;
            else hi = mid;
        }
        return false;
    }

    // The first name of every page has an empty prefix.
    [[nodiscard]] auto UnicodeByName(const char* key, unsigned length) noexcept -> unsigned
    {
        if (!length || length > 128) return 0x110000;
        const char* data = unicode_names::packed;
        unsigned lo = 0;
        unsigned hi = sizeof(unicode_names::pages) / sizeof(unsigned) - 1;
        while (hi - lo > 1)
        {
            unsigned mid = (lo + hi) / 2;
            unsigned pos = unicode_names::pages[mid] + 1;
            unsigned i = 0;
            while (i < length && data[pos + i] != '|' && key[i] == data[pos + i]) ++i;
            if (data[pos + i] == '|' || (i < length && key[i] > data[pos + i])) lo = mid;
            else hi = mid;
        }
        unsigned pos = unicode_names::pages[lo];
        char name[128];
        while (pos < unicode_names::pages[lo + 1])
        {
            unsigned n = static_cast<unsigned>(data[pos++] - '0');
            while (data[pos] != '|') name[n++] = data[pos++];
            ++pos;
            if (length == n && unicode_names::Prefix(key, name, n))
            {
                unsigned value = 0;
                for (unsigned j = 0; j < 5; ++j) value = value * 16 + unicode_names::Digit(data[pos + j]);
                return value;
            }
            pos += 5;
        }
        return unicode_names::Algorithmic(key, length);
    }
}
