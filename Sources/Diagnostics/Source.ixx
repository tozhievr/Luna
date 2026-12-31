/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.slice;

export namespace luna::diag
{
    inline constexpr std::uint64_t unknown_position = ~0ull;

    [[nodiscard]] constexpr auto EqualText(Text a, Text b) noexcept -> bool
    {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            if (a[i] != b[i]) return false;
        }
        return true;
    }

    // Byte offsets refer to one immutable UTF-8 snapshot, not LSP columns.
    struct SourceRange
    {
        Text filename;
        std::uint64_t begin = unknown_position;
        std::uint64_t end = unknown_position;
        std::uint32_t line = 0;
        std::uint32_t column = 0;
        std::uint32_t end_line = 0;
        std::uint32_t end_column = 0;
        std::uint64_t document_version = 0;

        [[nodiscard]] constexpr auto Valid() const noexcept -> bool
        {
            if ((begin == unknown_position) != (end == unknown_position) || begin > end)
                return false;
            if ((!line && column) || (!end_line && end_column)) return false;
            if (!line || !end_line) return true;
            if (line != end_line) return line < end_line;
            return !column || !end_column || column <= end_column;
        }
    };

    enum class Applicability : std::uint8_t
    {
        MachineApplicable, MaybeIncorrect, HasPlaceholders, Unspecified
    };

    struct Edit
    {
        SourceRange range;
        Text replacement;
        Applicability applicability = Applicability::Unspecified;
    };

    struct FixGroup
    {
        Text title;
        slice<const Edit> edits;

        [[nodiscard]] auto Valid() const noexcept -> bool
        {
            auto count = edits.size();
            if (!count || count > 128) return false;
            for (std::size_t i = 0; i < count; ++i)
            {
                const auto& a = edits[i].range;
                if (!a.Valid() || a.begin == unknown_position || a.filename.empty())
                    return false;
                if (static_cast<unsigned>(edits[i].applicability) > 3u)
                    return false;
                for (std::size_t j = 0; j < i; ++j)
                {
                    const auto& b = edits[j].range;
                    if (!EqualText(a.filename, b.filename)) continue;
                    if (a.document_version != b.document_version) return false;
                    if (a.begin == a.end || b.begin == b.end)
                    {
                        if (a.begin <= b.end && b.begin <= a.end) return false;
                    }
                    else if (a.begin < b.end && b.begin < a.end) return false;
                }
            }
            return true;
        }
    };
} // namespace luna::diag
