/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Diagnostics.Codes;
import Diagnostics.Data;
export import std.slice;

export namespace luna::diag
{
    inline constexpr unsigned diagnostic_count = data::count;

    struct Descriptor
    {
        ErrorCode code;
        Severity severity;
        StandardStatus status;
        unsigned argument_count;
        Text name;
        Text english;
        Text russian;
        Text paper;

        [[nodiscard]] constexpr auto GetErrorClass() const noexcept -> ErrorClass
        {
            return static_cast<ErrorClass>(static_cast<std::uint32_t>(code) >> 16u);
        }

        [[nodiscard]] constexpr auto Message(Language lang) const noexcept -> Text
        {
            return lang == Language::Russian ? russian : english;
        }
    };

    [[nodiscard]] auto Find(ErrorCode code, Descriptor& result) noexcept -> bool
    {
        auto p = data::Lookup(static_cast<unsigned>(code));
        if (p.size() < 3)
        {
            return false;
        }
        result.code = code;
        result.severity = static_cast<Severity>(p[0] - '0');
        result.status = static_cast<StandardStatus>(p[1] - '0');
        result.argument_count = static_cast<unsigned>(p[2] - '0');
        std::size_t start = 3;
        for (unsigned field = 0; field < 4; ++field)
        {
            auto end = start;
            while (end < p.size() && p[end]) ++end;
            if (end == p.size()) return false;
            auto value = p.sub(start, end - start);
            if (field == 0) result.name = value;
            if (field == 1) result.english = value;
            if (field == 2) result.russian = value;
            if (field == 3) result.paper = value;
            start = end + 1;
        }
        return true;
    }
} // namespace luna::diag
