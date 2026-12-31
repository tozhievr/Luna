/*
    NextOS - System updates
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.Update.Policy;
import NextOS.Update.Layout;
import NextOS.Update.Partitions;
import Vela.Wire;
import Vela.Crypto;

export namespace next::update
{
    // A receipt describes what an interrupted installation was trying to
    // write. It is untrusted input. Only the signed setup media, a new
    // confirmation and a full sector comparison can authorize resumption.
    constexpr u64 ReceiptMagic = 0x313050435254584eull; // NXTRCP01

    struct Receipt
    {
        u64 Magic{};
        u64 Created{};
        Binding Install{};
        Release System{};
        u8 Hardware[32]{};
        u8 Reserved[64]{};
        u8 Checksum[32]{};

        auto Seal() noexcept -> void
        {
            Magic = ReceiptMagic;
            vela::ByteSlice Bytes{reinterpret_cast<const u8*>(this), Sector - 32};
            auto Sum = vela::crypto::sha256(Bytes);
            __builtin_memcpy(Checksum, Sum.bytes, 32);
        }

        auto Matches(const Binding& Target, const Release& Item,
                     const u8* Device) const noexcept -> bool
        {
            if (Magic != ReceiptMagic || !Created || Created > (~0ull >> 1) ||
                !Bound(Install) || Install.Sectors != Target.Sectors || Install.Magic != Target.Magic ||
                (Install.Magic == SharedInstallMagic && !Equal(Install.Disk, Target.Disk, 16)) ||
                !Equal(Install.BootProfile, Target.BootProfile, 32) ||
                !Equal(Install.Publisher, Target.Publisher, 32) ||
                !Equal(Hardware, Device, 32) || Nonzero(Reserved, sizeof(Reserved)) ||
                !Equal(reinterpret_cast<const u8*>(&System),
                       reinterpret_cast<const u8*>(&Item), sizeof(Item))) return false;
            vela::ByteSlice Bytes{reinterpret_cast<const u8*>(this), Sector - 32};
            auto Sum = vela::crypto::sha256(Bytes);
            return Equal(Checksum, Sum.bytes, 32);
        }
    };
    static_assert(sizeof(Receipt) == Sector);
    static_assert(ReceiptLba + 1 < Workspace);

    // A partial sector may contain independent data or a torn write.
    // Compare the entire sector before deciding it belongs to this plan.
    inline auto IsBlank(const u8* Data, u32 Size) noexcept -> bool
    {
        for (u32 Offset = 0; Offset + 8 <= Size; Offset += 8)
        {
            u64 Word{};
            __builtin_memcpy(&Word, Data + Offset, 8);
            if (Word) return false;
        }
        for (u32 Offset = Size & ~7u; Offset < Size; ++Offset)
            if (Data[Offset]) return false;
        return true;
    }

    // A new drive has no live partition map. The protective MBR is
    // committed last. A cut can leave an exact subset of the planned
    // sectors, but that subset by itself never authorizes a retry.
    inline auto Unpublished(const Partitions& Current, const Partitions& Planned,
                            bool ReceiptMatched) noexcept -> bool
    {
        if (!IsBlank(Current.First, Sector)) return false;
        for (u32 Copy = 0; Copy < 2; ++Copy)
        {
            auto* Old = Copy ? Current.Last : Current.First + Sector;
            auto* Next = Copy ? Planned.Last : Planned.First + Sector;
            for (u32 Index = 0; Index < Partitions::BackupSectors; ++Index)
            {
                auto Offset = Index * Sector;
                if (IsBlank(Old + Offset, Sector)) continue;
                if (!ReceiptMatched || !Equal(Old + Offset, Next + Offset, Sector)) return false;
            }
        }
        return true;
    }
}
