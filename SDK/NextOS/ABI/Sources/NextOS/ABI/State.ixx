/*
    NextOS - Abi
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi {

inline constexpr u32 kStateKeyCap     = 64u;
inline constexpr u32 kStateValCap     = 512u;
inline constexpr u32 kStateMaxEntries = 256u;
inline constexpr u32 kStateMaxSchemas = 13u;
inline constexpr u32 kStateTxRingCap  = 64u;
inline constexpr u32 kStateDeltaCap   = 64u;

// Known NextState system schema Type IDs and versions.
inline constexpr u32 kTypeUiConfig             = 0x7348C719u;
inline constexpr u16 kTypeUiConfigVer          = 2u;
inline constexpr u32 kTypeSystemPolicy         = 0x4BA8A9A7u;
inline constexpr u16 kTypeSystemPolicyVer      = 2u;
inline constexpr u32 kTypeQuotaPolicy          = 0xCD2328B6u;
inline constexpr u16 kTypeQuotaPolicyVer       = 1u;
inline constexpr u32 kTypeNetConfig            = 0x88F75A89u;
inline constexpr u16 kTypeNetConfigVer         = 1u;
inline constexpr u32 kTypeServiceConfig        = 0x9A150D45u;
inline constexpr u16 kTypeServiceConfigVer     = 1u;
inline constexpr u32 kTypeWorkspaceManifest    = 0xEF4BFF01u;
inline constexpr u16 kTypeWorkspaceManifestVer = 1u;
inline constexpr u32 kTypeNdsDevConfig         = 0x4E445343u; // "NDSC"
inline constexpr u16 kTypeNdsDevConfigVer      = 1u;
inline constexpr u32 kTypeNdsController        = 0x4E445352u; // "NDSR"
inline constexpr u16 kTypeNdsControllerVer     = 1u;
inline constexpr u32 kTypeServiceLifecycle     = 0x5356434Cu; // "SVCL"
inline constexpr u16 kTypeServiceLifecycleVer  = 1u;
inline constexpr u32 kTypeFsMount              = 0x4E564653u; // "NVFS"
inline constexpr u16 kTypeFsMountVer           = 1u;

inline constexpr u32 kTypeFileLabels = 0x464C424Cu; // FLBL
inline constexpr u32 kTypeFileAssociation = 0x46415353u; // FASS
inline constexpr u32 kTypeVaultPreferences = 0x564C5450u; // VLTP
inline constexpr u16 kUserPreferenceVersion = 1u;

namespace StateDeltaOp {
inline constexpr u32 None   = 0u;
inline constexpr u32 Put    = 1u;
inline constexpr u32 Update = 2u;
inline constexpr u32 Del    = 3u;
} // namespace StateDeltaOp

// Syscall sub-operations for OpCode::State (arg0 = StateSysOp).
// Wire calling conventions:
//   Get(0):         arg1=key_ptr, arg2=val_out, arg3=val_cap, deadline_ns=key_len(opt) -> data0=val_len
//   Set(1):         arg1=key_ptr, arg2=val_ptr, arg3=val_len, deadline_ns=key_len(opt)
//   Health(2):      (none) -> result=kOk or kErrIo
//   PolicyQuery(3): (reserved)
//   BootEpoch(4):   (none) -> data0=boot_epoch
//   PutTyped(5):    arg1=&StatePutTypedReq, arg2=sizeof(StatePutTypedReq) -> data0=txid, data1=obj_id
//   GetTyped(6):    arg1=key_ptr, arg2=&StateGetTypedResp, arg3=sizeof(StateGetTypedResp), deadline_ns=key_len -> data0=val_len
//   DelTyped(7):    arg1=key_ptr, arg2=key_len, arg3=actor_ptr(opt) -> data0=txid
//   ListSchemas(8): arg1=StateSchemaWire*, arg2=count -> result=copied, data0=total
//   EnumObjects(9): arg1=StateObjMetaWire*, arg2=count, arg3=type_filter(0=all) -> result=copied, data0=total
//   ListTx(10):     arg1=StateTxWire*, arg2=count -> result=copied, data0=total
//   Stats(11):      arg1=&StateStatsWire, arg2=sizeof(StateStatsWire)
//   PollDeltas(12): arg1=after_txid, arg2=StateDeltaWire*, arg3=count -> result=copied, data0=latest_txid
//   VerifyCrc(13):  (none) -> result=kOk or kErrIo, data0=slot_a_crc, data1=slot_b_crc
//   QueryByType(14):arg1=type_id, arg2=StateObjMetaWire*, arg3=count -> result=copied, data0=total
enum class StateSysOp : u32 {
    Get         = 0u,
    Set         = 1u,
    Health      = 2u,
    PolicyQuery = 3u,
    BootEpoch   = 4u,
    PutTyped    = 5u,
    GetTyped    = 6u,
    DelTyped    = 7u,
    ListSchemas = 8u,
    EnumObjects = 9u,
    ListTx      = 10u,
    Stats       = 11u,
    PollDeltas  = 12u,
    VerifyCrc   = 13u,
    QueryByType = 14u,
    Snapshot    = 15u,
    History     = 16u,
    Commit      = 17u,
    Revert      = 18u,
    Changes     = 19u,
    Installations = 20u,
};

struct StateSchemaWire {
    u32  type_id{};
    u16  version{};
    u16  field_count{};
    u32  live_count{};
    u32  payload_max{};
    char name[32]{};
    char fields_summary[64]{};
};

static_assert(sizeof(StateSchemaWire) == 112);
static_assert(alignof(StateSchemaWire) == 4);

struct StateObjMetaWire {
    u64  obj_id{};
    u32  type_id{};
    u16  schema_ver{};
    u16  reserved0{};
    u32  generation{};
    u32  flags{};
    u32  owner_role{};
    u32  reserved1{};
    u64  updated_txid{};
    u64  updated_ts_ns{};
    u32  val_len{};
    u32  crc32c{};
    char key[kStateKeyCap]{};
    char owner[24]{};
    char summary[80]{};
};

static_assert(sizeof(StateObjMetaWire) == 224);
static_assert(alignof(StateObjMetaWire) == 8);

struct StateTxWire {
    u64  txid{};
    u64  ts_ns{};
    u64  obj_id{};
    u32  type_id{};
    u32  op_kind{};
    char actor[24]{};
    char target[32]{};
    char diff[64]{};
};

static_assert(sizeof(StateTxWire) == 152);
static_assert(alignof(StateTxWire) == 8);

struct StateDeltaWire {
    u64  txid{};
    u64  obj_id{};
    u32  type_id{};
    u32  new_gen{};
    u32  op_kind{};
    u32  val_len{};
    char key[48]{};
};

static_assert(sizeof(StateDeltaWire) == 80);
static_assert(alignof(StateDeltaWire) == 8);

struct StateStatsWire {
    u64 committed_txid{};
    u64 boot_epoch{};
    u32 live_objects{};
    u32 max_objects{};
    u32 schema_count{};
    u32 tx_log_count{};
    u64 delta_seq{};
    u32 slot_a_crc{};
    u32 slot_b_crc{};
    u32 crc_ok{};
    u32 flags{};
};

static_assert(sizeof(StateStatsWire) == 56);
static_assert(alignof(StateStatsWire) == 8);

struct StatePutTypedReq {
    char key[kStateKeyCap]{};
    u32  type_id{};
    u16  schema_ver{};
    u16  reserved0{};
    u32  flags{};
    u32  owner_role{};
    char owner[24]{};
    char summary[80]{};
    u32  val_len{};
    u32  reserved1{};
    u8   val[kStateValCap]{};
};

static_assert(sizeof(StatePutTypedReq) == 704);
static_assert(alignof(StatePutTypedReq) == 4);

struct StateGetTypedResp {
    StateObjMetaWire meta{};
    u8               val[kStateValCap]{};
};

static_assert(sizeof(StateGetTypedResp) == 736);
static_assert(alignof(StateGetTypedResp) == 8);

} // namespace next::abi
