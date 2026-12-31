/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::vela {

using u8    = next::abi::u8;
using u16   = next::abi::u16;
using u32   = next::abi::u32;
using u64   = next::abi::u64;
using i8    = next::abi::i8;
using i16   = next::abi::i16;
using i32   = next::abi::i32;
using i64   = next::abi::i64;
using usize = next::abi::usize;
using isize = next::abi::isize;

// ============================================================================
// Constants (RFC-0004 v1.0-draft)
// ============================================================================

inline constexpr u8 kVelaMagic[8] = { 0x56u, 0x45u, 0x4cu, 0x41u, 0x0du, 0x0au, 0x1au, 0x0au }; // VELA\r\n\x1a\n
inline constexpr u8 kLumaMagic[8] = { 0x4cu, 0x55u, 0x4du, 0x41u, 0x0du, 0x0au, 0x1au, 0x0au }; // LUMA\r\n\x1a\n
inline constexpr u8 kSailMagic[8] = { 0x53u, 0x41u, 0x49u, 0x4cu, 0x0du, 0x0au, 0x1au, 0x0au }; // SAIL\r\n\x1a\n

inline constexpr u8 kSailDomain[14] = {
    'N','e','x','t','O','S','.','S','a','i','l','.','1', 0x00u
};
inline constexpr u8 kModuleDomain[16] = {
    'N','e','x','t','O','S','.','M','o','d','u','l','e','.','1', 0x00u
};
inline constexpr u8 kContractDomain[18] = {
    'N','e','x','t','O','S','.','C','o','n','t','r','a','c','t','.','1', 0x00u
};

inline constexpr u16 kFormatMajor = 1u;
inline constexpr u16 kFormatMinor = 0u;
inline constexpr u8  kAbiV1       = 1u;

inline constexpr u64 kPage4K       = 4096ull;
inline constexpr u64 kPage16K      = 16384ull;
inline constexpr u8  kPageShift4K  = 12u;
inline constexpr u8  kPageShift16K = 14u;

inline constexpr u32 kAbsentIndexU32 = 0xffffffffu;

// Packed binary record sizes (bytes).
inline constexpr u64 kVelaHeaderBytes   = 160ull;
inline constexpr u64 kDirEntryBytes     = 32ull;
inline constexpr u64 kMapEntryBytes     = 40ull;
inline constexpr u64 kNeedEntryBytes    = 80ull;
inline constexpr u64 kTakeEntryBytes    = 48ull;
inline constexpr u64 kGiveEntryBytes    = 80ull;
inline constexpr u64 kAskEntryBytes     = 40ull;
inline constexpr u64 kWarmEntryBytes    = 16ull;
inline constexpr u64 kNamesEntryBytes   = 1ull;
inline constexpr u64 kDebugEntryBytes   = 1ull;

inline constexpr u64 kLaunchV1Bytes     = 96ull;
inline constexpr u64 kImportSlotBytes   = 32ull;
inline constexpr u64 kCallV1Bytes       = 96ull;
inline constexpr u64 kFrameV1Bytes      = 128ull;
inline constexpr u64 kGateHeaderBytes   = 32ull;
inline constexpr u64 kCompletionV1Bytes = 48ull;

inline constexpr u64 kLumaHeaderBytes   = 80ull;
inline constexpr u64 kLumaDirEntryBytes = 32ull;
inline constexpr u64 kLumaFuncBytes     = 24ull;
inline constexpr u64 kLumaLineBytes     = 24ull;
inline constexpr u64 kLumaUnwindBytes   = 24ull;

inline constexpr u64 kSailHeaderBytes   = 32ull;
inline constexpr u64 kSailSigBytes      = 96ull;
inline constexpr u64 kSailPrefixBytes   = 128ull; // 32B header + 96B signature

// Format & runtime limits.
inline constexpr u64 kMaxImageBytes          = 8ull << 30;
inline constexpr u64 kMaxSpanBytes           = 64ull << 30;
inline constexpr u64 kMaxHotEndBytes         = 16ull << 20;
inline constexpr u64 kMaxDirCount            = 64ull;
inline constexpr u64 kMaxMapCount            = 64ull;
inline constexpr u64 kMaxNeedCount           = 256ull;
inline constexpr u64 kMaxTakeCount           = 65536ull;
inline constexpr u64 kMaxGiveCount           = 65536ull;
inline constexpr u64 kMaxNamesBytes          = 4ull << 20;
inline constexpr u64 kMaxWarmCount           = 128ull;
inline constexpr u64 kMaxDebugBytes          = 1ull << 30;
inline constexpr u64 kMaxSymbolNameBytes     = 127ull;

inline constexpr u64 kMinVelaStackBytes      = 64ull << 10;
inline constexpr u64 kMaxVelaStackBytes      = 64ull << 20;
inline constexpr u64 kMinRayStackBytes       = 16ull << 10;
inline constexpr u64 kMaxRayStackBytes       = 64ull << 20;
inline constexpr u8  kMinAlignLog2           = 4u;

inline constexpr u64 kMaxGraphRays           = 256ull;
inline constexpr u64 kMaxGraphDepth          = 16ull;
inline constexpr u64 kMaxGraphImports        = 262144ull;
inline constexpr u64 kMaxMetaTablesBytes     = 64ull << 20;

inline constexpr u64 kMaxArgsBytes           = 64ull << 10;
inline constexpr u32 kMaxArgsCount           = 256u;
inline constexpr u64 kMaxCallIoBytes         = 64ull << 20;
inline constexpr u64 kDefaultWarmBudgetBytes = 256ull << 10;

inline constexpr u32 kMaxGatePayloadBytes    = 4096u;
inline constexpr u32 kMaxPendingGateOps      = 64u;

inline constexpr u64 kMaxLumaTotalBytes      = 1ull << 30;
inline constexpr u64 kMaxLumaDirCount        = 64ull;
inline constexpr u64 kMaxLumaStrBytes        = 4096ull;
inline constexpr u32 kMaxUnwindFrames        = 256u;

inline constexpr u64 kMaxSailEntries         = 65536ull;
inline constexpr u64 kMaxSailIndexBytes      = 16ull << 20;
inline constexpr u64 kMaxSailFileBytes       = 8ull << 30;
inline constexpr u64 kMaxSailTotalBytes      = 64ull << 30;
inline constexpr u64 kMaxSailPathBytes       = 768ull;
inline constexpr u64 kMaxSailComponentBytes  = 120ull;

inline constexpr u64 kMaxManifestBytes       = 256ull << 10;
inline constexpr u64 kMaxCapLinkBytes        = 4096ull;
inline constexpr u32 kMaxJsonDepth           = 16u;
inline constexpr u32 kMaxRequests            = 256u;
inline constexpr u32 kMaxContractFields      = 64u;
inline constexpr u32 kMaxNameScalars         = 80u;
inline constexpr u32 kMaxReasonScalars       = 320u;
inline constexpr u32 kMaxLabelScalars        = 128u;

inline constexpr u32 kHeaderFlagDirectOk     = 1u << 0;
inline constexpr u16 kDirFlagRequired        = 1u << 0;

inline constexpr u64 kCpuX86Avx2             = 1ull << 0;
inline constexpr u64 kCpuX86Fma              = 1ull << 1;
inline constexpr u64 kCpuArmCrc32            = 1ull << 0;
inline constexpr u64 kCpuArmLse              = 1ull << 1;
inline constexpr u64 kCpuKnownMask           = 0x3ull;

inline constexpr u32 kContractErrMin         = 0x10000u;
inline constexpr u32 kContractErrMax         = 0x7fffffffu;

inline constexpr i32 kUnwindPreserveOrX30    = -2147483647 - 1; // INT32_MIN

// ============================================================================
// Enumerations (RFC-0004 §§4, 5, 6, 8, 9, 11.1)
// ============================================================================

enum class LoadError : u32 {
    Ok                   = 0u,
    E_FORMAT_VERSION     = 1u,
    E_BOUNDS             = 2u,
    E_REQUIRED           = 3u,
    E_LAYOUT             = 4u,
    E_IDENTITY           = 5u,
    E_TARGET             = 6u,
    E_IMPORT             = 7u,
    E_CONTRACT           = 8u,
    E_GRAPH              = 9u,
    E_DOMAIN_UNAVAILABLE = 10u,
    E_QUOTA              = 11u,
    E_PRIVATE_OFFLINE    = 12u,
    E_REVOKED_BUILD      = 13u,
    E_NOSPACE            = 14u,
    E_POLICY             = 15u,
    E_IO                 = 16u,
};

enum class CallStatus : u32 {
    Ok          = 0u,
    E_BUFFER    = 1u,
    E_INPUT     = 2u,
    E_STATE     = 3u,
    E_CANCELLED = 4u,
    E_FAULT     = 5u,
    E_STACK     = 6u,
    E_BUDGET    = 7u,
    E_BUSY      = 8u,
    E_SCOPE     = 9u,
};

enum class CompletionStatus : u32 {
    Ok          = 0u,
    E_DENIED    = 1u,
    E_CANCELLED = 2u,
    E_REVOKED   = 3u,
    E_EXPIRED   = 4u,
    E_STALE     = 5u,
    E_NOENT     = 6u,
    E_SCOPE     = 7u,
    E_OFFLINE   = 8u,
    E_BUSY      = 9u,
    E_POLICY    = 10u,
};

enum class GateStatus : u32 {
    Accepted     = 0u,
    InvalidBlock = 1u,
    QueueBusy    = 2u,
    UnknownOp    = 3u,
};

enum class GateOp : u16 {
    Request        = 1u,
    Activate       = 2u,
    Revoke         = 3u,
    CloseHandle    = 4u,
    Cancel         = 5u,
    TakeCompletion = 6u,
    ListGrants     = 7u,
};

enum class RightBit : u32 {
    Stat     = 0u,
    Read     = 1u,
    Write    = 2u,
    Truncate = 3u,
    List     = 4u,
    Traverse = 5u,
    Create   = 6u,
    Delete   = 7u,
    Rename   = 8u,
    Connect  = 9u,
    Capture  = 10u,
    Play     = 11u,
    Call     = 12u,
};

[[nodiscard]] constexpr auto right_mask(RightBit bit) noexcept -> u64 {
    return 1ull << static_cast<u32>(bit);
}

inline constexpr u64 kAllValidRightsMask = (1ull << 13) - 1ull;

enum class ImageKind : u8 {
    Vela = 1u,
    Ray  = 2u,
};

enum class Isa : u8 {
    X86_64 = 1u,
    Arm64  = 2u,
};

enum class DirType : u16 {
    Map   = 1u,
    Need  = 2u,
    Take  = 3u,
    Give  = 4u,
    Names = 5u,
    Ask   = 6u,
    Warm  = 7u,
    Debug = 8u,
};

enum class MapClass : u8 {
    Rx     = 1u,
    R      = 2u,
    RwCow  = 3u,
    RwZero = 4u,
};

enum class CallMode : u32 {
    Isolated = 1u,
    Direct   = 2u,
};

enum class Lifetime : u32 {
    Once       = 1u,
    Session    = 2u,
    Persistent = 3u,
};

enum class LumaKind : u32 {
    Str             = 1u,
    Func            = 2u,
    Line            = 3u,
    Unwind          = 4u,
    SourceMap       = 5u,
    DwarfInfo       = 16u,
    DwarfAbbrev     = 17u,
    DwarfStr        = 18u,
    DwarfLine       = 19u,
    DwarfLineStr    = 20u,
    DwarfAddr       = 21u,
    DwarfStrOffsets = 22u,
    DwarfRngLists   = 23u,
    DwarfLocLists   = 24u,
    DwarfFrame      = 25u,
};

enum class Stage : u32 {
    None     = 0u,
    Header   = 1u,
    Dir      = 2u,
    Table    = 3u,
    Map      = 4u,
    Names    = 5u,
    Need     = 6u,
    Take     = 7u,
    Give     = 8u,
    Ask      = 9u,
    Warm     = 10u,
    Identity = 11u,
    Target   = 12u,
    Bind     = 13u,
    Window   = 14u,
    Luma     = 15u,
    Sail     = 16u,
    Json     = 17u,
};

[[nodiscard]] constexpr auto load_error_name(LoadError err) noexcept -> char const* {
    switch (err) {
        case LoadError::Ok:                   return "OK";
        case LoadError::E_FORMAT_VERSION:     return "E_FORMAT_VERSION";
        case LoadError::E_BOUNDS:             return "E_BOUNDS";
        case LoadError::E_REQUIRED:           return "E_REQUIRED";
        case LoadError::E_LAYOUT:             return "E_LAYOUT";
        case LoadError::E_IDENTITY:           return "E_IDENTITY";
        case LoadError::E_TARGET:             return "E_TARGET";
        case LoadError::E_IMPORT:             return "E_IMPORT";
        case LoadError::E_CONTRACT:           return "E_CONTRACT";
        case LoadError::E_GRAPH:              return "E_GRAPH";
        case LoadError::E_DOMAIN_UNAVAILABLE: return "E_DOMAIN_UNAVAILABLE";
        case LoadError::E_QUOTA:              return "E_QUOTA";
        case LoadError::E_PRIVATE_OFFLINE:    return "E_PRIVATE_OFFLINE";
        case LoadError::E_REVOKED_BUILD:      return "E_REVOKED_BUILD";
        case LoadError::E_NOSPACE:            return "E_NOSPACE";
        case LoadError::E_POLICY:             return "E_POLICY";
        case LoadError::E_IO:                 return "E_IO";
    }
    return "E_UNKNOWN";
}

[[nodiscard]] constexpr auto call_status_name(CallStatus st) noexcept -> char const* {
    switch (st) {
        case CallStatus::Ok:          return "OK";
        case CallStatus::E_BUFFER:    return "E_BUFFER";
        case CallStatus::E_INPUT:     return "E_INPUT";
        case CallStatus::E_STATE:     return "E_STATE";
        case CallStatus::E_CANCELLED: return "E_CANCELLED";
        case CallStatus::E_FAULT:     return "E_FAULT";
        case CallStatus::E_STACK:     return "E_STACK";
        case CallStatus::E_BUDGET:    return "E_BUDGET";
        case CallStatus::E_BUSY:      return "E_BUSY";
        case CallStatus::E_SCOPE:     return "E_SCOPE";
    }
    return "E_FAULT";
}

[[nodiscard]] constexpr auto completion_status_name(CompletionStatus st) noexcept -> char const* {
    switch (st) {
        case CompletionStatus::Ok:          return "OK";
        case CompletionStatus::E_DENIED:    return "E_DENIED";
        case CompletionStatus::E_CANCELLED: return "E_CANCELLED";
        case CompletionStatus::E_REVOKED:   return "E_REVOKED";
        case CompletionStatus::E_EXPIRED:   return "E_EXPIRED";
        case CompletionStatus::E_STALE:     return "E_STALE";
        case CompletionStatus::E_NOENT:     return "E_NOENT";
        case CompletionStatus::E_SCOPE:     return "E_SCOPE";
        case CompletionStatus::E_OFFLINE:   return "E_OFFLINE";
        case CompletionStatus::E_BUSY:      return "E_BUSY";
        case CompletionStatus::E_POLICY:    return "E_POLICY";
    }
    return "E_UNKNOWN";
}

// ============================================================================
// Freestanding Buffer / Value Types (Zero Heap)
// ============================================================================

struct ByteSlice {
    u8 const* data{nullptr};
    usize     size{0u};

    [[nodiscard]] constexpr auto empty() const noexcept -> bool { return size == 0u; }
    [[nodiscard]] constexpr auto operator[](usize i) const noexcept -> u8 { return data[i]; }
    [[nodiscard]] constexpr auto sub(usize off, usize len) const noexcept -> ByteSlice {
        if (off > size || len > size - off) return {};
        return { data + off, len };
    }
};

struct MutByteSlice {
    u8*   data{nullptr};
    usize size{0u};

    [[nodiscard]] constexpr auto empty() const noexcept -> bool { return size == 0u; }
    [[nodiscard]] constexpr auto as_const() const noexcept -> ByteSlice { return { data, size }; }
};

struct StrView {
    char const* data{nullptr};
    usize       size{0u};

    [[nodiscard]] constexpr auto empty() const noexcept -> bool { return size == 0u; }
    [[nodiscard]] constexpr auto operator[](usize i) const noexcept -> char { return data[i]; }
    [[nodiscard]] constexpr auto sub(usize off, usize len) const noexcept -> StrView {
        if (off > size || len > size - off) return {};
        return { data + off, len };
    }
};

[[nodiscard]] constexpr auto str_from_cstr(char const* s) noexcept -> StrView {
    if (!s) return {};
    usize n = 0u;
    while (s[n] != '\0') ++n;
    return { s, n };
}

[[nodiscard]] constexpr auto str_eq(StrView a, StrView b) noexcept -> bool {
    if (a.size != b.size) return false;
    for (usize i = 0u; i < a.size; ++i) {
        if (a.data[i] != b.data[i]) return false;
    }
    return true;
}

[[nodiscard]] constexpr auto str_eq(StrView a, char const* b) noexcept -> bool {
    return str_eq(a, str_from_cstr(b));
}

[[nodiscard]] constexpr auto str_cmp(StrView a, StrView b) noexcept -> int {
    usize const n = a.size < b.size ? a.size : b.size;
    for (usize i = 0u; i < n; ++i) {
        u8 const ca = static_cast<u8>(a.data[i]);
        u8 const cb = static_cast<u8>(b.data[i]);
        if (ca < cb) return -1;
        if (ca > cb) return 1;
    }
    if (a.size < b.size) return -1;
    if (a.size > b.size) return 1;
    return 0;
}

[[nodiscard]] constexpr auto str_starts_with(StrView s, StrView prefix) noexcept -> bool {
    if (prefix.size > s.size) return false;
    for (usize i = 0u; i < prefix.size; ++i) {
        if (s.data[i] != prefix.data[i]) return false;
    }
    return true;
}

[[nodiscard]] constexpr auto str_ends_with(StrView s, StrView suffix) noexcept -> bool {
    if (suffix.size > s.size) return false;
    usize const off = s.size - suffix.size;
    for (usize i = 0u; i < suffix.size; ++i) {
        if (s.data[off + i] != suffix.data[i]) return false;
    }
    return true;
}

[[nodiscard]] inline auto str_as_bytes(StrView s) noexcept -> ByteSlice {
    return { reinterpret_cast<u8 const*>(s.data), s.size };
}

struct Digest32 {
    u8 bytes[32]{};

    [[nodiscard]] constexpr auto is_zero() const noexcept -> bool {
        u8 acc = 0u;
        for (usize i = 0u; i < 32u; ++i) acc |= bytes[i];
        return acc == 0u;
    }
};

[[nodiscard]] constexpr auto digest_cmp(Digest32 const& a, Digest32 const& b) noexcept -> int {
    for (usize i = 0u; i < 32u; ++i) {
        if (a.bytes[i] < b.bytes[i]) return -1;
        if (a.bytes[i] > b.bytes[i]) return 1;
    }
    return 0;
}

[[nodiscard]] constexpr auto digest_eq(Digest32 const& a, Digest32 const& b) noexcept -> bool {
    u8 diff = 0u;
    for (usize i = 0u; i < 32u; ++i) diff |= static_cast<u8>(a.bytes[i] ^ b.bytes[i]);
    return diff == 0u;
}

struct Sig64 {
    u8 bytes[64]{};
};

struct Id16 {
    u8 bytes[16]{};
};

// ============================================================================
// Low-Level Memory & Hex Helpers
// ============================================================================

constexpr void mem_copy(u8* dst, u8 const* src, usize n) noexcept {
    for (usize i = 0u; i < n; ++i) dst[i] = src[i];
}

constexpr void mem_zero(u8* dst, usize n) noexcept {
    for (usize i = 0u; i < n; ++i) dst[i] = 0u;
}

[[nodiscard]] constexpr auto mem_eq(u8 const* a, u8 const* b, usize n) noexcept -> bool {
    u8 diff = 0u;
    for (usize i = 0u; i < n; ++i) diff |= static_cast<u8>(a[i] ^ b[i]);
    return diff == 0u;
}

[[nodiscard]] constexpr auto is_all_zero(u8 const* p, usize n) noexcept -> bool {
    u8 acc = 0u;
    for (usize i = 0u; i < n; ++i) acc |= p[i];
    return acc == 0u;
}

[[nodiscard]] constexpr auto is_range_zero(ByteSlice buf, u64 off, u64 len) noexcept -> bool {
    if (off > buf.size || len > buf.size - off) return false;
    u8 acc = 0u;
    for (u64 i = 0u; i < len; ++i) acc |= buf.data[off + i];
    return acc == 0u;
}

[[nodiscard]] constexpr auto hex_nibble_lower(char c) noexcept -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    return -1;
}

