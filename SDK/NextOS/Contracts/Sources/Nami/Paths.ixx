/*
    NextOS - Nami route snapshots
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Nami.Wire;
export import Nami.Access;

export namespace next::nami
{
enum class NicDriverKind : u8 {
    None    = 0u,
    I225    = 1u,
    Rtl8168 = 2u,
    Usb     = 3u,
    Virtio  = 4u,
    Wifi    = 5u,
};

enum class DhcpPhase : u8 {
    Idle        = 0u,
    WaitLink    = 1u,
    Discovering = 2u,
    Requesting  = 3u,
    Bound       = 4u,
    Renewing    = 5u,
    Rebinding   = 6u,
    Probing     = 7u,
    Static      = 8u,
    Conflict    = 9u,
};

struct NetDhcpStatus {
    DhcpPhase     phase{DhcpPhase::Idle};
    NicDriverKind nic_kind{NicDriverKind::None};
    bool          nic_ready{false};
    bool          link_up{false};
    bool          bound{false};
    u32           attempts{0};
    u32           ip{0};
    u32           netmask{0};
    u32           gw_ip{0};
    u32           dns_ip{0};
    u32           server_ip{0};
    u32           tx_submitted{0};
    u32           tx_done{0};
    u32           rx_pkts{0};
    u32           rx_dropped{0};
    u32           rx_dhcp_seen{0};
    u32           last_isr{0};
    u16           rtl_xid{0};
    u8            rtl_pci_rev{0};
    u8            phy_status{0};
    u8            mac[6]{};
};

struct Ip6 {
    u8 bytes[16]{};
    constexpr bool operator==(const Ip6 &) const = default;
    constexpr bool multicast() const { return bytes[0] == 0xff; }
    constexpr bool link_local() const { return bytes[0] == 0xfe && (bytes[1] & 0xc0) == 0x80; }
    constexpr bool global_unicast() const { return (bytes[0] & 0xe0) == 0x20 || (bytes[0] & 0xfe) == 0xfc; }
    constexpr bool unicast() const { return global_unicast() || link_local(); }
};

struct NetIPv6Status {
    u32 interface_id{};
    u64 generation{};
    Ip6 link{}, global{}, dns{}, router{};
    u16 mtu{1500};
    bool duplicate{}, managed{}, other_config{};
};

struct NetVpnSnapshot {
    u64 generation{};
    u32 tunnel_ip{}, dns{};
    bool active{}, restricted{}, confirmed{};
    bool operator==(const NetVpnSnapshot&) const = default;
};

struct Routes
{
    NetDhcpStatus IPv4{};
    NetIPv6Status IPv6{};
    NetVpnSnapshot VPN{};
    AccessSnapshot Access{};
};
}
