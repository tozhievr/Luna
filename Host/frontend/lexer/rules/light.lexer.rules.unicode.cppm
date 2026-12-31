// Strict UTF-8, Unicode 15.1 NFC and identifier profile, scalar-name lookup.
export module light.lexer.rules.unicode;
import std;
import light.lexer.rules.common;
import light.lexer.rules.unicode.data;

export namespace light::lexer::rules_detail
{
    using namespace light::lexer::unicode_data;

    struct Scalar
    {
        char32_t    value  = 0;
        std::size_t length = 0;
        bool        valid  = false;
    };

    constexpr bool scalar_value(std::uint32_t c) noexcept
    {
        return c <= 0x10ffff && !(c >= 0xd800 && c <= 0xdfff);
    }

    constexpr Scalar decode(std::string_view s, std::size_t i = 0) noexcept
    {
        if (i >= s.size())
        {
            return {};
        }
        auto b = static_cast<unsigned char>(s[i]);
        if (b < 0x80)
        {
            return {b, 1, true};
        }
        unsigned len = b >= 0xc2 && b <= 0xdf   ? 2
                       : b >= 0xe0 && b <= 0xef ? 3
                       : b >= 0xf0 && b <= 0xf4 ? 4
                                                : 0;
        if (!len || s.size() - i < len)
        {
            return {0, 1, false};
        }
        std::uint32_t c = b & (len == 2 ? 31u : len == 3 ? 15u : 7u);
        for (unsigned j = 1; j < len; ++j)
        {
            auto next = static_cast<unsigned char>(s[i + j]);
            if ((next & 0xc0) != 0x80)
            {
                return {0, 1, false};
            }
            c = (c << 6) | (next & 63);
        }
        if (c
                < (len == 2   ? 0x80u
                   : len == 3 ? 0x800u
                              : 0x10000u)
            || !scalar_value(c))
        {
            return {0, 1, false};
        }
        return {static_cast<char32_t>(c), len, true};
    }

    inline void append_utf8(std::string& s, char32_t c)
    {
        if (!scalar_value(c))
        {
            throw std::invalid_argument("invalid Unicode scalar");
        }
        if (c < 0x80)
        {
            s += static_cast<char>(c);
        }
        else if (c < 0x800)
        {
            s += static_cast<char>(0xc0 | (c >> 6));
            s += static_cast<char>(0x80 | (c & 63));
        }
        else if (c < 0x10000)
        {
            s += static_cast<char>(0xe0 | (c >> 12));
            s += static_cast<char>(0x80 | ((c >> 6) & 63));
            s += static_cast<char>(0x80 | (c & 63));
        }
        else
        {
            s += static_cast<char>(0xf0 | (c >> 18));
            s += static_cast<char>(0x80 | ((c >> 12) & 63));
            s += static_cast<char>(0x80 | ((c >> 6) & 63));
            s += static_cast<char>(0x80 | (c & 63));
        }
    }

    template <std::size_t N>
    constexpr bool in_ranges(char32_t c, Range const (&ranges)[N]) noexcept
    {
        std::size_t lo = 0, hi = N;
        while (lo < hi)
        {
            auto mid = lo + (hi - lo) / 2;
            if (ranges[mid].last < c)
            {
                lo = mid + 1;
            }
            else
            {
                hi = mid;
            }
        }
        return lo < N && ranges[lo].first <= c;
    }

    constexpr bool identifier_start(char32_t c, bool dollar = false) noexcept
    {
        if (c < 128)
        {
            return ascii_id(static_cast<char>(c)) || (dollar && c == '$');
        }
        return in_ranges(c, kStart);
    }

    constexpr bool identifier_continue(char32_t c, bool dollar = false) noexcept
    {
        if (c < 128)
        {
            return ascii_id(static_cast<char>(c)) || digit(static_cast<char>(c))
                   || (dollar && c == '$');
        }
        return in_ranges(c, kContinue);
    }

    constexpr bool math_operator(char32_t c) noexcept
    {
        return in_ranges(c, kMathOperators);
    }

    constexpr bool bidi_control(char32_t c) noexcept
    {
        return c == 0x061c || c == 0x200e || c == 0x200f
               || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
    }