[[nodiscard]] constexpr auto parse_lower_hex(StrView s, u8* out, usize out_len) noexcept -> bool {
    if (s.size != out_len * 2u) return false;
    for (usize i = 0u; i < out_len; ++i) {
        int const hi = hex_nibble_lower(s.data[i * 2u]);
        int const lo = hex_nibble_lower(s.data[i * 2u + 1u]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<u8>((hi << 4) | lo);
    }
    return true;
}

constexpr void encode_lower_hex(u8 const* in, usize len, char* out) noexcept {
    static constexpr char kHex[] = "0123456789abcdef";
    for (usize i = 0u; i < len; ++i) {
        out[i * 2u]      = kHex[(in[i] >> 4) & 0x0fu];
        out[i * 2u + 1u] = kHex[in[i] & 0x0fu];
    }
}

[[nodiscard]] constexpr auto parse_dec_u64_strict(StrView s, u64& out) noexcept -> bool {
    if (s.size == 0u || s.size > 20u) return false;
    if (s.size > 1u && s.data[0] == '0') return false;
    u64 v = 0ull;
    for (usize i = 0u; i < s.size; ++i) {
        char const c = s.data[i];
        if (c < '0' || c > '9') return false;
        u64 const d = static_cast<u64>(c - '0');
        if (v > (0xffffffffffffffffull - d) / 10ull) return false;
        v = v * 10ull + d;
    }
    out = v;
    return true;
}

// ============================================================================
// Checked Arithmetic (RFC-0004 §4.1 & §6.3)
// ============================================================================

[[nodiscard]] constexpr auto checked_add(u64 a, u64 b, u64& out) noexcept -> bool {
    if (a > 0xffffffffffffffffull - b) return false;
    out = a + b;
    return true;
}

[[nodiscard]] constexpr auto checked_sub(u64 a, u64 b, u64& out) noexcept -> bool {
    if (a < b) return false;
    out = a - b;
    return true;
}

[[nodiscard]] constexpr auto checked_mul(u64 a, u64 b, u64& out) noexcept -> bool {
    if (a == 0ull || b == 0ull) {
        out = 0ull;
        return true;
    }
    if (a > 0xffffffffffffffffull / b) return false;
    out = a * b;
    return true;
}

[[nodiscard]] constexpr auto is_valid_page_shift(u8 shift) noexcept -> bool {
    return shift == kPageShift4K || shift == kPageShift16K;
}

[[nodiscard]] constexpr auto page_size_for_shift(u8 shift) noexcept -> u64 {
    if (shift == kPageShift4K) return kPage4K;
    if (shift == kPageShift16K) return kPage16K;
    return 0ull;
}

[[nodiscard]] constexpr auto is_page_aligned(u64 val, u64 page_bytes) noexcept -> bool {
    if (page_bytes == 0ull || (page_bytes & (page_bytes - 1ull)) != 0ull) return false;
    return (val & (page_bytes - 1ull)) == 0ull;
}

[[nodiscard]] constexpr auto checked_round_up(u64 x, u64 page_bytes, u64& out) noexcept -> bool {
    if (page_bytes == 0ull || (page_bytes & (page_bytes - 1ull)) != 0ull) return false;
    if (x == 0ull) {
        out = 0ull;
        return true;
    }
    u64 const mask = page_bytes - 1ull;
    if (x > 0xffffffffffffffffull - mask) return false;
    out = (x + mask) & ~mask;
    return true;
}

[[nodiscard]] constexpr auto check_range(u64 container_len, u64 off, u64 len) noexcept -> bool {
    return off <= container_len && len <= container_len - off;
}

// RFC-0004 §4.1: off <= L && stride > 0 && count <= (L - off) / stride.
[[nodiscard]] constexpr auto check_array_bounds(u64 container_len, u64 off, u64 stride, u64 count, u64& out_bytes) noexcept -> bool {
    if (off > container_len || stride == 0ull) return false;
    if (count > (container_len - off) / stride) return false;
    out_bytes = count * stride;
    return true;
}

[[nodiscard]] constexpr auto ranges_overlap(u64 a_off, u64 a_len, u64 b_off, u64 b_len) noexcept -> bool {
    if (a_len == 0ull || b_len == 0ull) return false;
    u64 a_end = 0ull;
    u64 b_end = 0ull;
    if (!checked_add(a_off, a_len, a_end) || !checked_add(b_off, b_len, b_end)) return true;
    return a_off < b_end && b_off < a_end;
}

// ============================================================================
// Safe Packed-Offset Little-Endian Codecs (NO reinterpret_cast)
// ============================================================================

[[nodiscard]] constexpr auto rd_u8(u8 const* p) noexcept -> u8 { return p[0]; }

[[nodiscard]] constexpr auto rd_u16_le(u8 const* p) noexcept -> u16 {
    return static_cast<u16>(
        static_cast<u16>(p[0]) |
        (static_cast<u16>(p[1]) << 8));
}

[[nodiscard]] constexpr auto rd_u32_le(u8 const* p) noexcept -> u32 {
    return static_cast<u32>(p[0])
         | (static_cast<u32>(p[1]) << 8)
         | (static_cast<u32>(p[2]) << 16)
         | (static_cast<u32>(p[3]) << 24);
}

[[nodiscard]] constexpr auto rd_i32_le(u8 const* p) noexcept -> i32 {
    u32 const v = rd_u32_le(p);
    if (v <= 0x7fffffffu) return static_cast<i32>(v);
    return static_cast<i32>(v - 0x80000000u) - 0x7fffffff - 1;
}

[[nodiscard]] constexpr auto rd_u64_le(u8 const* p) noexcept -> u64 {
    return static_cast<u64>(rd_u32_le(p))
         | (static_cast<u64>(rd_u32_le(p + 4u)) << 32);
}

[[nodiscard]] constexpr auto rd_digest32(u8 const* p) noexcept -> Digest32 {
    Digest32 d{};
    for (usize i = 0u; i < 32u; ++i) d.bytes[i] = p[i];
    return d;
}

[[nodiscard]] constexpr auto rd_id16(u8 const* p) noexcept -> Id16 {
    Id16 id{};
    for (usize i = 0u; i < 16u; ++i) id.bytes[i] = p[i];
    return id;
}

constexpr void wr_u8(u8* p, u8 v) noexcept { p[0] = v; }

constexpr void wr_u16_le(u8* p, u16 v) noexcept {
    p[0] = static_cast<u8>(v & 0xffu);
    p[1] = static_cast<u8>((v >> 8) & 0xffu);
}

constexpr void wr_u32_le(u8* p, u32 v) noexcept {
    p[0] = static_cast<u8>(v & 0xffu);
    p[1] = static_cast<u8>((v >> 8) & 0xffu);
    p[2] = static_cast<u8>((v >> 16) & 0xffu);
    p[3] = static_cast<u8>((v >> 24) & 0xffu);
}

constexpr void wr_i32_le(u8* p, i32 v) noexcept {
    u32 const u = (v >= 0) ? static_cast<u32>(v)
                           : (static_cast<u32>(v + 0x7fffffff + 1) + 0x80000000u);
    wr_u32_le(p, u);
}

constexpr void wr_u64_le(u8* p, u64 v) noexcept {
    wr_u32_le(p, static_cast<u32>(v & 0xffffffffull));
    wr_u32_le(p + 4u, static_cast<u32>(v >> 32));
}

constexpr void wr_digest32(u8* p, Digest32 const& d) noexcept {
    for (usize i = 0u; i < 32u; ++i) p[i] = d.bytes[i];
}

constexpr void wr_id16(u8* p, Id16 const& id) noexcept {
    for (usize i = 0u; i < 16u; ++i) p[i] = id.bytes[i];
}

// ============================================================================
// Decoded Wire Records & Diagnostics
// ============================================================================

struct LoadDiag {
    LoadError code{LoadError::Ok};
    Stage     stage{Stage::None};
    Digest32  build_id{};
    u32       table_type{0u};
    u32       entry_index{0u};
};

inline constexpr void set_diag(LoadDiag* diag, LoadError code, Stage stage,
                               u32 table_type = 0u, u32 entry_index = 0u,
                               Digest32 const* build_id = nullptr) noexcept {
    if (!diag) return;
    diag->code        = code;
    diag->stage       = stage;
    diag->table_type  = table_type;
    diag->entry_index = entry_index;
    if (build_id) {
        diag->build_id = *build_id;
    } else {
        diag->build_id = Digest32{};
    }
}

struct VelaHeader {
    u8       magic[8]{};
    u16      major{0u};
    u16      minor{0u};
    u16      header_bytes{0u};
    u8       kind{0u};
    u8       isa{0u};
    u8       page_shift{0u};
    u8       abi{0u};
    u16      dir_count{0u};
    u32      flags{0u};
    u64      file_bytes{0ull};
    u64      span{0ull};
    u64      entry{0ull};
    u64      dir_fo{0ull};
    u64      cpu{0ull};
    Digest32 module_id{};
    Digest32 build_id{};
    u32      api_major{0u};
    u32      api_minor{0u};
    u64      stack_bytes{0ull};
    u64      hot_end{0ull};
    u64      zero{0ull};
};

struct DirEntry {
    u16 type{0u};
    u16 flags{0u};
    u32 stride{0u};
    u64 fo{0ull};
    u64 count{0ull};
    u64 bytes{0ull};
};

struct MapEntry {
    u64 rva{0ull};
    u64 fo{0ull};
    u64 file_len{0ull};
    u64 mem_len{0ull};
    u8  map_class{0u};
    u8  zero[7]{};
};

struct NeedEntry {
    Digest32 module_id{};
    Digest32 build_id{};
    u32      major{0u};
    u32      min_minor{0u};
    u32      max_minor{0u};
    u32      zero{0u};
};

struct TakeEntry {
    u32      need{0u};
    u32      name{0u};
    Digest32 contract{};
    u32      min_revision{0u};
    u32      zero{0u};
};

struct GiveEntry {
    u32      name{0u};
    u32      revision{0u};
    Digest32 contract{};
    u64      target_rva{0ull};
    u64      state{0ull};
    u64      scratch{0ull};
    u64      stack{0ull};
    u8       align_log2{0u};
    u8       zero[7]{};
};

struct AskEntry {
    u32      request{0u};
    u32      zero{0u};
    Digest32 digest{};
};

struct WarmEntry {
    u32 map_index{0u};
    u32 first_page{0u};
    u32 pages{0u};
    u8  priority{0u};
    u8  zero[3]{};
};

struct LaunchV1 {
    u32 size{96u};
    u32 abi{1u};
    u64 module_base{0ull};
    u64 imports{0ull};
    u32 nimports{0u};
    u32 nrequests{0u};
    u64 os_gate{0ull};
    u64 start_id{0ull};
    u64 args{0ull};
    u64 args_len{0ull};
    u64 private_max{0ull};
    u64 cache_max{0ull};
    u64 call_max{0ull};
    u64 zero{0ull};
};

struct ImportSlot {
    u64 invoke{0ull};
    u64 window_bytes{0ull};
    u64 descriptor{0ull};
    u32 mode{0u};
    u32 zero{0u};
};

struct CallV1 {
    u32 size{96u};
    u32 flags{0u};
    u64 window{0ull};
    u64 window_len{0ull};
    u64 input{0ull};
    u64 input_len{0ull};
    u64 output{0ull};
    u64 output_cap{0ull};
    u64 written{0ull};
    u64 required{0ull};
    u64 deadline_ns{0ull};
    u64 state_epoch{0ull};
    u64 zero{0ull};
};

struct FrameV1 {
    u32 size{128u};
    u32 abi{1u};
    u64 imports{0ull};
    u32 nimports{0u};
    u32 zero{0u};
    u64 state{0ull};
    u64 state_len{0ull};
    u64 scratch{0ull};
    u64 scratch_len{0ull};
    u64 child{0ull};
    u64 child_len{0ull};
    u64 input{0ull};
    u64 input_len{0ull};
    u64 output{0ull};
    u64 output_cap{0ull};
    u64 written{0ull};
    u64 required{0ull};
    u64 state_epoch{0ull};
};

struct GateHeader {
    u32 size{32u};
    u16 op{0u};
    u16 version{1u};
    u64 cookie{0ull};
    u64 payload_ptr{0ull};
    u32 payload_len{0u};
    u32 zero{0u};
};

struct CompletionV1 {
    u64  cookie{0ull};
    u32  status{0u};
    u32  slot{0u};
    Id16 grant_id{};
    u64  value{0ull};
    u64  effective_mask{0ull};
};

struct LumaHeader {
    u8       magic[8]{};
    u16      major{0u};
    u16      minor{0u};
    u32      count{0u};
    Digest32 image_id{};
    u64      total{0ull};
    u64      dir{0ull};
    u8       isa{0u};
    u8       abi{0u};
    u8       zero[14]{};
};

struct LumaDirEntry {
    u32 kind{0u};
    u32 flags{0u};
    u64 fo{0ull};
    u64 bytes{0ull};
    u32 stride{0u};
    u32 zero{0u};
};

struct LumaFuncEntry {
    u64 rva{0ull};
    u64 len{0ull};
    u32 name{0u};
    u32 file{0u};
};

struct LumaLineEntry {
    u64 rva{0ull};
    u32 file{0u};
    u32 line{0u};
    u32 column{0u};
    u32 zero{0u};
};

struct LumaUnwindEntry {
    u64 rva{0ull};
    u32 len{0u};
    i32 cfa_delta{0};
    i32 ra_delta{0};
    i32 fp_delta{0};
};

struct SailHeader {
    u8  magic[8]{};
    u16 major{0u};
    u16 minor{0u};
    u32 index_bytes{0u};
    u64 total_bytes{0ull};
    u64 zero{0ull};
};

struct TargetProfile {
    Isa isa{Isa::X86_64};
    u8  page_shift{kPageShift4K};
    u8  abi{kAbiV1};
    u64 supported_cpu{kCpuKnownMask};
    bool allow_direct{false};
};

// ============================================================================
// Packed-Offset Decode / Encode Functions
// ============================================================================

[[nodiscard]] constexpr auto decode_vela_header(ByteSlice buf, VelaHeader& out) noexcept -> bool {
    if (buf.size < kVelaHeaderBytes) return false;
    u8 const* p = buf.data;
    for (usize i = 0u; i < 8u; ++i) out.magic[i] = p[i];
    out.major        = rd_u16_le(p + 8u);
    out.minor        = rd_u16_le(p + 10u);
    out.header_bytes = rd_u16_le(p + 12u);
    out.kind         = rd_u8(p + 14u);
    out.isa          = rd_u8(p + 15u);
    out.page_shift   = rd_u8(p + 16u);
    out.abi          = rd_u8(p + 17u);
    out.dir_count    = rd_u16_le(p + 18u);
    out.flags        = rd_u32_le(p + 20u);
    out.file_bytes   = rd_u64_le(p + 24u);
    out.span         = rd_u64_le(p + 32u);
    out.entry        = rd_u64_le(p + 40u);
    out.dir_fo       = rd_u64_le(p + 48u);
    out.cpu          = rd_u64_le(p + 56u);
    out.module_id    = rd_digest32(p + 64u);
    out.build_id     = rd_digest32(p + 96u);
    out.api_major    = rd_u32_le(p + 128u);
    out.api_minor    = rd_u32_le(p + 132u);
    out.stack_bytes  = rd_u64_le(p + 136u);
    out.hot_end      = rd_u64_le(p + 144u);
    out.zero         = rd_u64_le(p + 152u);
    return true;
}

[[nodiscard]] constexpr auto encode_vela_header(VelaHeader const& h, MutByteSlice dst) noexcept -> bool {
    if (dst.size < kVelaHeaderBytes) return false;
    u8* p = dst.data;
    for (usize i = 0u; i < 8u; ++i) p[i] = h.magic[i];
    wr_u16_le(p + 8u, h.major);
    wr_u16_le(p + 10u, h.minor);
    wr_u16_le(p + 12u, h.header_bytes);
    wr_u8(p + 14u, h.kind);
    wr_u8(p + 15u, h.isa);
    wr_u8(p + 16u, h.page_shift);
    wr_u8(p + 17u, h.abi);
    wr_u16_le(p + 18u, h.dir_count);
    wr_u32_le(p + 20u, h.flags);
    wr_u64_le(p + 24u, h.file_bytes);
    wr_u64_le(p + 32u, h.span);
    wr_u64_le(p + 40u, h.entry);
    wr_u64_le(p + 48u, h.dir_fo);
    wr_u64_le(p + 56u, h.cpu);
    wr_digest32(p + 64u, h.module_id);
    wr_digest32(p + 96u, h.build_id);
    wr_u32_le(p + 128u, h.api_major);
    wr_u32_le(p + 132u, h.api_minor);
    wr_u64_le(p + 136u, h.stack_bytes);
    wr_u64_le(p + 144u, h.hot_end);
    wr_u64_le(p + 152u, h.zero);
    return true;
}

[[nodiscard]] constexpr auto decode_dir_entry(ByteSlice buf, u64 off, DirEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kDirEntryBytes)) return false;
    u8 const* p = buf.data + off;
    out.type   = rd_u16_le(p + 0u);
    out.flags  = rd_u16_le(p + 2u);
    out.stride = rd_u32_le(p + 4u);
    out.fo     = rd_u64_le(p + 8u);
    out.count  = rd_u64_le(p + 16u);
    out.bytes  = rd_u64_le(p + 24u);
    return true;
}

