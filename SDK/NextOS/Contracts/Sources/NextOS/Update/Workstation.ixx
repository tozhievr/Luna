/*
    NextOS - Workstation media layout
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.Partitions;

export namespace next::update::media
{
    // The installer always has an aligned gap at each end. Replace its
    // trailing gap with the source partition and a fresh backup GPT.
    constexpr u64 SystemStart = FirstSystem * Sector;
    constexpr u64 Margin = 32 * MiB;

    struct Receipt
    {
        Release Header{};
        u8 Signature[64]{};
    };
    static_assert(sizeof(Receipt) == 320);

    struct Layout
    {
        u64 SourceStart{};
        u64 SourceSize{};
        u64 Total{};

        auto Plan(const Release& Item) noexcept -> bool
        {
            if (Item.ImageBytes < 16 * MiB || Item.ImageBytes > SlotMiB * MiB ||
                Item.ImageBytes % MiB || Item.SourceBytes < 16 * MiB ||
                Item.SourceBytes > WorkspaceMiB * MiB || Item.SourceBytes % MiB)
                return false;
            SourceStart = SystemStart + Item.ImageBytes;
            SourceSize = Item.SourceBytes + Margin;
            if (SourceSize < 64 * MiB) SourceSize = 64 * MiB;
            Total = SourceStart + SourceSize + MiB;
            return true;
        }

        auto InstallerBytes() const noexcept -> u64
        {
            return SourceStart + MiB;
        }

        // Removable media use reproducible GUIDs. Never inherit the
        // installed computer's private partition or journal identifiers.
        auto Map(Partitions& Output) const noexcept -> void
        {
            Binding Disk{};
            Disk.Sectors = Total / Sector;
            Put(Disk.Disk, 0x3333222211111111ull, 8);
            Put(Disk.Disk + 8, 0x5555555555554444ull, 8);
            Output.Begin(Disk);
            Output.Entry(Disk, 1, 0x11d2f81fc12a7328ull, 0x3bc93ec9a0004bbaull,
                         SectorsPerMiB, EspMiB * SectorsPerMiB, "NextOS ESP");
            Output.Entry(Disk, 2, 0x11aa00007c3457efull, 0xacec4365300011aaull,
                         FirstSystem, (SourceStart - SystemStart) / Sector, "NextOS APFS");
            Output.Entry(Disk, 3, 0x4433b9e5ebd0a0a2ull, 0xc79926b7b668c087ull,
                         SourceStart / Sector, SourceSize / Sector, "NextOS Sources");
            u8* Id = Output.First + 2 * Sector + 16;
            Put(Id, 0xccccbbbbaaaaaaaaull, 8);
            Put(Id + 8, 0xeeeeeeeeeeeeddddull, 8);
            Put(Id + 128, 0xddddccccbbbbbbbbull, 8);
            Put(Id + 136, 0xffffffffffffeeeeull, 8);
            // UUIDv5(disk GUID, "NextOS Sources"), in GPT byte order.
            Put(Id + 256, 0x559974f2d6ed1b01ull, 8);
            Put(Id + 264, 0x33c811f565852784ull, 8);
            Output.Seal(Disk);
        }
    };
}
