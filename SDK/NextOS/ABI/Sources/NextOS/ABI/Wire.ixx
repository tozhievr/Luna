/*
    NextOS - Abi
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi {

struct NextIpcSubmitV1 {
    u64 request_id{};
    u64 endpoint_handle{};
    u64 payload_handle{};
    u64 payload_offset{};
    u32 payload_length{};
    u32 operation_ordinal{};
    u32 flags{};
    u32 deadline_ms{};
};

struct NextIpcReplyV1 {
    u64 request_id{};
    i32 status{};
    u32 reply_length{};
    u64 reply_offset{};
    u64 flags{};
};

[[nodiscard]] constexpr auto le16(u8 const* p) noexcept -> u16 {
    return static_cast<u16>(p[0]) | (static_cast<u16>(p[1]) << 8);
}

[[nodiscard]] constexpr auto le32(u8 const* p) noexcept -> u32 {
    return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8)
         | (static_cast<u32>(p[2]) << 16) | (static_cast<u32>(p[3]) << 24);
}

[[nodiscard]] constexpr auto le64(u8 const* p) noexcept -> u64 {
    return static_cast<u64>(le32(p)) | (static_cast<u64>(le32(p + 4)) << 32);
}

} // namespace next::abi
