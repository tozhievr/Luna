/*
    NextOS - Boot volume
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.Partitions;

export namespace next::update
{
    constexpr u32 EspSize = 64 * MiB;
    constexpr u32 EspOffset = MiB;
    constexpr u32 SystemOffset = EspOffset + EspSize;

    // The installed ESP also contains the immutable disk binding.
    // No APFS payloads or user data belong on the firmware volume.
    template<class Provider>
    struct Firmware
    {
        static constexpr u32 Sectors = EspSize / Sector;
        static constexpr u32 Reserved = FatReserved;
        static constexpr u32 EndOfChain = 0x0fffffffu;
        static constexpr u32 DosDate = ((2026 - 1980) << 9) | 33;
        u8* Data;
        u8* Fat;
        u32 TableSize;
        u32 ClusterCount;
        u32 FirstData;
        u32 Next;
        u32 Used;
        u32 Limit;
        u32 FreeGaps{};

        auto Cluster(u32 Number) noexcept -> u8*
        {
            return Data + (FirstData + Number - 2) * Sector;
        }

        auto Chain(u32 Size) noexcept -> void
        {
            // The caller checked the capacity before filling these sectors.
            u32 Stop = Next + (Size + Sector - 1) / Sector;
            while (Next < Stop)
            {
                Put(Fat + 4 * Next, Next + 1 == Stop ? EndOfChain : Next + 1, 4);
                ++Next;
            }
        }

        auto Entry(u8* Slot, const char* Name, u32 Start, u32 Size) noexcept -> void
        {
            __builtin_memcpy(Slot, Name, 11);
            Slot[11] = Size ? 32 : 16;
            Put(Slot + 16, DosDate, 2);
            Put(Slot + 18, DosDate, 2);
            Put(Slot + 20, Start >> 16, 2);
            Put(Slot + 24, DosDate, 2);
            Put(Slot + 26, Start, 2);
            Put(Slot + 28, Size, 4);
        }

        auto Directory(u8* Slot, const char* Name, u32 Parent) noexcept -> void
        {
            Entry(Slot, Name, Next, 0);
            auto Content = Cluster(Next);
            Entry(Content, ".          ", Next, 0);
            Entry(Content + 32, "..         ", Parent == 2 ? 0 : Parent, 0);
            Chain(Sector);
        }

        auto File(Provider& Host, u8* Slot, const char* Name, const char* Source) noexcept -> bool
        {
            if (Next >= Limit) return false;
            u32 Capacity = (Limit - Next) * Sector;
            u32 Size = 0;
            if (!Host.Read(Source, Cluster(Next), Capacity, Size) || !Size || Size > Capacity) return false;
            Entry(Slot, Name, Next, Size);
            Chain(Size);
            return true;
        }

        auto Describe(u32 First) noexcept -> void
        {
            Put(Data, 0x9058eb, 3);
            __builtin_memcpy(Data + 3, "NEXTOS  ", 8);
            Put(Data + 11, Sector, 2);
            Data[13] = 1;
            Put(Data + 14, Reserved, 2);
            Data[16] = 2;
            Data[21] = 0xf8;
            Put(Data + 24, 63, 2);
            Put(Data + 26, 255, 2);
            Put(Data + 28, First, 4);
            Put(Data + 32, Sectors, 4);
            Put(Data + 36, TableSize, 4);
            Put(Data + 44, 2, 4);
            Put(Data + 48, 1, 2);
            Put(Data + 50, 6, 2);
            Data[64] = 0x80;
            Data[66] = 0x29;
            Put(Data + 67, 0x4e455854, 4);
            __builtin_memcpy(Data + 71, "NEXTOS ESP FAT32   ", 19);
            Put(Data + 510, 0xaa55, 2);

            auto Info = Data + Sector;
            Put(Info, 0x41615252, 4);
            Put(Info + 484, 0x61417272, 4);
            Put(Info + 488, ClusterCount + 2 - Next + FreeGaps, 4);
            Put(Info + 492, Next, 4);
            Put(Info + 508, 0xaa550000u, 4);
            __builtin_memcpy(Data + 6 * Sector, Data, 2 * Sector);
        }

        auto LocalFile(u32 Slot, u32 ClusterId, const char* Name) noexcept -> void
        {
            FreeGaps += ClusterId - Next;
            Next = ClusterId;
            Entry(Cluster(5) + 128 + 32 * Slot, Name, Next, Sector);
            __builtin_memset(Cluster(Next), 0, Sector);
            Chain(Sector);
        }

        auto InstalledFiles(Provider& Host) noexcept -> bool
        {
            if (Limit <= LoaderCluster || FirstData != FatData) return false;
            Directory(Cluster(3) + 96, "NEXTOS     ", 3);
            if (!File(Host, Cluster(5) + 96, "INSTALL BIN", "Install.bin") || Next != 7)
                return false;
            LocalFile(0, TrustClusterA, "LOCALA  BIN");
            LocalFile(1, TrustClusterB, "LOCALB  BIN");
            // Leave free space on both sides of each 512-byte key so the
            // installer never places loader data in either physical page.
            FreeGaps += LoaderCluster - Next;
            Next = LoaderCluster;
            return File(Host, Cluster(4) + 64, "BOOTX64 EFI", "BOOTX64.EFI") &&
                   File(Host, Cluster(5) + 64, "BOOT    CFG", "Boot.cfg");
        }

        auto Create(Provider& Host, u32 Bytes, bool Installed,
                    u32 First = EspOffset / Sector) noexcept -> bool
        {
            // At one sector per cluster, both FATs and the two reserved
            // entries must fit in the same volume as the data they describe.
            constexpr u32 Entries = Sector / 4;
            FreeGaps = 0;
            TableSize = FatSectors;
            FirstData = Reserved + 2 * TableSize;
            ClusterCount = Sectors - FirstData;
            if (ClusterCount < 65525 || ClusterCount + 2 > TableSize * Entries) return false;
            if (Bytes > EspSize || Bytes / Sector < FirstData + 6) return false;
            Limit = Bytes / Sector - FirstData + 2;
            Data = Host.Allocate(Bytes);
            if (!Data) return false;
            Fat = Data + Reserved * Sector;
            Put(Fat, 0x0ffffff8u, 4);
            Put(Fat + 4, EndOfChain, 4);
            Next = 2;
            Chain(Sector);
            Directory(Cluster(2), "EFI        ", 2);
            Directory(Cluster(3) + 64, "BOOT       ", 3);
            if (Installed)
            {
                if (!InstalledFiles(Host)) return false;
            }
            else
            {
                if (!File(Host, Cluster(4) + 64, "BOOTX64 EFI", "BOOTX64.EFI")) return false;
                u32 Config = Next;
                if (Config >= Limit) return false;
                Directory(Cluster(3) + 96, "NEXTOS     ", 3);
                if (!File(Host, Cluster(Config) + 64, "BOOT    CFG", "Boot.cfg")) return false;
            }
            __builtin_memcpy(Fat + TableSize * Sector, Fat, TableSize * Sector);
            Describe(First);
            Used = (FirstData + Next - 2) * Sector;
            return true;
        }
    };
}
