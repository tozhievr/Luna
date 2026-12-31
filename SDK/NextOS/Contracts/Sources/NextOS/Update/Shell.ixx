/*
    NextOS - immutable application bindings for the editable shell
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
import NextOS.Update.SourceTree;

export namespace next::update::shell
{
    using abi::u8;
    using abi::u32;
    constexpr char Path[] = "/Users/Shared/Developer/Shell.bind";
    constexpr char Module[] = "/Users/Shared/Developer/NextOS/System/Shell.ixx";
    constexpr u32 Hooks = 9;
    constexpr u32 TableSize = 8 + Hooks * 8;

    auto Token(u32 Index) noexcept -> const char*
    {
        switch (Index)
        {
            case 0: return "@APP_IMPORTS@";
            case 1: return "@APP_PANELS@";
            case 2: return "@APP_BASES@";
            case 3: return "@APP_bind@";
            case 4: return "@APP_setup@";
            case 5: return "@APP_object@";
            case 6: return "@APP_route@";
            case 7: return "@APP_sync@";
            case 8: return "@APP_tick@";
        }
        return "";
    }

    struct Output
    {
        u8* Data{};
        u32 Capacity{};
        u32 Used{};

        auto Add(const void* Text, u32 Length) noexcept -> bool
        {
            if (Length > Capacity - Used) return false;
            if (Data && Length) __builtin_memcpy(Data + Used, Text, Length);
            Used += Length;
            return true;
        }
    };

    struct Bindings
    {
        const u8* File{};
        u32 Size{};
        u32 Offset[Hooks]{};
        u32 Length[Hooks]{};

        auto Open(const u8* Table, u32 Count, const u8* Bytes, u32 Amount) noexcept -> bool
        {
            *this = {};
            if (!Table || Count != TableSize || !Bytes || !Amount || Amount > source::ByteLimit)
                return false;
            constexpr char Magic[] = "NXBIND01";
            for (u32 I = 0; I < 8; ++I)
                if (Table[I] != u8(Magic[I])) return false;
            u32 Start = 0;
            for (u32 I = 0; I < Hooks; ++I)
            {
                __builtin_memcpy(&Offset[I], Table + 8 + I * 8, 4);
                __builtin_memcpy(&Length[I], Table + 12 + I * 8, 4);
                if (Offset[I] < Start || Offset[I] > Amount || Length[I] > Amount - Offset[I])
                    return false;
                Start = Offset[I] + Length[I];
            }
            File = Bytes;
            Size = Amount;
            return true;
        }

        // The signed module is the sole source of app imports, panel
        // types and hook calls. The owner edits the surrounding template.
        auto Restore(Output& Target) const noexcept -> bool
        {
            if (!File) return false;
            u32 Start = 0;
            for (u32 I = 0; I < Hooks; ++I)
            {
                auto* Marker = Token(I);
                u32 N = 0;
                while (Marker[N]) ++N;
                if (!Target.Add(File + Start, Offset[I] - Start) || !Target.Add(Marker, N))
                    return false;
                Start = Offset[I] + Length[I];
            }
            return Target.Add(File + Start, Size - Start);
        }

        static auto Letter(u8 C) noexcept -> bool
        {
            return C == '_' || (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z');
        }

        // A standalone '@' (for example in an email) is ordinary text.
        // Only a complete @identifier@ is a binding. Each expected marker
        // must occur exactly once, in the original declared order.
        auto Expand(const u8* Bytes, u32 Amount, Output& Target) const noexcept -> bool
        {
            if (!File || !Bytes || Amount > source::ByteLimit) return false;
            u32 Index = 0;
            u32 Start = 0;
            for (u32 I = 0; I + 1 < Amount; ++I)
            {
                if (Bytes[I] != '@' || !Letter(Bytes[I + 1])) continue;
                u32 End = I + 2;
                while (End < Amount && (Letter(Bytes[End]) ||
                       (Bytes[End] >= '0' && Bytes[End] <= '9'))) ++End;
                if (End == Amount || Bytes[End] != '@') continue;
                source::Name Found{reinterpret_cast<const char*>(Bytes + I), End - I + 1};
                if (Index == Hooks || !Found.Same(Token(Index)) ||
                    !Target.Add(Bytes + Start, I - Start) ||
                    !Target.Add(File + Offset[Index], Length[Index])) return false;
                ++Index;
                I = End;
                Start = End + 1;
            }
            return Index == Hooks && Target.Add(Bytes + Start, Amount - Start);
        }
    };
}
