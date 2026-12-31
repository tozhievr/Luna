/*
    NextOS - Abi
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi {

inline constexpr u32 kBootAbiMajor    = 1u;
inline constexpr u32 kBootAbiMinor    = 0u;
inline constexpr u64 kBootMagic       = 0x544F4F425F545853ull; // "SXT_BOOT" LE
inline constexpr u64 kKernelVirtBase  = 0xFFFFFFFF80000000ull;

inline constexpr u32 kBootFlagUefiRuntime = 1u << 0;
inline constexpr u32 kBootFlagFramebuffer = 1u << 1;
inline constexpr u32 kBootFlagEntropy     = 1u << 2;
inline constexpr u32 kBootFlagSharedInstall = 1u << 3;

enum class MemType : u32 {
    Usable      = 0,
    Loader      = 1,
    Kernel      = 2,
    Module      = 3,
    AcpiReclaim = 4,
    AcpiNvs     = 5,
    Mmio        = 6,
    Runtime     = 7,
    Reserved    = 8,
};

struct MemEntry {
    u64     base{};
    u64     length{};
    MemType type{MemType::Reserved};
    u32     attr{};
};

enum class PixelFormat : u32 {
    Bgrx8 = 0,
    Rgbx8 = 1,
};

struct FramebufferDesc {
    PhysAddr    base{};
    u32         width{};
    u32         height{};
    u32         pitch{};
    u32         bpp{32u};
    PixelFormat format{PixelFormat::Bgrx8};
    u32         reserved{};
};

inline constexpr u32 kConfiguredModules = 160u;
inline constexpr u32 kBootModuleCapacity = kConfiguredModules + 16u;

struct BootModuleDesc {
    PhysAddr base{};
    u64      size{};
    char     name[64]{};
};

struct BootInfo {
    u64      magic{kBootMagic};
    u32      abi_major{kBootAbiMajor};
    u32      abi_minor{kBootAbiMinor};
    u32      total_size{};
    u32      flags{};

    PhysAddr physical_self{};

    PhysAddr memory_map{};
    u32      memory_map_count{};
    u32      memory_map_entry_size{};

    PhysAddr modules{};
    u32      module_count{};
    u32      reserved0{};

    PhysAddr acpi_rsdp{};
    PhysAddr smbios_entry{};
    PhysAddr framebuffer_info{};

    PhysAddr tpm_event_log{};
    u64      tpm_event_log_size{};

    PhysAddr cmdline{};
    u64      cmdline_size{};

    PhysAddr entropy{};
    u32      entropy_size{};
    u32      reserved1{};

    PhysAddr efi_system_table{};
    PhysAddr efi_memory_map_raw{};
    u32      efi_memory_map_size{};
    u32      efi_descriptor_size{};
    u32      efi_descriptor_version{};
    u32      reserved2{};

    PhysAddr kernel_phys_base{};
    VirtAddr kernel_virt_base{};
    u64      kernel_size{};
    VirtAddr kernel_entry{};

    PhysAddr page_table_root{};
    PhysAddr stack_base{};
    u64      stack_size{};
};

using KernelEntryFn = void (*)(BootInfo const*) noexcept;

} // namespace next::abi
