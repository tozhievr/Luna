/*
    NextOS - System updates
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.Layout;

export namespace next::update
{
    auto Put(u8* Destination, u64 Value, u32 Width) noexcept -> void
    {
        for (u32 I = 0; I < Width; ++I)
            Destination[I] = static_cast<u8>(Value >> (I * 8));
    }

    auto Crc32(const u8* Data, u32 Size) noexcept -> u32
    {
        u32 Value = 0xffffffffu;
        for (u32 I = 0; I < Size; ++I)
        {
            Value ^= Data[I];
            for (u32 Bit = 0; Bit < 8; ++Bit)
                Value = (Value >> 1) ^ ((Value & 1) ? 0xedb88320u : 0u);
        }
        return ~Value;
    }

    auto DataSectors(u64 Capacity) noexcept -> u64
    {
        if (!ValidSectors(Capacity)) return 0;
        return ((Capacity - UserData - 34) / SectorsPerMiB) * SectorsPerMiB;
    }

    // The writer and the kernel mount path share a single canonical GPT.
    // Regenerate both tables from the handoff before granting write access.
    struct Partitions
    {
        static constexpr u32 TableSize = 128 * 128;
        static constexpr u32 BackupSectors = TableSize / Sector + 1;
        u8 First[(BackupSectors + 1) * Sector]{};
        u8 Last[BackupSectors * Sector]{};

        auto Entry(const Binding& Drive, u32 Number, u64 Low, u64 High,
                   u64 Start, u64 Count, const char* Name) noexcept -> void
        {
            u8* Data = First + 2 * Sector + 128 * (Number - 1);
            Put(Data, Low, 8);
            Put(Data + 8, High, 8);
            PartitionId(Drive.Disk, Number, Data + 16);
            Put(Data + 32, Start, 8);
            Put(Data + 40, Start + Count - 1, 8);
            for (u32 Index = 0; Name[Index]; ++Index)
                Data[56 + 2 * Index] = Name[Index];
        }

        auto Header(const Binding& Drive, u8* Data, u64 Current, u64 Other,
                    u64 Table, u32 Digest) noexcept -> void
        {
            __builtin_memcpy(Data, "EFI PART", 8);
            Put(Data + 8, 0x10000, 4);
            Put(Data + 12, 92, 4);
            Put(Data + 24, Current, 8);
            Put(Data + 32, Other, 8);
            Put(Data + 40, BackupSectors + 1, 8);
            Put(Data + 48, Drive.Sectors - BackupSectors - 1, 8);
            __builtin_memcpy(Data + 56, Drive.Disk, 16);
            Put(Data + 72, Table, 8);
            Put(Data + 80, 128, 4);
            Put(Data + 84, 128, 4);
            Put(Data + 88, Digest, 4);
            Put(Data + 16, Crc32(Data, 92), 4);
        }

        auto Begin(const Binding& Drive) noexcept -> void
        {
            __builtin_memset(First, 0, sizeof(First));
            __builtin_memset(Last, 0, sizeof(Last));
            First[448] = 2;
            Put(First + 450, 0xffffffeeu, 4);
            Put(First + 454, 1, 4);
            Put(First + 458, Drive.Sectors - 1, 4);
            Put(First + 510, 0xaa55, 2);
        }

        auto Seal(const Binding& Drive) noexcept -> void
        {
            u8* Table = First + 2 * Sector;
            u32 Digest = Crc32(Table, TableSize);
            __builtin_memcpy(Last, Table, TableSize);
            Header(Drive, First + Sector, 1, Drive.Sectors - 1, 2, Digest);
            Header(Drive, Last + TableSize, Drive.Sectors - 1, 1,
                   Drive.Sectors - BackupSectors, Digest);
        }

        auto Build(const Binding& Drive) noexcept -> bool
        {
            if (!ValidSectors(Drive.Sectors)) return false;
            Begin(Drive);
            constexpr u64 ApfsLow = 0x11aa00007c3457efull;
            constexpr u64 ApfsHigh = 0xacec4365300011aaull;
            Entry(Drive, 1, 0x11d2f81fc12a7328ull, 0x3bc93ec9a0004bbaull,
                  SectorsPerMiB, EspMiB * SectorsPerMiB, "NextOS EFI");
            Entry(Drive, 2, ApfsLow, ApfsHigh, SystemLba(0), SlotMiB * SectorsPerMiB, "NextOS A");
            Entry(Drive, 3, ApfsLow, ApfsHigh, SystemLba(1), SlotMiB * SectorsPerMiB, "NextOS B");
            Entry(Drive, 4, 0x4795eb0af29a1553ull, 0x24b00069051d12baull,
                  Control, SectorsPerMiB, "NextOS Journal");
            Entry(Drive, 5, 0x43eebe35d95fdf33ull, 0x91cc596963a534beull,
                  Workspace, WorkspaceMiB * SectorsPerMiB, "NextOS Build");
            Entry(Drive, 6, ApfsLow, ApfsHigh, UserData, DataSectors(Drive.Sectors), "NextOS Data");
            Seal(Drive);
            return true;
        }
    };
}
