// LunaLint: byte/scalar text utilities shared by rules, reports and edits.
// Everything here is independent of the compiler frontend.
export module LunaLint.Text;

import std;

export namespace lunalint::text
{
    // ───────────── UTF-8 ─────────────

    struct Scalar
    {
        char32_t    cp;
        std::size_t begin;  // byte offsets, half-open
        std::size_t end;
    };

    // Strict decoder: rejects overlong forms, surrogates and values above
    // U+10FFFF.
    [[nodiscard]] inline std::optional<std::vector<Scalar>> decode_utf8(
        std::string_view s
    )
    {
        std::vector<Scalar> out;
        out.reserve(s.size());
        std::size_t i = 0;
        while (i < s.size())
        {
            auto        c = static_cast<unsigned char>(s[i]);
            char32_t    cp;
            std::size_t n;
            if (c < 0x80)
            {
                cp = c;
                n  = 1;
            }
            else if ((c & 0xE0) == 0xC0)
            {
                cp = c & 0x1F;
                n  = 2;
            }
            else if ((c & 0xF0) == 0xE0)
            {
                cp = c & 0x0F;
                n  = 3;
            }
            else if ((c & 0xF8) == 0xF0)
            {
                cp = c & 0x07;
                n  = 4;
            }
            else
            {
                return std::nullopt;
            }
            if (i + n > s.size())
            {
                return std::nullopt;
            }
            for (std::size_t k = 1; k < n; ++k)
            {
                auto cc = static_cast<unsigned char>(s[i + k]);
                if ((cc & 0xC0) != 0x80)
                {
                    return std::nullopt;
                }
                cp = (cp << 6) | (cc & 0x3F);
            }
            static constexpr char32_t min_for[] = {0, 0, 0x80, 0x800, 0x10000};
            if (n > 1 && cp < min_for[n])
            {
                return std::nullopt;
            }
            if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            {
                return std::nullopt;
            }
            out.push_back({cp, i, i + n});
            i += n;
        }
        return out;
    }

