/*
    NextOS - Abi
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi {

inline constexpr PhysAddr kFbPhysBase   = 0xE0000000ull;
inline constexpr u64      kFbMaxBytes   = 2560ull * 1440ull * 4ull;
inline constexpr PhysAddr kLegacyMmio   = 0xFF000000ull;

enum class ScanoutSubOp : u16 {
    Acquire        = 1u,
    Flip           = 2u,
    Release        = 3u,
    ReadInput      = 4u,
    Reacquire      = 5u,
    QueryCaps      = 6u,
    WaitFlip       = 7u,
    QueryGpuPolicy = 8u,
    ReportGpuFault = 9u,
    // Slot 10 is retired. Work submission always carries a descriptor.
    PowerAction    = 11u,
    SetCursor      = 12u,
    GpuCtxCreate   = 13u,
    GpuCtxDestroy  = 14u,
    GpuBoAlloc     = 15u,
    GpuBoMap       = 16u,
    GpuBoFree      = 17u,
    GpuSubmitBatch = 18u,
    GpuFenceWait   = 19u,
    GpuFlipPlane   = 20u,
    GpuBoMapUser   = 21u,
    ReportXeSurface = 22u,
    MapXeBackBuffer = 23u,
    GpuPass        = 24u,
};

// Only the owner of scanout can publish the outcome of a compositor pass.
enum class XeSurfaceResult : u8 {
    Inactive = 0, Context = 1, Allocation = 2, Mapping = 3, Submit = 4,
    Wait = 5, Pixels = 6, Ready = 7, Presented = 8, Scanout = 9,
    Opaque = 10 // Confirmed Xe presentation with CPU source-over.
};

enum class LegacyReg : u32 {
    SerialTx    = 0x00u,
    SerialRx    = 0x04u,
    KbdData     = 0x10u,
    KbdCount    = 0x14u,
    MouseX      = 0x20u,
    MouseY      = 0x24u,
    MouseBtn    = 0x28u,
    MouseWheel  = 0x2Cu,
    TimeLo      = 0x30u,
    TimeHi      = 0x34u,
    FbWidth     = 0x40u,
    FbHeight    = 0x44u,
    FbPitch     = 0x48u,
    RamSizeMb   = 0x50u,
    FbGen       = 0x58u,
    Power       = 0x60u,
    VgpuCaps    = 0x70u,
    VgpuAddrLo  = 0x74u,
    VgpuAddrHi  = 0x78u,
    VgpuLen     = 0x7Cu,
    VgpuDoorbell= 0x80u,
    VgpuFence   = 0x84u,
    DiskLba     = 0x100u,
    DiskLbaHi   = 0x104u,
    DiskAddr    = 0x108u,
    DiskCount   = 0x10Cu,
    DiskCmd     = 0x110u,
    DiskStatus  = 0x114u,
    DiskSectors = 0x118u,
};

struct KeyEvent {
    u32  scancode{};
    char utf8[4]{};
    bool down{};
    bool ctrl{};
    bool shift{};
    bool alt{};
};

struct PointerEvent {
    i32  x{};
    i32  y{};
    u8   buttons{};
    i8   wheel{};
    bool down{};
    bool up{};
};

} // namespace next::abi