[[nodiscard]] constexpr auto decode_map_entry(ByteSlice buf, u64 off, MapEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kMapEntryBytes)) return false;
    u8 const* p = buf.data + off;
    out.rva       = rd_u64_le(p + 0u);
    out.fo        = rd_u64_le(p + 8u);
    out.file_len  = rd_u64_le(p + 16u);
    out.mem_len   = rd_u64_le(p + 24u);
    out.map_class = rd_u8(p + 32u);
    for (usize i = 0u; i < 7u; ++i) out.zero[i] = p[33u + i];
    return true;
}

[[nodiscard]] constexpr auto decode_need_entry(ByteSlice buf, u64 off, NeedEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kNeedEntryBytes)) return false;
    u8 const* p = buf.data + off;
    out.module_id = rd_digest32(p + 0u);
    out.build_id  = rd_digest32(p + 32u);
    out.major     = rd_u32_le(p + 64u);
    out.min_minor = rd_u32_le(p + 68u);
    out.max_minor = rd_u32_le(p + 72u);
    out.zero      = rd_u32_le(p + 76u);
    return true;
}

[[nodiscard]] constexpr auto decode_take_entry(ByteSlice buf, u64 off, TakeEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kTakeEntryBytes)) return false;
    u8 const* p = buf.data + off;
    out.need         = rd_u32_le(p + 0u);
    out.name         = rd_u32_le(p + 4u);
    out.contract     = rd_digest32(p + 8u);
    out.min_revision = rd_u32_le(p + 40u);
    out.zero         = rd_u32_le(p + 44u);
    return true;
}

