/*
    NextOS - System commands · lease lifetime and bounded per-process mailboxes
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
import NextOS.ABI.Commands;
import NextOS.State.Packages;
export import NextOS.Commands.Rules;

export namespace next::commands
{
    using namespace abi::commands;

    struct Destination
    {
        u32 Process{}, Generation{};

        auto Is(const Owner& Other) const noexcept -> bool
        {
            return Process == Other.Process && Generation == Other.Generation;
        }
    };

    class Directory
    {
        static constexpr u32 Capacity = 512;
        static constexpr u32 Backlog = 128;
        static constexpr u32 Inbox = 8;

        struct Message
        {
            Destination To{};
            Invocation Call{};
        };

        Entry Slots[Capacity]{};
        Message Pending[Backlog]{};
        u64 Revision{};
        u64 Sequence{};

        auto Forget(u64 Lease) noexcept -> void
        {
            for (auto& Item : Pending)
                if (Item.Call.Lease == Lease) Item = {};
        }

        auto Advance() noexcept -> u64
        {
            if (!++Revision) ++Revision;
            return Revision;
        }

    public:
        // Publish acts as a compare-and-exchange. A replacement has a
        // different lease, so a click on an old row cannot invoke new code.
        auto Publish(const Owner& Who, const Publication& Input, u64& Lease) noexcept -> Status
        {
            Lease = 0;
            auto& Spec = Input.Value;
            if (!Who.Process || !Who.Generation || !Valid(Spec)) return Status::Invalid;
            Entry* Place{};
            u32 Count{};
            Destination Author{Who.Process, Who.Generation};
            for (auto& Item : Slots)
            {
                if (!Item.Lease)
                {
                    if (!Place && !Input.Previous) Place = &Item;
                    continue;
                }
                if (!Author.Is(Item.Provider)) continue;
                ++Count;
                if (Same(Item.Value.Id, Spec.Id))
                {
                    if (!Input.Previous) return Status::Duplicate;
                    if (Item.Lease != Input.Previous) return Status::Changed;
                    Place = &Item;
                    break;
                }
            }
            if (Input.Previous && !Place) return Status::Changed;
            if (!Place || (!Input.Previous && Count >= PerProcess)) return Status::Limit;
            if (Input.Previous) Forget(Input.Previous);
            Lease = Advance();
            Place->Lease = Lease;
            Place->Provider = Who;
            Place->Value = Spec;
            return Status::Accepted;
        }

        auto Withdraw(Destination Who, u64 Lease) noexcept -> Status
        {
            if (!Lease) return Status::Invalid;
            for (auto& Item : Slots)
            {
                if (Item.Lease != Lease || !Who.Is(Item.Provider)) continue;
                Forget(Lease);
                Item = {};
                Advance();
                return Status::Accepted;
            }
            return Status::Changed;
        }

        auto Disconnect(Destination Who) noexcept -> void
        {
            if (!Who.Process) return;
            bool Changed{};
            for (auto& Item : Slots)
                if (Item.Lease && Who.Is(Item.Provider))
                {
                    Item = {};
                    Changed = true;
                }
            if (!Changed) return;
            for (auto& Item : Pending)
                if (Item.To.Process == Who.Process && Item.To.Generation == Who.Generation)
                    Item = {};
            Advance();
        }

        auto EndSession() noexcept -> void
        {
            for (auto& Item : Slots)
                if (Item.Lease) Item = {};
            ClearPending();
            Advance();
        }

        auto ClearPending() noexcept -> void
        {
            for (auto& Item : Pending) Item = {};
        }

        auto Snapshot(const Query& Input, Page& Out) const noexcept -> Status
        {
            if (Input.Cursor >= Capacity || (Input.Cursor && !Input.Revision))
                return Status::Invalid;
            Out.Count = Out.Next = 0;
            Out.Revision = Revision ? Revision : ~u64(0);
            if (Input.Revision && Input.Revision != Out.Revision) return Status::Changed;
            if (Input.Revision && !Input.Cursor) return Status::Empty;
            for (u32 I = Input.Cursor; I < Capacity; ++I)
            {
                const auto& Item = Slots[I];
                if (!Item.Lease || Item.Value.How == Launch::Declared) continue;
                if (Out.Count == PageSize)
                {
                    Out.Next = I;
                    break;
                }
                Out.Items[Out.Count++] = Item;
            }
            return Status::Accepted;
        }

        auto Activate(const Activation& Input, const Owner& Active) noexcept -> Status
        {
            if (!state::packages::ValidName(Input.Identity, sizeof(Input.Identity), true) ||
                !state::packages::ValidName(Input.Id, sizeof(Input.Id), true) ||
                Input.Focused != Active.Process) return Status::Invalid;
            const Entry* Handler{};
            for (const auto& Item : Slots)
            {
                if (!Item.Lease || (Input.Target && Input.Target != Item.Provider.Process) ||
                    !Same(Input.Id, Item.Value.Id) || !Same(Input.Identity, Item.Provider.Identity))
                    continue;
                if (Input.Lease)
                {
                    if (Item.Value.How == Launch::Declared || Item.Lease != Input.Lease)
                        continue;
                }
                else if (Item.Value.How != Launch::Declared) continue;
                if (Handler) return Status::Duplicate;
                Handler = &Item;
            }
            if (!Handler) return Input.Lease ? Status::Changed : Status::Unavailable;
            const auto& Target = Handler->Provider;
            if (!Matches(Handler->Value, Target, Active, Input.Scope, Input.From))
                return Status::Denied;
            Message* Vacancy{};
            u32 Count{};
            for (auto& Item : Pending)
                if (!Item.Call.Lease)
                {
                    if (!Vacancy) Vacancy = &Item;
                }
                else if (Item.To.Is(Target)) ++Count;
            if (!Vacancy || Count >= Inbox) return Status::Busy;
            if (!++Sequence) ++Sequence;
            Vacancy->To = {Target.Process, Target.Generation};
            auto& Call = Vacancy->Call;
            Call.Lease = Handler->Lease;
            Call.Sequence = Sequence;
            Call.From = Input.From;
            Call.Scope = Input.Scope;
            for (usize I{}; I < sizeof(Call.Id); ++I)
                Call.Id[I] = Input.Id[I];
            return Status::Accepted;
        }

        // Copy to the caller outside the kernel lock. Only the consumer
        // that acknowledges this exact sequence may dispatch the callback.
        auto Peek(const Owner& Who, Invocation& Output) const noexcept -> Status
        {
            const Invocation* First{};
            for (const auto& Item : Pending)
                if (Item.Call.Lease && Item.To.Is(Who) &&
                    (!First || Item.Call.Sequence < First->Sequence)) First = &Item.Call;
            if (!First) return Status::Empty;
            Output = *First;
            return Status::Accepted;
        }

        auto Consume(const Owner& Who, u64 Number) noexcept -> Status
        {
            if (!Number) return Status::Invalid;
            for (auto& Item : Pending)
                if (Item.Call.Sequence == Number && Item.To.Is(Who))
                {
                    Item = {};
                    return Status::Accepted;
                }
            return Status::Changed;
        }
    };
}