    inline void append_utf8(std::string& o, char32_t c)
    {
        if (c < 0x80)
        {
            o.push_back(static_cast<char>(c));
        }
        else if (c < 0x800)
        {
            o.push_back(static_cast<char>(0xC0 | (c >> 6)));
            o.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
        else if (c < 0x10000)
        {
            o.push_back(static_cast<char>(0xE0 | (c >> 12)));
            o.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            o.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
        else
        {
            o.push_back(static_cast<char>(0xF0 | (c >> 18)));
            o.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
            o.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            o.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
    }

    // Decodes UCNs (\uXXXX, \UXXXXXXXX) of an identifier into scalar values
    // (RFC §14.1: UCNs are decoded before measuring). nullopt = malformed.
    [[nodiscard]] inline std::optional<std::vector<char32_t>>
    identifier_scalars(std::string_view s)
    {
        std::vector<char32_t> out;
        std::size_t           i = 0;
        while (i < s.size())
        {
            if (s[i] == '\\' && i + 1 < s.size()
                && (s[i + 1] == 'u' || s[i + 1] == 'U'))
            {
                std::size_t digits = s[i + 1] == 'u' ? 4 : 8;
                if (i + 2 + digits > s.size())
                {
                    return std::nullopt;
                }
                char32_t v = 0;
                for (std::size_t k = 0; k < digits; ++k)
                {
                    char c = s[i + 2 + k];
                    v <<= 4;
                    if (c >= '0' && c <= '9')
                    {
                        v |= static_cast<char32_t>(c - '0');
                    }
                    else if (c >= 'a' && c <= 'f')
                    {
                        v |= static_cast<char32_t>(c - 'a' + 10);
                    }
                    else if (c >= 'A' && c <= 'F')
                    {
                        v |= static_cast<char32_t>(c - 'A' + 10);
                    }
                    else
                    {
                        return std::nullopt;
                    }
                }
                if (v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF))
                {
                    return std::nullopt;
                }
                out.push_back(v);
                i += 2 + digits;
                continue;
            }
            std::size_t j = i + 1;
            while (j < s.size()
                   && (static_cast<unsigned char>(s[j]) & 0xC0) == 0x80)
            {
                ++j;
            }
            auto d = decode_utf8(s.substr(i, j - i));
            if (!d || d->size() != 1)
            {
                return std::nullopt;
            }
            out.push_back((*d)[0].cp);
            i = j;
        }
        return out;
    }

    // ───────────── Unicode general category Lu / Lt (profile "luna-lu-lt-1")
    // ───────────── The linter does not own Unicode tables. This compact table
    // covers the scripts that have case in practice; the table version is
    // reported in the profile so that a change is a visible semantic-version
    // event.
    inline constexpr std::string_view unicode_profile = "luna-lu-lt-1";

    [[nodiscard]] constexpr bool is_titlecase(char32_t c) noexcept
    {
        return c == 0x01C5 || c == 0x01C8 || c == 0x01CB || c == 0x01F2
               || (c >= 0x1F88 && c <= 0x1F8F) || (c >= 0x1F98 && c <= 0x1F9F)
               || (c >= 0x1FA8 && c <= 0x1FAF) || c == 0x1FBC || c == 0x1FCC
               || c == 0x1FFC;
    }

    [[nodiscard]] constexpr bool is_uppercase(char32_t c) noexcept
    {
        if (c < 0x80)
        {
            return c >= 'A' && c <= 'Z';
        }
        if (c >= 0xC0 && c <= 0xDE)
        {
            return c != 0xD7;  // Latin-1
        }
        if (c >= 0x0100 && c <= 0x017F)  // Latin Extended-A
        {
            if (c >= 0x0139 && c <= 0x0148)
            {
                return (c & 1) != 0;
            }
            if (c >= 0x0179 && c <= 0x017E)
            {
                return (c & 1) != 0;
            }
            if (c == 0x0138 || c == 0x0149 || c == 0x017F)
            {
                return false;
            }
            if (c == 0x0178)
            {
                return true;
            }
            return (c & 1) == 0;
        }
        if (c >= 0x0386 && c <= 0x03AB)  // Greek
        {
            return c == 0x0386
                   || (c >= 0x0388 && c <= 0x038F && c != 0x038B && c != 0x038D)
                   || (c >= 0x0391 && c <= 0x03A1)
                   || (c >= 0x03A3 && c <= 0x03AB);
        }
        if (c >= 0x0400 && c <= 0x042F)
        {
            return true;  // Cyrillic
        }
        if (c >= 0x0460 && c <= 0x0481)
        {
            return (c & 1) == 0;
        }
        if (c >= 0x048A && c <= 0x04BF)
        {
            return (c & 1) == 0;
        }
        if (c >= 0x04D0 && c <= 0x052F)
        {
            return (c & 1) == 0;
        }
        if (c >= 0x0531 && c <= 0x0556)
        {
            return true;  // Armenian
        }
        if (c >= 0x10A0 && c <= 0x10C5)
        {
            return true;  // Georgian
        }
        if (c >= 0x1E00 && c <= 0x1EFF)
        {
            return (c & 1) == 0 && !(c >= 0x1E96 && c <= 0x1E9F);
        }
        if (c >= 0x2160 && c <= 0x216F)
        {
            return false;  // roman numerals are Nl
        }
        if (c >= 0xFF21 && c <= 0xFF3A)
        {
            return true;  // fullwidth
        }
        if (c >= 0x10400 && c <= 0x10427)
        {
            return true;  // Deseret
        }
        if (c >= 0x1D400 && c <= 0x1D419)
        {
            return true;  // math bold
        }
        return false;
    }

    [[nodiscard]] constexpr bool is_upper_or_title(char32_t c) noexcept
    {
        return is_uppercase(c) || is_titlecase(c);
    }

    // ───────────── SHA-256 ─────────────

    [[nodiscard]] inline std::string sha256_hex(std::string_view data)
    {
        static constexpr std::uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b,
            0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
            0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7,
            0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
            0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152,
            0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
            0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
            0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
            0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
            0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
            0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
        };
        std::uint32_t h[8] = {
            0x6a09e667,
            0xbb67ae85,
            0x3c6ef372,
            0xa54ff53a,
            0x510e527f,
            0x9b05688c,
            0x1f83d9ab,
            0x5be0cd19
        };
        std::string msg(data);
        auto const  bits = static_cast<std::uint64_t>(data.size()) * 8;
        msg.push_back(static_cast<char>(0x80));
        while (msg.size() % 64 != 56)
        {
            msg.push_back('\0');
        }
        for (int i = 7; i >= 0; --i)
        {
            msg.push_back(static_cast<char>((bits >> (8 * i)) & 0xFF));
        }
        auto rotr = [](std::uint32_t x, int n)
        {
            return (x >> n) | (x << (32 - n));
        };
        for (std::size_t off = 0; off < msg.size(); off += 64)
        {
            std::uint32_t w[64];
            for (int i = 0; i < 16; ++i)
            {
                w[i] =
                    (std::uint32_t(std::uint8_t(msg[off + 4 * i])) << 24)
                    | (std::uint32_t(std::uint8_t(msg[off + 4 * i + 1])) << 16)
                    | (std::uint32_t(std::uint8_t(msg[off + 4 * i + 2])) << 8)
                    | std::uint32_t(std::uint8_t(msg[off + 4 * i + 3]));
            }
            for (int i = 16; i < 64; ++i)
            {
                auto s0 =
                    rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
                auto s1 =
                    rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
                w[i] = w[i - 16] + s0 + w[i - 7] + s1;
            }
            auto a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5],
                 g = h[6], hh = h[7];
            for (int i = 0; i < 64; ++i)
            {
                auto S1  = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
                auto ch  = (e & f) ^ (~e & g);
                auto t1  = hh + S1 + ch + k[i] + w[i];
                auto S0  = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
                auto maj = (a & b) ^ (a & c) ^ (b & c);
                auto t2  = S0 + maj;
                hh       = g;
                g        = f;
                f        = e;
                e        = d + t1;
                d        = c;
                c        = b;
                b        = a;
                a        = t1 + t2;
            }
            h[0] += a;
            h[1] += b;
            h[2] += c;
            h[3] += d;
            h[4] += e;
            h[5] += f;
            h[6] += g;
            h[7] += hh;
        }
        std::string out;
        for (auto v : h)
        {
            out += std::format("{:08x}", v);
        }
        return out;
    }

