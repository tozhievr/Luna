/*
    NextOS - Abi
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export namespace next::abi {

using u8    = unsigned char;
using u16   = unsigned short;
using u32   = unsigned int;
using u64   = unsigned long long;
using i8    = signed char;
using i16   = short;
using i32   = int;
using i64   = long long;
using usize = decltype(sizeof(0));
using isize = decltype(static_cast<char*>(nullptr) - static_cast<char*>(nullptr));

using PhysAddr  = u64;
using VirtAddr  = u64;
using CapHandle = u64;
using OpId      = u64;

enum class Status : i32 {
    Ok           = 0,
    InvalidArg   = -22,
    NoMemory     = -12,
    AccessDenied = -13,
    NotFound     = -2,
    Again        = -11,
    Fault        = -14,
    Busy         = -16,
    NoSys        = -38,
    TimedOut     = -110,
    Volatile     = -95,
};

enum class CapType : u32 {
    None    = 0,
    Stdout  = 1,
    Stdin   = 2,
    Clock   = 3,
    ProcSvc = 4,
    Vm      = 5,
    Fs      = 6,
    Net     = 7,
    Scanout = 9,
    Module  = 10,
    Debug   = 11,
    State   = 12,
    DevMmio = 13,
    DevIrq  = 14,
    DevDma  = 15,
    Commands = 16,
};

[[nodiscard]] consteval auto cap_bit(CapType cap) noexcept -> u32 {
    return 1u << static_cast<u32>(cap);
}

enum class CapRights : u32 {
    None  = 0,
    Read  = 1u << 0,
    Write = 1u << 1,
    Dup   = 1u << 2,
};

[[nodiscard]] constexpr auto operator|(CapRights a, CapRights b) noexcept -> CapRights {
    return static_cast<CapRights>(static_cast<u32>(a) | static_cast<u32>(b));
}

[[nodiscard]] constexpr auto has_right(u32 mask, CapRights r) noexcept -> bool {
    return (mask & static_cast<u32>(r)) == static_cast<u32>(r);
}

enum class VmRights : u32 {
    None = 0,
    R    = 1u << 0,
    W    = 1u << 1,
    X    = 1u << 2,
    RW   = R | W,
    RX   = R | X,
};

[[nodiscard]] constexpr auto operator|(VmRights a, VmRights b) noexcept -> VmRights {
    return static_cast<VmRights>(static_cast<u32>(a) | static_cast<u32>(b));
}

inline constexpr u64 kPageSize  = 4096ull;
inline constexpr u64 kLargePage = 2ull * 1024ull * 1024ull;

} // namespace next::abi
