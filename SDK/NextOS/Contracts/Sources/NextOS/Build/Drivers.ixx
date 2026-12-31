/*
    NextOS - NextBuild · controller and service identities
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
export import NextOS.ABI.NextBuild;

export namespace NextOS::Build::Drivers
{
    using next::abi::u32;
    using next::abi::build::DriverPairs;
    using next::abi::build::MaxDriverPairs;

    inline constexpr auto Letter(char Value) noexcept -> bool
    {
        return (Value >= 'A' && Value <= 'Z') || (Value >= 'a' && Value <= 'z');
    }

    inline constexpr auto Lower(char Value) noexcept -> char
    {
        return Value >= 'A' && Value <= 'Z' ? char(Value + 'a' - 'A') : Value;
    }

    inline auto ValidPart(const char* Text, u32 Size, bool Family) noexcept -> bool
    {
        if (!Text || !Size || Size >= 32 || !Letter(Text[0]) ||
            (!Family && (Text[0] < 'A' || Text[0] > 'Z'))) return false;
        for (u32 I = 1; I < Size; ++I)
        {
            char C = Text[I];
            if (Letter(C) || (C >= '0' && C <= '9')) continue;
            if (!Family || C != '-' || I + 1 == Size || Text[I - 1] == '-') return false;
        }
        return true;
    }

    inline auto Match(const char* Left, const char* Right, u32 Size) noexcept -> bool
    {
        for (u32 I = 0; I < Size; ++I)
            if (Left[I] != Right[I]) return false;
        return true;
    }

    struct Location
    {
        u32 Family{}, Length{}, Sources{};

        auto Parse(const char* Path, u32 Size) noexcept -> bool
        {
            if (!Path) return false;
            constexpr char Physical[] = "Devices/Physical/";
            constexpr char Virtual[] = "Devices/Virtual/";
            constexpr char Folder[] = "/Sources/";
            if (Size > sizeof(Physical) && Match(Path, Physical, sizeof(Physical) - 1))
                Family = sizeof(Physical) - 1;
            else if (Size > sizeof(Virtual) && Match(Path, Virtual, sizeof(Virtual) - 1))
                Family = sizeof(Virtual) - 1;
            else return false;
            u32 End = Family;
            while (End < Size && Path[End] != '/') ++End;
            Length = End - Family;
            if (!ValidPart(Path + Family, Length, true) || Size - End < sizeof(Folder) ||
                !Match(Path + End, Folder, sizeof(Folder) - 1)) return false;
            Sources = End + sizeof(Folder) - 2;
            return true;
        }
    };

    inline auto Length(const char* Part) noexcept -> u32
    {
        u32 Count{};
        while (Count < 32 && Part[Count]) ++Count;
        return Count;
    }

    inline auto Same(const char* Left, const char* Right) noexcept -> bool
    {
        u32 I{};
        while (Left[I] && Left[I] == Right[I]) ++I;
        return Left[I] == Right[I];
    }

    // Keep the literal family (including hyphens) in the package name.
    // A Ray provider must be an identifier and omits those hyphens.
    struct Identity
    {
        char Provider[49]{};
        char Contract[72]{};
        char Package[96]{};

        auto Make(const DriverPairs& Group, u32 Index) noexcept -> bool
        {
            if (Index >= Group.Count || Index >= MaxDriverPairs) return false;
            const auto* Family = Group.Family;
            const auto* Role = Group.Roles[Index];
            if (!ValidPart(Family, Length(Family), true) ||
                !ValidPart(Role, Length(Role), false)) return false;

            constexpr char Prefix[] = "dev.nextos.drivers.";
            constexpr char Domain[] = "nextos.nds.v1.";
            u32 At = 3, Used = sizeof(Prefix) - 1;
            __builtin_memcpy(Provider, "Nds", 3);
            __builtin_memcpy(Package, Prefix, Used);
            for (u32 Part = 0; Part < 2; ++Part)
            {
                if (Part) Package[Used++] = '.';
                const auto* Name = Part ? Role : Family;
                for (u32 I = 0; Name[I]; ++I)
                {
                    Package[Used++] = Lower(Name[I]);
                    if (Name[I] == '-') continue;
                    if (At >= sizeof(Provider) - 1) return false;
                    Provider[At++] = Name[I];
                }
            }
            Provider[At] = Package[Used] = 0;
            __builtin_memcpy(Contract, Domain, sizeof(Domain) - 1);
            __builtin_memcpy(Contract + sizeof(Domain) - 1, Provider, At + 1);
            return true;
        }

        auto File(char (&Output)[96], const char* Suffix, bool Full = true) const noexcept -> bool
        {
            constexpr char Root[] = "/Users/Shared/Developer/";
            u32 Used{};
            if (Full)
            {
                Used = sizeof(Root) - 1;
                __builtin_memcpy(Output, Root, Used);
            }
            for (u32 Part = 0; Part < 2; ++Part)
            {
                const char* Value = Part ? Suffix : Provider;
                for (u32 I = 0; Value[I]; ++I)
                {
                    if (Used + 1 >= sizeof(Output)) return false;
                    Output[Used++] = Value[I];
                }
            }
            Output[Used] = 0;
            return true;
        }
    };

    inline auto Valid(const DriverPairs& Group) noexcept -> bool
    {
        if (!Group.Count || Group.Count > MaxDriverPairs) return false;
        for (u32 I = 0; I < Group.Count; ++I)
        {
            Identity Target{};
            if (!Target.Make(Group, I) || (!I && !Same(Group.Roles[I], "Controller"))) return false;
            // The two compiler input names end in .cpp and Ray.cpp.
            // Reject aliases, including collisions on case-insensitive APFS.
            for (u32 J = 0; J < I; ++J)
            {
                auto* A = Group.Roles[I];
                auto* B = Group.Roles[J];
                while (*A && Lower(*A) == Lower(*B))
                {
                    ++A;
                    ++B;
                }
                if (*A && *B) continue;
                auto* Tail = *A ? A : B;
                if (!*Tail || (Lower(Tail[0]) == 'r' && Lower(Tail[1]) == 'a' &&
                    Lower(Tail[2]) == 'y' && !Tail[3])) return false;
            }
        }
        return true;
    }
}