    // ───────────── Lines and columns ─────────────

    // Physical lines are terminated by LF or CRLF (a lone CR is not a
    // terminator in the LunaC++ lexer). `starts[i]` is the byte offset of line
    // i.
    class LineIndex final
    {
      public:

        LineIndex() = default;

        explicit LineIndex(std::string_view s)
            : size_(s.size())
        {
            starts_.push_back(0);
            for (std::size_t i = 0; i < s.size(); ++i)
            {
                if (s[i] == '\n')
                {
                    starts_.push_back(i + 1);
                }
            }
        }

        [[nodiscard]] std::size_t line_count() const noexcept
        {
            return starts_.size();
        }

        // 0-based line containing byte offset `off`.
        [[nodiscard]] std::size_t line_of(std::size_t off) const noexcept
        {
            auto it = std::upper_bound(starts_.begin(), starts_.end(), off);
            return static_cast<std::size_t>(it - starts_.begin()) - 1;
        }

        [[nodiscard]] std::size_t line_begin(std::size_t line) const noexcept
        {
            return starts_[line];
        }

        // End of line content, excluding LF and a preceding CR.
        [[nodiscard]] std::size_t line_end(
            std::string_view s,
            std::size_t      line
        ) const noexcept
        {
            bool        terminated = line + 1 < starts_.size();
            std::size_t e = terminated ? starts_[line + 1] - 1 : s.size();
            if (terminated && e > starts_[line] && s[e - 1] == '\r')
            {
                --e;
            }
            return e;
        }

      private:

        std::vector<std::size_t> starts_;
        std::size_t              size_ = 0;
    };

    // Column model `scalar-tabs` (RFC §14.1): one scalar = one column, a tab
    // jumps to the next multiple of tab_width, counting from width 0.
    // Returns nullopt when the line is not valid UTF-8.
    [[nodiscard]] inline std::optional<std::size_t> width_scalar_tabs(
        std::string_view line,
        std::size_t      tab_width
    )
    {
        auto sc = decode_utf8(line);
        if (!sc)
        {
            return std::nullopt;
        }
        std::size_t w = 0;
        for (auto const& s : *sc)
        {
            if (s.cp == '\t')
            {
                w = tab_width ? (w / tab_width + 1) * tab_width : w + 1;
            }
            else
            {
                ++w;
            }
        }
        return w;
    }