    constexpr unsigned ccc(char32_t c) noexcept
    {
        auto it = std::lower_bound(
            std::begin(kCombining),
            std::end(kCombining),
            c,
            [](auto v, auto key)
            {
                return v.code < key;
            }
        );
        return it != std::end(kCombining) && it->code == c ? it->value : 0;
    }

    inline void decompose(char32_t c, std::u32string& out)
    {
        if (c >= 0xac00 && c <= 0xd7a3)
        {
            auto s = c - 0xac00;
            out += static_cast<char32_t>(0x1100 + s / 588);
            out += static_cast<char32_t>(0x1161 + (s % 588) / 28);
            if (s % 28)
            {
                out += static_cast<char32_t>(0x11a7 + s % 28);
            }
            return;
        }
        auto it = std::lower_bound(
            std::begin(kDecomposition),
            std::end(kDecomposition),
            c,
            [](auto v, auto key)
            {
                return v.code < key;
            }
        );
        if (it != std::end(kDecomposition) && it->code == c)
        {
            for (unsigned j = 0; j < it->length; ++j)
            {
                decompose(kDecompositionValues[it->offset + j], out);
            }
        }
        else
        {
            out += c;
        }
    }

    constexpr char32_t compose(char32_t a, char32_t b) noexcept
    {
        if (a >= 0x1100 && a < 0x1113 && b >= 0x1161 && b < 0x1176)
        {
            return 0xac00 + (a - 0x1100) * 588 + (b - 0x1161) * 28;
        }
        if (a >= 0xac00 && a <= 0xd7a3 && (a - 0xac00) % 28 == 0 && b > 0x11a7
            && b < 0x11c3)
        {
            return a + (b - 0x11a7);
        }
        auto const key = std::pair{a, b};
        auto       it  = std::lower_bound(
            std::begin(kComposition),
            std::end(kComposition),
            key,
            [](auto p, auto k)
            {
                return std::pair{p.first, p.second} < k;
            }
        );
        return it != std::end(kComposition) && it->first == a && it->second == b
                   ? it->result
                   : 0;
    }

    inline bool is_nfc(std::u32string_view input)
    {
        if (std::ranges::all_of(
                input,
                [](char32_t c)
                {
                    return c < 128;
                }
            ))
        {
            return true;
        }
        std::u32string d;
        d.reserve(input.size());
        for (auto c : input)
        {
            decompose(c, d);
        }
        // Stable canonical ordering within each sequence of non-starters.
        for (std::size_t i = 0; i < d.size();)
        {
            if (ccc(d[i]) == 0)
            {
                ++i;
                continue;
            }
            auto j = i + 1;
            while (j < d.size() && ccc(d[j]) != 0)
            {
                ++j;
            }
            std::stable_sort(
                d.begin() + i,
                d.begin() + j,
                [](auto a, auto b)
                {
                    return ccc(a) < ccc(b);
                }
            );
            i = j;
        }
        std::u32string n;
        n.reserve(d.size());
        std::size_t starter = std::string::npos;
        unsigned    prev    = 0;
        for (auto c : d)
        {
            auto cls = ccc(c);
            auto merged =
                starter != std::string::npos && (prev < cls || prev == 0)
                    ? compose(n[starter], c)
                    : 0;
            if (merged)
            {
                n[starter] = merged;
                continue;
            }
            if (cls == 0)
            {
                starter = n.size();
            }
            n += c;
            prev = cls;
        }
        return n == input;
    }

