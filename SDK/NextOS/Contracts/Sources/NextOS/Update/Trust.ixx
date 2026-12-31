/*
    NextOS - Local releases · device-bound public keys
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.Layout;
import Vela.Wire;
import Vela.Crypto;

export namespace next::update
{
    auto Equal(const u8* Left, const u8* Right, u32 Size) noexcept -> bool
    {
        return vela::crypto::ct_eq(Left, Right, Size);
    }

    auto Nonzero(const u8* Bytes, u32 Size) noexcept -> bool
    {
        for (u32 At = 0; At < Size; ++At)
            if (Bytes[At]) return true;
        return false;
    }

    auto Bound(const Binding& Identity) noexcept -> bool
    {
        return (Identity.Magic == InstallMagic || Identity.Magic == SharedInstallMagic) &&
               ValidSectors(Identity.Sectors) &&
               Nonzero(Identity.Disk, 16) && Nonzero(Identity.Container, 16) &&
               Nonzero(Identity.Publisher, 32) && Nonzero(Identity.BootProfile, 32);
    }

    auto VerifySignature(const u8* Publisher, const u8* Profile,
                         const Release& Item, u64 Features) noexcept -> Failure
    {
        if (Item.Magic != ReleaseMagic || Item.Sequence == 0 ||
            Item.ImageBytes < 16 * MiB || Item.ImageBytes > SlotMiB * MiB ||
            Item.ImageBytes % MiB || Item.SourceBytes > WorkspaceMiB * MiB ||
            Item.SourceBytes % MiB || (Item.SourceBytes && Item.SourceBytes < 16 * MiB) ||
            !Nonzero(Item.ImageHash, 32) || (bool(Item.SourceBytes) != Nonzero(Item.SourceHash, 32)) ||
            !Item.Label[0] || Item.Label[47]) return Failure::Format;
        for (u32 Index = 0; Index < 48; ++Index)
        {
            char C = Item.Label[Index];
            if ((C && (C < 32 || C > 126)) || (Index && !Item.Label[Index - 1] && C))
                return Failure::Format;
        }
        if (!Publisher || !Profile || !Nonzero(Publisher, 32) || !Nonzero(Profile, 32))
            return Failure::Incompatible;
        vela::ByteSlice Message{reinterpret_cast<const u8*>(&Item), sizeof(Item) - 64};
        if (!vela::crypto::ed25519_verify(Message, Item.Signature, Publisher))
            return Failure::Untrusted;
        if (Item.Schema != Schema || Item.Target != TargetX64 || Item.Features != Features ||
            !Equal(Item.BootProfile, Profile, 32)) return Failure::Incompatible;
        return Failure::None;
    }

    // External packages always require the publisher key and feature zero.
    auto VerifyPublisher(const u8* Publisher, const u8* Profile,
                         const Release& Item) noexcept -> Failure
    {
        if (Item.Features) return Failure::Incompatible;
        return VerifySignature(Publisher, Profile, Item, 0);
    }

    auto Verify(const Binding& Identity, const Release& Item) noexcept -> Failure
    {
        if (!Bound(Identity)) return Failure::Incompatible;
        return VerifyPublisher(Identity.Publisher, Identity.BootProfile, Item);
    }

    auto IsLocal(const Release& Item) noexcept -> bool
    {
        return Item.Features == LocalFeature;
    }

    auto TrustLayout(const TrustInfo& Trust) noexcept -> bool
    {
        constexpr u64 Minimum = (FatData + LoaderCluster) * Sector;
        return Trust.Magic == TrustMagic && Trust.PrefixBytes >= Minimum &&
               Trust.PrefixBytes <= TrustPrefixLimit && Trust.PrefixBytes % Sector == 0 &&
               Nonzero(Trust.Immutable, 32);
    }

    auto SupportsLocal(const Handoff& Boot) noexcept -> bool
    {
        return Bound(Boot.Install) && TrustLayout(Boot.Trust);
    }

    auto Fingerprint(const void* Object, u32 Size) noexcept -> vela::Digest32
    {
        return vela::crypto::sha256(vela::ByteSlice{static_cast<const u8*>(Object), Size});
    }

    auto LocalBase(const Release& Active, const Release& Candidate) noexcept -> bool
    {
        return Candidate.Sequence == Active.Sequence && Active.SourceBytes &&
               Candidate.SourceBytes == Active.SourceBytes &&
               Candidate.ImageBytes == Active.ImageBytes &&
               Candidate.Schema == Active.Schema && Candidate.Target == Active.Target &&
               Candidate.Magic == Active.Magic &&
               Equal(Candidate.SourceHash, Active.SourceHash, 32) &&
               Equal(Candidate.BootProfile, Active.BootProfile, 32) &&
               Nonzero(Candidate.ImageHash, 32) &&
               !Equal(Candidate.ImageHash, Active.ImageHash, 32);
    }

    auto LocalName(Release& Item) noexcept -> void
    {
        constexpr char Prefix[] = "Local ";
        __builtin_memset(Item.Label, 0, sizeof(Item.Label));
        __builtin_memcpy(Item.Label, Prefix, sizeof(Prefix) - 1);
        u64 Number = Item.Sequence;
        u32 At = sizeof(Prefix) - 1;
        for (u64 N = Number; N; N /= 10) ++At;
        while (Number)
        {
            Item.Label[--At] = static_cast<char>('0' + Number % 10);
            Number /= 10;
        }
    }

    // Keep the private seed out of both sides of the handoff. The caller
    // supplies only a public key and an already signed, complete release.
    auto BindKey(const Binding& Install, u32 Slot, const u8* PublicKey,
                 const Release& Item, LocalKey& Key) noexcept -> void
    {
        Key = {};
        Key.Magic = SlotMagic;
        Key.Version = Schema;
        Key.Slot = Slot;
        auto Drive = Fingerprint(&Install, sizeof(Install));
        auto ReleaseId = Fingerprint(&Item, sizeof(Item));
        __builtin_memcpy(Key.Installation, Drive.bytes, 32);
        __builtin_memcpy(Key.PublicKey, PublicKey, 32);
        __builtin_memcpy(Key.SignedRelease, ReleaseId.bytes, 32);
        auto Sum = Fingerprint(&Key, sizeof(Key) - 32);
        __builtin_memcpy(Key.Digest, Sum.bytes, 32);
    }

    auto VerifyKey(const Binding& Identity, u32 Slot, const LocalKey& Key) noexcept -> bool
    {
        if (Slot > 1 || Key.Magic != SlotMagic || Key.Version != Schema ||
            Key.Slot != Slot || Nonzero(Key.Reserved, sizeof(Key.Reserved)) ||
            !Nonzero(Key.PublicKey, 32) || !Nonzero(Key.SignedRelease, 32) ||
            Equal(Key.PublicKey, Identity.Publisher, 32)) return false;
        auto Drive = Fingerprint(&Identity, sizeof(Identity));
        auto Sum = Fingerprint(&Key, sizeof(Key) - 32);
        return Equal(Key.Installation, Drive.bytes, 32) && Equal(Key.Digest, Sum.bytes, 32);
    }

    auto VerifyInstalled(const Binding& Identity, const TrustInfo* Trust, u32 Slot,
                         const Release& Item) noexcept -> Failure
    {
        if (Slot > 1) return Failure::Format;
        if (!IsLocal(Item)) return Verify(Identity, Item);
        if (!Trust || !TrustLayout(*Trust) || !Bound(Identity) || !Item.SourceBytes)
            return Failure::Incompatible;
        const auto& Key = Trust->Keys[Slot];
        auto ReleaseId = Fingerprint(&Item, sizeof(Item));
        if (!VerifyKey(Identity, Slot, Key) ||
            !Equal(ReleaseId.bytes, Key.SignedRelease, 32)) return Failure::Untrusted;
        return VerifySignature(Key.PublicKey, Identity.BootProfile, Item, LocalFeature);
    }

    auto VerifyInstalled(const Handoff& Boot, u32 Slot, const Release& Item) noexcept -> Failure
    {
        return VerifyInstalled(Boot.Install, &Boot.Trust, Slot, Item);
    }
}
