#pragma once
// Shared memory protocol between TCKit (UI process) and
// studio-worker.vela (off-thread Sonata JS + VS Code workbench process).
// Freestanding POD only — safe for wasm32, Ring-3 x86-64, and host unit tests.

namespace next::studio::shm {

using u8  = unsigned char;
using u16 = unsigned short;
using u32 = unsigned int;
using u64 = unsigned long long;
using i32 = int;

inline constexpr u32 kMagic      = 0x53545557u; // "STUW"
inline constexpr u32 kVersion    = 1u;
inline constexpr u64 kVmMapKey   = 0x53545544494F3031ull; // "STUDIO01"
inline constexpr u32 kTotalBytes = 16u * 1024u * 1024u;   // 16 MiB demand-paged VMO

inline constexpr u32 kHeaderOffset = 0x000000u;
inline constexpr u32 kHeaderBytes  = 0x001000u; // 4 KiB
inline constexpr u32 kRingOffset   = 0x001000u;
inline constexpr u32 kRingCap      = 128u;
inline constexpr u32 kRingBytes    = kRingCap * 64u; // 8 KiB
inline constexpr u32 kSlot0Offset  = 0x004000u;
inline constexpr u32 kSlot1Offset  = 0x800000u;
inline constexpr u32 kSlotBytes    = 0x7FC000u; // ~8 MiB per display-list slot (cmds + pool + pixel blobs)

inline constexpr u64 kInvalidBlobOffset = 0xFFFFFFFFFFFFFFFFull;
inline constexpr u32 kCmdBytes          = 112u; // matches sonata::display::Cmd

enum class WorkerState : u32 {
    Idle          = 0u,
    Loading       = 1u,
    Ready         = 2u,
    MissingBundle = 3u,
    Error         = 4u,
};

enum class InputKind : u32 {
    None        = 0u,
    Resize      = 1u,
    PointerMove = 2u,
    PointerBtn  = 3u,
    Wheel       = 4u,
    Key         = 5u,
    Text        = 6u,
    Focus       = 7u,
    Retry       = 8u,
};

// Keep in exact lockstep with sonata::display::Cmd (112 bytes).
struct RawCmd {
    u32   op;
    u32   a, b, c;
    float rect[4];
    float c0[4];
    float c1[4];
    float p[4];
    float e[4];
    u64   ptr;            // For Image/Alpha8 in SHM: byte offset into slot blob[], or kInvalidBlobOffset.
    u64   image_revision;
};
static_assert(sizeof(RawCmd) == kCmdBytes);

struct InputEvent {
    u32   kind;      // InputKind
    u32   mods;      // bit0=shift, bit1=ctrl, bit2=alt, bit3=super
    u32   a0;        // Key: vk | PointerBtn: button | Focus: 0/1 | Resize: w | Text: len
    u32   a1;        // Key: scancode | PointerBtn: down(0/1) | Resize: h
    float f0;        // x | wheel dx
    float f1;        // y | wheel dy
    u32   a2;        // Key: down(0/1)
    u32   wheel_seq; // Wheel: sequence echoed in the published frame
    char  utf8[32];  // Text UTF-8 bytes
};
static_assert(sizeof(InputEvent) == 64);

struct Header {
    u32  magic;
    u32  version;
    u32  comp_ready;
    u32  worker_pid;
    u32  worker_state;    // WorkerState
    u32  active_slot;     // 0 or 1 (release-stored by worker after slot write)
    u32  frame_seq;       // monotonic counter bumped when active_slot is updated
    u32  progress_milli;  // 0..1000
    u32  vp_w;
    u32  vp_h;
    u32  load_ms;
    u32  cache_status;    // 0=none/cold, 1=hit, 2=written
    u32  mem_mb;
    u32  live_mb;
    u32  mapped_mb;
    u32  free_pg;
    u32  cmd_count;
    u32  input_head;      // written by compositor
    u32  input_tail;      // written by worker
    u32  bg_rgba_bits[4];
    u32  status_len;
    u32  error_len;
    u32  console_seq;
    u32  console_len;
    u32  ipc_invokes;
    u32  worker_hb_ms;    // monotonic heartbeat updated by worker loop
    u32  reserved[2];
    char status_text[128];
    char error_text[256];
    char console_tail[512];
};
static_assert(sizeof(Header) <= kHeaderBytes);

struct SlotHeader {
    u32 magic;       // kMagic
    u32 seq;         // matches Header::frame_seq at publish time
    u32 cmd_count;
    u32 pool_len;
    u32 blob_len;
    u32 cmds_off;    // relative to slot start, after optional scroll metadata
    u32 pool_off;    // relative to slot start
    u32 blob_off;    // relative to slot start
};
static_assert(sizeof(SlotHeader) == 32);

// Optional extension in the gap before cmds_off. Legacy readers skip it.
struct ScrollInfo {
    u32 ack{}, node{}, generation{}, begin{}, end{};
    float x{}, y{}, offset{}, limit{};
    u32 tag{0x53435231u};
};
static_assert(sizeof(ScrollInfo) == 40);

inline constexpr u32 kMaxSlotPayload = kSlotBytes - static_cast<u32>(sizeof(SlotHeader));

// Offset helpers for SHM header fields accessed via atomic load/store imports.
inline constexpr u32 kOffWorkerState   = 16u;
inline constexpr u32 kOffActiveSlot    = 20u;
inline constexpr u32 kOffFrameSeq      = 24u;
inline constexpr u32 kOffInputHead     = 68u;
inline constexpr u32 kOffInputTail     = 72u;
inline constexpr u32 kOffWorkerHbMs    = 112u;

static_assert(__builtin_offsetof(Header, worker_state) == kOffWorkerState);
static_assert(__builtin_offsetof(Header, active_slot) == kOffActiveSlot);
static_assert(__builtin_offsetof(Header, frame_seq) == kOffFrameSeq);
static_assert(__builtin_offsetof(Header, input_head) == kOffInputHead);
static_assert(__builtin_offsetof(Header, input_tail) == kOffInputTail);
static_assert(__builtin_offsetof(Header, worker_hb_ms) == kOffWorkerHbMs);

[[nodiscard]] constexpr auto slot_offset(u32 slot_idx) noexcept -> u32 {
    return (slot_idx & 1u) ? kSlot1Offset : kSlot0Offset;
}

[[nodiscard]] constexpr auto ring_entry_offset(u32 idx) noexcept -> u32 {
    return kRingOffset + (idx & (kRingCap - 1u)) * static_cast<u32>(sizeof(InputEvent));
}

[[nodiscard]] constexpr auto align_up_4(u32 v) noexcept -> u32 {
    return (v + 3u) & ~3u;
}

// Pure serialization helper used by studio-worker (and host unit tests).
// Packs RawCmd[], UTF-8 pool, and deduplicated Image/Alpha8 pixel blobs into dst[0..dst_cap).
// Returns total bytes written (including SlotHeader), or 0 if cmds/pool don't fit.
inline auto pack_slot(
    u8* dst,
    u32 dst_cap,
    u32 seq,
    RawCmd const* src_cmds,
    u32 cmd_count,
    char const* src_pool,
    u32 pool_len,
    SlotHeader* out_hdr = nullptr,
    ScrollInfo const* scroll = nullptr
) noexcept -> u32 {
    if (!dst || dst_cap < sizeof(SlotHeader)) return 0u;
    if (cmd_count > (kMaxSlotPayload / sizeof(RawCmd))) return 0u;

    u32 const cmds_bytes = cmd_count * static_cast<u32>(sizeof(RawCmd));
    u32 const cmds_off = sizeof(SlotHeader) + (scroll ? sizeof(ScrollInfo) : 0u);
    if (cmds_off + cmds_bytes > dst_cap) return 0u;

    u32 const pool_off = align_up_4(cmds_off + cmds_bytes);
    if (pool_off > dst_cap || pool_len > dst_cap - pool_off) return 0u;

    u32 const blob_off = align_up_4(pool_off + pool_len);
    if (blob_off > dst_cap) return 0u;

    auto* out_cmds = reinterpret_cast<RawCmd*>(dst + cmds_off);
    if (cmd_count > 0u && src_cmds) {
        __builtin_memcpy(out_cmds, src_cmds, cmds_bytes);
    }
    if (pool_len > 0u && src_pool) {
        __builtin_memcpy(dst + pool_off, src_pool, pool_len);
    }

    // Small fixed open-addressed dedup table for repeated icons/glyphs in one frame.
    struct DedupEntry {
        u64 src_ptr;
        u64 rev;
        u32 bytes;
        u32 blob_rel;
    };
    constexpr u32 kDedupCap = 512u;
    DedupEntry dedup[kDedupCap]{};
    u32 blob_len = 0u;

    for (u32 i = 0u; i < cmd_count; ++i) {
        RawCmd& c = out_cmds[i];
        if (c.op != 2u) continue; // sonata::display::Op::Image
        if (c.ptr == 0ull || c.a == 0u || c.b == 0u) {
            c.ptr = kInvalidBlobOffset;
            continue;
        }
        bool const is_a8 = (c.p[3] > 0.5f);
        u32 const stride = c.c ? c.c : c.a;
        u64 const row_bytes = is_a8 ? static_cast<u64>(stride) : static_cast<u64>(stride) * 4ull;
        u64 const total64 = row_bytes * static_cast<u64>(c.b);
        if (total64 == 0ull || total64 > (kSlotBytes / 2u)) {
            c.ptr = kInvalidBlobOffset;
            continue;
        }
        u32 const total = static_cast<u32>(total64);
        u64 const src_ptr = c.ptr;
        u64 const rev = c.image_revision;

        // Check dedup table
        u32 h = static_cast<u32>((src_ptr ^ (src_ptr >> 17) ^ (rev * 0x9E3779B97F4A7C15ull)) & (kDedupCap - 1u));
        bool found = false;
        u32 rel = 0u;
        for (u32 probe = 0u; probe < 16u; ++probe) {
            DedupEntry const& e = dedup[(h + probe) & (kDedupCap - 1u)];
            if (e.src_ptr == 0ull) break;
            if (e.src_ptr == src_ptr && e.rev == rev && e.bytes == total) {
                found = true;
                rel = e.blob_rel;
                break;
            }
        }
        if (found) {
            c.ptr = static_cast<u64>(rel);
            continue;
        }

        u32 const aligned_off = align_up_4(blob_len);
        if (blob_off + aligned_off > dst_cap || total > dst_cap - (blob_off + aligned_off)) {
            c.ptr = kInvalidBlobOffset;
            continue;
        }
        __builtin_memcpy(dst + blob_off + aligned_off,
                         reinterpret_cast<void const*>(static_cast<__SIZE_TYPE__>(src_ptr)),
                         total);
        blob_len = aligned_off + total;
        c.ptr = static_cast<u64>(aligned_off);

        for (u32 probe = 0u; probe < 16u; ++probe) {
            DedupEntry& e = dedup[(h + probe) & (kDedupCap - 1u)];
            if (e.src_ptr == 0ull) {
                e.src_ptr = src_ptr;
                e.rev = rev;
                e.bytes = total;
                e.blob_rel = aligned_off;
                break;
            }
        }
    }

    SlotHeader hdr{};
    hdr.magic = kMagic;
    hdr.seq = seq;
    hdr.cmd_count = cmd_count;
    hdr.pool_len = pool_len;
    hdr.blob_len = blob_len;
    hdr.cmds_off = cmds_off;
    hdr.pool_off = pool_off;
    hdr.blob_off = blob_off;
    __builtin_memcpy(dst, &hdr, sizeof(hdr));
    if (scroll) __builtin_memcpy(dst + sizeof(hdr), scroll, sizeof(*scroll));
    if (out_hdr) *out_hdr = hdr;
    return blob_off + blob_len;
}

// Validates a SlotHeader inside a local buffer of size `buf_len`.
[[nodiscard]] inline auto validate_slot(u8 const* buf, u32 buf_len, SlotHeader& out_hdr) noexcept -> bool {
    if (!buf || buf_len < sizeof(SlotHeader)) return false;
    __builtin_memcpy(&out_hdr, buf, sizeof(SlotHeader));
    if (out_hdr.magic != kMagic) return false;
    if (out_hdr.cmds_off % alignof(RawCmd) || out_hdr.cmds_off < sizeof(SlotHeader) || out_hdr.cmds_off > buf_len) return false;
    if (out_hdr.cmd_count > (buf_len - out_hdr.cmds_off) / static_cast<u32>(sizeof(RawCmd))) return false;
    if (out_hdr.pool_off > buf_len || out_hdr.pool_len > buf_len - out_hdr.pool_off) return false;
    if (out_hdr.blob_off > buf_len || out_hdr.blob_len > buf_len - out_hdr.blob_off) return false;
    return true;
}

} // namespace next::studio::shm
