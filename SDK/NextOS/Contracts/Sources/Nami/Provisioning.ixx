/*
    NextOS - Nami · private VPN provisioning
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/


import NextOS.ABI.Types;

export namespace next::nami::provisioning
{
    using namespace next::abi;

    // The identifier correlates a browser tab and the requesting panel.
    // It conveys no authority outside the signed owner's desktop.
    enum class Operation : u32 { Begin = 1, Attach, Paste, Deliver, Poll, Take, Cancel };
    enum class Phase : u8 { None, Opening, Ready, Issued, Downloaded };
    struct Request
    {
        Operation Action{};
        u32 Reserved{};
        u64 Ticket{};
    };

    static_assert(sizeof(Request) == 16);
    inline constexpr usize KeyLimit = 4096;
    inline constexpr usize ProfileLimit = 16384 - sizeof("NEXTOS_VPN_PROFILE ");
    inline constexpr u64 Lifetime = 600'000'000'000ull;
    inline constexpr usize TicketSize = 16;

    inline void Encode(u64 Ticket, char* Text)
    {
        constexpr char Digits[] = "0123456789abcdef";
        for (usize I = 0; I < TicketSize; ++I)
        {
            Text[TicketSize - I - 1] = Digits[Ticket & 15];
            Ticket >>= 4;
        }
    }

    inline u64 Decode(char const* Text, usize Length)
    {
        if (!Text || Length != TicketSize) return 0;
        u64 Result{};
        for (usize I = 0; I < TicketSize; ++I)
        {
            char C = Text[I];
            if (C >= '0' && C <= '9') Result = Result * 16 + (C - '0');
            else if (C >= 'a' && C <= 'f') Result = Result * 16 + (C - 'a' + 10);
            else return 0;
        }
        return Result;
    }
}
