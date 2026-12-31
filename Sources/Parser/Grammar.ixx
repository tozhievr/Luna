/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Parser.Tables;
export import Lexer.Common;

export namespace luna::parse
{
    using Symbol = unsigned;
    using Index = unsigned;
    using Terminal = tables::Terminal;
    using Predicate = tables::Predicate;
    using Gate = tables::Gate;
    inline constexpr Index none = 0xffffffffu;

    [[nodiscard]] auto Name(Symbol s) noexcept -> Text
    {
        if (s >= tables::symbols) return Text{};
        auto p = tables::names_offset[s];
        return text(tables::names).sub(p, tables::names_offset[s + 1] - p);
    }

    [[nodiscard]] auto Find(Text key) noexcept -> Symbol
    {
        for (Symbol i = 0; i < tables::symbols; ++i)
        {
            auto candidate = Name(i);
            if (candidate.size() == key.size() && lex::Starts(key, 0, candidate)) return i;
        }
        return none;
    }

    [[nodiscard]] auto Enabled(Index rule, const lex::Options& profile) noexcept -> bool
    {
        auto gate = static_cast<Gate>(tables::gate[rule]);
        switch (gate)
        {
            case Gate::Cpp29Draft: return profile.cpp29;
            case Gate::Implication: return profile.implication_operator;
            case Gate::PatternMatching: return profile.pattern_matching;
            case Gate::TemplateStrings: return profile.template_strings;
            case Gate::Backtick: return profile.backtick_operator;
            case Gate::UnicodeOperators: return profile.unicode_operators;
            default: return true;
        }
    }

    [[nodiscard]] auto Opening(lex::Kind k) noexcept -> bool
    {
        return k == lex::Kind::LeftParen || k == lex::Kind::LeftBrace
            || k == lex::Kind::LeftBracket || k == lex::Kind::SpliceBegin;
    }

    [[nodiscard]] auto Closing(lex::Kind k) noexcept -> bool
    {
        return k == lex::Kind::RightParen || k == lex::Kind::RightBrace
            || k == lex::Kind::RightBracket || k == lex::Kind::SpliceEnd;
    }

    [[nodiscard]] auto GetWord(lex::Kind k) noexcept -> bool
    {
        unsigned n = static_cast<unsigned>(k);
        return k == lex::Kind::Identifier || (n >= 0x300 && n <= 0x305);
    }

    [[nodiscard]] auto Matches(Symbol s, lex::Kind k, Text spelling, bool split, bool directive) noexcept -> bool
    {
        if (s < tables::nonterminals || s >= tables::symbols) return false;
        Index i = s - tables::nonterminals;
        auto category = static_cast<Terminal>(tables::category[i]);
        unsigned n = static_cast<unsigned>(k);
        bool id = GetWord(k) || k == lex::Kind::ExperimentalContextualMatch;
        if (split) return category == Terminal::CloseAngle;
        switch (category)
        {
            case Terminal::Exact: return tables::exact[i] == n;
            case Terminal::Identifier: return id && !directive;
            case Terminal::Integer:
                return (n >= 0x100 && n <= 0x103) || k == lex::Kind::IntegerLiteralOctalExplicit;
            case Terminal::Floating: return n == 0x120 || n == 0x121;
            case Terminal::Character: return n >= 0x140 && n <= 0x144;
            case Terminal::String: return n >= 0x160 && n <= 0x169;
            case Terminal::AttributeWord: return !directive && (GetWord(k) || (n >= 0x200 && n <= 0x251));
            case Terminal::Balanced: return n > 5 && !Opening(k) && !Closing(k);
            case Terminal::CloseAngle: return k == lex::Kind::Greater;
            case Terminal::Zero: return k == lex::Kind::IntegerLiteralOctal && spelling.size() == 1 && spelling[0] == '0';
            case Terminal::Contextual:
            {
                auto p = tables::words_offset[i];
                auto size = tables::words_offset[i + 1] - p;
                return id && spelling.size() == size && lex::Starts(spelling, 0, text(tables::words).sub(p, size));
            }
            default: return false;
        }
    }

    struct Site
    {
        bool unit = false;
        bool start = true;
        unsigned depth = 0;

        auto Directive(lex::Kind k, Text spelling) const noexcept -> bool
        {
            return unit && !depth && start && GetWord(k) && spelling.size() == 6
                && (lex::Starts(spelling, 0, text("module")) || lex::Starts(spelling, 0, text("import")));
        }

        auto Advance(lex::Kind k) noexcept -> void
        {
            if (Opening(k)) ++depth;
            if (Closing(k) && depth) --depth;
            start = !depth && (k == lex::Kind::RightBrace || k == lex::Kind::Semicolon
                || (start && k == lex::Kind::KwExport));
        }
    };
}