[[nodiscard]] constexpr auto decode_give_entry(ByteSlice buf, u64 off, GiveEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kGiveEntryBytes)) return false;
    u8 const* p = buf.data + off;
    out.name       = rd_u32_le(p + 0u);
    out.revision   = rd_u32_le(p + 4u);
    out.contract   = rd_digest32(p + 8u);
    out.target_rva = rd_u64_le(p + 40u);
    out.state      = rd_u64_le(p + 48u);
    out.scratch    = rd_u64_le(p + 56u);
    out.stack      = rd_u64_le(p + 64u);
    out.align_log2 = rd_u8(p + 72u);
    for (usize i = 0u; i < 7u; ++i) out.zero[i] = p[73u + i];
    return true;
}

[[nodiscard]] constexpr auto decode_ask_entry(ByteSlice buf, u64 off, AskEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kAskEntryBytes)) return false;
    u8 const* p = buf.data + off;
    out.request = rd_u32_le(p + 0u);
    out.zero    = rd_u32_le(p + 4u);
    out.digest  = rd_digest32(p + 8u);
    return true;
}

[[nodiscard]] constexpr auto decode_warm_entry(ByteSlice buf, u64 off, WarmEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kWarmEntryBytes)) return false;
    u8 const* p = buf.data + off;
    out.map_index  = rd_u32_le(p + 0u);
    out.first_page = rd_u32_le(p + 4u);
    out.pages      = rd_u32_le(p + 8u);
    out.priority   = rd_u8(p + 12u);
    out.zero[0]    = p[13u];
    out.zero[1]    = p[14u];
    out.zero[2]    = p[15u];
    return true;
}

