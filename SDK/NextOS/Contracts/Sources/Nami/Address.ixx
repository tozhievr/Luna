/*
    NextOS - Nami IP literals and canonical authorities
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
import Nami.Wire;

export namespace next::nami::ip
{
    constexpr bool PublicV4(const u8* Bytes)
    {
        return Bytes[0] && Bytes[0] != 10 && Bytes[0] != 127 && Bytes[0] < 224 &&
            !(Bytes[0] == 100 && (Bytes[1] & 192) == 64) &&
            !(Bytes[0] == 169 && Bytes[1] == 254) &&
            !(Bytes[0] == 172 && (Bytes[1] & 240) == 16) &&
            !(Bytes[0] == 192 && (Bytes[1] == 168 || Bytes[1] == 0)) &&
            !(Bytes[0] == 198 && (Bytes[1] & 254) == 18);
    }

    // Dotted decimal is the only IPv4 spelling on the wire. Legacy
    // abbreviations, octal and integer hosts cannot become DNS aliases.
    constexpr bool V4(Bytes Host, u8* Address)
    {
        u32 At = 0;
        for (u32 I = 0; I < 4; ++I)
        {
            if (At == Host.size) return false;
            u32 Begin = At;
            u32 Byte = 0;
            while (At < Host.size && Host.p[At] >= '0' && Host.p[At] <= '9')
            {
                Byte = Byte * 10 + Host.p[At++] - '0';
                if (Byte > 255 || (At - Begin > 1 && Host.p[Begin] == '0')) return false;
            }
            if (At == Begin) return false;
            Address[I] = static_cast<u8>(Byte);
            if (I < 3 && (At == Host.size || Host.p[At++] != '.')) return false;
        }
        return At == Host.size;
    }

    constexpr unsigned Digit(u8 C)
    {
        if (C >= '0' && C <= '9') return C - '0';
        if (C >= 'a' && C <= 'f') return C - 'a' + 10;
        if (C >= 'A' && C <= 'F') return C - 'A' + 10;
        return 16;
    }

    constexpr bool V6(Bytes Host, u8* Output)
    {
        if (!Host.p || Host.size < 2 || Host.size > 45) return false;
        u32 Gap = 17;
        u32 Count = 0, At = 0;
        if (Host.p[0] == ':')
        {
            if (Host.p[1] != ':') return false;
            Gap = 0;
            At = 2;
        }
        while (At < Host.size)
        {
            if (Count == 16) return false;
            u32 Begin = At;
            u32 Word = 0;
            while (At < Host.size && Digit(Host.p[At]) < 16)
            {
                if (At - Begin >= 4) return false;
                Word = Word * 16 + Digit(Host.p[At++]);
            }
            if (At == Begin) return false;
            if (At < Host.size && Host.p[At] == '.')
            {
                if (Count > 12 || !V4({Host.p + Begin, Host.size - Begin}, Output + Count)) return false;
                Count += 4;
                break;
            }
            Output[Count++] = static_cast<u8>(Word >> 8);
            Output[Count++] = static_cast<u8>(Word);
            if (At == Host.size) break;
            if (Host.p[At++] != ':' || At == Host.size) return false;
            if (Host.p[At] == ':')
            {
                if (Gap != 17) return false;
                Gap = Count;
                ++At;
            }
        }
        if (Gap == 17) return Count == 16;
        if (Count == 16) return false;
        auto Width = 16 - Count;
        for (u32 I = Count; I > Gap; --I) Output[I + Width - 1] = Output[I - 1];
        for (u32 I = Gap; I < Gap + Width; ++I) Output[I] = 0;
        return true;
    }

    constexpr u16 Word(u8 const* Bytes, u32 I)
    {
        return (static_cast<u16>(Bytes[I * 2]) << 8) | Bytes[I * 2 + 1];
    }

    // Compress only the first longest run, so equivalent IPv6 inputs
    // share one cache key and one broker scope.
    constexpr void Print6(u8 const* Input, char* Text)
    {
        u32 Start = 8, Length = 1;
        for (u32 I = 0; I < 8;)
        {
            if (Word(Input, I)) { ++I; continue; }
            u32 Begin = I;
            while (I < 8 && !Word(Input, I)) ++I;
            if (I - Begin > Length) { Start = Begin; Length = I - Begin; }
        }
        u32 N = 0;
        for (u32 I = 0; I < 8;)
        {
            if (I == Start)
            {
                Text[N++] = ':';
                Text[N++] = ':';
                I += Length;
                continue;
            }
            if (N && Text[N - 1] != ':') Text[N++] = ':';
            u16 Value = Word(Input, I++);
            bool Any = false;
            for (u32 J = 4; J; --J)
            {
                auto Code = (Value >> ((J - 1) * 4)) & 15;
                if (!Any && J > 1 && !Code) continue;
                Text[N++] = static_cast<char>(Code < 10 ? '0' + Code : 'a' + Code - 10);
                Any = true;
            }
        }
        Text[N] = 0;
    }
}
