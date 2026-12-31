/*
    NextOS - NextBuild immutable source snapshot
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.ABI.NextBuild;
import NextOS.ABI.Types;

export namespace NextOS::Build
{
    using namespace next::abi::build;
    using next::abi::u32;

    struct Writer
    {
        char* Data{};
        u32 Limit{};
        Snapshot Header{};
        bool Failed{};

        bool Begin(char* Buffer, u32 Capacity) noexcept
        {
            Failed = !Buffer || Capacity < sizeof(Snapshot);
            Header = {};
            Header.Bytes = sizeof(Snapshot);
            Limit = Capacity < MaxBytes ? Capacity : MaxBytes;
            Data = Buffer;
            return !Failed;
        }

        bool Add(const char* Path, u32 Size, const char* Text, u32 Length) noexcept
        {
            if (Failed) return false;
            u32 Remaining = Limit - Header.Bytes;
            if (!Path || !Size || Size >= 216 || (Length && !Text) || Header.Files >= MaxFiles ||
                Remaining < sizeof(Entry) + Size || Length > Remaining - sizeof(Entry) - Size)
            {
                Failed = true;
                return false;
            }
            Entry Item{Size, Length};
            auto* Cursor = Data + Header.Bytes;
            __builtin_memcpy(Cursor, &Item, sizeof(Entry));
            __builtin_memcpy(Cursor + sizeof(Entry), Path, Size);
            if (Length) __builtin_memcpy(Cursor + sizeof(Entry) + Size, Text, Length);
            ++Header.Files;
            Header.Bytes += sizeof(Entry) + Size + Length;
            return true;
        }

        u32 Finish(u32 Selected) noexcept
        {
            if (Failed || !Header.Files || Selected >= Header.Files) return 0;
            Header.Active = Selected;
            __builtin_memcpy(Data, &Header, sizeof(Snapshot));
            return Header.Bytes;
        }
    };

    // Entries have no padding. Read the fixed fields with memcpy so that
    // a path with an odd length cannot misalign the following descriptor.
    struct Reader
    {
        const char* Data{};
        Snapshot Header{};
        u32 Offset{};
        u32 At{};

        bool Open(const char* Bytes, u32 Length) noexcept
        {
            Data = nullptr;
            if (!Bytes || Length < sizeof(Header) || Length > MaxBytes) return false;
            __builtin_memcpy(&Header, Bytes, sizeof(Header));
            if (Header.Signature != Magic || Header.Version != 1 || Header.Reserved ||
                Header.Active >= Header.Files || Header.Files > MaxFiles || Header.Bytes != Length)
                return false;
            Data = Bytes;
            Offset = sizeof(Header);
            At = 0;
            return true;
        }

        bool Next(Entry& Item, const char*& Path, const char*& Text) noexcept
        {
            if (!Data || At >= Header.Files || Header.Bytes - Offset < sizeof(Entry)) return false;
            __builtin_memcpy(&Item, Data + Offset, sizeof(Item));
            Offset += sizeof(Item);
            u32 Size = Header.Bytes - Offset;
            if (!Item.Name || Item.Name >= 216 || Item.Name > Size || Item.Bytes > Size - Item.Name)
                return false;
            Path = Data + Offset;
            Text = Path + Item.Name;
            Offset += Item.Name + Item.Bytes;
            ++At;
            return At < Header.Files || Offset == Header.Bytes;
        }
    };
}
