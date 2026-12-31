/*
    NextOS - System commands · labels, identifiers and activation conditions
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
import NextOS.State.Packages;
import NextOS.Text.UTF8;
export import NextOS.ABI.Commands;

export namespace next::commands
{
    using abi::u8;
    using abi::u32;
    using abi::u64;
    using abi::usize;
    using namespace abi::commands;

    template<usize Size>
    inline auto Same(const char (&A)[Size], const char (&B)[Size]) noexcept -> bool
    {
        for (usize I{}; I < Size; ++I)
        {
            if (A[I] != B[I]) return false;
            if (!A[I]) return true;
        }
        return false;
    }

    template<usize Size>
    inline auto Empty(const char (&Text)[Size]) noexcept -> bool
    {
        for (usize I{}; I < Size; ++I)
            if (Text[I]) return false;
        return true;
    }

    template<usize Size>
    inline auto Label(const char (&Text)[Size]) noexcept -> bool
    {
        // A display label is one line. Keep bidi overrides and invisible
        // separators out of the owner attribution drawn beside a command.
        bool Content{};
        usize Offset{};
        while (Offset < Size && Text[Offset])
        {
            auto Unit = text::utf8::Decode(Text, Size, Offset);
            auto C = Unit.Value;
            if (!Unit.Valid || C < 32 || (C >= 0x7f && C <= 0x9f) ||
                (C >= 0x2028 && C <= 0x202e) || (C >= 0x2066 && C <= 0x2069))
                return false;
            Content = Content || C > 32;
            Offset = Unit.Next;
        }
        if (!Content || Offset == Size) return false;
        for (++Offset; Offset < Size; ++Offset)
            if (Text[Offset]) return false;
        return true;
    }

    inline auto Valid(const Definition& Item) noexcept -> bool
    {
        using state::packages::ValidName;
        if (!ValidName(Item.Id, sizeof(Item.Id), true) ||
            Item.How > Launch::Declared || Item.When > Focus::Desktop ||
            !Item.Views || Item.Views > 7 || !Item.Sources || Item.Sources > 7)
            return false;
        if (Item.When == Focus::Application)
        {
            if (!ValidName(Item.Application, sizeof(Item.Application), true)) return false;
        }
        else if (!Empty(Item.Application)) return false;
        if (Item.How == Launch::Declared)
            return Empty(Item.Russian) && Empty(Item.English) &&
                   Empty(Item.Keywords) && Empty(Item.Icon);
        return Label(Item.Russian) && Label(Item.English) &&
               (Empty(Item.Keywords) || Label(Item.Keywords)) &&
               (Empty(Item.Icon) || state::packages::ValidName(Item.Icon, sizeof(Item.Icon)));
    }

    inline auto Matches(const Definition& Item, const Owner& Provider,
                        const Owner& Active, View Scope, Source From) noexcept -> bool
    {
        if (Scope != View::All && Scope != View::System && Scope != View::Actions)
            return false;
        if (From != Source::Shortcut && From != Source::Island && From != Source::Panel)
            return false;
        if (!(u8(Scope) & Item.Views) || !(u8(From) & Item.Sources)) return false;
        bool Own = Active.Process == Provider.Process && Active.Generation == Provider.Generation;
        switch (Item.When)
        {
            case Focus::Anywhere: return true;
            case Focus::Own: return Own;
            case Focus::Outside: return !Own;
            case Focus::Application: return Same(Active.Identity, Item.Application);
            case Focus::Desktop: return !Active.Process;
        }
        return false;
    }
}
