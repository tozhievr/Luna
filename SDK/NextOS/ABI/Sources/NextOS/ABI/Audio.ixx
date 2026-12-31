/*
    NextOS - Physical audio routes
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi
{
    // Persistent NextState values. AudioCommand::Output takes mode + 1.
    // Zero in the syscall is always a side-effect-free query.
    namespace AudioMode
    {
        inline constexpr u32 Automatic = 0;
        inline constexpr u32 Usb = 1;
        inline constexpr u32 Hda = 2;
        inline constexpr u32 Main = 3;
        inline constexpr u32 Headphones = 4;
        inline constexpr u32 Count = 5;
    }

    // AudioOutput.Reserved is a tagged byte, keeping the object compatible
    // with existing clients. A missing endpoint in Phase::Failed carries
    // an issue, never a pin bitmap or a physical device identifier.
    enum class AudioIssue : u8
    {
        Unknown, Controller, Reset, NoCodec, NoReply, NoRoute, Memory,
        Dma, Power, Amplifier, Eapd, Pin, Format, Stream, Usb, Repeated
    };

    // A zero byte is also valid for older kernels and USB-only outputs.
    namespace AudioPins
    {
        inline constexpr u8 Main = 1;
        inline constexpr u8 Speaker = 2;
        inline constexpr u8 Jack = 4;
        inline constexpr u8 Detect = 8;
        inline constexpr u8 Inserted = 16;
        inline constexpr u8 ToJack = 32;
        inline constexpr u8 Eapd = 64;
        inline constexpr u8 SenseLost = 128;
    }
}
