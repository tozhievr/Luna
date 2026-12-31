/*
    NextOS - Placement of the six NextOS partitions
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.Partitions;

export namespace next::update
{
    // Addresses above the media layer remain relative to the layout
    // shared by the installer and updater. Map the six partitions only.
    // The protective MBR and both GPT copies are outside this window.
    struct Window
    {
        u64 Start{};
        u64 Count{};
        u32 Slot{};
        u32 Neighbours{};

        static constexpr u32 Entries = 6;
        static constexpr u32 Capacity = Partitions::TableSize / 128;
        static constexpr u64 Minimum = UserData + 511 * SectorsPerMiB;

        auto Shared() const noexcept -> bool
        {
            return Count != 0;
        }

        auto Valid(u64 Sectors) const noexcept -> bool
        {
            if (!ValidSectors(Sectors)) return false;
            if (!Count) return !Start && !Slot && !Neighbours;
            return Slot <= Capacity - Entries && Neighbours <= Capacity - Entries &&
                   Start >= SectorsPerMiB && Start % SectorsPerMiB == 0 &&
                   Count >= Minimum && Count % SectorsPerMiB == 0 &&
                   Start < Sectors - Partitions::BackupSectors &&
                   Count <= Sectors - Partitions::BackupSectors - Start;
        }

        auto Same(const Window& Other) const noexcept -> bool
        {
            return Start == Other.Start && Count == Other.Count &&
                   Slot == Other.Slot && Neighbours == Other.Neighbours;
        }

        auto DataSize(u64 Sectors) const noexcept -> u64
        {
            if (!Valid(Sectors)) return 0;
            return Shared() ? Count - (UserData - SectorsPerMiB) : DataSectors(Sectors);
        }

        auto Place(u64& Lba, u32 Length) const noexcept -> bool
        {
            if (!Shared()) return true;
            if (!Length || Length > Count || Lba < SectorsPerMiB ||
                Lba - SectorsPerMiB > Count - Length) return false;
            Lba = Start + (Lba - SectorsPerMiB);
            return true;
        }

        auto Local(u64& Lba, u32 Length) const noexcept -> bool
        {
            if (!Shared()) return true;
            if (!Length || Length > Count || Lba < Start ||
                Lba - Start > Count - Length) return false;
            Lba = SectorsPerMiB + (Lba - Start);
            return true;
        }

        // Only sectors containing one of our six formerly empty entries
        // and the corresponding CRC headers need to change on a shared disk.
        auto Metadata(u64 Lba, u64 Sectors) const noexcept -> bool
        {
            if (!Valid(Sectors) || Lba >= Sectors) return false;
            if (!Lba) return !Shared();
            if (Lba == 1 || Lba == Sectors - 1) return true;
            auto Index = Lba >= Sectors - 33 ? Lba - (Sectors - 33) : Lba - 2;
            return Index >= Slot / 4 && Index <= (Slot + Entries - 1) / 4;
        }
    };
}
