/*
    NextOS - signed repository companion to the editable source map
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
import NextOS.Update.SourceTree;

export namespace next::update::repository
{
    using abi::u8;
    using abi::u16;
    using abi::u32;
    using abi::u64;
    using source::Name;

    constexpr char Table[] = "/Users/Shared/Developer/Repository.map";
    constexpr char Payload[] = "/Users/Shared/Developer/Repository.data";
    constexpr char Git[] = "/Users/Shared/Projects/NextOS/.git";
    constexpr u32 Header = 48;
    constexpr u32 MaxFile = 16u << 20;
    constexpr u32 MaxBytes = 256u << 20;
    constexpr u32 MaxPacks = 32;

    inline auto ValidPath(Name Path) noexcept -> bool
    {
        if (!Path.Size || Path.Size > 128 || Path.After("Luna/", true).Size ||
            Path.Same("Luna", true)) return false;
        u32 Start{}, Depth{};
        for (u32 I = 0; I <= Path.Size; ++I)
        {
            if (I == Path.Size || Path.Data[I] == '/')
            {
                Name Part{Path.Data + Start, I - Start};
                if (!Part.Size || Part.Size > 96 || Part.Data[Part.Size - 1] == '.' ||
                    Part.Same(".git", true) || ++Depth > 16) return false;
                Start = I + 1;
                continue;
            }
            char C = source::Lower(Path.Data[I]);
            if ((C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') ||
                C == '-' || C == '_') continue;
            if (C != '.' || (I > Start && Path.Data[I - 1] == '.')) return false;
        }
        return true;
    }

    // Git metadata is a closed set. A published tree cannot install a hook,
    // alternate object source, credential store or arbitrary control file.
    inline auto Control(Name Path, u32 I, u32 Count, Name Previous) noexcept -> bool
    {
        if (I == 0) return Path.Same("config");
        if (I == 1) return Path.Same("HEAD");
        if (I == 2) return Path.Same("index");
        if (I == 3) return Path.Same("info/exclude");
        if (I == Count - 1) return Path.Same("refs/heads/main");
        Name Tail = Path.After("objects/pack/pack-");
        if (Tail.Size < 44) return false;
        for (u32 J{}; J < 40; ++J)
        {
            auto C = Tail.Data[J];
            if ((C < '0' || C > '9') && (C < 'a' || C > 'f')) return false;
        }
        Name Type{Tail.Data + 40, Tail.Size - 40};
        if (!(I & 1)) return Type.Same(".idx");
        Name Index = Previous.After("objects/pack/pack-");
        if (Index.Size != 44 || !Type.Same(".pack")) return false;
        for (u32 J{}; J < 40; ++J)
            if (Index.Data[J] != Tail.Data[J]) return false;
        return true;
    }

    struct Entry
    {
        Name Path{};
        const u8* Hash{};
        u32 Bytes{};
    };

    struct Cursor
    {
        const u8* Data{};
        u32 Offset{}, Size{}, Pending{};
        u64 Position{};

        auto Next(Entry& Item, bool Metadata) noexcept -> bool
        {
            if (!Pending || Offset > Size || Size - Offset < 40) return false;
            u16 Width{}, Kind{};
            __builtin_memcpy(&Item.Bytes, Data + Offset, 4);
            __builtin_memcpy(&Width, Data + Offset + 4, 2);
            __builtin_memcpy(&Kind, Data + Offset + 6, 2);
            Item.Hash = Data + Offset + 8;
            Offset += 40;
            if (Kind != u16(Metadata) || Width > Size - Offset ||
                Item.Bytes > MaxFile || Position > MaxBytes - Item.Bytes) return false;
            Item.Path = {reinterpret_cast<const char*>(Data + Offset), Width};
            Offset += Width;
            Position += Item.Bytes;
            --Pending;
            return ValidPath(Item.Path);
        }
    };

    struct Directory
    {
        Cursor Files{}, History{};
        const u8* Revision{};

        auto Open(const u8* Data, u32 Length, u64 Size, source::Reader Modules) noexcept -> bool
        {
            if (!Data || Length < Header || Length > source::MapLimit || !Size || Size > MaxBytes)
                return false;
            constexpr char Magic[] = "NXREPO01";
            for (u32 I{}; I < 8; ++I)
                if (Data[I] != Magic[I]) return false;
            u32 Count{}, Extra{}, Expected{};
            u64 Total{};
            __builtin_memcpy(&Count, Data + 8, 4);
            __builtin_memcpy(&Extra, Data + 12, 4);
            __builtin_memcpy(&Total, Data + 16, 8);
            __builtin_memcpy(&Expected, Data + 44, 4);
            if (Expected != Length || Total != Size || Count > source::FileLimit ||
                Count <= Extra || Extra > source::FileLimit - Modules.Count ||
                Count - Extra < 7 || Count - Extra > 5 + 2 * MaxPacks ||
                !((Count - Extra) & 1)) return false;
            u8 Nonzero{};
            for (u32 I{}; I < 20; ++I) Nonzero |= Data[24 + I];
            if (!Nonzero) return false;
            Cursor Scan{Data, Header, Length, Extra, 0};
            auto Original = Scan;
            Entry Item{};
            source::Entry Module{};
            bool Loaded{};
            // Both maps have folded path order. Merge them once to reject
            // aliases without allocating a second index or admitting the
            // extra files into the compiler's input namespace.
            while (Scan.Pending)
            {
                Name Previous = Item.Path;
                if (!Scan.Next(Item, false) || Previous.Compare(Item.Path) >= 0) return false;
                while (!Loaded || Module.Repository.Compare(Item.Path) < 0)
                {
                    if (Modules.Current >= Modules.Count) break;
                    if (!Modules.Next(Module)) return false;
                    Loaded = true;
                }
                if (Loaded && !Module.Repository.Compare(Item.Path)) return false;
            }
            Scan.Pending = Count - Extra;
            auto Controls = Scan;
            Item = {};
            for (u32 I{}; I < Count - Extra; ++I)
            {
                Name Previous = Item.Path;
                if (!Scan.Next(Item, true) || !Item.Bytes || Previous.Compare(Item.Path) >= 0 ||
                    !Control(Item.Path, I, Count - Extra, Previous)) return false;
            }
            if (Scan.Position != Size || Scan.Offset != Length) return false;
            Files = Original;
            History = Controls;
            Revision = Data + 24;
            return true;
        }
    };
}
