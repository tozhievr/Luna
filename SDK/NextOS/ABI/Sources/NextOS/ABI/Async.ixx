/*
    NextOS - Abi
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
export import NextOS.ABI.Audio;
export import NextOS.ABI.FileRevision;

export namespace next::abi {

enum class Syscall : u64 {
    Submit    = 0u,
    Wait      = 1u,
    Exit      = 2u,
    Yield     = 3u,
    SetFsBase = 4u,
};

inline constexpr u32 kWaitPoll = 1u;
// The kernel bounds the individual staging buffer for FsRead and FsWrite.
inline constexpr u32 kFileTransferBytes = 1u << 20;

enum class OpCode : u16 {
    Nop          = 0u,
    Timer        = 1u,
    Write        = 3u,
    Read         = 4u,
    Sleep        = 5u,
    Spawn        = 6u,
    Clock        = 7u,
    VmMap        = 8u,
    VmUnmap      = 9u,
    VmProtect    = 10u,
    Cancel       = 11u,
    FsOpen       = 12u,
    FsClose      = 13u,
    FsSeek       = 14u,
    FsSync       = 15u,
    FsRemove     = 16u,
    FsRename     = 17u,
    FsRead       = 18u,
    FsWrite      = 19u,
    NetSocket    = 20u,
    NetBind      = 21u,
    NetListen    = 22u,
    NetConnect   = 23u,
    NetSend      = 24u,
    NetRecv      = 25u,
    NetClose     = 26u,
    NetPoll      = 27u,
    Scanout      = 29u,
    FaultHandler = 30u,
    ModOpen      = 31u,
    ModSym       = 32u,
    ModCall      = 33u,
    ModClose     = 34u,
    RtcRead      = 35u,
    FaultResume  = 36u,
    ModRecv      = 37u,
    ModReply     = 38u,
    SysInfo      = 39u,
    Debug        = 40u,
    State        = 41u,
    DevMmio      = 42u,
    DevIrq       = 43u,
    DevDma       = 44u,
    FsStat       = 45u,
    FsReaddir    = 46u,
    DevCtl          = 47u,
    // 48 is retired. Never reuse it for another operation.
    FaultRegister   = 49u,
    FaultComplete   = 50u,
    FaultUnregister = 51u,
    RayMap          = 52u,
    FsMkdir         = 53u,
    Audio           = 54u,
    StudioPreview   = 55u,
    ScriptJob       = 56u,
    NetGate         = 57u,
    MarkJob         = 58u,
    FsCatalog       = 59u,
    FsVolume        = 60u,
    LunaJob         = 61u,
    Distribution    = 62u,
    // Submit (completed, total) to the caller's own progress counter.
    // A parent waiting on a running child can read total:completed in data1.
    TaskProgress    = 63u,
    NextBuildJob    = 64u,
    FsPublish       = 65u,
    FsDrafts        = 66u,
    Commands        = 67u,
    VirtualMachine  = 68u,
};

// The editor passes a sealed source snapshot. Only its own compiler child
// can read it, report diagnostics and return a single Vela for validation.
enum class LunaCommand : u64 { ReadSource, Diagnostic, Publish };

enum class AudioCommand : u64
{
    Write, Close, List, Drain, CaptureStart, CaptureRead, CaptureStop, Output
};

// Snapshot of the selected physical sink. Accepted frames are not evidence
// of playback. Active requires an advancing DMA cursor or a completed USB TD.
enum class AudioPhase : u8 { Missing, Ready, Priming, Active, Failed };
enum class AudioBus : u8 { None, Hda, Usb };
struct AudioOutput
{
    u64 Device{};
    u64 Completed{};
    u32 Rate{};
    u32 Channels{};
    u32 Codec{};
    AudioBus Bus{};
    AudioPhase Phase{};
    u8 Muted{}, Reserved{}; // AudioPins or AudioIssue. Preserve name and offset.
    char Name[48]{};
};

static_assert(sizeof(AudioOutput) == 80);
static_assert(__builtin_offsetof(AudioOutput, Reserved) == 31);
inline constexpr u32 kAudioRoutes = 31;
struct AudioRoute { u32 pid, frames; char name[40]; };

// FsRename only. Without this flag an existing destination is never replaced.
inline constexpr u16 kRenameReplaceFile = 1u;
// FsRename / FsRemove. The source is an exclusively created, still
// open file. Compare the inode under the same lock as the mutation.
inline constexpr u16 kMatchCreatedFile = 2u;
struct CreatedFile
{
    u64 Descriptor{};
    u64 Path{};
    u64 Length{};
};
static_assert(sizeof(CreatedFile) == 24);

// FsStat returns the two revision words in data0 and data1. FsRename
// consumes a staged descriptor and compares the destination revision
// inside the publication transaction, returning the committed revision.
inline constexpr u16 kFileRevision = 4u;
struct CheckedFile
{
    CreatedFile Source{};
    FileRevision Expected{};
};
static_assert(sizeof(CheckedFile) == 40);

// Conditional move. Compare the source file and require the destination
// to be absent in one operation. Return its new revision after the move.
inline constexpr u16 kMoveRevision = 8u;
struct MoveFile
{
    u64 Path{}, Length{};
    FileRevision Expected{};
};
static_assert(sizeof(MoveFile) == 32);

// Spawn only. The scanout owner may end its own guest child by PID in arg0.
inline constexpr u16 kEndGuest = 0x4000u;

struct AsyncOp {
    OpCode    opcode{OpCode::Nop};
    u16       flags{};
    u32       size{sizeof(AsyncOp)};
    OpId      id{};
    CapHandle object{};
    u64       deadline_ns{};
    u64       cancel_key{};
    u64       arg0{};
    u64       arg1{};
    u64       arg2{};
    u64       arg3{};
};

struct Completion {
    OpId id{};
    i64  result{};
    u32  flags{};
    u16  type{};
    u16  size{sizeof(Completion)};
    u64  data0{};
    u64  data1{};
};

inline constexpr u64 kStartupMagic = 0x50555453584E534Full;

struct StartupCap {
    CapHandle handle{};
    CapType   type{CapType::None};
    u32       rights{};
};

struct StartupInfo {
    u64        magic{kStartupMagic};
    u32        pid{};
    u32        ncaps{};
    VirtAddr   image_base{};
    u64        entropy{};
    char       name[16]{};
    char       args[96]{};
    StartupCap caps[16]{};
    char       full_name[64]{};
    char       full_args[512]{};
};

static_assert(__builtin_offsetof(StartupInfo, caps) == 144);
static_assert(sizeof(StartupInfo) <= 4096);

} // namespace next::abi
