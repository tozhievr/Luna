/*
    NextOS - NextState versioned objects
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
import NextOS.ABI.State;

export namespace next::abi::state
{
    // Pages and transactions can evolve independently of the syscall number.
    // Identifiers remain meaningful across mounts. A cursor also includes
    // its boot epoch, so a subscriber can recognize a different session.
    constexpr u32 Protocol = 1;
    constexpr u32 PageSize = 8;
    constexpr u32 BatchSize = 24;
    constexpr u32 MaxObjects = 192;
    constexpr u32 MaxChanges = 128;
    constexpr u32 KeySize = kStateKeyCap;
    constexpr u32 DataSize = kStateValCap;

    enum class Type : u32
    {
        None, Boolean, Integer, Text, Reference, Appearance, Access, Sound, Display,
        Network, Power, Devices, Applications, NetworkAccess,
        Handler = kTypeFileAssociation, Vault = kTypeVaultPreferences
    };

    enum class Mode : u32 { Session, Durable, Recovered, ReadOnly, Uncertain };
    enum class Outcome : u32
    {
        Accepted, Conflict, Denied, TypeMismatch, BadKey, BadValue, Full,
        BrokenReference, Loop, Expired, Io, Uncertain, Busy, Unavailable,
        RevisionMismatch, Missing, Changed, Limit, Duplicate, Corrupt, Invalid
    };

    enum class Operation : u16 { Set, Remove };
    enum Access : u32
    {
        CanRead = 1, CanWrite = 2, TimeTravel = 4, Manage = 8, Inspect = 16
    };

    struct Appearance
    {
        u8 Theme{}, Language{}, Blur = 1, Accent{}, Island = 1, Layout{};
        u16 Scale = 100;
        u8 Dock = 1, Motion = 1, BlurRadius = 18, Reserved{};
    };

    struct Audio
    {
        u8 Endpoint{}, Surround = 1, SubBass = 1, Warmth = 65;
        i16 Level = 4, Trim = -12;
    };

    struct Screen
    {
        u16 Width = 1920, Height = 1080, Hertz = 60, Reserved{};
    };

    struct Network
    {
        char Address[16]{}, Mask[16]{}, Gateway[16]{}, Dns[16]{}, Proxy[64]{};
        u8 Offline{}, Manual{}, Reserved[6]{};
    };

    struct Energy
    {
        u32 Timeout = 2000;
        u16 DisplaySleep = 15, IdleSleep = 30;
        u8 Profile = 1, Turbo = 1, TimeoutAction{}, Reserved{};
    };

    struct Devices
    {
        u8 Usb = 1, Aspm = 1, Night{}, Dry = 1;
        u16 Kelvin = 4200, Reserved{};
    };

    struct Applications
    {
        u32 Memory = 256;
        u8 Cpu = 50, AutoSync = 1, Reserved[2]{};
    };

    // A one-bit grant never expands the kernel capabilities of a principal.
    // The manager remains able to revoke a grant or undo an accidental lock.
    struct Grants
    {
        u8 EditAppearance = 1, EditSound = 1, EditDisplay = 1, EditVault = 1;
        u8 ReadHandlers = 1, ReadVault = 1, Applications = 1, Reserved{};
        u8 EditNetwork = 1, EditPower = 1, EditDevices = 1, EditApplications = 1;
    };

    struct Value
    {
        Type Class{};
        u16 Schema = 1, Size{};
        u64 Target{};
        char Key[KeySize]{};
        alignas(8) u8 Data[DataSize]{};
    };

    struct Object
    {
        u64 Id{}, Version{}, Timestamp{};
        char Author[32]{};
        Value Field{};
    };

    struct Change
    {
        u64 Sequence{}, Revision{}, Source{};
        u32 Index{}, Group{};
        Object Before{}, After{};
    };

    struct Mutation
    {
        Operation Op{};
        u16 Reserved{};
        u32 Flags{};
        Value Field{};
    };

    struct Cursor
    {
        u64 Epoch{}, Revision{}, Sequence{};
    };

    struct Info
    {
        u32 Version = Protocol;
        Outcome Result{};
        Cursor End{};
        Mode Storage{};
        u32 Total{}, HistorySize{}, AccessMask{};
        u64 Oldest{}, Restored{}, Skipped{};
    };

    struct Query
    {
        u32 Version = Protocol, Offset{};
        Cursor From{};
        u64 At{};
        char Prefix[KeySize]{};
    };

    struct Objects
    {
        Info State{};
        u32 Next{}, Count{};
        Object Items[PageSize]{};
    };

    struct History
    {
        Info State{};
        u32 Next{}, Count{};
        Change Items[PageSize]{};
    };

    struct Delta
    {
        u64 Sequence{}, Revision{}, Id{};
        Type Class{};
        Operation Op{};
        u16 Reserved{};
        char Key[KeySize]{};
    };

    struct Updates
    {
        Info State{};
        u64 Next{};
        u32 Count{};
        bool Resync{};
        u8 Reserved[3]{};
        Delta Items[BatchSize]{};
    };

    struct Transaction
    {
        u32 Version = Protocol, Count{};
        Cursor Base{};
        Mutation Items[BatchSize]{};
    };

    struct Restore
    {
        u32 Version = Protocol, Reserved{};
        Cursor Base{};
        u64 Revision{};
    };

    struct Receipt
    {
        Info State{};
        u32 At{}, Applied{};
    };

    static_assert(sizeof(Appearance) == 12 && sizeof(Grants) == 12);
    static_assert(sizeof(Network) == 136 && sizeof(Energy) == 12);
    static_assert(sizeof(Devices) == 8 && sizeof(Applications) == 8);
    static_assert(sizeof(Audio) == 8 && sizeof(Screen) == 8);
    static_assert(sizeof(Value) == 592 && sizeof(Object) == 648);
    static_assert(sizeof(Mutation) == 600 && sizeof(Change) == 1328);
    static_assert(sizeof(Transaction) == 14432);
}
