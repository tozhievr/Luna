/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
import NextOS.ABI.Async;
import NextOS.ABI.NDS;
import NextOS.ABI.State;
import NextOS.ABI.FS;

export namespace next::abi {

inline constexpr u32 kSyscallPolicyVersion = 6u;

// High-level policy classification checked at syscall entry before any OpCode handler executes.
enum class PolicyClass : u8 {
    AllowNoCap      = 0u, // Benign / self-scoped operation requiring no capability handle
    CapRequired     = 1u, // Must present a valid, non-expired, non-revoked matching capability
    CapOptionalSelf = 2u, // Self-scoped when object == 0; validated against cap table when object != 0
    SubOpDispatch   = 3u, // Exact capability & privilege requirement selected from kSubOpPolicyTable
    SystemOnly      = 4u, // Requires matching capability AND system_role privilege
    Deny            = 5u, // Unconditionally denied with kErrPerm
};

enum class PolicySubOpDomain : u8 {
    None    = 0u,
    DevCtl  = 1u,
    State   = 2u,
    Catalog = 3u,
    Volume = 15u,
    SysInfo = 4u,
    Debug   = 5u,
    Mod     = 6u,
    Vm      = 7u,
    Fs      = 8u,
    Net     = 9u,
    DevMmio = 10u,
    DevIrq  = 11u,
    DevDma  = 12u,
    Scanout = 13u,
    Ipc     = 14u,
};

struct PolicyRuleEntry {
    OpCode            opcode{OpCode::Nop};
    char const*       name{""};
    PolicyClass       cls{PolicyClass::Deny};
    PolicySubOpDomain sub_domain{PolicySubOpDomain::None};
    CapType           primary_cap{CapType::None};
    u32               alt_cap_mask{0u};
    CapRights         required_rights{CapRights::None};
    bool              require_system_role{false};
    bool              audit_on_deny{true};
    bool              audit_on_allow{false};
    u32               sub_op_code{0u};
};

// Helper: bitmask of CapType values accepted by a rule (always includes primary_cap if non-None).
[[nodiscard]] constexpr auto policy_cap_mask(PolicyRuleEntry const& r) noexcept -> u32 {
    u32 m = r.alt_cap_mask;
    if (r.primary_cap != CapType::None) {
        m |= (1u << static_cast<u32>(r.primary_cap));
    }
    return m;
}

// Declarative top-level policy table covering EVERY OpCode in abi/Sources/Native/next/abi/async.ixx.
// Verified at build time by tools/abi-check/check_policy.py.
inline constexpr PolicyRuleEntry kOpPolicyTable[] = {
    { OpCode::Nop,          "Nop",          PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, false, false, 0u },
    { OpCode::Timer,        "Timer",        PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, false, false, 0u },
    { OpCode::Write,        "Write",        PolicyClass::CapRequired,     PolicySubOpDomain::None,     CapType::Stdout,  cap_bit(CapType::Debug),                                             CapRights::Write,                       false, true,  false, 0u },
    { OpCode::Read,         "Read",         PolicyClass::CapRequired,     PolicySubOpDomain::None,     CapType::Stdin,   0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::Sleep,        "Sleep",        PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, false, false, 0u },
    { OpCode::Spawn,        "Spawn",        PolicyClass::CapRequired,     PolicySubOpDomain::None,     CapType::ProcSvc, 0u,                                                                  CapRights::Write,                       false, true,  true,  0u },
    { OpCode::Clock,        "Clock",        PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, false, false, 0u },
    { OpCode::VirtualMachine, "VirtualMachine", PolicyClass::CapRequired, PolicySubOpDomain::Vm, CapType::Vm, 0u, CapRights::Write, false, true, false, 0u },
    { OpCode::VmMap,        "VmMap",        PolicyClass::CapOptionalSelf, PolicySubOpDomain::Vm,       CapType::Vm,      0u,                                                                  CapRights::Read | CapRights::Write,     false, true,  false, 0u },
    { OpCode::VmUnmap,      "VmUnmap",      PolicyClass::CapOptionalSelf, PolicySubOpDomain::Vm,       CapType::Vm,      0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::VmProtect,    "VmProtect",    PolicyClass::CapOptionalSelf, PolicySubOpDomain::Vm,       CapType::Vm,      0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::Cancel,       "Cancel",       PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, false, false, 0u },
    { OpCode::FsOpen,       "FsOpen",       PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::FsClose,      "FsClose",      PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::FsSeek,       "FsSeek",       PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::FsSync,       "FsSync",       PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::FsRemove,     "FsRemove",     PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::FsRename,     "FsRename",     PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::FsPublish,    "FsPublish",    PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::FsDrafts,     "FsDrafts",    PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::Commands,     "Commands",    PolicyClass::CapRequired,     PolicySubOpDomain::None,     CapType::Commands,0u,                                                                  CapRights::Read | CapRights::Write,     false, true,  false, 0u },
    { OpCode::FsRead,       "FsRead",       PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::FsWrite,      "FsWrite",      PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::NetSocket,    "NetSocket",    PolicyClass::CapRequired,     PolicySubOpDomain::Net,      CapType::Net,     0u,                                                                  CapRights::Read | CapRights::Write,     false, true,  false, 0u },
    { OpCode::NetBind,      "NetBind",      PolicyClass::CapRequired,     PolicySubOpDomain::Net,      CapType::Net,     0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::NetListen,    "NetListen",    PolicyClass::CapRequired,     PolicySubOpDomain::Net,      CapType::Net,     0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::NetConnect,   "NetConnect",   PolicyClass::CapRequired,     PolicySubOpDomain::Net,      CapType::Net,     0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::NetSend,      "NetSend",      PolicyClass::CapRequired,     PolicySubOpDomain::Net,      CapType::Net,     0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::NetRecv,      "NetRecv",      PolicyClass::CapRequired,     PolicySubOpDomain::Net,      CapType::Net,     0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::NetClose,     "NetClose",     PolicyClass::CapRequired,     PolicySubOpDomain::Net,      CapType::Net,     0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::NetGate, "NetGate", PolicyClass::CapRequired, PolicySubOpDomain::Net, CapType::Net, 0u, CapRights::Read | CapRights::Write, false, true, false, 0u },
    { OpCode::NetPoll,      "NetPoll",      PolicyClass::CapRequired,     PolicySubOpDomain::Net,      CapType::Net,     0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::Scanout,      "Scanout",      PolicyClass::CapRequired,     PolicySubOpDomain::Scanout,  CapType::Scanout, 0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::FaultHandler, "FaultHandler", PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, false, false, 0u },
    { OpCode::ModOpen,      "ModOpen",      PolicyClass::CapRequired,     PolicySubOpDomain::Mod,      CapType::Module,  0u,                                                                  CapRights::Read | CapRights::Write,     false, true,  false, 0u },
    { OpCode::ModSym,       "ModSym",       PolicyClass::CapRequired,     PolicySubOpDomain::Mod,      CapType::Module,  0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::ModCall,      "ModCall",      PolicyClass::CapRequired,     PolicySubOpDomain::Ipc,      CapType::Module,  0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::ModClose,     "ModClose",     PolicyClass::CapRequired,     PolicySubOpDomain::Mod,      CapType::Module,  0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::RtcRead,      "RtcRead",      PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, false, false, 0u },
    { OpCode::FaultResume,  "FaultResume",  PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, false, false, 0u },
    { OpCode::ModRecv,      "ModRecv",      PolicyClass::CapRequired,     PolicySubOpDomain::Ipc,      CapType::Module,  0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::ModReply,     "ModReply",     PolicyClass::CapRequired,     PolicySubOpDomain::Ipc,      CapType::Module,  0u,                                                                  CapRights::Write,                       false, true,  false, 0u },
    { OpCode::SysInfo,      "SysInfo",      PolicyClass::SubOpDispatch,   PolicySubOpDomain::SysInfo,  CapType::None,    0u,                                                                  CapRights::None,                        false, true,  false, 0u },
    { OpCode::Debug,        "Debug",        PolicyClass::SubOpDispatch,   PolicySubOpDomain::Debug,    CapType::Debug,   0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::State,        "State",        PolicyClass::SubOpDispatch,   PolicySubOpDomain::State,    CapType::State,   0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::DevMmio,      "DevMmio",      PolicyClass::CapRequired,     PolicySubOpDomain::DevMmio,  CapType::DevMmio, 0u,                                                                  CapRights::Read,                        false, true,  true,  0u },
    { OpCode::DevIrq,       "DevIrq",       PolicyClass::CapRequired,     PolicySubOpDomain::DevIrq,   CapType::DevIrq,  0u,                                                                  CapRights::Read,                        false, true,  true,  0u },
    { OpCode::DevDma,       "DevDma",       PolicyClass::CapRequired,     PolicySubOpDomain::DevDma,   CapType::DevDma,  0u,                                                                  CapRights::Read | CapRights::Write,     false, true,  true,  0u },
    { OpCode::FsStat,       "FsStat",       PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::FsReaddir,    "FsReaddir",    PolicyClass::CapRequired,     PolicySubOpDomain::Fs,       CapType::Fs,      0u,                                                                  CapRights::Read,                        false, true,  false, 0u },
    { OpCode::DevCtl,       "DevCtl",       PolicyClass::SubOpDispatch,   PolicySubOpDomain::DevCtl,   CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout), CapRights::Read, false, true, false, 0u },
    { OpCode::FsCatalog,        "Catalog",        PolicyClass::SubOpDispatch,   PolicySubOpDomain::Catalog, CapType::Fs,      cap_bit(CapType::State),                                             CapRights::Read,                        false, true,  false, 0u },
    { OpCode::FsVolume,        "Volume",        PolicyClass::SubOpDispatch,   PolicySubOpDomain::Volume, CapType::Fs,      cap_bit(CapType::State),                                             CapRights::Read,                        false, true,  false, 0u },
    { OpCode::FaultRegister,   "FaultRegister",   PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, true,  false, 0u },
    { OpCode::FaultComplete,   "FaultComplete",   PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, true,  false, 0u },
    { OpCode::FaultUnregister, "FaultUnregister", PolicyClass::AllowNoCap,      PolicySubOpDomain::None,     CapType::None,    0u,                                                                  CapRights::None,                        false, true,  false, 0u },
    { OpCode::RayMap, "RayMap", PolicyClass::CapRequired, PolicySubOpDomain::Vm, CapType::Vm, 0u, CapRights::Read | CapRights::Write, false, true, false, 0u },
    { OpCode::ScriptJob, "ScriptJob", PolicyClass::CapRequired, PolicySubOpDomain::None, CapType::Vm, 0u, CapRights::Write, false, true, false, 0u },
    { OpCode::MarkJob, "MarkJob", PolicyClass::CapRequired, PolicySubOpDomain::None, CapType::Vm, 0u, CapRights::Write, false, true, false, 0u },
    { OpCode::TaskProgress, "TaskProgress", PolicyClass::CapRequired, PolicySubOpDomain::None, CapType::Stdout, 0u, CapRights::Write, false, true, false, 0u },
    { OpCode::Distribution, "Distribution", PolicyClass::CapRequired, PolicySubOpDomain::None, CapType::Fs, 0u, CapRights::Write, false, true, false, 0u },
    { OpCode::LunaJob, "LunaJob", PolicyClass::CapRequired, PolicySubOpDomain::None, CapType::Vm, 0u, CapRights::Write, false, true, false, 0u },
    { OpCode::NextBuildJob, "NextBuildJob", PolicyClass::CapRequired, PolicySubOpDomain::None, CapType::Vm, 0u, CapRights::Write, false, true, false, 0u },
    { OpCode::StudioPreview, "StudioPreview", PolicyClass::CapRequired, PolicySubOpDomain::None, CapType::ProcSvc, cap_bit(CapType::Vm), CapRights::Write, false, true, false, 0u },
    { OpCode::Audio, "Audio", PolicyClass::CapRequired, PolicySubOpDomain::None, CapType::Vm, 0u, CapRights::Read | CapRights::Write, false, true, false, 0u },
    { OpCode::FsMkdir, "FsMkdir", PolicyClass::CapRequired, PolicySubOpDomain::Fs, CapType::Fs, 0u, CapRights::Write, false, true, false, 0u },
};

