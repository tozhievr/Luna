/*
    NextOS - NextBuild project ABI
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi::build
{
    constexpr u32 Magic = 0x3144424eu;
    constexpr u32 MaxFiles = 512;
    constexpr u32 MaxBytes = 32u << 20;

    // No addresses cross the API. The snapshot contains a header followed
    // by [Entry, UTF-8 relative path, file bytes] for each source.
    struct Snapshot
    {
        u32 Signature = Magic;
        u32 Version = 1;
        u32 Files{};
        u32 Bytes{};
        u32 Active{};
        u32 Reserved{};
    };

    struct Entry
    {
        u32 Name{};
        u32 Bytes{};
    };

    static_assert(sizeof(Snapshot) == 24);
    static_assert(sizeof(Entry) == 8);

    // The coordinator owns the source plan. Only the kernel starts and
    // observes toolchain processes. No command accepts executable bytes.
    enum class Command : u64
    {
        Input,
        Compile,
        Link,
        Poll,
        Publish,
        Diagnostic,
        Output
    };

    enum class Artifact : u32
    {
        Executable = 1,
        Application,
        Ray,
        Library,
        Panel,
        DriverCheck
    };

    // A driver check returns a validation report only. The planner passes
    // no paths, binaries or device handles across this boundary.
    constexpr u32 MaxDriverPairs = 32;
    struct DriverPairs
    {
        u32 Count{};
        char Family[32]{};
        char Roles[MaxDriverPairs][32]{};
    };
    static_assert(sizeof(DriverPairs) == 1060);

    constexpr u64 Submit = 15;
    constexpr u64 Stop = 16;
    constexpr u64 Inspect = 17;

    // RayMap requires the local discriminator in arg3 and the same bit
    // in the length. Kernels predating this extension reject that length
    // before consulting the system Ray directory.
    constexpr u64 LocalRay = 1ull << 32;
    constexpr u32 MaxRayName = 48;

    struct Report
    {
        Artifact Kind{};
        u32 Files{};
        u64 Bytes{};
        char Name[64]{};
    };
}
