/*
    NextOS - Nami private service channel
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Nami.Wire;
import NextOS.ABI.Identity;

export namespace next::nami
{
    struct Binding
    {
        abi::Id128 user{}, install{}, grant{};
        u64 epoch{}, handle{};
        u32 pid{};
        bool operator==(const Binding &) const = default;
    };

    struct Policy
    {
        u64 id{};
        u32 traffic{}, paths{}, parallel{}, privacy{};
        u64 AccessEpoch{};
    };

    struct NetworkScope
    {
        char origin[272]{};
        bool local{};
        u32 TunnelProfile{};
    };

    // Only the digest-verified session peer can use these private methods.
    // A ticket identifies a single dispatch even if the client reuses a
    // buffer or the worker dies between reading and completing a request.
    enum class ServiceOp : u64
    {
        Acquire = 256,
        Publish,
        Permit,
        Sent,
        Reserve,
        Release,
        Routes,
        Roots,
        Random,
        WallTime,
        Open,
        Until,
        Poll,
        Send,
        Receive,
        Source,
        Close,
        Local,
        Continue,
        Read,
        Detach,
        Wait
    };

    enum class Task : u32
    {
        Submit,
        Cancel,
        Close
    };

    struct Work
    {
        Task Kind{};
        u32 Size{};
        u64 Ticket{}, Exchange{};
        Sqe Request{};
        Binding Key{};
        Policy Profile{};
        NetworkScope Scope{};
    };

    struct Response
    {
        Cqe Completion{};
        u64 Address{}, Size{};
    };

    enum class Destination : u32
    {
        Remote,
        Resolver,
        EncryptedResolver,
        Datagram
    };

    struct Packet
    {
        u64 Ticket{}, Data{}, Size{};
    };

    struct Connection
    {
        Address Peer{};
        u64 Expires{}, RouteGeneration{}, VPNGeneration{};
        u32 Protocol{};
        Destination Purpose{};
        u16 DNSId{};
        bool Tunnel{};
    };

    inline constexpr u32 MaximumMessage = 4u * 1024 * 1024;
    inline constexpr u32 MaximumTransfer = 65536;
    inline constexpr u32 MaximumStreams = 128;
}
