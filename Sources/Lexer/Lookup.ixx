/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Common;
import Lexer.Spelling;

export namespace luna::lex
{
    [[nodiscard]] auto TokenIndex(Kind kind) noexcept -> Size
    {
        Size lo = 0;
        Size hi = sizeof(ids) / sizeof(ids[0]);
        while (lo < hi)
        {
            Size mid = (lo + hi) / 2;
            if (ids[mid] < static_cast<unsigned>(kind)) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }

    [[nodiscard]] auto TokenName(Kind kind) noexcept -> Text
    {
        auto i = TokenIndex(kind);
        if (i >= sizeof(ids) / sizeof(ids[0]) || ids[i] != static_cast<unsigned>(kind))
            return Text{};
        return text(names).sub(names_offset[i], names_offset[i + 1] - names_offset[i]);
    }

    [[nodiscard]] auto Spelling(Kind kind) noexcept -> Text
    {
        auto i = TokenIndex(kind);
        if (i >= sizeof(ids) / sizeof(ids[0]) || ids[i] != static_cast<unsigned>(kind))
            return Text{};
        return text(canonical).sub(canonical_offset[i], canonical_offset[i + 1] - canonical_offset[i]);
    }

    [[nodiscard]] auto Lookup(Text word, const Options& options) noexcept -> Kind
    {
        Size lo = 0;
        Size hi = sizeof(kinds) / sizeof(kinds[0]);
        while (lo < hi)
        {
            Size mid = (lo + hi) / 2;
            Size start = words_offset[mid];
            Size len = words_offset[mid + 1] - start;
            Size i = 0;
            while (i < len && i < word.size() && words[start + i] == word[i]) ++i;
            if (i == len && i == word.size())
            {
                Kind k = static_cast<Kind>(kinds[mid]);
                if (!options.contextual_keywords && k >= Kind::ContextualFinal && k <= Kind::ContextualPost)
                    return Kind::Identifier;
                if (k == Kind::ExperimentalContextualMatch && !(options.pattern_matching && options.contextual_keywords))
                    return Kind::Identifier;
                if (k == Kind::ExperimentalFatArrow && !(options.pattern_matching || options.implication_operator))
                    return Kind::Invalid;
                if (k == Kind::ExperimentalBacktick && !options.backtick_operator) return Kind::Invalid;
                if (options.remove_digraphs && len == 2 && (k == Kind::LeftBrace || k == Kind::RightBrace
                    || k == Kind::LeftBracket || k == Kind::RightBracket)) return Kind::Invalid;
                return k;
            }
            if (i == len || (i < word.size() && words[start + i] < word[i])) lo = mid + 1;
            else hi = mid;
        }
        return Kind::Invalid;
    }

    auto Punctuation(Text s, const Options& opts, Token& token) noexcept -> void
    {
        Size p = token.begin;
        char fourth = At(s, p + 3);
        Size len = s.size() - p;
        if (len > 3) len = 3;
        if ((!opts.remove_digraphs && Starts(s, p, text("<::")) && fourth != ':' && fourth != '>')
            || (Starts(s, p, text("[::")) && fourth != ':')
            || (!opts.remove_digraphs && Starts(s, p, text("[:>")))) len = 1;
        while (len)
        {
            auto k = Lookup(s.sub(p, len), opts);
            if (k != Kind::Invalid)
            {
                token.type = k;
                token.end = p + len;
                return;
            }
            --len;
        }
        token.end = p + 1;
        token.Report(s[p] ? Code::LexerInvalidCharacter : Code::LexerNullCharacter);
    }
}