    inline std::optional<char32_t> unicode_name(std::string_view name) noexcept
    {
        auto it = std::lower_bound(
            std::begin(kNames),
            std::end(kNames),
            name,
            [](auto const& n, auto k)
            {
                return n.name < k;
            }
        );
        if (it != std::end(kNames) && it->name == name)
        {
            return it->code;
        }
        for (auto const& a : kAlgorithmicNames)
        {
            if (name.starts_with(a.prefix))
            {
                auto tail = name.substr(a.prefix.size());
                if (tail.size() < 4 || tail.size() > 6)
                {
                    continue;
                }
                std::uint32_t c     = 0;
                bool          valid = true;
                for (char ch : tail)
                {
                    if (!in_base(ch, 16) || (ch >= 'a' && ch <= 'f'))
                    {
                        valid = false;
                        break;
                    }
                    c = c * 16 + digit_value(ch);
                }
                if (valid && c >= a.first && c <= a.last
                    && tail.size()
                           == (c <= 0xffff    ? 4u
                               : c <= 0xfffff ? 5u
                                              : 6u))
                {
                    return static_cast<char32_t>(c);
                }
            }
        }
        if (name.starts_with("HANGUL SYLLABLE "))
        {
            auto const                 tail = name.substr(16);
            constexpr std::string_view L[]  = {
                "G",
                "GG",
                "N",
                "D",
                "DD",
                "R",
                "M",
                "B",
                "BB",
                "S",
                "SS",
                "",
                "J",
                "JJ",
                "C",
                "K",
                "T",
                "P",
                "H"
            };
            constexpr std::string_view V[] = {"A",   "AE",  "YA", "YAE", "EO",
                                              "E",   "YEO", "YE", "O",   "WA",
                                              "WAE", "OE",  "YO", "U",   "WEO",
                                              "WE",  "WI",  "YU", "EU",  "YI",
                                              "I"};
            constexpr std::string_view T[] = {
                "",   "G",  "GG", "GS", "N",  "NJ", "NH", "D", "L",  "LG",
                "LM", "LB", "LS", "LT", "LP", "LH", "M",  "B", "BS", "S",
                "SS", "NG", "J",  "C",  "K",  "T",  "P",  "H"
            };
            for (unsigned l = 0; l < 19; ++l)
            {
                if (tail.starts_with(L[l]))
                {
                    for (unsigned v = 0; v < 21; ++v)
                    {
                        auto rem = tail.substr(L[l].size());
                        if (rem.starts_with(V[v]))
                        {
                            for (unsigned t = 0; t < 28; ++t)
                            {
                                if (rem.substr(V[v].size()) == T[t])
                                {
                                    return static_cast<char32_t>(
                                        0xac00 + (l * 21 + v) * 28 + t
                                    );
                                }
                            }
                        }
                    }
                }
            }
        }
        return std::nullopt;
    }

    struct Universal
    {
        char32_t         value  = 0;
        std::size_t      length = 0;
        Code             code   = Code::Unknown;
        std::string_view argument{};
    };

    constexpr bool ucn_start(std::string_view s, std::size_t p = 0) noexcept
    {
        return at(s, p) == '\\'
               && (at(s, p + 1) == 'u' || at(s, p + 1) == 'U'
                   || at(s, p + 1) == 'N');
    }

    inline Universal read_ucn(std::string_view s, std::size_t p = 0)
    {
        if (!ucn_start(s, p))
        {
            return {};
        }
        auto const begin = p;
        auto const kind  = s[p + 1];
        p += 2;
        auto fail = [&]
        {
            return Universal{
                0,
                p - begin,
                Code::LexerInvalidUniversalCharacter,
                {}
            };
        };
        if (kind == 'N')
        {
            if (at(s, p) != '{')
            {
                return fail();
            }
            ++p;
            auto const n = p;
            while (p < s.size() && s[p] != '}' && !newline(s[p]) && s[p] != '"'
                   && s[p] != '\'')
            {
                ++p;
            }
            if (at(s, p) != '}')
            {
                return fail();
            }
            auto name = s.substr(n, p - n);
            ++p;
            if (auto c = unicode_name(name))
            {
                return {*c, p - begin, Code::Unknown, {}};
            }
            return {0, p - begin, Code::LexerUnknownUnicodeName, name};
        }
        bool const delimited = kind == 'u' && at(s, p) == '{';
        if (delimited)
        {
            ++p;
        }
        auto          start    = p;
        std::uint32_t c        = 0;
        bool          overflow = false;
        auto          required = kind == 'U' ? 8u : 4u;
        while (p < s.size() && in_base(s[p], 16)
               && (delimited || p - start < required))
        {
            auto d = static_cast<unsigned>(digit_value(s[p++]));
            if (c > (0x10ffff - d) / 16)
            {
                overflow = true;
            }
            else if (!overflow)
            {
                c = c * 16 + d;
            }
        }
        if (delimited)
        {
            if (at(s, p) != '}')
            {
                return fail();
            }
            ++p;
            if (p - start == 1)
            {
                return fail();
            }
        }
        else if (p - start != required)
        {
            return fail();
        }
        if (overflow || !scalar_value(c))
        {
            return fail();
        }
        return {static_cast<char32_t>(c), p - begin, Code::Unknown, {}};
    }