[[nodiscard]] constexpr auto encode_launch_v1(LaunchV1 const& v, MutByteSlice dst) noexcept -> bool {
    if (dst.size < kLaunchV1Bytes) return false;
    u8* p = dst.data;
    wr_u32_le(p + 0u,  v.size);
    wr_u32_le(p + 4u,  v.abi);
    wr_u64_le(p + 8u,  v.module_base);
    wr_u64_le(p + 16u, v.imports);
    wr_u32_le(p + 24u, v.nimports);
    wr_u32_le(p + 28u, v.nrequests);
    wr_u64_le(p + 32u, v.os_gate);
    wr_u64_le(p + 40u, v.start_id);
    wr_u64_le(p + 48u, v.args);
    wr_u64_le(p + 56u, v.args_len);
    wr_u64_le(p + 64u, v.private_max);
    wr_u64_le(p + 72u, v.cache_max);
    wr_u64_le(p + 80u, v.call_max);
    wr_u64_le(p + 88u, v.zero);
    return true;
}

[[nodiscard]] constexpr auto decode_launch_v1(ByteSlice buf, LaunchV1& out) noexcept -> bool {
    if (buf.size < kLaunchV1Bytes) return false;
    u8 const* p = buf.data;
    out.size        = rd_u32_le(p + 0u);
    out.abi         = rd_u32_le(p + 4u);
    out.module_base = rd_u64_le(p + 8u);
    out.imports     = rd_u64_le(p + 16u);
    out.nimports    = rd_u32_le(p + 24u);
    out.nrequests   = rd_u32_le(p + 28u);
    out.os_gate     = rd_u64_le(p + 32u);
    out.start_id    = rd_u64_le(p + 40u);
    out.args        = rd_u64_le(p + 48u);
    out.args_len    = rd_u64_le(p + 56u);
    out.private_max = rd_u64_le(p + 64u);
    out.cache_max   = rd_u64_le(p + 72u);
    out.call_max    = rd_u64_le(p + 80u);
    out.zero        = rd_u64_le(p + 88u);
    return out.size == kLaunchV1Bytes && out.abi == kAbiV1 && out.zero == 0ull;
}

