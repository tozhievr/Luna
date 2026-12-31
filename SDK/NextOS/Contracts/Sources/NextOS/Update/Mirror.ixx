/*
    NextOS - System updates
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.ABI.Types;

export namespace next::update
{
    // The mirror never chooses a destination path or a signing key. The
    // caller appends one of the two fixed filenames to this base URL.
    struct Mirror
    {
        static constexpr abi::u32 Capacity = 320;
        static constexpr abi::u32 Limit = 4;
        bool Secure{};
        abi::u32 Port{};
        abi::u32 Address{};
        abi::u32 HostStart{};
        abi::u32 PathStart{};
        char Host[128]{};

        auto Parse(const char* Text, abi::u32 Length) noexcept -> bool
        {
            if (!Text || Length < 8 || Length > Capacity) return false;
            for (abi::u32 I = 0; I < 4; ++I)
                if (Text[I] != "http"[I]) return false;
            Secure = Text[4] == 's';
            abi::u32 At = Secure ? 5 : 4;
            if (Text[At] != ':' || Text[At + 1] != '/' || Text[At + 2] != '/') return false;
            At += 3;
            HostStart = At;
            Port = Secure ? 443 : 80;
            Address = 0;
            bool Numeric = true;
            abi::u32 Label = 0;
            abi::u32 Octet = 0;
            abi::u32 Dots = 0;
            while (At < Length && Text[At] != '/' && Text[At] != ':')
            {
                auto C = Text[At];
                if (At - HostStart >= sizeof(Host) - 1) return false;
                if (C == '.')
                {
                    if (!Label || Text[At - 1] == '-') return false;
                    if (Octet > 255 || Label > 3) Numeric = false;
                    Address = (Address << 8) | Octet;
                    ++Dots;
                    Label = 0;
                    Octet = 0;
                }
                else
                {
                    if (C >= '0' && C <= '9') Octet = Octet * 10 + (C - '0');
                    else
                    {
                        if (!(C >= 'a' && C <= 'z') && !(C >= 'A' && C <= 'Z') &&
                            !(Label && C == '-')) return false;
                        Numeric = false;
                    }
                    if (++Label > 63) return false;
                }
                Host[At - HostStart] = C;
                ++At;
            }
            if (!Label || Text[At - 1] == '-') return false;
            Host[At - HostStart] = 0;
            if (Numeric)
            {
                if (Dots != 3 || Octet > 255 || Label > 3) return false;
                Address = (Address << 8) | Octet;
                if (!Address) return false;
            }
            else Address = 0;
            if (At < Length && Text[At] == ':')
            {
                ++At;
                Port = 0;
                while (At < Length && Text[At] != '/')
                {
                    if (Text[At] < '0' || Text[At] > '9') return false;
                    Port = Port * 10 + (Text[At] - '0');
                    if (Port > 65535) return false;
                    ++At;
                }
                if (!Port) return false;
            }
            PathStart = At;
            while (At < Length)
            {
                char C = Text[At++];
                if ((C >= '0' && C <= '9') || (C >= 'A' && C <= 'Z') ||
                    (C >= 'a' && C <= 'z') || C == '-' || C == '_' || C == '~') continue;
                if (C == '/' || (C == '.' && Text[At - 2] != '/')) continue;
                return false;
            }
            return true;
        }
    };
}
