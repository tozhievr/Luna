/*
    NextOS - Nami system resolver and route requirements
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Nami.Wire;
import Nami.Address;

export namespace next::nami
{
    enum class Resolver : u8 { Network, TLS, HTTPS };
    enum class AccessError : u8 { None, Mode, Domain, Primary, Alternate, ECH };

    // Do not spend the entire request deadline waiting for one unreachable
    // address. This clock only runs before a connection is established.
    constexpr bool AddressStalled(u64 Start, u64 Now, u64 Deadline, u32 Remaining) noexcept
    {
        if (!Remaining || Now < Start || Deadline <= Now) return false;
        u64 Slice = (Deadline - Start) / (u64(Remaining) + 1);
        if (Slice < 500'000'000ull) Slice = 500'000'000ull;
        if (Slice > 3'000'000'000ull) Slice = 3'000'000'000ull;
        return Now - Start >= Slice;
    }

    inline u32 ResolverAddress(const char* TextValue) noexcept
    {
        u32 Size{};
        while (Size < 16 && TextValue[Size]) ++Size;
        u8 Address[4]{};
        Bytes Host{reinterpret_cast<u8 const*>(TextValue), Size};
        if (Size >= 16 || !ip::V4(Host, Address) ||
            !ip::PublicV4(Address)) return 0;
        return (u32(Address[0]) << 24) | (u32(Address[1]) << 16) |
               (u32(Address[2]) << 8) | Address[3];
    }

    // The certificate name and bootstraps belong to one resolver. A second
    // address may improve reachability, never change the peer's identity.
    struct NetworkAccess
    {
        Resolver Mode{};
        u8 Tunnel{}, RequireECH{}, Reserved{};
        char Name[254]{}, Primary[16]{}, Alternate[16]{};

        bool operator==(const NetworkAccess&) const = default;
        bool Encrypted() const noexcept { return Mode != Resolver::Network; }
        u16 Port() const noexcept { return Mode == Resolver::HTTPS ? 443 : 853; }

        bool Domain() const noexcept
        {
            u32 Length{}, Last{};
            bool Numeric = true;
            for (u32 I = 0; I < sizeof(Name); ++I)
            {
                char C = Name[I];
                if (!C || C == '.')
                {
                    if (!Length || Name[I - 1] == '-') return false;
                    if (!C)
                    {
                        Bytes Label{reinterpret_cast<u8 const*>(Name + Last), Length};
                        return Last && !Numeric && !Label.equal("local") && !Label.equal("localhost");
                    }
                    Last = I + 1;
                    Length = 0;
                    Numeric = true;
                    continue;
                }
                bool Digit = C >= '0' && C <= '9';
                if (!Digit && !(C >= 'a' && C <= 'z') && !(Length && C == '-')) return false;
                if (++Length > 63) return false;
                if (!Digit) Numeric = false;
            }
            return false;
        }

        AccessError Validate() const noexcept
        {
            if (Mode > Resolver::HTTPS || Tunnel > 1 || RequireECH > 1 || Reserved)
                return AccessError::Mode;
            if (!Encrypted())
            {
                if (RequireECH) return AccessError::ECH;
                return Name[0] || Primary[0] || Alternate[0] ? AccessError::Mode : AccessError::None;
            }
            if (!Domain()) return AccessError::Domain;
            auto Address = ResolverAddress(Primary);
            if (!Address) return AccessError::Primary;
            if (Alternate[0])
            {
                auto Other = ResolverAddress(Alternate);
                if (!Other || Other == Address) return AccessError::Alternate;
            }
            return AccessError::None;
        }
    };

    struct AccessSnapshot
    {
        NetworkAccess Profile{};
        bool Offline{};
        u32 Primary{}, Alternate{};
        u64 Epoch{};

        bool Allows(u32 Address, u16 Port) const noexcept
        {
            return !Offline && Profile.Encrypted() && Address && Port == Profile.Port() &&
                   (Address == Primary || Address == Alternate);
        }
    };
}