[[nodiscard]] constexpr auto encode_import_slot(ImportSlot const& s, MutByteSlice dst) noexcept -> bool {
    if (dst.size < kImportSlotBytes) return false;
    u8* p = dst.data;
    wr_u64_le(p + 0u,  s.invoke);
    wr_u64_le(p + 8u,  s.window_bytes);
    wr_u64_le(p + 16u, s.descriptor);
    wr_u32_le(p + 24u, s.mode);
    wr_u32_le(p + 28u, s.zero);
    return true;
}

[[nodiscard]] constexpr auto decode_import_slot(ByteSlice buf, ImportSlot& out) noexcept -> bool {
    if (buf.size < kImportSlotBytes) return false;
    u8 const* p = buf.data;
    out.invoke       = rd_u64_le(p + 0u);
    out.window_bytes = rd_u64_le(p + 8u);
    out.descriptor   = rd_u64_le(p + 16u);
    out.mode         = rd_u32_le(p + 24u);
    out.zero         = rd_u32_le(p + 28u);
    return (out.mode == static_cast<u32>(CallMode::Isolated) ||
            out.mode == static_cast<u32>(CallMode::Direct)) && out.zero == 0u;
}

[[nodiscard]] constexpr auto encode_call_v1(CallV1 const& c, MutByteSlice dst) noexcept -> bool {
    if (dst.size < kCallV1Bytes) return false;
    u8* p = dst.data;
    wr_u32_le(p + 0u,  c.size);
    wr_u32_le(p + 4u,  c.flags);
    wr_u64_le(p + 8u,  c.window);
    wr_u64_le(p + 16u, c.window_len);
    wr_u64_le(p + 24u, c.input);
    wr_u64_le(p + 32u, c.input_len);
    wr_u64_le(p + 40u, c.output);
    wr_u64_le(p + 48u, c.output_cap);
    wr_u64_le(p + 56u, c.written);
    wr_u64_le(p + 64u, c.required);
    wr_u64_le(p + 72u, c.deadline_ns);
    wr_u64_le(p + 80u, c.state_epoch);
    wr_u64_le(p + 88u, c.zero);
    return true;
}

