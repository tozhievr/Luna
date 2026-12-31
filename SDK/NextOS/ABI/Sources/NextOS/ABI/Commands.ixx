/*
    NextOS - System commands · versioned, pointer-free messages
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi::commands
{
    inline constexpr u32 Protocol = 1;
    inline constexpr u32 PerProcess = 32;
    inline constexpr u32 PageSize = 4;

    enum class Operation : u32
    {
        Publish, Withdraw, Receive, Snapshot, Activate, ClearPending
    };

    enum class Status : u32
    {
        Accepted, Empty, Invalid, Denied, Duplicate, Changed, Limit,
        Busy, Unavailable, Incompatible
    };

    enum class Source : u8 { Shortcut = 1, Island = 2, Panel = 4 };
    enum class View : u8 { All = 1, System = 2, Actions = 4 };
    enum class Focus : u8 { Anywhere, Own, Outside, Application, Desktop };
    enum class Launch : u8 { Background, Foreground, Declared };

    struct Definition
    {
        char Id[48]{};
        char Russian[96]{};
        char English[96]{};
        char Keywords[256]{};
        char Icon[32]{};
        char Application[48]{};
        Focus When{};
        Launch How{};
        u8 Sources{7}, Views{7};
    };

    // The kernel fills in every owner. Both numbers are required even
    // after the process table has reused the same slot.
    struct Owner
    {
        u32 Process{}, Generation{};
        char Bundle[24]{};
        char Identity[48]{};
    };

    struct Publication
    {
        u64 Previous{};
        Definition Value{};
    };

    struct Entry
    {
        u64 Lease{};
        Owner Provider{};
        Definition Value{};
    };

    struct Query
    {
        u64 Revision{};
        u32 Cursor{};
        u32 Focused{};
    };

    struct Page
    {
        u64 Revision{};
        u32 Next{}, Count{};
        Owner Active{};
        Entry Items[PageSize]{};
    };

    // A declared command may wait for a newly launched application to
    // bind its handler. A live command always addresses one exact lease.
    struct Activation
    {
        u64 Lease{};
        char Identity[48]{};
        char Id[48]{};
        u32 Focused{};
        u32 Target{};
        View Scope{};
        Source From{};
    };

    struct Invocation
    {
        u64 Lease{};
        u64 Sequence{};
        char Id[48]{};
        View Scope{};
        Source From{};
    };

    static_assert(sizeof(Definition) == 580);
    static_assert(sizeof(Owner) == 80);
    static_assert(sizeof(Invocation) == 72);
    static_assert(sizeof(Page) < 4096);
}
