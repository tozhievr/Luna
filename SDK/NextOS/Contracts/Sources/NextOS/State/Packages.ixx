/*
    NextOS - NextState · installation catalogue and canonical bundle paths
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
export import NextOS.ABI.State.Installations;

export namespace next::state::packages
{
    using abi::u8;
    using abi::u32;
    using abi::usize;
    using abi::state::Package;
    using abi::state::EntryPoint;
    using abi::state::MaximumInfo;
    using abi::state::MaximumTypes;
    using abi::state::MaximumPackages;

    inline auto Equal(void const* Left, void const* Right, usize Size) -> bool
    {
        auto A = static_cast<const u8*>(Left);
        auto B = static_cast<const u8*>(Right);
        for (usize I{}; I < Size; ++I)
            if (A[I] != B[I]) return false;
        return true;
    }

    inline auto ValidName(const char* Text, u32 Size, bool Identifier = false) -> bool
    {
        bool Initial = true, Dot = false;
        for (u32 I{}; I < Size; ++I)
        {
            auto Ch = Text[I];
            if (!Ch)
            {
                if (Initial || (Identifier && !Dot)) return false;
                for (++I; I < Size; ++I)
                    if (Text[I]) return false;
                return true;
            }
            if (Identifier && !Initial && Ch == '.')
            {
                Initial = Dot = true;
                continue;
            }
            if (!(Ch >= 'a' && Ch <= 'z') && !(Ch >= '0' && Ch <= '9' && !Initial) &&
                !(Identifier && Ch == '-' && !Initial) &&
                !(!Identifier && ((Ch >= 'A' && Ch <= 'Z') || Ch == '_'))) return false;
            Initial = false;
        }
        return false;
    }

    struct Paths
    {
        char Executable[96]{"/Applications/"};
        char Info[80]{"/Applications/"};
        char Types[80]{"/Applications/"};
        char Storage[64]{"/Library/"};

        explicit Paths(const Package& Record)
        {
            // Both validators bound Name to 23 ASCII characters.
            const auto* Name = Record.Name;
            Append(Executable, Name);
            Append(Executable, ".app/Contents/Executables/");
            Append(Executable, Name);
            Append(Executable, ".vela");
            Append(Info, Name);
            Append(Info, ".app/Contents/Info.json");
            Append(Types, Name);
            Append(Types, ".app/Contents/FileTypes");
            Append(Storage, Name);
            Append(Storage, "/PrivateFS");
        }

    private:
        template<usize N>
        static auto Append(char (&To)[N], const char* From) -> void
        {
            usize I{};
            while (I < N && To[I]) ++I;
            while (I + 1 < N && *From) To[I++] = *From++;
            if (I < N) To[I] = 0;
        }
    };

    struct Index
    {
        const Package* Records{};
        const u8* Data{};
        u32 Count{};

        // Validate offsets in one forward walk. Every record must have a
        // matching row at the same index in the independent Vela grant table.
        auto Decode(const u8* Source, usize Bytes, const u8* Grants, usize Size) -> bool
        {
            Records = nullptr;
            Data = nullptr;
            Count = 0;
            if (!Source || Bytes < 16 || !Grants || !Equal(Source, "NXAR", 4) ||
                reinterpret_cast<usize>(Source) % alignof(Package)) return false;
            auto Word = [&](u32 At) -> u32
            {
                return u32(Source[At]) | u32(Source[At + 1]) << 8 |
                       u32(Source[At + 2]) << 16 | u32(Source[At + 3]) << 24;
            };
            auto N = Word(8);
            if (Word(4) != 1 || Word(12) != sizeof(Package) || !N ||
                N > MaximumPackages || Size != 56 * N) return false;
            auto Begin = 16 + N * sizeof(Package);
            if (Begin > Bytes) return false;
            auto* List = reinterpret_cast<const Package*>(Source + 16);
            usize Cursor{};
            for (u32 I{}; I < N; ++I)
            {
                const auto& Item = List[I];
                if (!Equal(&Item, Grants + I * 56, 56) ||
                    !ValidName(Item.Name, sizeof(Item.Name)) ||
                    !ValidName(Item.Identity, sizeof(Item.Identity), true) ||
                    Item.Entry > EntryPoint::Service || !Item.Length ||
                    Item.Length > MaximumInfo || Item.Types > MaximumTypes ||
                    Item.Offset != Cursor) return false;
                Cursor += Item.Length + Item.Types;
                if (Cursor > Bytes - Begin) return false;
                for (u32 J{}; J < I; ++J)
                    if (Equal(Item.Name, List[J].Name, sizeof(Item.Name)) ||
                        Equal(Item.Identity, List[J].Identity, sizeof(Item.Identity))) return false;
            }
            if (Begin + Cursor != Bytes) return false;
            Records = List;
            Data = Source + Begin;
            Count = N;
            return true;
        }
    };
}
