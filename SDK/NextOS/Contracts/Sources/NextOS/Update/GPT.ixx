/*
    NextOS - Validation of a neighbouring GPT
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.Window;
export import NextOS.Update.Policy;

export namespace next::update::gpt
{
    constexpr u32 EntrySize = 128;
    constexpr u32 HeaderSize = 92;
    constexpr u32 ArraySize = Partitions::TableSize;
    constexpr u32 LastSectors = Partitions::BackupSectors;

    auto Number(const u8* Data, u32 Length = 8) noexcept -> u64
    {
        u64 Value{};
        for (u32 Index = 0; Index < Length; ++Index)
            Value |= u64(Data[Index]) << (Index * 8);
        return Value;
    }

    auto Protective(const u8* First, u64 Sectors) noexcept -> bool
    {
        // Preserve all boot code and disk signatures. Hybrid partition
        // maps have two sources of ownership and cannot be extended here.
        if (!ValidSectors(Sectors) || Number(First + 510, 2) != 0xaa55)
            return false;
        auto* Record = First + 446;
        return Record[0] == 0 && Record[4] == 0xee &&
               Number(Record + 8, 4) == 1 && Number(Record + 12, 4) == Sectors - 1 &&
               !Nonzero(Record + 16, 48);
    }

    auto ValidHeader(const u8* Header, const u8* Entries,
                     u64 Sectors, bool Last) noexcept -> bool
    {
        if (!ValidSectors(Sectors) ||
            Number(Header) != 0x5452415020494645ull ||
            Number(Header + 8, 4) != 0x10000 ||
            Number(Header + 12, 4) != HeaderSize ||
            Number(Header + 20, 4) ||
            Number(Header + 24) != (Last ? Sectors - 1 : 1) ||
            Number(Header + 32) != (Last ? 1 : Sectors - 1) ||
            Number(Header + 40) < 34 || Number(Header + 48) >= Sectors - LastSectors ||
            Number(Header + 40) > Number(Header + 48) ||
            !Nonzero(Header + 56, 16) ||
            Number(Header + 72) != (Last ? Sectors - LastSectors : 2) ||
            Number(Header + 80, 4) != Window::Capacity ||
            Number(Header + 84, 4) != EntrySize ||
            Number(Header + 88, 4) != Crc32(Entries, ArraySize) ||
            Nonzero(Header + HeaderSize, Sector - HeaderSize)) return false;

        u8 Copy[HeaderSize]{};
        __builtin_memcpy(Copy, Header, HeaderSize);
        Put(Copy + 16, 0, 4);
        return Number(Header + 16, 4) == Crc32(Copy, HeaderSize);
    }

    auto Checksum(u8* Header, u32 Digest) noexcept -> void
    {
        Put(Header + 88, Digest, 4);
        Put(Header + 16, 0, 4);
        Put(Header + 16, Crc32(Header, HeaderSize), 4);
    }

    auto Mirror(Partitions& Table, u64 Sectors) noexcept -> void
    {
        auto* Header = Table.First + Sector;
        auto* Entries = Header + Sector;
        auto* Backup = Table.Last + ArraySize;
        auto Sum = Crc32(Entries, ArraySize);
        Checksum(Header, Sum);
        __builtin_memcpy(Table.Last, Entries, ArraySize);
        __builtin_memcpy(Backup, Header, Sector);
        Put(Backup + 24, Sectors - 1, 8);
        Put(Backup + 32, 1, 8);
        Put(Backup + 72, Sectors - LastSectors, 8);
        Checksum(Backup, Sum);
    }

    // Every occupied entry participates, including hidden, encrypted
    // and unrecognised types. Never infer free space from a filesystem.
    struct Intervals
    {
        struct Range
        {
            u64 Begin;
            u64 End;
            const u8* Identifier;
        };

        Range Sorted[Window::Capacity]{};
        u32 Used{};
        u32 Empty{};
        u32 FirstSlot{};
        u32 Owned{};

        auto Collect(const u8* Header, const u8* Entries) noexcept -> bool
        {
            Used = Empty = 0;
            FirstSlot = Owned = Window::Capacity;
            u8 Expected[16]{};
            for (u32 Index = 0; Index < Window::Capacity; ++Index)
            {
                auto* Item = Entries + EntrySize * Index;
                if (!Nonzero(Item, 16))
                {
                    if (Nonzero(Item + 16, EntrySize - 16)) return false;
                    if (++Empty == Window::Entries && FirstSlot == Window::Capacity)
                        FirstSlot = Index + 1 - Window::Entries;
                    continue;
                }
                Empty = 0;
                auto* Id = Item + 16;
                auto Begin = Number(Item + 32);
                auto Last = Number(Item + 40);
                if (!Nonzero(Id, 16) || Begin > Last ||
                    Begin < Number(Header + 40) || Last > Number(Header + 48))
                    return false;
                for (u32 Part = 1; Part <= Window::Entries; ++Part)
                {
                    PartitionId(Header + 56, Part, Expected);
                    if (!Equal(Id, Expected, 16)) continue;
                    if (Part == 1) Owned = Index;
                    if (Owned == Window::Capacity || Owned + Part - 1 != Index)
                        return false;
                }
                u32 At{};
                for (u32 Other = 0; Other < Used; ++Other)
                {
                    auto& Prior = Sorted[Other];
                    if (Equal(Id, Prior.Identifier, 16) ||
                        (Begin < Prior.End && Prior.Begin <= Last)) return false;
                    if (Prior.Begin < Begin) ++At;
                }
                for (u32 Other = Used; Other > At; --Other)
                    Sorted[Other] = Sorted[Other - 1];
                Sorted[At] = {Begin, Last + 1, Id};
                ++Used;
            }
            return true;
        }

        auto Choose(const u8* Header, u64 Sectors, Window& Choice) const noexcept -> bool
        {
            if (FirstSlot == Window::Capacity || Owned != Window::Capacity) return false;
            auto From = Number(Header + 40);
            auto Through = Number(Header + 48) + 1;
            Choice = {};
            for (u32 Index = 0; Index <= Used; ++Index)
            {
                auto Limit = Index < Used ? Sorted[Index].Begin : Through;
                auto Begin = (From + SectorsPerMiB - 1) / SectorsPerMiB * SectorsPerMiB;
                auto End = Limit / SectorsPerMiB * SectorsPerMiB;
                if (Begin < End && End - Begin > Choice.Count)
                    Choice = {Begin, End - Begin, FirstSlot, Used};
                if (Index < Used) From = Sorted[Index].End;
            }
            return Choice.Shared() && Choice.Valid(Sectors);
        }
    };
}
