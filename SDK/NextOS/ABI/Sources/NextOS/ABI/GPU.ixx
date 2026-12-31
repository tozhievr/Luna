/*
    NextOS - ABI
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi
{
// Common bound for a scanout plane, an UMA image and a render target.
// Equal limits let the adapter sample the original allocation at 4K.
inline constexpr u64 GpuSurfaceBytes = 32ull << 20;

[[nodiscard]] constexpr bool CompatibleGpuMap(u8 Cache, u32 Flags) noexcept
{
    if (Cache > 2 || Flags > 2) return false;
    return !Flags || (Flags == 1 && Cache == 1) || (Flags == 2 && Cache == 0);
}

// Output rectangles use pixel units. All addresses are virtual
// addresses in the issuing process. The driver constructs GPU mappings.
enum class GpuPassKind : u32 { Field = 1, SourceOver = 2 };

struct GpuPass
{
    u64 Epoch{};
    u64 Program{};
    u64 Source{};
    u64 Backdrop{};
    u64 Destination{};
    GpuPassKind Kind{};
    u32 ProgramBytes{};
    u32 Width{};
    u32 Height{};
    u32 Left{};
    u32 Top{};
    u32 Columns{};
    u32 Rows{};
    u32 SourcePitch{};
    u32 OutputPitch{};
    float Time{};
    u32 Reserved{};

    static constexpr bool Surface(u64 Base, u32 Pitch, u32 W, u32 H,
                                  u64 UserLimit) noexcept
    {
        if (!Base || (Base & 3) || Pitch < W || Pitch > 65536 || !W || !H ||
            W > 16384 || H > 16384 || Base >= UserLimit) return false;
        u64 Bytes = (u64(H - 1) * Pitch + W) * 4;
        return Bytes <= GpuSurfaceBytes && Bytes <= UserLimit - Base;
    }

    constexpr u64 Extent(u32 Pitch) const noexcept
    {
        return (u64(Height - 1) * Pitch + Width) * 4;
    }

    // Distinct base addresses can still alias the next upload strip.
    // Compare the distance to avoid wrapping a pointer near the VA limit.
    constexpr bool Separate(u64 Base, u64 Size) const noexcept
    {
        return Base < Destination ? Size <= Destination - Base :
                                  Extent(OutputPitch) <= Base - Destination;
    }

    constexpr bool Valid(u64 UserLimit, u32 IRSize) const noexcept
    {
        if (Reserved || !Epoch || !Columns || !Rows || Columns > Width || Rows > Height ||
            Left > Width - Columns || Top > Height - Rows ||
            !Surface(Destination, OutputPitch, Width, Height, UserLimit)) return false;
        if (Kind == GpuPassKind::Field)
            return Program && !(Program & 3) && Program < UserLimit && Separate(Program, IRSize) &&
                   ProgramBytes == IRSize && IRSize <= UserLimit - Program &&
                   !Source && !Backdrop && !SourcePitch;
        return Kind == GpuPassKind::SourceOver && !Program && !ProgramBytes &&
               Surface(Source, SourcePitch, Width, Height, UserLimit) &&
               Surface(Backdrop, SourcePitch, Width, Height, UserLimit) &&
               Separate(Source, Extent(SourcePitch)) && Separate(Backdrop, Extent(SourcePitch));
    }
};
static_assert(sizeof(GpuPass) == 88);

struct GpuBoInfo {
    u32 handle{};
    u32 usage{};
    u64 size{};
    u64 alloc_bytes{};
    u32 pitch{};
    u8  tiling{};
    u8  cache{};
    u16 flags{};
    u64 ggtt_va{};
    u64 ppgtt_va{};
    u64 cpu_va{};
    u64 phys_addr{};
};
static_assert(sizeof(GpuBoInfo) == 64u);

struct GpuSubmitDesc {
    u32 ctx_id{};
    u32 batch_bo{};
    u32 batch_offset{};
    u32 batch_dwords{};
    u8  engine{};
    u8  use_ppgtt{};
    u8  is_compute{};
    u8  flags{};
    u32 pad0{};
    u64 wait_fence{};
    u64 out_fence{};
    u32 surf_state_bo{};
    u32 sampler_state_bo{};
    u32 isa_bo{};
    u32 reserved{};
    u64 indirect_va{};
};
static_assert(sizeof(GpuSubmitDesc) == 64u);

struct GpuFlipDesc {
    u32 plane_idx{};   // 0=primary (1_A), 1=overlay (2_A), 2=sprite (3_A), 3=cursor
    u32 bo_handle{};
    u32 width{};
    u32 height{};
    u32 pitch{};
    u32 format{};      // 0=BGRX8888, 1=RGBX8888
    u32 flags{};       // bit0=async, bit1=disable_plane, bits[15:8]=alpha/dst packed
    u32 reserved{};
    u64 wait_fence{};
    u64 deadline_ns{};
};
static_assert(sizeof(GpuFlipDesc) == 48u);
}