[[nodiscard]] constexpr auto decode_call_v1(ByteSlice buf, CallV1& out) noexcept -> bool {
    if (buf.size < kCallV1Bytes) return false;
    u8 const* p = buf.data;
    out.size        = rd_u32_le(p + 0u);
    out.flags       = rd_u32_le(p + 4u);
    out.window      = rd_u64_le(p + 8u);
    out.window_len  = rd_u64_le(p + 16u);
    out.input       = rd_u64_le(p + 24u);
    out.input_len   = rd_u64_le(p + 32u);
    out.output      = rd_u64_le(p + 40u);
    out.output_cap  = rd_u64_le(p + 48u);
    out.written     = rd_u64_le(p + 56u);
    out.required    = rd_u64_le(p + 64u);
    out.deadline_ns = rd_u64_le(p + 72u);
    out.state_epoch = rd_u64_le(p + 80u);
    out.zero        = rd_u64_le(p + 88u);
    return out.size == kCallV1Bytes && out.flags == 0u && out.zero == 0ull;
}

[[nodiscard]] constexpr auto encode_frame_v1(FrameV1 const& f, MutByteSlice dst) noexcept -> bool {
    if (dst.size < kFrameV1Bytes) return false;
    u8* p = dst.data;
    wr_u32_le(p + 0u,   f.size);
    wr_u32_le(p + 4u,   f.abi);
    wr_u64_le(p + 8u,   f.imports);
    wr_u32_le(p + 16u,  f.nimports);
    wr_u32_le(p + 20u,  f.zero);
    wr_u64_le(p + 24u,  f.state);
    wr_u64_le(p + 32u,  f.state_len);
    wr_u64_le(p + 40u,  f.scratch);
    wr_u64_le(p + 48u,  f.scratch_len);
    wr_u64_le(p + 56u,  f.child);
    wr_u64_le(p + 64u,  f.child_len);
    wr_u64_le(p + 72u,  f.input);
    wr_u64_le(p + 80u,  f.input_len);
    wr_u64_le(p + 88u,  f.output);
    wr_u64_le(p + 96u,  f.output_cap);
    wr_u64_le(p + 104u, f.written);
    wr_u64_le(p + 112u, f.required);
    wr_u64_le(p + 120u, f.state_epoch);
    return true;
}

[[nodiscard]] constexpr auto decode_frame_v1(ByteSlice buf, FrameV1& out) noexcept -> bool {
    if (buf.size < kFrameV1Bytes) return false;
    u8 const* p = buf.data;
    out.size        = rd_u32_le(p + 0u);
    out.abi         = rd_u32_le(p + 4u);
    out.imports     = rd_u64_le(p + 8u);
    out.nimports    = rd_u32_le(p + 16u);
    out.zero        = rd_u32_le(p + 20u);
    out.state       = rd_u64_le(p + 24u);
    out.state_len   = rd_u64_le(p + 32u);
    out.scratch     = rd_u64_le(p + 40u);
    out.scratch_len = rd_u64_le(p + 48u);
    out.child       = rd_u64_le(p + 56u);
    out.child_len   = rd_u64_le(p + 64u);
    out.input       = rd_u64_le(p + 72u);
    out.input_len   = rd_u64_le(p + 80u);
    out.output      = rd_u64_le(p + 88u);
    out.output_cap  = rd_u64_le(p + 96u);
    out.written     = rd_u64_le(p + 104u);
    out.required    = rd_u64_le(p + 112u);
    out.state_epoch = rd_u64_le(p + 120u);
    return out.size == kFrameV1Bytes && out.abi == kAbiV1 && out.zero == 0u;
}