    // 1-based scalar column of byte offset `off` within its line (CLI
    // convention).
    [[nodiscard]] inline std::size_t scalar_column(
        std::string_view s,
        LineIndex const& li,
        std::size_t      off
    )
    {
        auto        line = li.line_of(off);
        auto        b    = li.line_begin(line);
        std::size_t col  = 1;
        for (std::size_t i = b; i < off && i < s.size(); ++i)
        {
            if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80)
            {
                ++col;
            }
        }
        return col;
    }

    // ───────────── Path globbing (RFC §14.3) ─────────────
    // `*` does not cross '/', `**` matches zero or more path components.

    [[nodiscard]] inline std::string normalize_path(std::string_view p)
    {
        std::string out(p);
        std::ranges::replace(out, '\\', '/');
        std::vector<std::string> parts;
        std::string              cur;
        auto                     flush = [&]
        {
            if (cur.empty() || cur == ".")
            {
            }
            else if (cur == ".." && !parts.empty() && parts.back() != "..")
            {
                parts.pop_back();
            }
            else
            {
                parts.push_back(cur);
            }
            cur.clear();
        };
        bool        absolute = !out.empty() && out[0] == '/';
        std::string drive;
        std::size_t start = 0;
        if (out.size() >= 2 && out[1] == ':')
        {
            drive = out.substr(0, 2);
            start = 2;
            if (out.size() > 2 && out[2] == '/')
            {
                absolute = true;
            }
        }
        for (std::size_t i = start; i < out.size(); ++i)
        {
            if (out[i] == '/')
            {
                flush();
            }
            else
            {
                cur.push_back(out[i]);
            }
        }
        flush();
        std::string r = drive;
        if (absolute)
        {
            r += '/';
        }
        for (std::size_t i = 0; i < parts.size(); ++i)
        {
            if (i)
            {
                r += '/';
            }
            r += parts[i];
        }
        return r;
    }

    [[nodiscard]] inline bool segment_match(
        std::string_view pat,
        std::string_view s
    )
    {
        std::size_t p = 0, i = 0, star = std::string_view::npos, mark = 0;
        while (i < s.size())
        {
            if (p < pat.size() && (pat[p] == '?' || pat[p] == s[i]))
            {
                ++p;
                ++i;
            }
            else if (p < pat.size() && pat[p] == '*')
            {
                star = p++;
                mark = i;
            }
            else if (star != std::string_view::npos)
            {
                p = star + 1;
                i = ++mark;
            }
            else
            {
                return false;
            }
        }
        while (p < pat.size() && pat[p] == '*')
        {
            ++p;
        }
        return p == pat.size();
    }

    [[nodiscard]] inline std::vector<std::string_view> split_path(
        std::string_view s
    )
    {
        std::vector<std::string_view> out;
        std::size_t                   b = 0;
        for (std::size_t i = 0; i <= s.size(); ++i)
        {
            if (i == s.size() || s[i] == '/')
            {
                if (i > b)
                {
                    out.push_back(s.substr(b, i - b));
                }
                b = i + 1;
            }
        }
        return out;
    }

    [[nodiscard]] inline bool glob_match(
        std::string_view pattern,
        std::string_view path
    )
    {
        auto pp = split_path(pattern);
        auto sp = split_path(path);
        // dp over (pattern index, path index)
        std::vector<std::vector<char>> memo(
            pp.size() + 1,
            std::vector<char>(sp.size() + 1, -1)
        );
        std::function<bool(std::size_t, std::size_t)> go =
            [&](std::size_t i, std::size_t j) -> bool
        {
            char& m = memo[i][j];
            if (m != -1)
            {
                return m == 1;
            }
            bool r;
            if (i == pp.size())
            {
                r = j == sp.size();
            }
            else if (pp[i] == "**")
            {
                r = go(i + 1, j) || (j < sp.size() && go(i, j + 1));
            }
            else
            {
                r = j < sp.size() && segment_match(pp[i], sp[j])
                    && go(i + 1, j + 1);
            }
            m = r ? 1 : 0;
            return r;
        };
        return go(0, 0);
    }
}  // namespace lunalint::text
