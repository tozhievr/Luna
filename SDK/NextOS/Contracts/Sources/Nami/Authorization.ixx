/*
    NextOS - Nami · private loopback sign-in
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::nami::authorization
{
    using namespace next::abi;

    inline constexpr u32 MaximumQuery = 4096;
    inline constexpr u64 Lifetime = 600'000'000'000ull;
    inline constexpr char Path[] = "/auth/callback";
    inline constexpr char Prefix[] = "GET /auth/callback?";

    // Only route the exact pathname, including the query delimiter.
    // A high port alone must not redirect an ordinary browser request.
    inline bool IsCallback(const u8* Bytes, u32 Count) noexcept
    {
        if (!Bytes || Count < sizeof(Path)) return false;
        for (u32 I = 0; I + 1 < sizeof(Path); ++I)
            if (Bytes[I] != u8(Path[I])) return false;
        return Bytes[sizeof(Path) - 1] == '?';
    }

    struct Start
    {
        u8 Host[16]{};
        u8 State[32]{};
        u8 Nonce[32]{};
        u8 Verifier[32]{};
        u16 Port{};
    };

    inline char Digit(u8 Value) noexcept
    {
        return "0123456789abcdef"[Value & 15];
    }

    // The listener stores only the query from the request line. A host
    // header, cookie or form body can never supply the returned state.
    // The provider issues the code. The app issued this opaque hex state.
    struct Callback
    {
        char Query[MaximumQuery]{};
        u32 Size{};

        [[nodiscard]] bool Receive(const u8* Bytes, u32 Count, const u8* State) noexcept
        {
            constexpr u32 Begin = sizeof(Prefix) - 1;
            if (Size || !Bytes || !State || Count <= Begin) return false;
            for (u32 I = 0; I < Begin; ++I)
                if (Bytes[I] != u8(Prefix[I])) return false;
            u32 End = Begin;
            while (End < Count && Bytes[End] != ' ')
            {
                if (Bytes[End] <= 32 || Bytes[End] > 126 || Bytes[End] == '#' ||
                    End - Begin >= MaximumQuery) return false;
                ++End;
            }
            constexpr char Version[] = " HTTP/1.1\r\n";
            if (Count - End < sizeof(Version) - 1) return false;
            for (u32 I = 0; I < sizeof(Version) - 1; ++I)
                if (Bytes[End + I] != u8(Version[I])) return false;

            bool Bound = false;
            for (u32 I = Begin; I < End;)
            {
                u32 Last = I;
                while (Last < End && Bytes[Last] != '&') ++Last;
                if (Last == I) return false;
                if (Last - I >= 6 && Bytes[I] == 's' && Bytes[I + 1] == 't' &&
                    Bytes[I + 2] == 'a' && Bytes[I + 3] == 't' && Bytes[I + 4] == 'e' &&
                    Bytes[I + 5] == '=')
                {
                    if (Bound || Last - I != 70) return false;
                    unsigned Difference = 0;
                    for (u32 J = 0; J < 32; ++J)
                    {
                        Difference |= Bytes[I + 6 + J * 2] ^ Digit(State[J] >> 4);
                        Difference |= Bytes[I + 7 + J * 2] ^ Digit(State[J]);
                    }
                    if (Difference) return false;
                    Bound = true;
                }
                I = Last + 1;
            }
            if (!Bound || Bytes[End - 1] == '&') return false;
            Size = End - Begin;
            __builtin_memcpy(Query, Bytes + Begin, Size);
            return true;
        }
    };

    static_assert(sizeof(Start) == 114);
    static_assert(sizeof(Callback) == MaximumQuery + 4);
}
