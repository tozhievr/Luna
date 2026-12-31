/*
    NextOS - editable source map
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::update::source
{
    using abi::u8;
    using abi::u16;
    using abi::u32;

    constexpr char MapFile[] = "/Users/Shared/Developer/Source.map";
    constexpr char Workspace[] = "/Users/Shared/Developer/";
    constexpr char Project[] = "/Users/Shared/Projects/NextOS";
    constexpr char Checkout[] = "/Users/Shared/Projects/NextOS/";
    constexpr char ShellSource[] = "System/Compositor/Sources/NextOS/System/Shell.ixx.in";
    constexpr char ShellModule[] = "NextOS/System/Shell.ixx";
    constexpr u32 FileLimit = 8192;
    constexpr u32 ByteLimit = 4u << 20;
    constexpr u32 MapLimit = 2u << 20;
    constexpr u32 AliasLimit = 64;
    constexpr u32 AliasCount = 16384;
    constexpr u32 Slots = AliasCount * 2;

    constexpr char Lower(char C) noexcept
    {
        return C >= 'A' && C <= 'Z' ? char(C + 'a' - 'A') : C;
    }

    struct Name
    {
        const char* Data{};
        u32 Size{};

        auto Same(const char* Value, bool Fold = false) const noexcept -> bool
        {
            for (u32 I = 0; I < Size; ++I)
                if (!Value[I] || (Fold ? Lower(Data[I]) != Lower(Value[I]) : Data[I] != Value[I]))
                    return false;
            return Value[Size] == 0;
        }

        auto After(const char* Prefix, bool Fold = false) const noexcept -> Name
        {
            u32 I = 0;
            while (Prefix[I])
            {
                if (I == Size || (Fold ? Lower(Prefix[I]) != Lower(Data[I]) :
                                  Prefix[I] != Data[I])) return {};
                ++I;
            }
            return {Data + I, Size - I};
        }

        auto Compiler() const noexcept -> bool { return After("Luna/").Size != 0; }

        // An external compiler tree has its own module roots. Never let a
        // system source redirect an import into the bootstrap compiler.
        auto BindsCompiler(Name Alias) const noexcept -> bool
        {
            if (Same("Luna/Sources/Driver/NextOS.cpp")) return Alias.Same("Compiler/Luna.cpp");
            auto Module = Alias.After("Compiler/");
            if (Module.Size <= 4 || !Name{Module.Data + Module.Size - 4, 4}.Same(".ixx"))
                return false;
            if (Module.After("NextOS/", true).Size || Module.After("Vela/", true).Size)
                return false;
            bool Library = Module.After("std/").Size || Module.After("pal/").Size;
            if (!Library && (Module.After("std/", true).Size || Module.After("pal/", true).Size))
                return false;
            auto Source = After(Library ? "Luna/SDK/Luna/" : "Luna/Sources/");
            if (Source.Size != Module.Size) return false;
            for (u32 I = 0; I < Source.Size; ++I)
                if (Source.Data[I] != Module.Data[I]) return false;
            return true;
        }

        auto Compare(Name Other) const noexcept -> int
        {
            for (u32 I = 0; I < Size && I < Other.Size; ++I)
            {
                int Delta = int(Lower(Data[I])) - int(Lower(Other.Data[I]));
                if (Delta) return Delta;
            }
            return int(Size) - int(Other.Size);
        }

        auto Slot() const noexcept -> u32
        {
            u32 Key = 2166136261u;
            for (u32 I = 0; I < Size; ++I)
                Key = (Key ^ u8(Lower(Data[I]))) * 16777619u;
            return Key & (Slots - 1);
        }

        auto Root() const noexcept -> bool
        {
            return Same("ABI") || Same("Applications") || Same("Boot") || Same("Contracts") ||
                   Same("Devices") || Same("Frameworks") || Same("Kernel") || Same("SDK") ||
                   Same("StandardLibrary") || Same("System") || Same("Tessera") ||
                   Same("tests") || Same("tools") || Same("Luna");
        }

        // No normalisation is performed. A relative name gets exactly
        // one spelling on disk, under a fixed kernel-selected prefix.
        auto Valid(bool Alias) const noexcept -> bool
        {
            if (!Data || Size < 5 || Size > (Alias ? 191u : 155u)) return false;
            if (!Alias && Same(ShellSource)) return true;
            Name End{Data + Size - 4, 4};
            if (!End.Same(".cpp") && !End.Same(".ixx")) return false;
            u32 Start = 0;
            for (u32 I = 0; I <= Size; ++I)
            {
                if (I == Size || Data[I] == '/')
                {
                    if (I == Start || I - Start > 64 || Data[I - 1] == '.') return false;
                    if (!Start)
                    {
                        Name First{Data, I};
                        if (Alias)
                        {
                            if ((First.Same("Compiler", true) && !After("Compiler/").Size) ||
                                First.Same("std", true) || First.Same("pal", true)) return false;
                        }
                        else if (I == Size || !First.Root()) return false;
                    }
                    Start = I + 1;
                    continue;
                }
                auto C = Data[I];
                if ((C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') ||
                    (C >= '0' && C <= '9') || C == '_') continue;
                if (I == Start || (C != '-' && C != '.') || (C == '.' && Data[I - 1] == '.'))
                    return false;
            }
            return true;
        }

        auto Path(char* Out, u32 Capacity, bool Alias) const noexcept -> bool
        {
            if (!Out || !Valid(Alias)) return false;
            auto Length = Alias ? sizeof(Workspace) - 1 : sizeof(Checkout) - 1;
            if (Length + Size >= Capacity) return false;
            __builtin_memcpy(Out, Alias ? Workspace : Checkout, Length);
            __builtin_memcpy(Out + Length, Data, Size);
            Out[Length + Size] = 0;
            return true;
        }
    };

    struct Entry
    {
        u32 Bytes{};
        Name Repository{};
        Name First{};
        const u8* Digest{};
        u32 Aliases{};
    };

    struct Alias
    {
        u32 Offset{};
        u32 File{};
    };

    // NXTREE01 is packed little endian. Read unaligned words by value.
    // The caller owns the immutable map and its small open-addressed index.
    struct Reader
    {
        const u8* Data{};
        Alias* Table{};
        u32 Size{};
        u32 Count{};
        u32 Cursor{};
        u32 Current{};

        auto Short(u32 At) const noexcept -> u16
        {
            u16 Value{};
            __builtin_memcpy(&Value, Data + At, sizeof(Value));
            return Value;
        }

        auto Word(u32 At) const noexcept -> u32
        {
            u32 Value{};
            __builtin_memcpy(&Value, Data + At, sizeof(Value));
            return Value;
        }

        auto Key(u32 Offset) const noexcept -> Name
        {
            return {reinterpret_cast<const char*>(Data + Offset + 2), Short(Offset)};
        }

        auto Find(Name Target) const noexcept -> Alias*
        {
            u32 Slot = Target.Slot();
            for (u32 I = 0; I < Slots; ++I)
            {
                auto& Location = Table[Slot];
                if (!Location.Offset || !Key(Location.Offset).Compare(Target)) return &Location;
                Slot = (Slot + 1) & (Slots - 1);
            }
            return nullptr;
        }

        // An alias cannot escape into a tool recipe, the private compiler
        // tree or a different input with a case-only spelling change.
        auto Lookup(const char* Path) const noexcept -> u32
        {
            if (!Path || !Count || !Table) return FileLimit;
            for (u32 I = 0; I < sizeof(Workspace) - 1; ++I)
                if (Path[I] != Workspace[I]) return FileLimit;
            auto* Relative = Path + sizeof(Workspace) - 1;
            u32 Length = 0;
            while (Length < 192 && Relative[Length]) ++Length;
            Name Target{Relative, Length};
            if (!Target.Valid(true)) return FileLimit;
            auto* Found = Find(Target);
            return Found && Found->Offset ? Found->File : FileLimit;
        }

        auto Next(Entry& Record, bool Index = false) noexcept -> bool
        {
            if (Current >= Count || Size - Cursor < 40) return false;
            Record.Bytes = Word(Cursor);
            u32 Length = Short(Cursor + 4);
            Record.Aliases = Short(Cursor + 6);
            Record.Digest = Data + Cursor + 8;
            Cursor += 40;
            if (Record.Bytes > ByteLimit || !Record.Aliases || Record.Aliases > AliasLimit ||
                Length > Size - Cursor) return false;
            Record.Repository = {reinterpret_cast<const char*>(Data + Cursor), Length};
            if (!Record.Repository.Valid(false)) return false;
            Cursor += Length;
            Name Previous{};
            for (u32 I = 0; I < Record.Aliases; ++I)
            {
                if (Size - Cursor < 2 || Short(Cursor) > Size - Cursor - 2) return false;
                auto Value = Key(Cursor);
                if (!Value.Valid(true) || Previous.Compare(Value) >= 0) return false;
                if (Record.Repository.Compiler())
                {
                    if (Record.Aliases != 1 || !Record.Repository.BindsCompiler(Value)) return false;
                }
                else if (Value.After("Compiler/").Size) return false;
                else if (Record.Repository.Same(ShellSource))
                {
                    if (Record.Aliases != 1 || !Value.Same(ShellModule)) return false;
                }
                else if (Value.Same(ShellModule, true)) return false;
                if (!I) Record.First = Value;
                if (Index)
                {
                    auto* Slot = Find(Value);
                    if (!Slot || Slot->Offset) return false;
                    *Slot = {Cursor, Current};
                }
                Previous = Value;
                Cursor += 2 + Value.Size;
            }
            ++Current;
            return true;
        }

        // Validate the complete table before the first filesystem change.
        auto Open(const u8* Bytes, u32 Length, Alias* Storage) noexcept -> bool
        {
            *this = {};
            if (!Bytes || !Storage || Length < 16 || Length > MapLimit) return false;
            constexpr char Magic[] = "NXTREE01";
            for (u32 I = 0; I < 8; ++I)
                if (Bytes[I] != u8(Magic[I])) return false;
            Reader Check{};
            Check.Data = Bytes;
            Check.Size = Length;
            Check.Count = Check.Word(8);
            if (!Check.Count || Check.Count > FileLimit || Check.Word(12) != Length) return false;
            Check.Table = Storage;
            __builtin_memset(Storage, 0, sizeof(Alias) * Slots);
            Check.Cursor = 16;
            Name Previous{};
            u32 Mounted{};
            for (u32 I = 0; I < Check.Count; ++I)
            {
                Entry Record{};
                if (!Check.Next(Record, true) || Previous.Compare(Record.Repository) >= 0)
                    return false;
                Mounted += Record.Aliases;
                if (Mounted > AliasCount) return false;
                Previous = Record.Repository;
            }
            if (Check.Cursor != Length) return false;
            Check.Current = 0;
            Check.Cursor = 16;
            *this = Check;
            return true;
        }
    };
}
