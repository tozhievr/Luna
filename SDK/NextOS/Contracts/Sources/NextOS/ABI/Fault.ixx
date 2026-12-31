/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi {

inline constexpr u32 kFaultAbiVersion        = 1u;
inline constexpr u64 kFaultAltStackMinBytes  = 4096ull;
inline constexpr u32 kFaultMaxNestedDepth    = 1u;

inline constexpr u64 kFaultRegFlagNone       = 0u;

inline constexpr u32 kFaultSnapFlagCr2Valid    = 1u << 0;
inline constexpr u32 kFaultSnapFlagRecoverable = 1u << 1;
inline constexpr u32 kFaultSnapFlagDebugTrap   = 1u << 2;
inline constexpr u32 kFaultSnapFlagOom         = 1u << 3;
inline constexpr u32 kFaultSnapFlagNoProgress  = 1u << 4;

enum class FaultReason : u32 {
    None                = 0u,
    PageNotPresent      = 1u,
    PageAccessViolation = 2u,
    OutOfMemory         = 3u,
    ProtectionFault     = 4u,
    InvalidOpcode       = 5u,
    DivideError         = 6u,
    DebugTrap           = 7u,
    AlignmentCheck      = 8u,
    FpuSimd             = 9u,
    NoProgressRetry     = 10u,
    HandlerFault        = 11u,
    NestedFault         = 12u,
    UserExit            = 13u,
    NonRecoverable      = 14u,
    InvalidContext      = 15u,
};

enum class FaultAction : u32 {
    Retry      = 0u,
    ResumeTrap = 1u,
    Transfer   = 2u,
    Exit       = 3u,
};

// Single-use generational fault token bound to (pid, proc_gen, tid, fault_gen)
// plus a kernel-generated non-zero nonce. Non-transferable across IPC or processes.
struct FaultToken {
    u32 pid{0u};
    u32 proc_gen{0u};
    u32 tid{0u};
    u32 fault_gen{0u};
    u64 nonce{0ull};

    [[nodiscard]] constexpr auto valid() const noexcept -> bool {
        return pid != 0u && proc_gen != 0u && tid != 0u && fault_gen != 0u && nonce != 0ull;
    }

    [[nodiscard]] constexpr auto operator==(FaultToken const&) const noexcept -> bool = default;
};

static_assert(sizeof(FaultToken) == 24);
static_assert(__builtin_offsetof(FaultToken, pid) == 0);
static_assert(__builtin_offsetof(FaultToken, proc_gen) == 4);
static_assert(__builtin_offsetof(FaultToken, tid) == 8);
static_assert(__builtin_offsetof(FaultToken, fault_gen) == 12);
static_assert(__builtin_offsetof(FaultToken, nonce) == 16);

struct FaultRegReq {
    VirtAddr handler_rip{0ull};
    VirtAddr alt_stack_base{0ull};
    u64      alt_stack_size{0ull};
    u64      flags{0ull};
};

static_assert(sizeof(FaultRegReq) == 32);
static_assert(__builtin_offsetof(FaultRegReq, handler_rip) == 0);
static_assert(__builtin_offsetof(FaultRegReq, alt_stack_base) == 8);
static_assert(__builtin_offsetof(FaultRegReq, alt_stack_size) == 16);
static_assert(__builtin_offsetof(FaultRegReq, flags) == 24);

struct FaultSnapshot {
    FaultToken  token{};
    u32         vector{0u};
    u32         cr2_valid{0u};
    VirtAddr    cr2{0ull};
    FaultReason reason{FaultReason::None};
    u32         flags{0u};
    VirtAddr    fault_rip{0ull};
    VirtAddr    fault_rsp{0ull};
    u64         rflags{0ull};
    u64         err_code{0ull};
    u64         incident_id{0ull};
};

static_assert(sizeof(FaultSnapshot) == 88);
static_assert(__builtin_offsetof(FaultSnapshot, token) == 0);
static_assert(__builtin_offsetof(FaultSnapshot, vector) == 24);
static_assert(__builtin_offsetof(FaultSnapshot, cr2_valid) == 28);
static_assert(__builtin_offsetof(FaultSnapshot, cr2) == 32);
static_assert(__builtin_offsetof(FaultSnapshot, reason) == 40);
static_assert(__builtin_offsetof(FaultSnapshot, flags) == 44);
static_assert(__builtin_offsetof(FaultSnapshot, fault_rip) == 48);
static_assert(__builtin_offsetof(FaultSnapshot, fault_rsp) == 56);
static_assert(__builtin_offsetof(FaultSnapshot, rflags) == 64);
static_assert(__builtin_offsetof(FaultSnapshot, err_code) == 72);
static_assert(__builtin_offsetof(FaultSnapshot, incident_id) == 80);

struct FaultCompleteReq {
    FaultToken  token{};
    FaultAction action{FaultAction::Exit};
    i32         exit_code{0};
    VirtAddr    transfer_rip{0ull};
    VirtAddr    transfer_rsp{0ull};
};

static_assert(sizeof(FaultCompleteReq) == 48);
static_assert(__builtin_offsetof(FaultCompleteReq, token) == 0);
static_assert(__builtin_offsetof(FaultCompleteReq, action) == 24);
static_assert(__builtin_offsetof(FaultCompleteReq, exit_code) == 28);
static_assert(__builtin_offsetof(FaultCompleteReq, transfer_rip) == 32);
static_assert(__builtin_offsetof(FaultCompleteReq, transfer_rsp) == 40);

// Vectors that must NEVER be delivered to Ring-3 user fault handlers:
// NMI (2), #DF (8), #MC (18), and any non-exception vector (>= 32).
[[nodiscard]] constexpr auto fault_vector_deliverable_to_user(u32 vec) noexcept -> bool {
    if (vec >= 32u) return false;
    if (vec == 2u || vec == 8u || vec == 18u) return false;
    return true;
}

[[nodiscard]] constexpr auto fault_vector_is_debug_trap(u32 vec) noexcept -> bool {
    return vec == 1u || vec == 3u;
}

} // namespace next::abi
