/*
    NextOS - Local releases · immutable firmware geometry
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.Trust;
import Vela.Crypto;

export namespace next::update
{
    // Firmware regenerates the canonical FAT32 prefix from the files it
    // actually loaded. That digest travels in the handoff, never on the
    // journal. Check both allocation tables, all directory entries, the
    // loader, profile and binding before granting either local sector.
    template<class Disk>
    auto InspectTrust(Disk& Drive, u8* Scratch, u32 Capacity,
                      TrustInfo& Evidence) noexcept -> bool
    {
        if (!TrustLayout(Evidence) || !Scratch || Capacity < Sector || Capacity % Sector)
            return false;
        vela::crypto::Sha256 Digest{};
        LocalKey Observed[2]{};
        u32 Total = static_cast<u32>(Evidence.PrefixBytes / Sector);
        for (u32 At = 0; At < Total;)
        {
            u32 Count = Capacity / Sector;
            if (Count > Total - At) Count = Total - At;
            if (!Drive.ReadEsp(At, Count, Scratch)) return false;
            for (u32 Slot = 0; Slot < 2; ++Slot)
            {
                u32 Index = TrustSector(Slot);
                if (Index < At || Index - At >= Count) continue;
                auto* Key = Scratch + (Index - At) * Sector;
                __builtin_memcpy(&Observed[Slot], Key, Sector);
                __builtin_memset(Key, 0, Sector);
            }
            Digest.update(Scratch, Count * Sector);
            At += Count;
        }
        auto Hash = Digest.finalize();
        if (!Equal(Hash.bytes, Evidence.Immutable, 32)) return false;
        __builtin_memcpy(Evidence.Keys, Observed, sizeof(Observed));
        return true;
    }

    // Never derive a sector number from untrusted disk contents. Compare
    // both snapshots before the write, then check the entire layout again
    // after the barrier. Only the selected slot is allowed to differ.
    template<class Disk>
    auto PublishKey(Disk& Drive, u8* Scratch, u32 Capacity, Handoff& Boot,
                    const Release& Candidate, const LocalKey& Next) noexcept -> bool
    {
        if (Boot.Running > 1 || Boot.Running != Boot.Record.Active ||
            Boot.Record.Current != Phase::Stable || Boot.Record.Reason != Failure::None ||
            !IsLocal(Candidate) || !LocalBase(Boot.Record.Slots[Boot.Running], Candidate))
            return false;
        u32 Slot = 1 - Boot.Running;
        TrustInfo Seen = Boot.Trust;
        if (!InspectTrust(Drive, Scratch, Capacity, Seen) ||
            !Equal(reinterpret_cast<const u8*>(Boot.Trust.Keys),
                   reinterpret_cast<const u8*>(Seen.Keys), sizeof(Seen.Keys))) return false;

        Seen.Keys[Slot] = Next;
        if (VerifyInstalled(Boot.Install, &Seen, Slot, Candidate) != Failure::None ||
            !Drive.StoreKey(Slot, Next) || !InspectTrust(Drive, Scratch, Capacity, Seen))
            return false;
        if (!Equal(reinterpret_cast<const u8*>(&Next),
                   reinterpret_cast<const u8*>(&Seen.Keys[Slot]), Sector) ||
            !Equal(reinterpret_cast<const u8*>(&Boot.Trust.Keys[Boot.Running]),
                   reinterpret_cast<const u8*>(&Seen.Keys[Boot.Running]), Sector))
            return false;
        Boot.Trust.Keys[Slot] = Next;
        return true;
    }
}
