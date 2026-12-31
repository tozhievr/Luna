/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Common;
import Lexer.Names;

export namespace luna::lex
{
    // The first name of every page has an empty prefix.
    [[nodiscard]] auto UnicodeName(Text key) noexcept -> unsigned
    {
        if (key.empty() || key.size() > 128) return 0x110000;
        auto data = text(unicode_names::packed);
        Size lo = 0;
        Size hi = sizeof(unicode_names::pages) / sizeof(unsigned) - 1;
        while (hi - lo > 1)
        {
            Size mid = (lo + hi) / 2;
            Size pos = unicode_names::pages[mid] + 1;
            Size i = 0;
            while (i < key.size() && data[pos + i] != '|' && key[i] == data[pos + i]) ++i;
            if (data[pos + i] == '|' || (i < key.size() && key[i] > data[pos + i])) lo = mid;
            else hi = mid;
        }
        Size pos = unicode_names::pages[lo];
        char name[128];
        while (pos < unicode_names::pages[lo + 1])
        {
            Size n = static_cast<Size>(data[pos++] - '0');
            while (data[pos] != '|') name[n++] = data[pos++];
            ++pos;
            if (key.size() == n && Starts(key, 0, written(buffer(name), n)))
            {
                unsigned value = 0;
                for (Size j = 0; j < 5; ++j) value = value * 16 + HexDigit(data[pos + j]);
                return value;
            }
            pos += 5;
        }
        return unicode_names::Algorithmic(key);
    }
}
