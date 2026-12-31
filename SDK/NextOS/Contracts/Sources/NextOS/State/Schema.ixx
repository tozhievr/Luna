/*
    NextOS - NextState schema and field validation
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
import NextOS.ABI.Audio;
import NextOS.ABI.State.Objects;
import Nami.Access;

export namespace next::state
{
    using abi::u8;
    using abi::u16;
    using abi::u32;
    using abi::u64;
    using abi::usize;
    using abi::state::Type;
    using abi::state::Value;
    using abi::state::Mutation;
    using abi::state::Operation;
    using abi::state::Outcome;

    inline u32 Length(char const* Data, u32 Capacity) noexcept
    {
        u32 Index = 0;
        while (Index < Capacity && Data[Index]) ++Index;
        return Index;
    }

    inline bool Same(char const* Left, char const* Right) noexcept
    {
        for (u32 I = 0; ; ++I)
        {
            if (Left[I] != Right[I]) return false;
            if (!Left[I]) return true;
        }
    }

    inline bool Begins(char const* Key, char const* Prefix) noexcept
    {
        for (u32 I = 0; Prefix[I]; ++I) if (Key[I] != Prefix[I]) return false;
        return true;
    }

    inline bool Copy(char* Target, u32 Capacity, char const* Text) noexcept
    {
        for (u32 I = 0; I < Capacity; ++I)
        {
            Target[I] = Text[I];
            if (!Text[I]) return true;
        }
        if (Capacity) Target[0] = 0;
        return false;
    }

    inline u64 ObjectId(char const* Key) noexcept
    {
        u64 Id = 0xcbf29ce484222325ull;
        for (u32 I = 0; Key[I]; ++I) Id = (Id ^ static_cast<u8>(Key[I])) * 0x100000001b3ull;
        return Id ? Id : 1;
    }

    inline bool Name(char const* Key, u32 Size) noexcept
    {
        bool Empty = true;
        for (u32 I = 0; I < Size; ++I)
        {
            char C = Key[I];
            if (C == '.')
            {
                if (Empty) return false;
                Empty = true;
                continue;
            }
            if ((C < 'a' || C > 'z') && (C < 'A' || C > 'Z') &&
                (C < '0' || C > '9') && C != '_' && C != '-') return false;
            Empty = false;
        }
        return !Empty;
    }

    inline bool Text(u8 const* Bytes, u32 Size) noexcept
    {
        for (u32 I = 0; I < Size; )
        {
            u32 C = Bytes[I++];
            if (C < 128)
            {
                if (!C || C == 127 || (C < 32 && C != 9 && C != 10 && C != 13)) return false;
                continue;
            }
            if (C < 0xc2 || C > 0xf4) return false;
            u32 Tail = C < 224 ? 1 : C < 240 ? 2 : 3;
            if (Size - I < Tail) return false;
            C &= 0x7f >> (Tail + 1);
            for (u32 J = 0; J < Tail; ++J)
            {
                u32 Part = Bytes[I++];
                if ((Part >> 6) != 2) return false;
                C = (C << 6) | (Part & 63);
            }
            if ((Tail == 2 && C < 2048) || (Tail == 3 && C < 65536) ||
                (C >= 0xd800 && C <= 0xdfff) || C > 0x10ffff) return false;
        }
        return true;
    }

    template<class T>
    inline void Store(Value& To, T const& From) noexcept
    {
        static_assert(sizeof(T) <= abi::state::DataSize);
        To.Size = sizeof(T);
        auto const* Bytes = reinterpret_cast<u8 const*>(&From);
        for (u32 I = 0; I < To.Size; ++I) To.Data[I] = Bytes[I];
    }

    template<class T>
    inline bool Read(Value const& From, T& To) noexcept
    {
        static_assert(sizeof(T) <= abi::state::DataSize);
        if (From.Size != sizeof(T)) return false;
        auto* Bytes = reinterpret_cast<u8*>(&To);
        for (u32 I = 0; I < From.Size; ++I) Bytes[I] = From.Data[I];
        return true;
    }

    inline bool Equal(Value const& Left, Value const& Right) noexcept
    {
        if (Left.Class != Right.Class || Left.Size != Right.Size ||
            Left.Schema != Right.Schema || Left.Target != Right.Target ||
            !Same(Left.Key, Right.Key)) return false;
        for (u32 I = 0; I < Left.Size; ++I) if (Left.Data[I] != Right.Data[I]) return false;
        return true;
    }

    inline Type Schema(char const* Key) noexcept
    {
        if (Same(Key, "user.appearance")) return Type::Appearance;
        if (Same(Key, "user.access")) return Type::Access;
        if (Same(Key, "user.display")) return Type::Display;
        if (Same(Key, "user.network")) return Type::Network;
        if (Same(Key, "user.network.access")) return Type::NetworkAccess;
        if (Same(Key, "user.power")) return Type::Power;
        if (Same(Key, "user.devices")) return Type::Devices;
        if (Same(Key, "user.applications")) return Type::Applications;
        if (Same(Key, "user.audio")) return Type::Sound;
        if (Same(Key, "user.vault")) return Type::Vault;
        if (Begins(Key, "user.open.")) return Type::Handler;
        return Type::None;
    }

    inline bool IPv4(char const* Value, bool Mask = false) noexcept
    {
        u32 Number = 0, Parts = 0, Digits = 0, Address = 0;
        for (u32 I = 0; I < 16; ++I)
        {
            char C = Value[I];
            if (!C || C == '.')
            {
                if (!Digits || Parts == 4) return false;
                Address = (Address << 8) | Number;
                if (!C) return Parts == 3 && (!Mask || (Address && !(~Address & (~Address + 1u))));
                ++Parts;
                Digits = Number = 0;
            }
            else
            {
                if (C < '0' || C > '9' || ++Digits > 3) return false;
                Number = 10 * Number + static_cast<u32>(C - '0');
                if (Number > 255) return false;
            }
        }
        return false;
    }

    inline bool Proxy(char const* Host) noexcept
    {
        if (!*Host) return true;
        bool Port = false;
        u32 Number = 0;
        for (u32 I = 0; I < 64; ++I)
        {
            char C = Host[I];
            if (!C) return Port && Number;
            if (Port)
            {
                if (C < '0' || C > '9') return false;
                Number = 10 * Number + static_cast<u32>(C - '0');
                if (Number > 65535) return false;
            }
            else if (C == ':' && I) Port = true;
            else if ((C < 'A' || C > 'Z') && (C < 'a' || C > 'z') &&
                     (C < '0' || C > '9') && C != '.' && C != '-') return false;
        }
        return false;
    }

    inline Outcome Validate(Mutation const& Item) noexcept
    {
        using namespace next::abi::state;
        auto const& F = Item.Field;
        if (Item.Reserved || Item.Flags || F.Schema != 1 || F.Size > DataSize ||
            (Item.Op != Operation::Set && Item.Op != Operation::Remove))
            return Outcome::Invalid;
        auto Size = Length(F.Key, KeySize);
        if (!Size || Size == KeySize || !Name(F.Key, Size)) return Outcome::BadKey;
        auto Expected = Schema(F.Key);
        if (Expected == Type::None)
        {
            if (!Begins(F.Key, "app.") && !Begins(F.Key, "user.values.")) return Outcome::BadKey;
            if (F.Class < Type::Boolean || F.Class > Type::Reference) return Outcome::TypeMismatch;
        }
        else if (Expected != F.Class) return Outcome::TypeMismatch;
        if (Item.Op == Operation::Remove)
            return !F.Size && !F.Target ? Outcome::Accepted : Outcome::BadValue;
        if (F.Class != Type::Reference && F.Target) return Outcome::BadValue;
        bool Valid = false;
        switch (F.Class)
        {
            case Type::Handler:
            {
                Valid = Size <= 30 && F.Size <= 63 && Name(reinterpret_cast<char const*>(F.Data), F.Size);
                for (u32 I = 10; I < Size; ++I)
                    if (F.Key[I] == '.' || (F.Key[I] >= 'A' && F.Key[I] <= 'Z')) Valid = false;
                break;
            }
            case Type::Vault: Valid = F.Size == 2 && F.Data[0] <= 1 && F.Data[1] <= 1; break;
            case Type::Appearance:
            {
                Appearance A{};
                Valid = Read(F, A) && A.Theme <= 2 && A.Language <= 1 && A.Blur <= 1 &&
                        A.Accent <= 4 && A.Island <= 1 && A.Layout <= 1 && A.Scale >= 75 && A.Scale <= 200 &&
                        A.Dock <= 1 && A.Motion <= 1 && A.BlurRadius <= 32 && !A.Reserved;
                break;
            }
            case Type::Sound:
            {
                Audio A{};
                Valid = Read(F, A) && A.Endpoint < abi::AudioMode::Count &&
                        A.Surround <= 1 && A.SubBass <= 1 &&
                        A.Warmth <= 100 && A.Level >= 0 && A.Level <= 12 && A.Trim >= -24 && A.Trim <= 6;
                break;
            }
            case Type::Display:
            {
                Screen S{};
                Valid = Read(F, S) && !S.Reserved && S.Width >= 640 && S.Width <= 16384 &&
                        S.Height >= 360 && S.Height <= 16384 && S.Hertz >= 30 && S.Hertz <= 240;
                break;
            }
            case Type::Network:
            {
                Network N{};
                Valid = Read(F, N) && N.Manual <= 1 && N.Offline <= 1 && Proxy(N.Proxy) &&
                        (!N.Manual || (IPv4(N.Address) && IPv4(N.Mask, true) &&
                                       IPv4(N.Gateway) && IPv4(N.Dns)));
                if (!N.Manual && (N.Address[0] || N.Mask[0] || N.Gateway[0] || N.Dns[0])) Valid = false;
                for (u32 I = 0; I < 6; ++I) if (N.Reserved[I]) Valid = false;
                break;
            }
            case Type::NetworkAccess:
            {
                next::nami::NetworkAccess Access{};
                Valid = Read(F, Access) && Access.Validate() == next::nami::AccessError::None;
                break;
            }
            case Type::Power:
            {
                Energy E{};
                Valid = Read(F, E) && E.Timeout >= 500 && E.Timeout <= 10000 && E.Profile <= 2 &&
                        E.DisplaySleep >= 1 && E.DisplaySleep <= 120 && E.IdleSleep >= 5 &&
                        E.IdleSleep <= 240 && E.Turbo <= 1 && E.TimeoutAction <= 2 && !E.Reserved;
                break;
            }
            case Type::Devices:
            {
                Devices D{};
                Valid = Read(F, D) && D.Usb <= 1 && D.Aspm <= 1 && D.Night <= 1 && D.Dry <= 1 &&
                        D.Kelvin >= 1000 && D.Kelvin <= 10000 && !D.Reserved;
                break;
            }
            case Type::Applications:
            {
                Applications A{};
                Valid = Read(F, A) && A.Memory >= 64 && A.Memory <= 2048 &&
                        A.Cpu >= 10 && A.Cpu <= 100 && A.AutoSync <= 1 && !A.Reserved[0] && !A.Reserved[1];
                break;
            }
            case Type::Access:
                Valid = F.Size == sizeof(Grants) && !F.Data[7];
                for (u32 I = 0; I < sizeof(Grants); ++I) Valid = Valid && F.Data[I] <= 1;
                break;
            case Type::Boolean: Valid = F.Size == 1 && F.Data[0] <= 1; break;
            case Type::Integer: Valid = F.Size == 8; break;
            case Type::Text: Valid = Text(F.Data, F.Size); break;
            case Type::Reference: Valid = !F.Size && F.Target; break;
            default: break;
        }
        return Valid ? Outcome::Accepted : Outcome::BadValue;
    }
}
