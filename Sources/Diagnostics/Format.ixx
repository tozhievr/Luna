/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Diagnostics.Catalog;
export import std.slice;

export namespace luna::diag
{
    struct Arguments
    {
        slice<const Text> values;

        [[nodiscard]] auto Valid(unsigned expected) const noexcept -> bool
        {
            return values.size() == expected;
        }
    };

    [[nodiscard]] auto StableId(ErrorCode code, Buffer out) noexcept -> bool
    {
        if (out.size() < 13) return false;
        auto hex = text("0123456789ABCDEF");
        unsigned value = static_cast<unsigned>(code);
        out[0] = 'L';
        out[1] = 'G';
        out[2] = 'T';
        out[3] = '-';
        for (unsigned i = 0; i < 8; ++i)
        {
            out[11u - i] = hex[value & 15u];
            value >>= 4u;
        }
        out[12] = 0;
        return true;
    }

    // Never expose a partial UTF-8 message on failure.
    [[nodiscard]] auto Format(const Descriptor& d, Language language,
                              const Arguments& args, Buffer out) noexcept -> bool
    {
        if (out.empty()) return false;
        out[0] = 0;
        if (static_cast<unsigned>(language) > 1 || !args.Valid(d.argument_count)) return false;
        auto pattern = d.Message(language);
        std::size_t used = 0;
        for (std::size_t i = 0; i < pattern.size(); ++i)
        {
            auto part = pattern.sub(i, 1);
            if (pattern[i] == '{')
            {
                if (pattern.size() - i < 3 || pattern[i + 2] != '}')
                {
                    out[0] = 0;
                    return false;
                }
                unsigned index = static_cast<unsigned>(pattern[i + 1] - '0');
                if (index >= args.values.size())
                {
                    out[0] = 0;
                    return false;
                }
                part = args.values[index];
                i += 2;
            }
            if (part.size() >= out.size() - used)
            {
                out[0] = 0;
                return false;
            }
            for (std::size_t j = 0; j < part.size(); ++j) out[used++] = part[j];
        }
        out[used] = 0;
        return true;
    }
} // namespace luna::diag
