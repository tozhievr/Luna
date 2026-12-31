/*
    NextOS - System updates
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.ABI.Types;

export namespace next::update
{
    using next::abi::u8;
    using next::abi::u32;
    using next::abi::u64;

    enum class Stage : u32
    {
        Idle,
        Checking,
        Downloading,
        Preparing,
        Compiling,
        Linking,
        Packaging,
        Installing,
        Verifying,
        Scheduled,
        Trial,
        Reverted,
        Inspecting,
        Formatting,
        Complete,
        Error,
        Available,
        Extracting,
        ProjectReady,
        Collecting,
        AwaitingOwner,
        CreatingMedia,
        MediaReady
    };

    enum class Failure : u32
    {
        None,
        LiveMedia,
        Permission,
        Busy,
        Missing,
        Directory,
        Format,
        Untrusted,
        Incompatible,
        NotNewer,
        NoSources,
        Transport,
        Truncated,
        Digest,
        NoMemory,
        Storage,
        Tool,
        Compiler,
        Linker,
        Packer,
        BuildMismatch,
        Interrupted,
        Unconfirmed,
        Cancelled,
        NoDisk,
        SectorSize,
        TooSmall,
        Occupied,
        Media,
        Mismatch,
        Offline,
        Certificate,
        Timeout,
        Changed,
        CompilerMismatch,
        PartitionMap,
        NoFreeExtent,
        Loader,
        GitHubAccess,
        GitHubRelease,
        GitHubAsset,
        GitHubRedirect,
        GitHubLimit,
        NoChanges,
        MissingBase,
        MediaInputs,
        MediaExists,
        MediaSpace,
        ModuleConflict,
        ModulePath
    };

    enum class SessionRole : u32 { Locked, Owner, Installer };

    // Nonnegative replies to Request::Advance. Yield returns a live job
    // to the run queue after one bounded group of file operations.
    enum class AdvanceResult : u32
    {
        Continue = 0,
        Complete = 1,
        Waiting = 2,
        Yield = 3
    };

    enum class Request : u32
    {
        Status,
        Local,
        Sources,
        Mirror,
        MirrorSources,
        Accept,
        Cancel,
        SelectDisk,
        Install,
        Session,
        Work,
        Begin,
        Block,
        Finish,
        Advance,
        Fail,
        Fetch,
        Read,
        Close,
        External,
        ExternalSources,
        Acknowledge,
        NextDisk,
        InstallAnother,
        ReturnToSystem,
        Apply,
        GitHub,
        GitHubSources,
        GitHubRedirect,
        BuildLocal,
        RestoreSources,
        ResumeProject,
        Workstation
    };

    enum class ProjectMode : u32 { None, Import, Build };

    inline auto ProjectJob(Request Method) noexcept -> bool
    {
        return Method == Request::BuildLocal || Method == Request::RestoreSources;
    }

    inline auto SourcePackage(Request Job) noexcept -> bool
    {
        return Job == Request::Sources || Job == Request::MirrorSources ||
               Job == Request::ExternalSources || Job == Request::GitHubSources;
    }

    inline auto GitHubPackage(Request Job) noexcept -> bool
    {
        return Job == Request::GitHub || Job == Request::GitHubSources;
    }

    inline auto MirrorPackage(Request Job) noexcept -> bool
    {
        return Job == Request::Mirror || Job == Request::MirrorSources;
    }

    inline auto VolumePackage(Request Job) noexcept -> bool
    {
        return Job == Request::External || Job == Request::ExternalSources;
    }

    struct Status
    {
        u64 Installed{};
        u64 Candidate{};
        u64 Completed{};
        u64 Total{};
        Stage Current{};
        Failure Error{};
        u32 Slot{};
        u32 CanUpdate{};
        char Version[48]{};
        char Next[48]{};
    };
    static_assert(sizeof(Status) == 144);

    enum class Mode : u32 { Live, Setup, Installed, FromSystem };

    inline auto Installing(Mode Boot) noexcept -> bool
    {
        return Boot == Mode::Setup || Boot == Mode::FromSystem;
    }

    enum class StorageBus : u32 { Unknown, NVMe, SATA };

    struct Report
    {
        Status Update{};
        Mode Boot{};
        u32 Device{};
        u64 Sectors{};
        u64 Confirmation{};
        u64 SessionId{};
        char Model[41]{};
        char Serial[21]{};
        u8 Destination{};
        u8 Destinations{};
        // A review names either a package in Available or a frozen local
        // build in AwaitingOwner. Each consent belongs to one session.
        Request Method{};
        u32 Volume{};
        u64 Review{};
        char Location[8]{};
        // Local path or network host, selected by Method.
        char Origin[128]{};
        u32 Port{};
        u32 Secure{};
        u32 InterruptedInstall{};
        u32 CompilerGeneration{};
        u64 FreeStart{};
        u64 FreeSectors{};
        u32 KeptPartitions{};
        u32 FirstPartition{};
        StorageBus Bus{};
        u32 PortIndex{};
        ProjectMode Project{};
        u32 Developer{};
        u32 Preserved{};
        u32 Modified{};
    };
    static_assert(sizeof(Report) == 456);
    constexpr u32 SystemPrefix = 440;
    static_assert(__builtin_offsetof(Report, Project) == SystemPrefix);
    constexpr u32 DrivePrefix = 432;
    static_assert(__builtin_offsetof(Report, Bus) == DrivePrefix);
    constexpr u32 ReportPrefix = 408;
    static_assert(__builtin_offsetof(Report, FreeStart) == ReportPrefix);

    constexpr u32 MaxTransfer = 64 * 1024;
    constexpr char BinaryFile[] = "/Users/Shared/Downloads/NextOS.nxu";
    constexpr char SourceFile[] = "/Users/Shared/Downloads/NextOS.nxs";
    constexpr char InstallerFile[] = "/Users/Shared/Downloads/Install.img";
    constexpr char InstallerProof[] = "/Users/Shared/Downloads/Install.img.sig";
    constexpr char WorkstationFile[] = "/Users/Shared/Downloads/Workstation.img";
    constexpr char RemovableBinary[] = "/NextOS.nxu";
    constexpr char RemovableSources[] = "/NextOS.nxs";
    constexpr char MirrorsFile[] = "/Library/Preferences/NextOS.mirrors";

    // The same signed release describes both delivery forms. Building a
    // source package must reproduce the exact image from its binary form.
    struct Release
    {
        u64 Magic{};
        u32 Schema{};
        u32 Target{};
        u64 Sequence{};
        u64 ImageBytes{};
        u64 SourceBytes{};
        u8 ImageHash[32]{};
        u8 SourceHash[32]{};
        u8 BootProfile[32]{};
        char Label[48]{};
        u64 Features{};
        u8 Signature[64]{};
    };
    static_assert(sizeof(Release) == 256);
}
