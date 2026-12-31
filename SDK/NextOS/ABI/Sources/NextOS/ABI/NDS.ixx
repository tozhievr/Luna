/*
    NextOS - Abi
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi {

using DevId        = u64;
using ControllerId = u32;
using ServiceId    = u32;

inline constexpr DevId kInvalidDevId           = 0ull;
inline constexpr u32   kMaxDevServices         = 8u;
inline constexpr u32   kDevInfoSubServiceSlots = 4u;

[[nodiscard]] constexpr auto make_dev_id(u16 epoch, u32 index, u16 gen) noexcept -> DevId {
    return (static_cast<u64>(epoch) << 48)
         | (static_cast<u64>(index) << 16)
         | static_cast<u64>(gen);
}

[[nodiscard]] constexpr auto dev_id_epoch(DevId id) noexcept -> u16 {
    return static_cast<u16>((id >> 48) & 0xFFFFull);
}

[[nodiscard]] constexpr auto dev_id_index(DevId id) noexcept -> u32 {
    return static_cast<u32>((id >> 16) & 0xFFFFFFFFull);
}

[[nodiscard]] constexpr auto dev_id_gen(DevId id) noexcept -> u16 {
    return static_cast<u16>(id & 0xFFFFull);
}

enum class BusKind : u8 {
    Root    = 0u,
    Acpi    = 1u,
    Pci     = 2u,
    Usb     = 3u,
    UsbIf   = 4u,
    Virtual = 5u,
};

enum class DevState : u8 {
    Discovered = 0u,
    Configured = 1u,
    Matching   = 2u,
    Probing    = 3u,
    Bound      = 4u,
    Quiescing  = 5u,
    Removing   = 6u,
    Removed    = 7u,
    Failed     = 8u,
};

[[nodiscard]] constexpr auto dev_state_name(DevState s) noexcept -> char const* {
    switch (s) {
    case DevState::Discovered: return "Discovered";
    case DevState::Configured: return "Configured";
    case DevState::Matching:   return "Matching";
    case DevState::Probing:    return "Probing";
    case DevState::Bound:      return "Bound";
    case DevState::Quiescing:  return "Quiescing";
    case DevState::Removing:   return "Removing";
    case DevState::Removed:    return "Removed";
    case DevState::Failed:     return "Faulted";
    }
    return "Unknown";
}

enum class SvcStage : u8 {
    Unloaded = 0u,
    PreInit  = 1u,
    Init     = 2u,
    Mount    = 3u,
    InWork   = 4u,
    Shutdown = 5u,
    Destroy  = 6u,
    Faulted  = 7u,
};

[[nodiscard]] constexpr auto svc_stage_can_transition(SvcStage from, SvcStage to) noexcept -> bool {
    if (from == to) return true;
    switch (from) {
    case SvcStage::Unloaded:
        return to == SvcStage::PreInit;
    case SvcStage::PreInit:
        return to == SvcStage::Init || to == SvcStage::Shutdown
            || to == SvcStage::Destroy || to == SvcStage::Faulted;
    case SvcStage::Init:
        return to == SvcStage::Mount || to == SvcStage::Shutdown
            || to == SvcStage::Destroy || to == SvcStage::Faulted;
    case SvcStage::Mount:
        return to == SvcStage::InWork || to == SvcStage::Shutdown
            || to == SvcStage::Destroy || to == SvcStage::Faulted;
    case SvcStage::InWork:
        return to == SvcStage::Shutdown || to == SvcStage::Faulted;
    case SvcStage::Shutdown:
        return to == SvcStage::Destroy || to == SvcStage::PreInit || to == SvcStage::Faulted;
    case SvcStage::Faulted:
        return to == SvcStage::Shutdown || to == SvcStage::Destroy || to == SvcStage::PreInit;
    case SvcStage::Destroy:
        return to == SvcStage::Unloaded || to == SvcStage::PreInit;
    }
    return false;
}

[[nodiscard]] constexpr auto svc_stage_name(SvcStage s) noexcept -> char const* {
    switch (s) {
    case SvcStage::Unloaded: return "Unloaded";
    case SvcStage::PreInit:  return "PreInit";
    case SvcStage::Init:     return "Init";
    case SvcStage::Mount:    return "Mount";
    case SvcStage::InWork:   return "InWork";
    case SvcStage::Shutdown: return "Shutdown";
    case SvcStage::Destroy:  return "Destroy";
    case SvcStage::Faulted:  return "Faulted";
    }
    return "Unknown";
}

enum class ServiceDomain : u8 {
    KernelCoro = 0u,
    UserVela    = 1u,
    Either     = 2u,
};

enum class ServiceQuality : u8 {
    Fallback  = 0u,
    Class     = 1u,
    Vendor    = 2u,
    Certified = 3u,
};

enum class BindPolicy : u8 {
    Exclusive     = 0u,
    SharedRead    = 1u,
    MultiFunction = 2u,
};

enum class ResKind : u8 {
    Mmio      = 0u,
    Io        = 1u,
    Irq       = 2u,
    BusNum    = 3u,
    DmaWindow = 4u,
};

enum class ResFlags : u16 {
    None       = 0u,
    Prefetch   = 1u << 0,
    Bit64      = 1u << 1,
    Rom        = 1u << 2,
    SharedIrq  = 1u << 3,
    FwAssigned = 1u << 4,
};

[[nodiscard]] constexpr auto operator|(ResFlags a, ResFlags b) noexcept -> ResFlags {
    return static_cast<ResFlags>(static_cast<u16>(a) | static_cast<u16>(b));
}

enum class IfaceKind : u16 {
    None    = 0u,
    Blk     = 1u,
    Nic     = 2u,
    Input   = 3u,
    Snd     = 4u,
    Vcap    = 5u,
    Gpu     = 6u,
    Display = 7u,
    UsbRaw  = 8u,
    PciRaw  = 9u,
};

[[nodiscard]] constexpr auto iface_bit(IfaceKind k) noexcept -> u32 {
    u32 const v = static_cast<u32>(k);
    return (v == 0u || v >= 32u) ? 0u : (1u << v);
}

enum class IommuMode : u8 {
    Strict      = 0u,
    Lazy        = 1u,
    Passthrough = 2u,
    Disabled    = 3u,
};

enum class UsbAuthPolicy : u8 {
    All          = 0u,
    InternalOnly = 1u,
    Manual       = 2u,
};

enum class DevEventKind : u16 {
    None          = 0u,
    Add           = 1u,
    RemovePending = 2u,
    Remove        = 3u,
    Bind          = 4u,
    Unbind        = 5u,
    Change        = 6u,
    Error         = 7u,
    AuthRequired  = 8u,
    GpuReset      = 9u,
    MediaChange   = 10u,
    Hpd           = 11u,
};

inline constexpr u32 kWsRequestAbiVersion = 2u;

enum class WsBufDir : u8 {
    None       = 0u,
    ToDevice   = 1u,
    FromDevice = 2u,
    Bidir      = 3u,
};

struct WsRequestHeader {
    u32      abi_version{kWsRequestAbiVersion};
    u32      size{sizeof(WsRequestHeader)};
    u32      opcode{};
    u32      flags{};
    u64      workspace_epoch{};
    u64      service_generation{};
    u64      op_id{};
    u64      deadline_ns{};
    // Strictly handle + offset + length + direction — ZERO raw pointers across AS!
    u64      buffer_handle{};
    u64      buffer_offset{};
    u64      buffer_length{};
    WsBufDir direction{WsBufDir::None};
    u8       reserved[7]{};
};

static_assert(sizeof(WsRequestHeader) == 80);
static_assert(alignof(WsRequestHeader) == 8);

// The startup page is read-only. Addresses below are local mappings
// created by the kernel, never supplied by an IPC sender.
inline constexpr u32 kDriverLaunchOffset = 1024;
struct DriverLaunch
{
    u32 Version{};
    u32 Size{};
    u64 Workspace{};
    u64 Epoch{};
    u64 Generation{};
    u32 Inbox{};
    u32 Outbox{};
    u64 BufferHandle{};
    u64 BufferBase{};
    u64 BufferBytes{};
    u64 BarBase{};
    u64 BarBytes{};
    u32 BarIndex{};
    u32 Reserved{};
};

static_assert(sizeof(DriverLaunch) == 88);

enum class DevReqKind : u16 {
    Nop             = 0u,
    Probe           = 1u,
    Remove          = 2u,
    Quiesce         = 3u,
    Reset           = 4u,
    Health          = 5u,
    Info            = 6u,
    BlkRead         = 10u,
    BlkWrite        = 11u,
    BlkFlush        = 12u,
    BlkDiscard      = 13u,
    BlkIdentify     = 14u,
    NicOpen         = 20u,
    NicStop         = 21u,
    NicTx           = 22u,
    NicRxPoll       = 23u,
    NicLink         = 24u,
    NicStats        = 25u,
    InputPoll       = 30u,
    InputSetLed     = 31u,
    InputReportDesc = 32u,
    SndPrepare      = 40u,
    SndTrigger      = 41u,
    SndPointer      = 42u,
    SndCodecInfo    = 43u,
    SndMix          = 44u,
    VcapEnumFmt     = 50u,
    VcapSetFmt      = 51u,
    VcapStream      = 52u,
    VcapDequeue     = 53u,
    GpuAllocBo      = 60u,
    GpuFreeBo       = 61u,
    GpuVmBind       = 62u,
    GpuSubmit       = 63u,
    GpuFenceWait    = 64u,
    GpuTdrReset     = 65u,
    GpuSubmitRcs    = 66u,
    GpuEncodeBlit   = 67u,
    DispModeset     = 70u,
    DispFlip        = 71u,
    DispHandoff     = 72u,
    DispEdid        = 73u,
    DispSetCursor   = 74u,
    DispBacklight   = 75u,
};

// Encode only. GPU virtual addresses are checked against the owning BO
// again by the kernel on submission. No CPU pointers are exchanged here.
struct LinearBlit
{
    u64 Destination{};
    u64 Source{};
    u32 DestinationPitch{};
    u32 SourcePitch{};
    u32 DestinationXY{};
    u32 SourceXY{};
    u32 Width{};
    u32 Height{};
    u32 Color{};
    u32 Copy{};
    u32 Commands[12]{};
};

static_assert(sizeof(LinearBlit) == 96);

enum class DevCtlSubOp : u16 {
    Enum         = 1u,
    Info         = 2u,
    MatchExplain = 3u,
    Bind         = 4u,
    Unbind       = 5u,
    Rescan       = 6u,
    PollEvents   = 7u,
    SetPolicy    = 8u,
    SubmitReq    = 9u,
    Stats        = 10u,
    HotplugSim   = 11u,
    Authorize    = 12u,
    AttachCtrl        = 13u,
    IpcOpen           = 14u,
    IpcSend           = 15u,
    IpcRecv           = 16u,
    QueryConfig       = 17u,
    ReportSvcStage    = 18u,
    EnumSvcLifecycles = 19u,
    FaultInfo         = 20u,
    Health            = 21u,
    PowerSnapshot     = 22u,
    StorageSnapshot   = 23u,
};

enum class MatchFlags : u32 {
    Vendor      = 1u << 0,
    Device      = 1u << 1,
    Subsys      = 1u << 2,
    RevRange    = 1u << 3,
    ClassBase   = 1u << 4,
    ClassSub    = 1u << 5,
    ClassProg   = 1u << 6,
    UsbVid      = 1u << 7,
    UsbPid      = 1u << 8,
    UsbBcdRange = 1u << 9,
    UsbDevClass = 1u << 10,
    UsbDevSub   = 1u << 11,
    UsbDevProto = 1u << 12,
    UsbIfClass  = 1u << 13,
    UsbIfSub    = 1u << 14,
    UsbIfProto  = 1u << 15,
    UsbIfNum    = 1u << 16,
    AcpiHid     = 1u << 17,
    AcpiCid     = 1u << 18,
    VirtualName = 1u << 19,
};

[[nodiscard]] constexpr auto operator|(MatchFlags a, MatchFlags b) noexcept -> MatchFlags {
    return static_cast<MatchFlags>(static_cast<u32>(a) | static_cast<u32>(b));
}

[[nodiscard]] constexpr auto match_has(u32 mask, MatchFlags f) noexcept -> bool {
    return (mask & static_cast<u32>(f)) == static_cast<u32>(f);
}

struct DevResource {
    ResKind kind{ResKind::Mmio};
    u8      index{};
    u16     flags{};
    u32     reserved{};
    u64     start{};
    u64     size{};
};

static_assert(sizeof(DevResource) == 24);

struct DevMatchKey {
    BusKind bus{BusKind::Root};
    u8      pci_bus{};
    u8      pci_dev{};
    u8      pci_fn{};
    u16     vendor{};
    u16     device{};
    u16     subvendor{};
    u16     subdevice{};
    u32     class_rev{};
    u16     usb_vid{};
    u16     usb_pid{};
    u16     usb_bcd{};
    u8      usb_dev_class{};
    u8      usb_dev_sub{};
    u8      usb_dev_proto{};
    u8      usb_if_class{};
    u8      usb_if_sub{};
    u8      usb_if_proto{};
    u8      usb_if_num{};
    u8      reserved0{};
    char    acpi_hid[16]{};
    char    acpi_cid[16]{};
    char    virt_name[24]{};
};

static_assert(sizeof(DevMatchKey) == 88);

struct DevMatchRule {
    BusKind bus{BusKind::Root};
    u8      rev_min{};
    u8      rev_max{};
    u8      usb_if_num{};
    u32     flags{};
    u16     vendor{};
    u16     device{};
    u16     subvendor{};
    u16     subdevice{};
    u32     class24{};
    u32     class_mask{};
    u16     usb_vid{};
    u16     usb_pid{};
    u16     bcd_min{};
    u16     bcd_max{};
    u8      usb_dev_class{};
    u8      usb_dev_sub{};
    u8      usb_dev_proto{};
    u8      usb_if_class{};
    u8      usb_if_sub{};
    u8      usb_if_proto{};
    u8      rsv0{};
    u8      rsv1{};
    char    hid_or_name[16]{};
    u64     driver_data{};
};

static_assert(sizeof(DevMatchRule) == 64);

inline constexpr u32 kServiceRuleCapacity = 6;

struct ServiceManifest {
    char           name[32]{};
    u32            version{1u};
    u8             priority{128u};
    ServiceQuality quality{ServiceQuality::Class};
    ServiceDomain  domain{ServiceDomain::KernelCoro};
    BindPolicy     bind_policy{BindPolicy::Exclusive};
    u32            iface_mask{};
    u32            cap_mask{};
    u8             sync_probe{};
    u8             rebind_from_fallback{};
    u8             requires_iommu{};
    u8             reserved0{};
    u32            rule_count{};
    DevMatchRule   rules[kServiceRuleCapacity]{};

    // A truncated list can change which driver owns a device. Preserve
    // the invalid state so registration rejects the entire manifest.
    bool Append(DevMatchRule const& Rule) noexcept
    {
        if (rule_count >= kServiceRuleCapacity)
        {
            rule_count = kServiceRuleCapacity + 1;
            return false;
        }
        rules[rule_count] = Rule;
        ++rule_count;
        return true;
    }

    bool ValidRules() const noexcept
    {
        return rule_count <= kServiceRuleCapacity;
    }
};

static_assert(sizeof(ServiceManifest) == 440);

struct DevAsyncReq {
    u64        req_id{};
    DevId      dev_id{kInvalidDevId};
    DevReqKind kind{DevReqKind::Nop};
    u16        flags{};
    u32        size{sizeof(DevAsyncReq)};
    u64        deadline_ns{};
    u64        arg0{};
    u64        arg1{};
    u64        arg2{};
    u64        arg3{};
};

static_assert(sizeof(DevAsyncReq) == 64);

struct DevAsyncResp {
    u64 req_id{};
    i64 status{};
    u64 data0{};
    u64 data1{};
};

static_assert(sizeof(DevAsyncResp) == 32);

struct DevEventRec {
    u64          seq{};
    u64          ts_ns{};
    DevEventKind kind{DevEventKind::None};
    u16          flags{};
    u32          iface_mask{};
    DevId        dev_id{kInvalidDevId};
    DevId        parent_id{kInvalidDevId};
    u64          data0{};
};

static_assert(sizeof(DevEventRec) == 48);

struct DevInfoRec {
    DevId         id{kInvalidDevId};
    DevId         parent_id{kInvalidDevId};
    BusKind       bus{BusKind::Root};
    DevState      state{DevState::Discovered};
    u8            authorized{1u};
    u8            external_facing{};
    u8            gone{};
    u8            quarantined{};
    u16           res_count{};
    ControllerId  controller_id{};
    ServiceId     service_id{};
    u32           iface_mask{};
    u32           controller_pid{};
    u64           iface_caps{};
    u32           ipc_chan_id{};
    ServiceDomain domain{ServiceDomain::KernelCoro};
    u8            service_count{};
    u16           reserved_flags{};
    DevMatchKey   key{};
    char          controller_name[24]{};
    char          service_name[32]{};
    char          sub_services[4][24]{};
};

static_assert(sizeof(DevInfoRec) == 296);

struct NdsCtrlAttachRec {
    DevId         dev_id{kInvalidDevId};
    u32           controller_pid{};
    u32           ipc_chan_id{};
    ServiceDomain domain{ServiceDomain::UserVela};
    u8            sub_service_count{};
    u16           flags{};
    u32           reserved{};
    char          controller_name[24]{};
    char          sub_services[4][24]{};
};

static_assert(sizeof(NdsCtrlAttachRec) == 144);

struct NdsIpcXferRec {
    u32 chan_id{};
    u32 op{};
    u64 req_id{};
    u64 buf_ptr{};
    u32 buf_len{};
    i32 status{};
    u32 src_pid{};
    u32 flags{};
};

static_assert(sizeof(NdsIpcXferRec) == 40);

struct DevMatchExplainRec {
    ServiceId      service_id{};
    u32            specificity{};
    i32            policy_rank{};
    u8             priority{};
    ServiceQuality quality{ServiceQuality::Fallback};
    u8             denied{};
    u8             pinned{};
    u32            version{};
    char           service_name[32]{};
};

static_assert(sizeof(DevMatchExplainRec) == 52);

struct NdsStatsRec {
    u32           device_count{};
    u32           bound_count{};
    u32           failed_count{};
    u32           controller_count{};
    u32           service_count{};
    u32           iommu_units{};
    IommuMode     iommu_mode{IommuMode::Lazy};
    UsbAuthPolicy usb_auth{UsbAuthPolicy::InternalOnly};
    u16           rsv{};
    u64           reqs_dispatched{};
    u64           reqs_completed{};
    u64           reqs_failed{};
    u64           hotplug_events{};
    u64           hotplug_storms{};
    u64           events_dropped{};
};

static_assert(sizeof(NdsStatsRec) == 80);

struct NdsDevConfig {
    DevId        dev_id{kInvalidDevId};
    DevId        parent_id{kInvalidDevId};
    ControllerId controller_id{};
    u32          ipc_chan_id{};
    BusKind      bus{BusKind::Root};
    IommuMode    iommu_mode{IommuMode::Lazy};
    u8           authorized{1u};
    u8           external_facing{};
    u8           usb_speed{};
    u8           usb_slot_id{};
    u8           usb_cfg_val{};
    u8           usb_if_num{};
    u8           usb_ep_in{};
    u8           usb_ep_out{};
    u8           usb_ep_intr{};
    u8           res_count{};
    u16          usb_max_pkt_in{};
    u16          usb_max_pkt_out{};
    u16          usb_max_pkt_intr{};
    u16          config_gen{};
    u32          iface_mask{};
    u8           usb_alt_setting{};
    u8           usb_reserved[3]{};
    u32          reserved_pad{};
    u64          iface_caps{};
    u64          state_txid{};
    u64          discovered_ts_ns{};
    DevMatchKey  key{};
    DevResource  resources[8]{};
    char         controller_name[24]{};
    char         assigned_services[4][24]{};
};

static_assert(sizeof(NdsDevConfig) == 480);
static_assert(alignof(NdsDevConfig) == 8);

struct SvcLifecycleRec {
    ServiceId     service_id{};
    ControllerId  controller_id{};
    DevId         dev_id{kInvalidDevId};
    u32           pid{};
    SvcStage      stage{SvcStage::Unloaded};
    SvcStage      prev_stage{SvcStage::Unloaded};
    ServiceDomain domain{ServiceDomain::UserVela};
    u8            flags{};
    u32           transition_count{};
    u32           reserved{};
    u64           config_txid{};
    u64           last_transition_ns{};
    u64           reqs_handled{};
    char          service_name[32]{};
    char          controller_name[24]{};
};

static_assert(sizeof(SvcLifecycleRec) == 112);
static_assert(alignof(SvcLifecycleRec) == 8);

// Read-only event, newest first. No kernel pointers or process payloads.
enum class NdsHealthState : u8 { Pending, Fault, Verifying, Verified, Limited, Blocked };
// Capacity is reported in mWh (unit 0) or mAh (unit 1). Percent 255 is unknown.
struct NdsPowerSource {
    char name[5]{};
    u8 adapter{}, state{}, unit{}, percent{255}, issue{};
    u16 reserved{};
    u32 detail{}, remaining{}, full{};
};
struct NdsPowerSnapshot {
    u64 sequence{}, time_ns{};
    u32 count{}, omitted{}, aml_error{}, ec_error{};
    NdsPowerSource sources[8]{};
};
static_assert(sizeof(NdsPowerSnapshot) == 224);

// Passive, boot-local observations of the selected system drive. No LBAs or serial numbers.
enum class NdsStorageBus : u8 { Unknown, NVMe, SATA };
enum class NdsStorageState : u8 { Unknown, Observed, Slow, Recovering, ReadOnly, Offline };
struct NdsStorageSnapshot {
    u64 reads{}, writes{}, flushes{}, read_bytes{}, written_bytes{};
    u64 timeouts{}, late_cq{}, status_errors{}, protocol_errors{}, integrity_errors{};
    u64 last_success_ns{}, last_fault_ns{}, worst_sync_us{};
    u32 resets{}, verified{}, recent_count{}, slow_count{}, p95_sync_us{}, last_code{};
    NdsStorageState state{};
    u8 uncertain{};
    NdsStorageBus bus{};
    u8 port{}, reserved[4]{};
    char last_stage[32]{};
};
static_assert(sizeof(NdsStorageSnapshot) == 168);

// Read-only DevCtl::Health selector for the last Xe-LP render test.
// Ordinary sequence cursors remain bounded by the circular history.
inline constexpr u64 kNdsLastRenderTest = ~u64{0};
inline constexpr u64 kNdsGraphicsMemory = ~u64{1};
inline constexpr u64 kNdsDiscreteRender = ~u64{2};

// Live keyboard snapshots are separate from the rolling event journal.
// One row per USB slot, regardless of how many HID interfaces it exposes.
// The key is the encoded slot and the code packs VID (high) and PID (low).
inline constexpr u64 kNdsUsbKeyboard = ~u64{15};
inline constexpr u32 kNdsUsbKeyboardLimit = 12;

struct NdsHealthRec {
    u64 sequence{}, time_ns{}, key{};
    u32 code{}, attempt{};
    NdsHealthState state{};
    char source[16]{};
    char stage[32]{};
    char action[40]{};
    char device[48]{};
    char detail[64]{};
    u8 reserved[7]{};
};
static_assert(sizeof(NdsHealthRec) == 240);

struct DevFaultRec {
    DevId     dev_id{kInvalidDevId};
    ServiceId service_id{};
    u32       reserved0{};
    DevState  state{DevState::Discovered};
    SvcStage  svc_stage{SvcStage::Unloaded};
    u8        quarantined{};
    u8        timed_out{};
    u32       retry_count{};
    i64       last_error{};
    u64       faulted_since_ns{};
    u64       next_retry_ns{};
    u64       backoff_ms{};
    char      stage[24]{};
    char      reason[64]{};
    char      service_name[32]{};
};

static_assert(sizeof(DevFaultRec) == 176);
static_assert(alignof(DevFaultRec) == 8);

} // namespace next::abi
