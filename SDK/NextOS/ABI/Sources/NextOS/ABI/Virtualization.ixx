/*
    NextOS - hardware virtual machine interface
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi::vm
{
    // Calls are bound to the installing process and its current generation.
    // There are no host addresses, VMCS fields or physical capabilities
    // in the user ABI. Page accesses are relative to this guest only.
    enum class Command : u32
    {
        Query, Create, Destroy, LoadFirmware, Seal, RefreshPage, Run,
        ReadPhysical, WritePhysical, ReadLinear, WriteLinear, SetLayout
    };

    enum class Status : u32
    {
        Ok, Denied, Unsupported, Disabled, Owned, NoEPT, NoRealMode, NoTimer,
        Invalid, Busy, Missing, NoMemory, BadAddress, Firmware, Control,
        Enter, Exit, Corrupt, NoAccess, Stale
    };

    enum class Reason : u32
    {
        None, Slice, Port, Memory, Halted, Shutdown, Instruction,
        Exception, InvalidEntry, Unhandled, Paused
    };

    struct Registers
    {
        // Architectural encoding order, including RSP in slot four.
        u64 Gpr[16]{};
        u64 Ip{}, Flags{};
    };

    // The integer aliases of the guest's eight x87 data registers.
    // A store observes all aliases but can only commit their MMX tag state.
    struct Multimedia
    {
        u64 Mm[8]{};
        u32 Index{};
        enum class Change : u32 { None, Load, Store };
        Change Action{};
    };

    struct Event
    {
        Registers Cpu{};
        u64 Address{}, Linear{};
        u64 CsBase{}, DsBase{}, EsBase{}, FsBase{}, GsBase{}, SsBase{};
        u64 Cr0{}, Cr3{}, Cr4{}, Efer{};
        u64 Qualification{};
        u32 Length{}, CodeBits{};
        u8 Bytes[15]{};
        u8 Available{};
        Reason Kind{};
        u32 Code{}, Detail{}, Vector{};
        u64 Serial{}, Pages{}, Exits{}, Clock{};
        u32 Interruptible{}, InterruptPending{};
        u32 StackBits{};
        Multimedia Media{};
    };

    struct Range
    {
        u64 Base{}, Size{};
    };

    inline constexpr u64 PageBytes = 4096;
    inline constexpr u64 TransferBytes = 1u << 20;
    inline constexpr u64 Top = 1ull << 32;
    inline constexpr u64 Alias = 0xf0000;
    inline constexpr u64 AliasBytes = 0x10000;
    inline constexpr u64 MaximumFirmware = 16u << 20;
    inline constexpr u64 Aperture = 0xa0000000ull;
    inline constexpr u32 MaximumRanges = 96;

    // Twelve 16 KiB ranges beginning at C0000h and a single 64 KiB
    // range at F0000h. Each pair selects RAM reads and writes separately.
    struct LegacyDecode
    {
        static constexpr u64 First = 0xc0000;
        static constexpr u64 End = Alias + AliasBytes;
        static constexpr u32 Mask = (1u << 26) - 1;
        static constexpr u32 Read = 1;
        static constexpr u32 Write = 2;

        static constexpr auto Covers(u64 Address) noexcept -> bool
        {
            return Address >= First && Address < End;
        }

        static constexpr auto Access(u32 Routes, u64 Address) noexcept -> u32
        {
            if (!Covers(Address)) return 0;
            auto Index = Address >= Alias ? 12u : static_cast<u32>((Address - First) >> 14);
            return (Routes >> (Index * 2)) & 3u;
        }
    };

    struct Layout
    {
        u64 LowEnd{}, TemporaryBase{}, TemporaryBytes{};
        u32 Count{}, Legacy{};
        Range Regions[MaximumRanges]{};
    };

    struct Hardware
    {
        u32 Revision{}, TimerShift{}, PhysicalBits{}, Reserved{};
        u64 Features{}, MaxRam{}, FreePages{};
    };

    struct Request
    {
        u64 Address{}, Bytes{}, Buffer{};
        u64 Token{};
        u32 Budget{}, Interrupt{};
        u32 Options{}, Reserved{};
    };

    static_assert(sizeof(Registers) == 144);
    static_assert(sizeof(Request) == 48);
}
