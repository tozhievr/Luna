/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Types;

export namespace luna::lex
{
    using Kind = TokenType;
    using Code = diag::ErrorCode;
    using Size = std::size_t;

    struct Options
    {
        bool cpp29 = true;
        bool preserve_trivia = false;
        bool contextual_keywords = false;
        bool pattern_matching = false;
        bool implication_operator = false;
        bool dollar_identifiers = false;
        bool unicode_operators = false;
        bool backtick_operator = false;
        bool remove_digraphs = false;
        bool template_strings = false;
        bool warn_reserved_identifiers = false;
        bool warn_bidi_controls = true;
        bool warn_multicharacter_literals = true;
        bool allow_conditional_escapes = false;
        bool allow_ordinary_multicharacter = true;
        unsigned max_interpolation_depth = 64;
        unsigned wchar_bits = 32;
    };

    enum class TextForm : unsigned
    {
        None, Identifier, Quoted, Raw, Segment, Format, Name
    };

    // Offsets survive moving a source buffer. The caller retains its snapshot.
    struct Token
    {
        Kind type = Kind::Invalid;
        Code code = Code::Unknown;
        Size begin = 0;
        Size end = 0;
        Size line = 1;
        Size column = 1;
        std::uint64_t integer = 0;
        double floating = 0.0;
        bool has_floating = false;
        TextForm form = TextForm::None;
        Size value_begin = 0;
        Size value_end = 0;
        bool has_integer = false;
        bool warning = false;

        auto Report(Code issue, bool warn = false) noexcept -> void
        {
            if (code == Code::Unknown || (warning && !warn))
            {
                code = issue;
                warning = warn;
            }
        }

        [[nodiscard]] auto Spelling(Text source) const noexcept -> Text
        {
            return source.sub(begin, end - begin);
        }
    };

    [[nodiscard]] auto At(Text s, Size i) noexcept -> char
    {
        return i < s.size() ? s[i] : '\0';
    }

    [[nodiscard]] auto Starts(Text s, Size i, Text prefix) noexcept -> bool
    {
        if (i > s.size() || prefix.size() > s.size() - i) return false;
        for (Size n = 0; n < prefix.size(); ++n)
        {
            if (s[i + n] != prefix[n]) return false;
        }
        return true;
    }

    [[nodiscard]] auto Digit(char c) noexcept -> bool { return c >= '0' && c <= '9'; }
    [[nodiscard]] auto Alpha(char c) noexcept -> bool
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    }
    [[nodiscard]] auto Newline(char c) noexcept -> bool { return c == '\r' || c == '\n'; }
    [[nodiscard]] auto Horizontal(char c) noexcept -> bool
    {
        return c == ' ' || c == '\t' || c == '\f' || c == '\v';
    }
    [[nodiscard]] auto HexDigit(char c) noexcept -> unsigned
    {
        if (Digit(c)) return static_cast<unsigned>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<unsigned>(c - 'a' + 10);
        if (c >= 'A' && c <= 'F') return static_cast<unsigned>(c - 'A' + 10);
        return 16;
    }
}