    // Read a source character, preserving physical width. UCNs only legal for
    // non-basic, non-control scalars outside character/string literal contents.
    inline Universal source_character(std::string_view s, std::size_t p = 0)
    {
        if (ucn_start(s, p))
        {
            auto u = read_ucn(s, p);
            if (u.code == Code::Unknown && u.value < 0xa0)
            {
                u.code = Code::LexerInvalidUniversalCharacter;
            }
            return u;
        }
        auto c = decode(s, p);
        return {
            c.value,
            c.length,
            c.valid ? Code::Unknown : Code::LexerInvalidUtf8,
            {}
        };
    }

    struct IdentifierScan
    {
        std::size_t      length = 0;
        Code             code   = Code::Unknown;
        std::string_view argument{};
        std::string      decoded;
    };

    inline bool identifier_candidate(
        std::string_view        s,
        LexerRuleOptions const& options
    )
    {
        if (s.empty())
        {
            return false;
        }
        if (ucn_start(s))
        {
            return true;
        }
        auto c = decode(s);
        return c.valid && identifier_start(c.value, options.dollar_identifiers);
    }

    inline std::size_t line_splice_length(
        std::string_view s,
        std::size_t      p = 0
    ) noexcept
    {
        if (at(s, p) != '\\')
        {
            return 0;
        }
        if (at(s, p + 1) == '\r' && at(s, p + 2) == '\n')
        {
            return 3;
        }
        if (at(s, p + 1) == '\n' || at(s, p + 1) == '\r')
        {
            return 2;
        }
        return 0;
    }

    inline std::size_t skip_line_splices(
        std::string_view s,
        std::size_t      p = 0
    ) noexcept
    {
        while (auto n = line_splice_length(s, p))
        {
            p += n;
        }
        return p;
    }

    // May consume malformed UCN as part of a candidate for meaningful recovery.
    inline IdentifierScan scan_identifier(
        std::string_view        s,
        LexerRuleOptions const& options,
        bool                    build
    )
    {
        IdentifierScan out;
        std::u32string cps;
        bool           nonascii = false;
        bool           first    = true;
        while (out.length < s.size())
        {
            auto const p =
                out.length == 0 ? 0 : skip_line_splices(s, out.length);
            if (p >= s.size())
            {
                break;
            }
            bool const ucn = ucn_start(s, p);
            auto       c   = source_character(s, p);
            if (!c.length)
            {
                break;
            }
            if (c.code != Code::Unknown)
            {
                if (!ucn)
                {
                    break;
                }
                out.length = p + c.length;
                first      = false;
                if (out.code == Code::Unknown)
                {
                    out.code     = c.code;
                    out.argument = c.argument;
                }
                continue;
            }
            bool accepted =
                first
                    ? identifier_start(c.value, options.dollar_identifiers)
                    : identifier_continue(c.value, options.dollar_identifiers);
            if (!accepted)
            {
                if (!ucn)
                {
                    break;  // experimental UCN operators must be left to
                            // operator rule
                }
                if (options.unicode_operators && math_operator(c.value))
                {
                    break;
                }
                out.length = p + c.length;
                first      = false;
                if (out.code == Code::Unknown)
                {
                    out.code = Code::LexerInvalidIdentifier;
                }
                continue;
            }
            out.length = p + c.length;
            first      = false;
            if (build)
            {
                cps += c.value;
                append_utf8(out.decoded, c.value);
                nonascii |= c.value >= 128;
            }
        }
        if (build && nonascii && out.code == Code::Unknown && !is_nfc(cps))
        {
            out.code = Code::LexerNonNormalizedIdentifier;
        }
        return out;
    }
}  // namespace light::lexer::rules_detail