// Fine-grained sub-op policies separating topology read from device control, state reads vs writes, etc.
inline constexpr PolicyRuleEntry kSubOpPolicyTable[] = {
    // DevCtl: Topology read-only sub-ops (separate from device control!)
    { OpCode::DevCtl, "DevCtl::Enum",              PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout) | cap_bit(CapType::DevMmio), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::Enum) },
    { OpCode::DevCtl, "DevCtl::Info",              PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout) | cap_bit(CapType::DevMmio), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::Info) },
    { OpCode::DevCtl, "DevCtl::MatchExplain",      PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout) | cap_bit(CapType::DevMmio), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::MatchExplain) },
    { OpCode::DevCtl, "DevCtl::PollEvents",        PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout) | cap_bit(CapType::DevMmio), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::PollEvents) },
    { OpCode::DevCtl, "DevCtl::Stats",             PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout) | cap_bit(CapType::DevMmio), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::Stats) },
    { OpCode::DevCtl, "DevCtl::QueryConfig",       PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout) | cap_bit(CapType::DevMmio), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::QueryConfig) },
    { OpCode::DevCtl, "DevCtl::EnumSvcLifecycles", PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout) | cap_bit(CapType::DevMmio), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::EnumSvcLifecycles) },
    { OpCode::DevCtl, "DevCtl::FaultInfo",         PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout) | cap_bit(CapType::DevMmio), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::FaultInfo) },
    { OpCode::DevCtl, "DevCtl::Health",         PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::Health) },
    { OpCode::DevCtl, "DevCtl::PowerSnapshot",         PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::PowerSnapshot) },
    { OpCode::DevCtl, "DevCtl::StorageSnapshot",         PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State) | cap_bit(CapType::Debug) | cap_bit(CapType::Scanout), CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::StorageSnapshot) },

    // DevCtl: Mutating / device control sub-ops (require Write rights; admin policy/bind/auth require SystemOnly)
    { OpCode::DevCtl, "DevCtl::Bind",              PolicyClass::SystemOnly,  PolicySubOpDomain::DevCtl, CapType::ProcSvc, 0u,                                                                  CapRights::Write, true,  true, true,  static_cast<u32>(DevCtlSubOp::Bind) },
    { OpCode::DevCtl, "DevCtl::Unbind",            PolicyClass::SystemOnly,  PolicySubOpDomain::DevCtl, CapType::ProcSvc, 0u,                                                                  CapRights::Write, true,  true, true,  static_cast<u32>(DevCtlSubOp::Unbind) },
    { OpCode::DevCtl, "DevCtl::Rescan",            PolicyClass::SystemOnly,  PolicySubOpDomain::DevCtl, CapType::ProcSvc, 0u,                                                                  CapRights::Write, true,  true, true,  static_cast<u32>(DevCtlSubOp::Rescan) },
    { OpCode::DevCtl, "DevCtl::SetPolicy",         PolicyClass::SystemOnly,  PolicySubOpDomain::DevCtl, CapType::ProcSvc, 0u,                                                                  CapRights::Write, true,  true, true,  static_cast<u32>(DevCtlSubOp::SetPolicy) },
    { OpCode::DevCtl, "DevCtl::SubmitReq",         PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::DevMmio),                                           CapRights::Write, false, true, false, static_cast<u32>(DevCtlSubOp::SubmitReq) },
    { OpCode::DevCtl, "DevCtl::HotplugSim",        PolicyClass::SystemOnly,  PolicySubOpDomain::DevCtl, CapType::ProcSvc, 0u,                                                                  CapRights::Write, true,  true, true,  static_cast<u32>(DevCtlSubOp::HotplugSim) },
    { OpCode::DevCtl, "DevCtl::Authorize",         PolicyClass::SystemOnly,  PolicySubOpDomain::DevCtl, CapType::ProcSvc, 0u,                                                                  CapRights::Write, true,  true, true,  static_cast<u32>(DevCtlSubOp::Authorize) },
    { OpCode::DevCtl, "DevCtl::AttachCtrl",        PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::DevMmio),                                           CapRights::Write, false, true, true,  static_cast<u32>(DevCtlSubOp::AttachCtrl) },
    { OpCode::DevCtl, "DevCtl::IpcOpen",           PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::Module) | cap_bit(CapType::DevMmio),                  CapRights::Write, false, true, false, static_cast<u32>(DevCtlSubOp::IpcOpen) },
    { OpCode::DevCtl, "DevCtl::IpcSend",           PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::Module) | cap_bit(CapType::DevMmio),                  CapRights::Write, false, true, false, static_cast<u32>(DevCtlSubOp::IpcSend) },
    { OpCode::DevCtl, "DevCtl::IpcRecv",           PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::Module) | cap_bit(CapType::DevMmio),                  CapRights::Read,  false, true, false, static_cast<u32>(DevCtlSubOp::IpcRecv) },
    { OpCode::DevCtl, "DevCtl::ReportSvcStage",    PolicyClass::CapRequired, PolicySubOpDomain::DevCtl, CapType::ProcSvc, cap_bit(CapType::State)  | cap_bit(CapType::DevMmio),                  CapRights::Write, false, true, false, static_cast<u32>(DevCtlSubOp::ReportSvcStage) },

    // State: read vs write separation
    { OpCode::State, "State::Get",          PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::Get) },
    { OpCode::State, "State::Set",          PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read | CapRights::Write,   false, true, true,  static_cast<u32>(StateSysOp::Set) },
    { OpCode::State, "State::Health",       PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::Health) },
    { OpCode::State, "State::PolicyQuery",  PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::PolicyQuery) },
    { OpCode::State, "State::BootEpoch",    PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::BootEpoch) },
    { OpCode::State, "State::PutTyped",     PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read | CapRights::Write,   false, true, true,  static_cast<u32>(StateSysOp::PutTyped) },
    { OpCode::State, "State::GetTyped",     PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::GetTyped) },
    { OpCode::State, "State::DelTyped",     PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read | CapRights::Write,   false, true, true,  static_cast<u32>(StateSysOp::DelTyped) },
    { OpCode::State, "State::ListSchemas",  PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::ListSchemas) },
    { OpCode::State, "State::EnumObjects",  PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::EnumObjects) },
    { OpCode::State, "State::ListTx",       PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::ListTx) },
    { OpCode::State, "State::Stats",        PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::Stats) },
    { OpCode::State, "State::PollDeltas",   PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::PollDeltas) },
    { OpCode::State, "State::VerifyCrc",    PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::VerifyCrc) },
    { OpCode::State, "State::QueryByType",  PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::QueryByType) },
    { OpCode::State, "State::Snapshot",     PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::Snapshot) },
    { OpCode::State, "State::History",      PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::History) },
    { OpCode::State, "State::Commit",       PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read | CapRights::Write,   false, true, true,  static_cast<u32>(StateSysOp::Commit) },
    { OpCode::State, "State::Revert",       PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read | CapRights::Write,   false, true, true,  static_cast<u32>(StateSysOp::Revert) },
    { OpCode::State, "State::Changes",      PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::Changes) },
    { OpCode::State, "State::Installations", PolicyClass::CapRequired, PolicySubOpDomain::State, CapType::State, 0u, CapRights::Read,                      false, true, false, static_cast<u32>(StateSysOp::Installations) },

    // File operations: read vs write separation
    { OpCode::FsCatalog, "Catalog::Query",          PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, cap_bit(CapType::State), CapRights::Read,                    false, true, false, static_cast<u32>(CatalogOp::Query) },
    { OpCode::FsCatalog, "Catalog::Snapshot", PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, cap_bit(CapType::State), CapRights::Read,                    false, true, false, static_cast<u32>(CatalogOp::Snapshot) },
    { OpCode::FsCatalog, "Catalog::PendingIndex", PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, 0u, CapRights::Read,                    false, true, false, static_cast<u32>(CatalogOp::PendingIndex) },
    { OpCode::FsCatalog, "Catalog::PublishIndex", PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, 0u, CapRights::Write,                    false, true, false, static_cast<u32>(CatalogOp::PublishIndex) },
    { OpCode::FsCatalog, "Catalog::GetMeta",        PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, cap_bit(CapType::State), CapRights::Read,                    false, true, false, static_cast<u32>(CatalogOp::GetMeta) },
    { OpCode::FsCatalog, "Catalog::ReadRange",      PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, cap_bit(CapType::State), CapRights::Read,                    false, true, false, static_cast<u32>(CatalogOp::ReadRange) },
    { OpCode::FsCatalog, "Catalog::CreateOrUpdate", PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, cap_bit(CapType::State), CapRights::Read | CapRights::Write, false, true, false, static_cast<u32>(CatalogOp::CreateOrUpdate) },
    { OpCode::FsCatalog, "Catalog::SetTags",        PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, cap_bit(CapType::State), CapRights::Read | CapRights::Write, false, true, false, static_cast<u32>(CatalogOp::SetTags) },
    { OpCode::FsCatalog, "Catalog::SetStar",        PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, cap_bit(CapType::State), CapRights::Read | CapRights::Write, false, true, false, static_cast<u32>(CatalogOp::SetStar) },
    { OpCode::FsCatalog, "Catalog::Delete",         PolicyClass::CapRequired, PolicySubOpDomain::Catalog, CapType::Fs, cap_bit(CapType::State), CapRights::Read | CapRights::Write, false, true, false, static_cast<u32>(CatalogOp::Delete) },
    { OpCode::FsVolume, "Volume::ListVolumes",    PolicyClass::CapRequired, PolicySubOpDomain::Volume, CapType::Fs, cap_bit(CapType::State), CapRights::Read,                    false, true, false, static_cast<u32>(VolumeOp::ListVolumes) },
    { OpCode::FsVolume, "Volume::ReadVolDir",     PolicyClass::CapRequired, PolicySubOpDomain::Volume, CapType::Fs, cap_bit(CapType::State), CapRights::Read,                    false, true, false, static_cast<u32>(VolumeOp::ReadVolDir) },
    { OpCode::FsVolume, "Volume::ReadVolFile",    PolicyClass::CapRequired, PolicySubOpDomain::Volume, CapType::Fs, cap_bit(CapType::State), CapRights::Read,                    false, true, false, static_cast<u32>(VolumeOp::ReadVolFile) },
    { OpCode::FsVolume, "Volume::ReadStream",     PolicyClass::CapRequired, PolicySubOpDomain::Volume, CapType::Fs, cap_bit(CapType::State), CapRights::Read,                    false, true, false, static_cast<u32>(VolumeOp::ReadStream) },
    { OpCode::FsVolume, "Volume::ImportFromVol",  PolicyClass::CapRequired, PolicySubOpDomain::Volume, CapType::Fs, cap_bit(CapType::State), CapRights::Read | CapRights::Write, false, true, false, static_cast<u32>(VolumeOp::ImportFromVol) },
    { OpCode::FsVolume, "Volume::ExportToVol",    PolicyClass::CapRequired, PolicySubOpDomain::Volume, CapType::Fs, cap_bit(CapType::State), CapRights::Read | CapRights::Write, false, true, false, static_cast<u32>(VolumeOp::ExportToVol) },
    { OpCode::FsVolume, "Volume::VolWriteFile",   PolicyClass::CapRequired, PolicySubOpDomain::Volume, CapType::Fs, cap_bit(CapType::State), CapRights::Read | CapRights::Write, false, true, false, static_cast<u32>(VolumeOp::VolWriteFile) },
    { OpCode::FsVolume, "Volume::VolMkdir",       PolicyClass::CapRequired, PolicySubOpDomain::Volume, CapType::Fs, cap_bit(CapType::State), CapRights::Read | CapRights::Write, false, true, false, static_cast<u32>(VolumeOp::VolMkdir) },
    { OpCode::FsVolume, "Volume::VolDelete",      PolicyClass::CapRequired, PolicySubOpDomain::Volume, CapType::Fs, cap_bit(CapType::State), CapRights::Read | CapRights::Write, false, true, false, static_cast<u32>(VolumeOp::VolDelete) },

    // SysInfo: separate telemetry reads from nsh command execution and process exit queries
    { OpCode::SysInfo, "SysInfo::Basic",     PolicyClass::AllowNoCap,  PolicySubOpDomain::SysInfo, CapType::None,    0u,                        CapRights::None,  false, false, false, 0u },
    { OpCode::SysInfo, "SysInfo::Stats",     PolicyClass::AllowNoCap,  PolicySubOpDomain::SysInfo, CapType::None,    0u,                        CapRights::None,  false, false, false, 1u },
    { OpCode::SysInfo, "SysInfo::Term",      PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::Scanout, cap_bit(CapType::Debug),   CapRights::Read,  false, true,  false, 2u },
    { OpCode::SysInfo, "SysInfo::NshExec",   PolicyClass::SystemOnly,  PolicySubOpDomain::SysInfo, CapType::ProcSvc, cap_bit(CapType::Debug),   CapRights::Write, true,  true,  true,  3u },
    { OpCode::SysInfo, "SysInfo::HwInfo",    PolicyClass::AllowNoCap,  PolicySubOpDomain::SysInfo, CapType::None,    0u,                        CapRights::None,  false, false, false, 4u },
    { OpCode::SysInfo, "SysInfo::ProcExit",    PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::ProcSvc, cap_bit(CapType::Scanout) | cap_bit(CapType::Vm), CapRights::Read,  false, true,  false, 5u },
    { OpCode::SysInfo, "SysInfo::SmpInfo",     PolicyClass::AllowNoCap,  PolicySubOpDomain::SysInfo, CapType::None,    0u,                        CapRights::None,  false, false, false, 6u },
    { OpCode::SysInfo, "SysInfo::SmpBench",    PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::Scanout, cap_bit(CapType::ProcSvc) | cap_bit(CapType::Debug), CapRights::Read, false, true, false, 7u },
    { OpCode::SysInfo, "SysInfo::UserLogRead", PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::Scanout, cap_bit(CapType::ProcSvc) | cap_bit(CapType::Debug), CapRights::Read, false, true, false, 8u },

    { OpCode::SysInfo, "SysInfo::Snapshot", PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::Vm, 0u, CapRights::Read, false, true, false, 9u },
    { OpCode::SysInfo, "SysInfo::Processes", PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::Vm, 0u, CapRights::Read, false, true, false, 10u },
    { OpCode::SysInfo, "SysInfo::Events", PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::Vm, 0u, CapRights::Read, false, true, false, 11u },
    { OpCode::SysInfo, "SysInfo::Devices", PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::Vm, 0u, CapRights::Read, false, true, false, 12u },
    { OpCode::SysInfo, "SysInfo::Previous", PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::Vm, 0u, CapRights::Read, false, true, false, 13u },
    { OpCode::SysInfo, "SysInfo::Retention", PolicyClass::CapRequired, PolicySubOpDomain::SysInfo, CapType::Vm, 0u, CapRights::Read, false, true, false, 14u },

    // Debug: separate emit/stats from trace mask mutation and cross-process snapshot
    { OpCode::Debug, "Debug::Emit",      PolicyClass::CapRequired, PolicySubOpDomain::Debug, CapType::Debug, 0u, CapRights::Write, false, true, false, 0u },
    { OpCode::Debug, "Debug::SetMask",   PolicyClass::SystemOnly,  PolicySubOpDomain::Debug, CapType::Debug, 0u, CapRights::Write, true,  true, true,  1u },
    { OpCode::Debug, "Debug::Snapshot",  PolicyClass::CapRequired, PolicySubOpDomain::Debug, CapType::Debug, 0u, CapRights::Read,  false, true, false, 5u },
    { OpCode::Debug, "Debug::Stats",     PolicyClass::CapRequired, PolicySubOpDomain::Debug, CapType::Debug, 0u, CapRights::Read,  false, true, false, 6u },

    // Device / Scanout / Mod / Vm / Fs / Net domain sub-op markers for policy completeness
    { OpCode::DevMmio, "DevMmio::Map",     PolicyClass::CapRequired, PolicySubOpDomain::DevMmio, CapType::DevMmio, 0u, CapRights::Read,  false, true, true,  0u },
    { OpCode::DevIrq,  "DevIrq::Bind",     PolicyClass::CapRequired, PolicySubOpDomain::DevIrq,  CapType::DevIrq,  0u, CapRights::Read,  false, true, true,  0u },
    { OpCode::DevDma,  "DevDma::Map",      PolicyClass::CapRequired, PolicySubOpDomain::DevDma,  CapType::DevDma,  0u, CapRights::Read | CapRights::Write, false, true, true, 0u },
    { OpCode::Scanout, "Scanout::Op",      PolicyClass::CapRequired, PolicySubOpDomain::Scanout, CapType::Scanout, 0u, CapRights::Read,  false, true, false, 0u },
    { OpCode::ModCall, "Mod::Call",        PolicyClass::CapRequired, PolicySubOpDomain::Ipc,     CapType::Module,  0u, CapRights::Write, false, true, false, 0u },
    { OpCode::ModRecv, "Mod::Recv",        PolicyClass::CapRequired, PolicySubOpDomain::Ipc,     CapType::Module,  0u, CapRights::Read,  false, true, false, 0u },
    { OpCode::ModReply,"Mod::Reply",       PolicyClass::CapRequired, PolicySubOpDomain::Ipc,     CapType::Module,  0u, CapRights::Write, false, true, false, 0u },
    { OpCode::VmMap,   "Vm::Map",          PolicyClass::CapOptionalSelf, PolicySubOpDomain::Vm,  CapType::Vm,      0u, CapRights::Read | CapRights::Write, false, true, false, 0u },
    { OpCode::FsOpen,  "Fs::Open",         PolicyClass::CapRequired, PolicySubOpDomain::Fs,      CapType::Fs,      0u, CapRights::Read,  false, true, false, 0u },
    { OpCode::NetSend, "Net::Send",        PolicyClass::CapRequired, PolicySubOpDomain::Net,     CapType::Net,     0u, CapRights::Write, false, true, false, 0u },
};

inline constexpr usize kOpPolicyCount    = sizeof(kOpPolicyTable) / sizeof(kOpPolicyTable[0]);
inline constexpr usize kSubOpPolicyCount = sizeof(kSubOpPolicyTable) / sizeof(kSubOpPolicyTable[0]);

[[nodiscard]] constexpr auto policy_lookup_op(OpCode op) noexcept -> PolicyRuleEntry const* {
    for (usize i = 0u; i < kOpPolicyCount; ++i) {
        if (kOpPolicyTable[i].opcode == op) {
            return &kOpPolicyTable[i];
        }
    }
    return nullptr;
}

[[nodiscard]] constexpr auto policy_lookup_subop(OpCode op, u32 sub_op) noexcept -> PolicyRuleEntry const* {
    for (usize i = 0u; i < kSubOpPolicyCount; ++i) {
        if (kSubOpPolicyTable[i].opcode == op && kSubOpPolicyTable[i].sub_op_code == sub_op) {
            return &kSubOpPolicyTable[i];
        }
    }
    return nullptr;
}

} // namespace next::abi
