// RFC-0001 §11.1: position model. The server works in byte offsets internally
// and converts at the protocol boundary (utf-8 preferred, utf-16 fallback)
// through a line table, so a conversion costs O(log lines) + O(line length).
export module cppls.text;

import std;

export namespace cppls::text
{

    enum class Encoding : std::uint8_t
    {
        Utf16 = 0,
        Utf8  = 1
    };

    [[nodiscard]] constexpr std::string_view encoding_name(Encoding e) noexcept
    {
        return e == Encoding::Utf8 ? "utf-8" : "utf-16";
    }

    struct Position
    {
        std::uint32_t line                                         = 0;
        std::uint32_t character                                    = 0;
        friend bool   operator==(Position const&, Position const&) = default;
    };

    struct Range
    {
        Position start{}, end{};
    };

    struct ByteRange
    {
        std::size_t start = 0, end = 0;

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return start >= end;
        }

        [[nodiscard]] constexpr bool contains(std::size_t o) const noexcept
        {
            return o >= start && o < end;
        }

        friend bool operator==(ByteRange const&, ByteRange const&) = default;
    };

    namespace detail
    {
        // Length of the UTF-8 sequence starting at `lead`, validated against
        // the buffer; 1 for invalid bytes.
        [[nodiscard]] inline std::pair<std::uint32_t, std::size_t> decode(
            std::string_view t,
            std::size_t      i
        ) noexcept
        {
            unsigned char c = static_cast<unsigned char>(t[i]);
            std::size_t   n = c < 0x80           ? 1
                              : (c >> 5) == 0x6  ? 2
                              : (c >> 4) == 0xE  ? 3
                              : (c >> 3) == 0x1E ? 4
                                                 : 0;
            if (n == 0 || i + n > t.size())
            {
                return {0xFFFD, 1};
            }
            if (n == 1)
            {
                return {c, 1};
            }
            std::uint32_t cp = c & (0xFFu >> (n + 1));
            for (std::size_t k = 1; k < n; ++k)
            {
                unsigned char cc = static_cast<unsigned char>(t[i + k]);
                if ((cc & 0xC0) != 0x80)
                {
                    return {0xFFFD, 1};
                }
                cp = (cp << 6) | (cc & 0x3F);
            }
            return {cp, n};
        }

        [[nodiscard]] inline std::uint32_t units(
            std::uint32_t cp,
            std::size_t   bytes,
            Encoding      e
        ) noexcept
        {
            return e == Encoding::Utf8 ? static_cast<std::uint32_t>(bytes)
                                       : (cp > 0xFFFF ? 2u : 1u);
        }
    }  // namespace detail

    class LineIndex
    {
      public:

        LineIndex()
            : starts_{0}
        {}

        explicit LineIndex(std::string_view t)
            : starts_{0}
        {
            for (std::size_t i = 0; i < t.size(); ++i)
            {
                if (t[i] == '\n')
                {
                    starts_.push_back(i + 1);
                }
            }
        }

        [[nodiscard]] std::size_t line_count() const noexcept
        {
            return starts_.size();
        }

        [[nodiscard]] std::size_t line_start(std::size_t line) const noexcept
        {
            return line < starts_.size() ? starts_[line] : starts_.back();
        }

        [[nodiscard]] std::uint32_t line_of(std::size_t off) const noexcept
        {
            auto it = std::upper_bound(starts_.begin(), starts_.end(), off);
            return static_cast<std::uint32_t>(it - starts_.begin() - 1);
        }

        [[nodiscard]] Position to_position(
            std::string_view t,
            std::size_t      off,
            Encoding         e
        ) const noexcept
        {
            off                = std::min(off, t.size());
            auto          line = line_of(off);
            std::uint32_t ch   = 0;
            for (std::size_t i = starts_[line]; i < off;)
            {
                auto [cp, n] = detail::decode(t, i);
                ch += detail::units(cp, n, e);
                i += n;
            }
            return {line, ch};
        }

        // LSP: a character beyond the line end clamps to the end of the line; a
        // line past EOF is invalid.
        [[nodiscard]] std::optional<std::size_t> to_offset(
            std::string_view t,
            Position         p,
            Encoding         e
        ) const noexcept
        {
            if (p.line >= starts_.size())
            {
                return std::nullopt;
            }
            std::size_t i   = starts_[p.line];
            std::size_t end = p.line + 1 < starts_.size()
                                  ? starts_[p.line + 1] - 1
                                  : t.size();  // exclude '\n'
            if (end > i && end <= t.size() && end > 0 && t[end - 1] == '\r'
                && end < t.size())
            {
                --end;  // exclude CR of CRLF
            }
            std::uint32_t ch = 0;
            while (i < end && ch < p.character)
            {
                auto [cp, n] = detail::decode(t, i);
                ch += detail::units(cp, n, e);
                i += n;
            }
            return std::min(i, end);
        }

        [[nodiscard]] Range to_range(
            std::string_view t,
            ByteRange        r,
            Encoding         e
        ) const noexcept
        {
            return {to_position(t, r.start, e), to_position(t, r.end, e)};
        }

      private:

        std::vector<std::size_t> starts_;
    };

}  // namespace cppls::text
