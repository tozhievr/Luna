/*
    NextOS - shared PCI inventory and controller telemetry
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi::hardware
{
    inline constexpr u32 kMaxSysInfoPciDevs = 24u;

    struct PciHwEntry
    {
        u8   bus{};
        u8   dev{};
        u8   fn{};
        u8   irq_line{};
        u16  vendor{};
        u16  device{};
        u16  subsys_vendor{};
        u16  subsys_device{};
        u32  class_rev{};
        u8   pcie_gen{};
        u8   pcie_width{};
        u8   hdr_type{};
        u8   flags{}; // bit0=MSI, bit1=MSIX, bit2=PCIE, bit3=MSE
        u64  bar0{};
        u64  bar1{};
        char name[24]{};
    };

    static_assert(sizeof(PciHwEntry) == 64);

    struct SysInfoPciHw
    {
        u32        version{1u};
        u32        struct_size{sizeof(SysInfoPciHw)};
        u32        pci_count{};
        u32        cpu_family_model{};
        char       cpu_brand[48]{};
        u64        pcie_ecam_base{};
        u32        pmm_total_mb{};
        u32        ddr4_mhz{};
        u32        ddr4_total_mb{};
        u16        ddr4_cl{};
        u16        ddr4_trcd{};
        u16        ddr4_trp{};
        u16        ddr4_tras{};
        u8         acpi_valid{};
        u8         lapic_count{};
        u8         ioapic_count{};
        u8         ddr4_present{};
        u8         ddr4_dimms{};
        u8         IntelPresent{};
        u8         NvidiaPresent{};
        u8         nvme_present{};
        u8         nvme_ready{};
        u8         net_present{};
        u8         net_link_up{};
        u8         hda_present{};
        u8         xhci_present{};
        u8         mei_present{};
        u8         vtd_present{};
        u8         reserved0{};
        char       ddr4_part[24]{};
        u16        IntelVendor{};
        u16        IntelDevice{};
        u16        IntelCdclkMhz{};
        u16        IntelPipeW{};
        u16        IntelPipeH{};
        u16        IntelBdf{};
        u32        IntelPlaneCtl{};
        u32        IntelPwrWell{};
        u64        IntelBar0{};
        u64        IntelBar2{};
        u16        NvidiaVendor{};
        u16        NvidiaDevice{};
        u16        NvidiaBdf{};
        u16        NvidiaLinkGenWidth{};
        u32        NvidiaBoot0{};
        u32        NvidiaVramMb{};
        u64        NvidiaBar0{};
        u64        NvidiaBar1{};
        u32        nvme_vs{};
        u32        net_status{};
        u64        nvme_sectors{};
        u64        nvme_bar0{};
        u64        net_bar0{};
        u8         net_mac[6]{};
        u16        hda_gcap{};
        u16        hda_statests{};
        u16        xhci_ver{};
        u32        vtd_ver{};
        u32        vtd_cap_lo{};
        u32        vtd_cap_hi{};
        PciHwEntry devs[kMaxSysInfoPciDevs]{};
    };

    static_assert(sizeof(SysInfoPciHw) == 1792);
}
