/*
    NextOS - System updates
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.ABI.Update;

export namespace next::update
{
    constexpr u64 MiB = 1ull << 20;
    constexpr u64 Sector = 512;
    constexpr u64 SectorsPerMiB = MiB / Sector;
    constexpr u64 EspMiB = 64;
    constexpr u64 SlotMiB = 320;
    constexpr u64 WorkspaceMiB = 1024;
    constexpr u64 FirstSystem = (1 + EspMiB) * SectorsPerMiB;
    constexpr u64 Control = FirstSystem + 2 * SlotMiB * SectorsPerMiB;
    constexpr u64 Workspace = Control + SectorsPerMiB;
    constexpr u64 UserData = Workspace + WorkspaceMiB * SectorsPerMiB;
    constexpr u64 PageSectors = 4096 / Sector;
    // Two complete state pages precede the immutable installation receipt.
    constexpr u64 ReceiptLba = Control + 2 * PageSectors;
    constexpr u64 ReleaseMagic = 0x313054445055584eull; // NXUPDT01
    constexpr u64 InstallMagic = 0x3130444e4942584eull; // NXBIND01
    constexpr u64 SharedInstallMagic = 0x3230444e4942584eull; // NXBIND02
    constexpr u64 StateMagic = 0x314554415453584eull;   // NXSTATE1
    constexpr u32 Schema = 1;
    constexpr u32 TargetX64 = 1;

    auto SystemLba(u32 Index) noexcept -> u64
    {
        return FirstSystem + Index * SlotMiB * SectorsPerMiB;
    }

    // The ESP provides an immutable binding for all online transactions.
    // Never derive write authority from the update package itself.
    struct Binding
    {
        u64 Magic{};
        u8 Disk[16]{};
        u8 Publisher[32]{};
        u8 BootProfile[32]{};
        u8 Container[16]{};
        u64 Sectors{};
    };
    static_assert(sizeof(Binding) == 112);

    struct Setup
    {
        u8 Publisher[32]{};
        Release System{};
    };
    static_assert(sizeof(Setup) == 288);

    auto PartitionId(const u8* Disk, u32 Number, u8* Id) noexcept -> void
    {
        __builtin_memcpy(Id, Disk, 16);
        Id[15] ^= static_cast<u8>(Number);
    }

    enum class Phase : u32 { Stable, Ready, Testing };

    // One 4 KiB journal record per copy. Persist and read back the other
    // copy before treating a transition as committed. Highest revision wins.
    struct State
    {
        u64 Magic{};
        u64 Revision{};
        u8 Disk[16]{};
        u64 Floor{};
        u32 Active{};
        Phase Current{};
        Failure Reason{};
        u32 Reserved{};
        Release Slots[2]{};
        u8 Padding[3496]{};
        u8 Digest[32]{};
    };
    static_assert(sizeof(State) == 4096);

    // Fixed clusters in the canonical installed FAT32. Each key occupies
    // one sector in its own aligned 4 KiB region. Never take a write
    // destination from directory entries or from the update journal.
    constexpr u32 TrustClusterA = 8;
    constexpr u32 TrustClusterB = 16;
    constexpr u32 LoaderCluster = 24;
    constexpr u32 TrustPrefixLimit = 6u << 20;
    constexpr u32 FatReserved = 32;
    constexpr u32 FatEntries = Sector / 4;
    constexpr u32 FatSectors = (EspMiB * SectorsPerMiB - FatReserved + 2 +
                               FatEntries + 1) / (FatEntries + 2);
    constexpr u32 FatData = FatReserved + 2 * FatSectors;
    constexpr u64 TrustMagic = 0x313053555254584eull; // NXTRUS01
    constexpr u64 SlotMagic = 0x3130544f4c53584eull;  // NXSLOT01
    constexpr u64 LocalFeature = 1;

    constexpr auto TrustSector(u32 Slot) noexcept -> u32
    {
        return FatData + (Slot ? TrustClusterB : TrustClusterA) - 2;
    }

    static_assert(TrustSector(0) % PageSectors == 0);
    static_assert(TrustSector(1) == TrustSector(0) + PageSectors);

    // A blank sector grants no authority. The checksum detects partial
    // writes. Authenticity rests on the same ESP boundary as INSTALL.BIN.
    struct LocalKey
    {
        u64 Magic{};
        u32 Version{}, Slot{};
        u8 Installation[32]{};
        u8 PublicKey[32]{};
        u8 SignedRelease[32]{};
        u8 Reserved[368]{};
        u8 Digest[32]{};
    };
    static_assert(sizeof(LocalKey) == Sector);

    struct TrustInfo
    {
        u64 Magic{};
        u64 PrefixBytes{};
        u8 Immutable[32]{};
        LocalKey Keys[2]{};
    };
    static_assert(sizeof(TrustInfo) == 1072);

    constexpr u32 LegacyHandoffBytes = 4216;

    struct Handoff
    {
        Binding Install{};
        State Record{};
        u32 Copy{};
        u32 Running{};
        TrustInfo Trust{};
    };
    static_assert(sizeof(Handoff) == LegacyHandoffBytes + sizeof(TrustInfo));
    // Deployment places the two journal pages immediately after these pages.
    static_assert(sizeof(Handoff) <= 2 * 4096);

    auto ImportHandoff(Handoff& Boot, const u8* Input, u64 Bytes) noexcept -> bool
    {
        if (!Input || (Bytes != sizeof(Boot) && Bytes != LegacyHandoffBytes)) return false;
        if (Bytes == LegacyHandoffBytes) Boot.Trust = {};
        __builtin_memcpy(&Boot, Input, Bytes);
        return true;
    }

    auto ValidSectors(u64 Count) noexcept -> bool
    {
        return Count >= UserData + 513 * SectorsPerMiB &&
               Count <= UserData + 1048577 * SectorsPerMiB;
    }
}