[[nodiscard]] constexpr auto encode_gate_header(GateHeader const& g, MutByteSlice dst) noexcept -> bool {
    if (dst.size < kGateHeaderBytes) return false;
    u8* p = dst.data;
    wr_u32_le(p + 0u,  g.size);
    wr_u16_le(p + 4u,  g.op);
    wr_u16_le(p + 6u,  g.version);
    wr_u64_le(p + 8u,  g.cookie);
    wr_u64_le(p + 16u, g.payload_ptr);
    wr_u32_le(p + 24u, g.payload_len);
    wr_u32_le(p + 28u, g.zero);
    return true;
}

[[nodiscard]] constexpr auto decode_gate_header(ByteSlice buf, GateHeader& out) noexcept -> bool {
    if (buf.size < kGateHeaderBytes) return false;
    u8 const* p = buf.data;
    out.size        = rd_u32_le(p + 0u);
    out.op          = rd_u16_le(p + 4u);
    out.version     = rd_u16_le(p + 6u);
    out.cookie      = rd_u64_le(p + 8u);
    out.payload_ptr = rd_u64_le(p + 16u);
    out.payload_len = rd_u32_le(p + 24u);
    out.zero        = rd_u32_le(p + 28u);
    return out.size == kGateHeaderBytes && out.version == 1u &&
           out.payload_len <= kMaxGatePayloadBytes && out.zero == 0u;
}

[[nodiscard]] constexpr auto encode_completion_v1(CompletionV1 const& c, MutByteSlice dst) noexcept -> bool {
    if (dst.size < kCompletionV1Bytes) return false;
    u8* p = dst.data;
    wr_u64_le(p + 0u,  c.cookie);
    wr_u32_le(p + 8u,  c.status);
    wr_u32_le(p + 12u, c.slot);
    wr_id16(p + 16u,   c.grant_id);
    wr_u64_le(p + 32u, c.value);
    wr_u64_le(p + 40u, c.effective_mask);
    return true;
}

[[nodiscard]] constexpr auto decode_completion_v1(ByteSlice buf, CompletionV1& out) noexcept -> bool {
    if (buf.size < kCompletionV1Bytes) return false;
    u8 const* p = buf.data;
    out.cookie         = rd_u64_le(p + 0u);
    out.status         = rd_u32_le(p + 8u);
    out.slot           = rd_u32_le(p + 12u);
    out.grant_id       = rd_id16(p + 16u);
    out.value          = rd_u64_le(p + 32u);
    out.effective_mask = rd_u64_le(p + 40u);
    return out.status <= static_cast<u32>(CompletionStatus::E_POLICY);
}

[[nodiscard]] constexpr auto decode_luma_header(ByteSlice buf, LumaHeader& out) noexcept -> bool {
    if (buf.size < kLumaHeaderBytes) return false;
    u8 const* p = buf.data;
    for (usize i = 0u; i < 8u; ++i) out.magic[i] = p[i];
    out.major    = rd_u16_le(p + 8u);
    out.minor    = rd_u16_le(p + 10u);
    out.count    = rd_u32_le(p + 12u);
    out.image_id = rd_digest32(p + 16u);
    out.total    = rd_u64_le(p + 48u);
    out.dir      = rd_u64_le(p + 56u);
    out.isa      = rd_u8(p + 64u);
    out.abi      = rd_u8(p + 65u);
    for (usize i = 0u; i < 14u; ++i) out.zero[i] = p[66u + i];
    return true;
}

[[nodiscard]] constexpr auto decode_luma_dir_entry(ByteSlice buf, u64 off, LumaDirEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kLumaDirEntryBytes)) return false;
    u8 const* p = buf.data + off;
    out.kind   = rd_u32_le(p + 0u);
    out.flags  = rd_u32_le(p + 4u);
    out.fo     = rd_u64_le(p + 8u);
    out.bytes  = rd_u64_le(p + 16u);
    out.stride = rd_u32_le(p + 24u);
    out.zero   = rd_u32_le(p + 28u);
    return true;
}

[[nodiscard]] constexpr auto decode_luma_func(ByteSlice buf, u64 off, LumaFuncEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kLumaFuncBytes)) return false;
    u8 const* p = buf.data + off;
    out.rva  = rd_u64_le(p + 0u);
    out.len  = rd_u64_le(p + 8u);
    out.name = rd_u32_le(p + 16u);
    out.file = rd_u32_le(p + 20u);
    return true;
}

[[nodiscard]] constexpr auto decode_luma_line(ByteSlice buf, u64 off, LumaLineEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kLumaLineBytes)) return false;
    u8 const* p = buf.data + off;
    out.rva    = rd_u64_le(p + 0u);
    out.file   = rd_u32_le(p + 8u);
    out.line   = rd_u32_le(p + 12u);
    out.column = rd_u32_le(p + 16u);
    out.zero   = rd_u32_le(p + 20u);
    return true;
}

[[nodiscard]] constexpr auto decode_luma_unwind(ByteSlice buf, u64 off, LumaUnwindEntry& out) noexcept -> bool {
    if (!check_range(buf.size, off, kLumaUnwindBytes)) return false;
    u8 const* p = buf.data + off;
    out.rva       = rd_u64_le(p + 0u);
    out.len       = rd_u32_le(p + 8u);
    out.cfa_delta = rd_i32_le(p + 12u);
    out.ra_delta  = rd_i32_le(p + 16u);
    out.fp_delta  = rd_i32_le(p + 20u);
    return true;
}

[[nodiscard]] constexpr auto decode_sail_header(ByteSlice buf, SailHeader& out) noexcept -> bool {
    if (buf.size < kSailHeaderBytes) return false;
    u8 const* p = buf.data;
    for (usize i = 0u; i < 8u; ++i) out.magic[i] = p[i];
    out.major       = rd_u16_le(p + 8u);
    out.minor       = rd_u16_le(p + 10u);
    out.index_bytes = rd_u32_le(p + 12u);
    out.total_bytes = rd_u64_le(p + 16u);
    out.zero        = rd_u64_le(p + 24u);
    return true;
}

[[nodiscard]] constexpr auto encode_sail_header(SailHeader const& h, MutByteSlice dst) noexcept -> bool {
    if (dst.size < kSailHeaderBytes) return false;
    u8* p = dst.data;
    for (usize i = 0u; i < 8u; ++i) p[i] = h.magic[i];
    wr_u16_le(p + 8u,  h.major);
    wr_u16_le(p + 10u, h.minor);
    wr_u32_le(p + 12u, h.index_bytes);
    wr_u64_le(p + 16u, h.total_bytes);
    wr_u64_le(p + 24u, h.zero);
    return true;
}

} // namespace next::vela
