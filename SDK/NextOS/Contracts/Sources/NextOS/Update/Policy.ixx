/*
    NextOS - System updates
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.Trust;
import Vela.Wire;
import Vela.Crypto;

export namespace next::update
{
    auto Seal(State& Record) noexcept -> void
    {
        vela::ByteSlice Bytes{reinterpret_cast<const u8*>(&Record), sizeof(State) - 32};
        auto Sum = vela::crypto::sha256(Bytes);
        __builtin_memcpy(Record.Digest, Sum.bytes, 32);
    }

    auto Valid(const Binding& Identity, const State& Record,
               const TrustInfo* Trust = nullptr) noexcept -> bool
    {
        if (Record.Magic != StateMagic || !Record.Revision || Record.Active > 1 ||
            Record.Reserved || Record.Current > Phase::Testing ||
            !Equal(Identity.Disk, Record.Disk, 16)) return false;
        vela::ByteSlice Bytes{reinterpret_cast<const u8*>(&Record), sizeof(State) - 32};
        auto Sum = vela::crypto::sha256(Bytes);
        if (!Equal(Record.Digest, Sum.bytes, 32)) return false;
        auto& Active = Record.Slots[Record.Active];
        if (Active.Sequence != Record.Floor ||
            VerifyInstalled(Identity, Trust, Record.Active, Active) != Failure::None)
            return false;
        if (Record.Current == Phase::Stable) return true;
        auto& Candidate = Record.Slots[1 - Record.Active];
        if (VerifyInstalled(Identity, Trust, 1 - Record.Active, Candidate) != Failure::None)
            return false;
        return IsLocal(Candidate) ? LocalBase(Active, Candidate) :
                                    Candidate.Sequence > Record.Floor;
    }

    auto Valid(const Handoff& Boot, const State& Record) noexcept -> bool
    {
        return Valid(Boot.Install, Record, &Boot.Trust);
    }

    auto Select(const Binding& Identity, const State* Records,
                const TrustInfo* Trust = nullptr) noexcept -> u32
    {
        bool First = Valid(Identity, Records[0], Trust);
        bool Second = Valid(Identity, Records[1], Trust);
        if (!First) return Second ? 1 : 2;
        if (!Second) return 0;
        if (Records[0].Revision == Records[1].Revision &&
            !Equal(Records[0].Digest, Records[1].Digest, 32)) return 2;
        return Records[0].Revision >= Records[1].Revision ? 0 : 1;
    }

    auto Select(const Handoff& Boot, const State* Records) noexcept -> u32
    {
        return Select(Boot.Install, Records, &Boot.Trust);
    }

    auto Check(const Handoff& Boot, const Release& Item, bool Source) noexcept -> Failure
    {
        if (Boot.Record.Current != Phase::Stable || Boot.Record.Active != Boot.Running)
            return Failure::Busy;
        auto Result = Verify(Boot.Install, Item);
        if (Result != Failure::None) return Result;
        if (Item.Sequence <= Boot.Record.Floor) return Failure::NotNewer;
        if (Source && !Item.SourceBytes) return Failure::NoSources;
        return Failure::None;
    }

    // Reopening an official source volume of the active release is a
    // checkout only. It must never qualify as an update of the same version.
    // Local releases retain the exact signed source identity of their base.
    auto MatchesSources(const Handoff& Boot, const Release& Item) noexcept -> bool
    {
        if (!SupportsLocal(Boot) || Boot.Running > 1 ||
            Boot.Record.Reason != Failure::None || Boot.Record.Active != Boot.Running ||
            Boot.Record.Current != Phase::Stable || Item.Sequence != Boot.Record.Floor ||
            !Item.SourceBytes || Verify(Boot.Install, Item) != Failure::None)
            return false;
        auto& Active = Boot.Record.Slots[Boot.Running];
        return Item.Sequence == Active.Sequence && Item.SourceBytes == Active.SourceBytes &&
               Item.ImageBytes == Active.ImageBytes && Equal(Item.SourceHash, Active.SourceHash, 32) &&
               Equal(Item.BootProfile, Active.BootProfile, 32) &&
               (IsLocal(Active) || Equal(Item.ImageHash, Active.ImageHash, 32));
    }

    // Opening a package is read-only. Confirm the exact review from
    // this session, including the transport and removable volume id.
    auto Approve(const Report& View, u64 Token, u64 Session,
                 Request Method, u32 Volume) noexcept -> bool
    {
        return View.Boot == Mode::Installed && View.Update.CanUpdate &&
               View.Update.Current == Stage::Available && Token && View.Review == Token &&
               View.SessionId == Session && View.Method == Method && View.Volume == Volume &&
               (Method == Request::Local || Method == Request::Sources ||
                MirrorPackage(Method) || GitHubPackage(Method) || VolumePackage(Method) ||
                (ProjectJob(Method) && View.Project == (Method == Request::BuildLocal ?
                     ProjectMode::Build : ProjectMode::Import))) &&
               VolumePackage(Method) == (Volume != 0);
    }

    auto Unchanged(const Release& Expected, const Release& Received) noexcept -> bool
    {
        // A publisher can issue two different payloads with the same
        // human-readable label or sequence. Bind all signed fields.
        return Equal(reinterpret_cast<const u8*>(&Expected),
                     reinterpret_cast<const u8*>(&Received), sizeof(Release));
    }

    // Activation is deliberately two-phase. UEFI durably consumes the
    // single trial before jumping to the candidate. Only an owner using
    // that candidate can advance the accepted sequence number.
    auto Advance(State& Record, Phase Next, Failure Reason) noexcept -> bool
    {
        if (Record.Revision == ~0ull) return false;
        ++Record.Revision;
        Record.Current = Next;
        Record.Reason = Reason;
        Seal(Record);
        return true;
    }

    auto Schedule(const Handoff& Boot, const Release& Item, State& Next) noexcept -> bool
    {
        if (Check(Boot, Item, false) != Failure::None || Boot.Running > 1) return false;
        Next = Boot.Record;
        Next.Slots[1 - Boot.Running] = Item;
        return Advance(Next, Phase::Ready, Failure::None);
    }

    // A local build stays on its publisher's sequence. Neither the raw
    // journal nor an imported package can introduce a slot's public key.
    auto ScheduleLocal(const Handoff& Boot, const Release& Item, State& Next) noexcept -> bool
    {
        auto& Current = Boot.Record;
        if (!SupportsLocal(Boot) || Boot.Running > 1 || Boot.Running != Current.Active ||
            Current.Current != Phase::Stable || Current.Reason != Failure::None ||
            !Valid(Boot, Current) || !IsLocal(Item) ||
            !LocalBase(Current.Slots[Boot.Running], Item) ||
            VerifyInstalled(Boot, 1 - Boot.Running, Item) != Failure::None) return false;
        Next = Current;
        Next.Slots[1 - Boot.Running] = Item;
        return Advance(Next, Phase::Ready, Failure::None);
    }

    auto TryOnce(const Handoff& Boot, State& Next) noexcept -> bool
    {
        if (Boot.Record.Current != Phase::Ready) return false;
        Next = Boot.Record;
        return Advance(Next, Phase::Testing, Failure::None);
    }

    auto Confirm(const Handoff& Boot, State& Next) noexcept -> bool
    {
        if (Boot.Record.Current != Phase::Testing || Boot.Running > 1 ||
            Boot.Running == Boot.Record.Active) return false;
        Next = Boot.Record;
        Next.Active = Boot.Running;
        Next.Floor = Next.Slots[Next.Active].Sequence;
        return Advance(Next, Phase::Stable, Failure::None);
    }

    // Dismissing a diagnostic may only clear its reason. The booted
    // release, rollback floor and both signed slot descriptions stay put.
    auto Acknowledge(const Handoff& Boot, State& Next) noexcept -> bool
    {
        if (Boot.Record.Current != Phase::Stable || Boot.Running != Boot.Record.Active ||
            Boot.Record.Reason == Failure::None) return false;
        Next = Boot.Record;
        return Advance(Next, Phase::Stable, Failure::None);
    }

    auto Reject(const Handoff& Boot, State& Next, Failure Reason) noexcept -> bool
    {
        if (Boot.Record.Current == Phase::Stable || Reason == Failure::None) return false;
        Next = Boot.Record;
        return Advance(Next, Phase::Stable, Reason);
    }
}
