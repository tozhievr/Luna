/*
    NextOS - private GitHub release delivery contract
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.Memory.Sensitive;
export import NextOS.ABI.Update;
import NextOS.Update.Layout;

export namespace next::update::github
{
    inline constexpr char Service[] = "https://api.github.com";
    inline constexpr char Releases[] = "https://api.github.com/repos/tozhievr/nextos/releases/";
    inline constexpr char AssetHost[] = "https://release-assets.githubusercontent.com";
    inline constexpr u32 MaxUrl = 8192;
    inline constexpr u32 MaxMetadata = 256 * 1024;

    inline bool Same(char const* Left, char const* Right, u32 Count) noexcept
    {
        for (u32 I = 0; I < Count; ++I)
            if (Left[I] != Right[I]) return false;
        return true;
    }

    inline bool Hex(char Byte) noexcept
    {
        return (Byte >= 'a' && Byte <= 'f') ||
               (Byte >= 'A' && Byte <= 'F') ||
               (Byte >= '0' && Byte <= '9');
    }

    // Release identifiers are data, never an arbitrary URL component.
    struct Tag
    {
        char Text[80]{};
        u32 Length{};

        u64 Sequence() const noexcept
        {
            if (Length < 16 || Length >= sizeof(Text) || !Same(Text, "nextos-", 7) ||
                Text[7] < '1' || Text[7] > '9') return 0;
            u64 Value{};
            u32 At = 7;
            while (At < Length && Text[At] != '-')
            {
                char C = Text[At++];
                if (C < '0' || C > '9') return 0;
                u32 Digit = u32(C - '0');
                if (Value > (~0ull - Digit) / 10) return 0;
                Value = Value * 10 + Digit;
            }
            if (At >= Length) return 0;
            ++At;
            if (Length - At < 7 || Length - At > 40) return 0;
            while (At < Length)
                if (!Hex(Text[At++])) return 0;
            return Value;
        }

        bool Matches(Tag const& Other) const noexcept
        {
            return Length < sizeof(Text) && Length == Other.Length &&
                Same(Text, Other.Text, Length);
        }
    };

    struct Access
    {
        u64 Session{}, Review{};
        Tag Requested{};
        char Token[192]{};
        u32 Count{};

        static bool Symbol(char Byte) noexcept
        {
            return (Byte >= 'a' && Byte <= 'z') || (Byte >= 'A' && Byte <= 'Z') ||
                (Byte >= '0' && Byte <= '9') || Byte == '_';
        }

        bool Valid() const noexcept
        {
            if ((Requested.Length && !Requested.Sequence()) ||
                Count <= 11 || Count > sizeof(Token) || !Same(Token, "github_pat_", 11))
                return false;
            for (u32 I = 11; I < Count; ++I)
                if (!Symbol(Token[I])) return false;
            return true;
        }

        void Clear() noexcept { next::sensitive::Erase(this, sizeof(Access)); }
    };

    // Only this non-secret selection is kept between header review and
    // download. A new 'latest' release cannot redirect an approved install.
    struct Asset
    {
        u64 Id{}, Bytes{};
        Tag Published{};

        bool Valid(bool Sources) const noexcept
        {
            if (!Id || !Published.Sequence() || Bytes < sizeof(Release)) return false;
            u64 const Size = Bytes - sizeof(Release);
            return Size >= 16 * MiB && Size <= (Sources ? WorkspaceMiB : SlotMiB) * MiB &&
                Size % MiB == 0;
        }

        bool Matches(Asset const& Other) const noexcept
        {
            return Id == Other.Id && Bytes == Other.Bytes &&
                Published.Matches(Other.Published);
        }
    };

    struct Job
    {
        Access Owner{};
        Asset Selection{};
    };

    struct Endpoint
    {
        char Url[sizeof(Releases) + 96]{};
        u32 Size{};

        void Start(char const* Suffix) noexcept
        {
            Size = sizeof(Releases) - 1;
            __builtin_memcpy(Url, Releases, Size);
            while (*Suffix) Url[Size++] = *Suffix++;
        }

        bool Metadata(Tag const& Requested) noexcept
        {
            if (Requested.Length && !Requested.Sequence()) return false;
            Start(Requested.Length ? "tags/" : "latest");
            __builtin_memcpy(Url + Size, Requested.Text, Requested.Length);
            Size += Requested.Length;
            Url[Size] = 0;
            return true;
        }

        bool Download(u64 Id) noexcept
        {
            if (!Id) return false;
            Start("assets/");
            char Digits[20]{};
            u32 Count{};
            do
            {
                Digits[Count++] = char('0' + Id % 10);
                Id /= 10;
            } while (Id);
            while (Count) Url[Size++] = Digits[--Count];
            Url[Size] = 0;
            return true;
        }
    };

    // GitHub redirects release downloads to a single HTTPS authority.
    // Preserve the signed path and query verbatim. Forbid fragments,
    // backslashes, whitespace, credentials, ports and malformed escapes.
    inline bool Redirect(char const* Url, u32 Size) noexcept
    {
        u32 const End = sizeof(AssetHost) - 1;
        if (!Url || Size > MaxUrl || Size < End + 2 || !Same(Url, AssetHost, End) ||
            Url[End] != '/' || Url[End + 1] == '/' || Url[End + 1] == '?') return false;
        for (u32 At = End + 1; At < Size; ++At)
        {
            char Byte = Url[At];
            if (Byte <= 32 || u8(Byte) >= 127 || Byte == '#' || Byte == '\\')
                return false;
            if (Byte == '%')
            {
                if (At + 2 >= Size || !Hex(Url[At + 1]) || !Hex(Url[At + 2]))
                    return false;
                At += 2;
            }
        }
        return true;
    }
}
