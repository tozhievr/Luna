/*
    NextOS - System diagnostics
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
import NextOS.ABI.NDS;

export namespace next::abi::diagnostics
{
    enum class Source : u16
    {
        System, Process, Panel, Memory, Hardware, Network, Graphics, State, Storage, Deployment
    };

    enum class Severity : u16
    {
        Info, Notice, Warning, Error, Critical
    };

    enum class Kind : u16
    {
        Started, Stopped, Crashed, TimedOut, Blocked, Limited, Fault,
        Retrying, Verifying, Recovered, Quarantined, Lost, Changed,
        Committed, Rejected, RolledBack, Pressure, Released, Online, Offline
    };

    enum class PanelReport : u32
    {
        None, NoHeartbeat, NoInput, NoFrame, InvalidFrame, Recovered, Retrying,
        Quarantined, UserStop, Closing
    };

    // Numeric codes and short system-owned names only. Arguments, memory
    // addresses, document contents and session credentials never cross here.
    struct Event
    {
        u64 Sequence{};
        u64 Timestamp{};
        u64 Correlation{};
        i64 Code{};
        u64 Value{};
        u32 Process{};
        u32 Device{};
        Source Origin{};
        Severity Level{};
        Kind Type{};
        u16 Reserved{};
        char Label[48]{};
        char Stage[32]{}, Action[40]{};
    };

    static_assert(sizeof(Event) == 176);
    constexpr u16 PanelControl = 0x2000;
    constexpr u16 NetworkControl = 0x2100;
    constexpr u32 Revision = 1;

    struct Page
    {
        static constexpr u32 Capacity = 24;
        u32 Version = Revision;
        u32 Count{};
        u64 First{}, Last{}, Next{}, Overwritten{}, Dropped{};
        Event Entries[Capacity]{};
    };

    enum class Read : u32 { Snapshot = 9, Processes, Events, Devices, Previous, Retention };

    enum class Persistence : u32
    {
        Session, Writable, ReadOnly, Failed
    };

    struct Retention
    {
        u32 Version = Revision;
        Persistence Mode{};
        u64 Boot{}, Previously{}, LastSaved{}, PreviousEnd{}, Invalid{};
    };

    static_assert(sizeof(Retention) == 48);

    enum Metric : u32
    {
        Thermal = 1, Storage = 2, Network = 4, Power = 8, Graphics = 16,
        SessionVolume = 32, Wifi = 64, Connected = 128, Addressed = 256,
        Pressure = 512, Critical = 1024, Storm = 2048
    };

    struct Adapter
    {
        u16 Vendor{}, Device{};
        u32 Width{}, Height{};
        u8 Render{}, Copy{}, Display{}, Fault{};
        u64 Submitted{}, Completed{}, Blits{}, Flips{}, Resets{}, Software{};
    };

    struct Snapshot
    {
        u32 Version = Revision;
        u32 Valid{};
        u64 Time{}, Total{}, Free{}, Heap{}, HeapLimit{};
        u64 Running{}, Idle{}, Completions{}, Incidents{}, Oom{}, Timeouts{};
        u64 PacketsIn{}, PacketsOut{}, BytesIn{}, BytesOut{}, TxFailures{};
        u64 DeviceSequence{}, Coalesced{}, Events{}, Lost{};
        u64 SessionUsed{}, SessionLimit{};
        i32 Celsius{}, Junction{};
        u32 WattsX10{}, NetworkDriver{};
        u32 Tasks{}, ScreenWidth{}, ScreenHeight{}, AdapterCount{};
        NdsStorageSnapshot Disk{};
        NdsPowerSnapshot Battery{};
        Adapter Adapters[4]{};
    };

    enum Role : u16
    {
        System = 1, Panel = 2, Driver = 4, Compiler = 8, Preview = 16,
        WebEngine = 32, Memory = 64, Compositor = 128, Guest = 256, NetworkService = 512
    };

    struct Process
    {
        u32 Id{}, Generation{}, Parent{}, Rights{};
        u64 Started{}, Cpu{}, Mapped{}, Resident{}, SystemCalls{}, LastActive{};
        u64 ReadBytes{}, WrittenBytes{}, Progress{};
        i64 Result{};
        u16 Operation{}, Roles{};
        u8 State{};
        char Label[48]{};
    };

    struct Processes
    {
        static constexpr u32 Capacity = 12;
        u32 Version = Revision;
        u32 Count{}, Next{}, Slots{};
        u64 Timestamp{};
        Process Items[Capacity]{};
    };

    struct Devices
    {
        static constexpr u32 Capacity = 8;
        u32 Version = Revision;
        u32 Count{};
        u64 Next{}, Last{}, Overwritten{};
        NdsHealthRec Items[Capacity]{};
    };
}
