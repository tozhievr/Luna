/*
    NextOS - Installation in unallocated GPT space
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.GPT;

export namespace next::update::gpt
{
    auto SameTable(const Partitions& Left, const Partitions& Right) noexcept -> bool
    {
        return Equal(Left.First, Right.First, sizeof(Left.First)) &&
               Equal(Left.Last, Right.Last, sizeof(Left.Last));
    }

    struct SharedLayout
    {
        Window Range{};
        Partitions Before{};
        bool Interrupted{};

        // Generate exactly the canonical six records, relocating their
        // LBAs without changing their stable identities. Copy every byte
        // outside these entries from the previously validated table.
        auto Compose(const Binding& Disk, Partitions& After) const noexcept -> bool
        {
            if (!Range.Shared() || !Range.Valid(Disk.Sectors) || !After.Build(Disk))
                return false;
            u8 Group[Window::Entries * EntrySize]{};
            __builtin_memcpy(Group, After.First + 2 * Sector, sizeof(Group));
            for (u32 Index = 0; Index < Window::Entries; ++Index)
            {
                auto* Entry = Group + Index * EntrySize;
                u64 Start = Number(Entry + 32);
                u64 Blocks = Index + 1 == Window::Entries ?
                    Range.DataSize(Disk.Sectors) : Number(Entry + 40) + 1 - Start;
                if (!Blocks || Blocks > 0xffffffffu ||
                    !Range.Place(Start, static_cast<u32>(Blocks))) return false;
                Put(Entry + 32, Start, 8);
                Put(Entry + 40, Start + Blocks - 1, 8);
            }
            __builtin_memcpy(After.First, Before.First, sizeof(After.First));
            auto* Destination = After.First + 2 * Sector + Range.Slot * EntrySize;
            if (Nonzero(Destination, sizeof(Group))) return false;
            __builtin_memcpy(Destination, Group, sizeof(Group));
            Mirror(After, Disk.Sectors);
            return true;
        }

        // Recover the two deterministic versions of the table. Only
        // whole sectors from one of these versions can be resumed. An
        // unrelated second GPT, even one with a valid CRC, is a conflict.
        auto Compatible(const Partitions& Current, const Partitions& After) const noexcept -> bool
        {
            for (u32 Part = 0; Part < 2; ++Part)
            {
                auto* Old = Part ? Before.Last : Before.First;
                auto* New = Part ? After.Last : After.First;
                auto* Actual = Part ? Current.Last : Current.First;
                auto Count = Part ? LastSectors : LastSectors + 1;
                for (u32 Index = 0; Index < Count; ++Index)
                {
                    auto Offset = Index * Sector;
                    if (!Equal(Actual + Offset, Old + Offset, Sector) &&
                        !Equal(Actual + Offset, New + Offset, Sector)) return false;
                }
            }
            return true;
        }

        auto Plan(const Partitions& Current, Binding& Disk, Partitions& After) noexcept -> Failure
        {
            Range = {};
            Interrupted = false;
            auto Sectors = Disk.Sectors;
            if (!Protective(Current.First, Sectors)) return Failure::PartitionMap;
            auto* Main = Current.First + Sector;
            auto* Backup = Current.Last + ArraySize;
            bool Primary = ValidHeader(Main, Main + Sector, Sectors, false);
            bool Secondary = ValidHeader(Backup, Current.Last, Sectors, true);
            if (!Primary && !Secondary) return Failure::PartitionMap;
            auto* Header = Before.First + Sector;
            auto* Table = Header + Sector;
            __builtin_memcpy(Before.First, Current.First, sizeof(Before.First));
            Intervals List{};
            if (!Primary)
            {
                // Publication writes the backup before touching the primary.
                // The complete new backup is the only permitted witness if
                // the old primary CRC no longer matches its entry array.
                if (!List.Collect(Backup, Current.Last) ||
                    List.Owned > Window::Capacity - Window::Entries)
                    return Failure::PartitionMap;
                __builtin_memcpy(Header, Backup, Sector);
                Put(Header + 24, 1, 8);
                Put(Header + 32, Sectors - 1, 8);
                Put(Header + 72, 2, 8);
                __builtin_memcpy(Table, Current.Last, ArraySize);
                __builtin_memset(Table + List.Owned * EntrySize, 0, Window::Entries * EntrySize);
            }
            Mirror(Before, Sectors);
            if (!List.Collect(Header, Table)) return Failure::PartitionMap;
            if (List.Owned != Window::Capacity) return Failure::Occupied;
            if (!List.Choose(Header, Sectors, Range)) return Failure::NoFreeExtent;
            Disk.Magic = SharedInstallMagic;
            __builtin_memcpy(Disk.Disk, Header + 56, 16);
            if (!Compose(Disk, After) || !Compatible(Current, After) ||
                (!Primary && !Equal(Current.Last, After.Last, sizeof(After.Last))))
                return Failure::PartitionMap;
            Interrupted = !SameTable(Current, Before);
            return Failure::None;
        }

        // Mounted systems use the actual signed installation's six
        // identities. A future change to a neighbouring partition must
        // never move the write grant to a newly created, larger hole.
        auto Mounted(const Partitions& Current, const Binding& Disk,
                     Partitions& Expected) noexcept -> bool
        {
            auto* Header = Current.First + Sector;
            auto* Table = Header + Sector;
            if (Disk.Magic != SharedInstallMagic ||
                !Protective(Current.First, Disk.Sectors) ||
                !ValidHeader(Header, Table, Disk.Sectors, false) ||
                !Equal(Header + 56, Disk.Disk, 16)) return false;
            Intervals List{};
            if (!List.Collect(Header, Table) || List.Used < Window::Entries ||
                List.Owned > Window::Capacity - Window::Entries) return false;
            auto First = Number(Table + List.Owned * EntrySize + 32);
            auto End = Number(Table + (List.Owned + Window::Entries - 1) * EntrySize + 40) + 1;
            if (End <= First) return false;
            Range = {First, End - First, List.Owned, List.Used - Window::Entries};
            __builtin_memcpy(Before.First, Current.First, sizeof(Before.First));
            __builtin_memset(Before.First + 2 * Sector + Range.Slot * EntrySize, 0,
                             Window::Entries * EntrySize);
            return Compose(Disk, Expected) && SameTable(Current, Expected);
        }
    };
}
