/*
    NextOS - System updates
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.ABI.Update;

export namespace next::update
{
    constexpr char Downloads[] = "/Users/Shared/Downloads/";
    constexpr u32 DirectoryLength = sizeof(Downloads) - 1;
    constexpr u32 NameLimit = 63;

    // The worker accepts a single visible leaf. No component supplied
    // through panel IPC may change its directory or pick a device path.
    inline auto DownloadName(const char* Name, u64 Length) noexcept -> Request
    {
        if (!Name || Length < 5 || Length > NameLimit || Name[0] == '.' ||
            Name[0] == ' ' || Name[Length - 4] != '.') return Request::Status;
        for (u32 At = 0; At < Length - 4;)
        {
            u32 Value = static_cast<u8>(Name[At++]);
            if (Value < 128)
            {
                if (Value < 32 || Value == 127 || Value == '/' || Value == '\\' ||
                    Value == ':' || (Value == '.' && Name[At] == '.')) return Request::Status;
                continue;
            }

            // Reject malformed UTF-8 and invisible direction overrides
            // that could disguise the filename on the review screen.
            if (Value < 194 || Value > 244) return Request::Status;
            u32 Extra = Value < 224 ? 1 : Value < 240 ? 2 : 3;
            if (At + Extra > Length - 4) return Request::Status;
            Value &= 0x7fu >> (Extra + 1);
            for (u32 Index = 0; Index < Extra; ++Index)
            {
                auto Byte = static_cast<u8>(Name[At++]);
                if ((Byte & 192) != 128) return Request::Status;
                Value = (Value << 6) | (Byte & 63);
            }
            if (Value < 160 || (Extra == 2 && Value < 2048) ||
                (Extra == 3 && Value < 65536) || Value > 0x10ffff ||
                (Value >= 0xd800 && Value <= 0xdfff) ||
                (Value >= 0x200b && Value <= 0x200f) ||
                (Value >= 0x2028 && Value <= 0x202e) ||
                (Value >= 0x2060 && Value <= 0x206f) ||
                Value == 0x061c || Value == 0xfeff) return Request::Status;
        }
        auto Type = Name + Length - 3;
        if ((Type[0] != 'n' && Type[0] != 'N') ||
            (Type[1] != 'x' && Type[1] != 'X')) return Request::Status;
        if (Type[2] == 'u' || Type[2] == 'U') return Request::Local;
        if (Type[2] == 's' || Type[2] == 'S') return Request::Sources;
        return Request::Status;
    }
}
