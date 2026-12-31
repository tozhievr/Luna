/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::nami {
using next::abi::u16;
using next::abi::u32;
using next::abi::u64;
using next::abi::u8;
// AsyncOp arguments: method, queue, address or identifier, length or count.
enum class Method : u64 {
    Create = 1, RegisterRead, RegisterWrite, RegisterBoth, Unregister, Submit, Poll, Cancel, Arm, Destroy, Wait, Changes, Diagnostics, Explain, ResetHistory, History, Origin, Control, BindRings, Kick, TunnelGrant, YieldReceive,
    StartAuthorization, PollAuthorization, EndAuthorization
};
// Unknown requests an initial snapshot. No identifiers cross the SDK boundary.
enum class Interface : u64 { Link = 1, Radio, Tunnel, Indicators, Provisioning };

enum LinkIndicator : u64
{
    RadioPresent = 1,
    RadioConnected = 2,
    TunnelPresent = 4,
    TunnelConnecting = 8,
    TunnelConnected = 16,
    TunnelProtected = 32
};
struct Control
{
    u64 Input{}, Length{};
    u64 Output{}, Capacity{};
};

enum class Connectivity : u64 { Unknown, Offline, Degraded, Online, Captive, Metered };
// In-flight HTTP bodies per owner. Idle WebSockets have their own admission
// count so a page with several live feeds cannot starve document requests.
inline constexpr u32 HttpConcurrency = 16;
inline constexpr u32 SocketConcurrency = 8;

enum class Op : u16 {
    Dial = 1,
    Read,
    Write,
    Send,
    Recv,
    Finish,
    Close,
    Listen,
    Accept,
    Resolve,
    HttpOpen,
    HttpHead,
    OpenStream,
    AcceptStream,
    Abort,
    Policy
};
enum class Status : u32 {
    Ok,
    Invalid,
    Unsupported,
    Again,
    Busy,
    Already,
    Quota,
    Cancelled,
    Timeout,
    ServiceRestart,
    Scope,
    Policy,
    Revoked,
    Expired,
    RouteBlocked,
    Metered,
    Offline,
    Captive,
    NoRoute,
    Clock,
    Dns,
    DnsPrivate,
    DnsBogus,
    EchRequired,
    Cert,
    Tls,
    Alpn,
    Refused,
    Reset,
    Truncated,
    Mtu,
    MsgSize,
    Protocol,
    Flow,
    OutcomeUnknown,
    Changed,
    Integrity,
    CommitScope,
    Storage,
    Limit,
    Unknown = 0xffffffffu
};
enum SubmitFlags : u16 { WaitOnline = 1, DenyMetered = 2, TunnelOnly = 4, Serial = 8 };
enum CompletionFlags : u32 { Eof = 1, Partial = 2, MaybeSent = 4, Retryable = 8, ResponseStarted = 16 };
struct Sqe {
    u64 id;
    Op op;
    u16 flags;
    u32 version{1};
    u64 handle, grant, deadline_ns, buffer, offset, length, aux, aux_offset;
    u32 aux_length, zero;
    u64 cookie;
};
// Only Status::Tls may carry this handshake category in Cqe.detail.
// No TLS records, provider codes or remote alert payloads cross the queue.
enum class TlsIssue : u8 { Unknown = 0, PeerAlert = 1, Interrupted = 2 };
struct Cqe {
    u64 id, cookie;
    Status status;
    u32 flags;
    u64 transferred, result, detail, finished_ns, path_epoch;
};
struct Address {
    u16 family, port;
    u32 interface_id;
    u8 bytes[16];
};
struct Tlv {
    u16 tag, flags;
    u32 length;
};
static_assert(sizeof(Sqe) == 96 && __builtin_offsetof(Sqe, cookie) == 88 &&
              __builtin_offsetof(Sqe, aux_length) == 80);
static_assert(sizeof(Cqe) == 64 && __builtin_offsetof(Cqe, finished_ns) == 48);
static_assert(sizeof(Address) == 24 && sizeof(Tlv) == 8 && static_cast<u32>(Status::Limit) == 39);

struct Bytes {
    const u8 *p{};
    u32 size{};
    constexpr u32 le32() const { return u32(p[0]) | u32(p[1]) << 8 | u32(p[2]) << 16 | u32(p[3]) << 24; }
    constexpr u64 le64() const { return le32() | (u64(Bytes{p + 4, 4}.le32()) << 32); }
    constexpr bool equal(const char *s) const {
        for (u32 i = 0; i < size; ++i)
            if (!s[i] || p[i] != u8(s[i]))
                return false;
        return !s[size];
    }
    constexpr bool token(bool lower) const {
        if (!size)
            return false;
        for (u32 i = 0; i < size; ++i) {
            u8 c = p[i];
            if ((c >= 'a' && c <= 'z') || (!lower && c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
                continue;
            bool ok = false;
            for (char t : "!#$%&'*+-.^_`|~")
                if (t && c == t)
                    ok = true;
            if (!ok)
                return false;
        }
        return true;
    }
    constexpr bool text(bool url = false) const {
        for (u32 i = 0; i < size;) {
            u32 c = p[i++];
            if (c == 127 || (c < 32 && (url || c != 9)) || (url && (c == ' ' || c == '#' || c == '\\')))
                return false;
            if (c < 128)
                continue;
            if (c < 194 || c > 244)
                return false;
            u32 count = c < 224 ? 1 : c < 240 ? 2 : 3;
            if (count > size - i)
                return false;
            c &= 127u >> (count + 1);
            for (u32 j = 0; j < count; ++j) {
                if ((p[i] & 192) != 128)
                    return false;
                c = c * 64 + (p[i++] & 63);
            }
            if ((count == 2 && c < 2048) || (count == 3 && c < 65536) || c > 0x10ffff ||
                (c >= 0xd800 && c <= 0xdfff))
                return false;
        }
        return true;
    }
};

struct Metadata {
    u32 protocol{}, traffic{}, paths{}, parallel{}, privacy{}, kind{};
    u64 policy{}, budget{};
    Bytes method{}, url{}, Protocols{};
    bool Credentials{};
};
constexpr Status decode(Op op, Bytes data, Metadata &m, u64 approved_budget = 0) {
    m = Metadata{};
    if (data.size > 65536 || (data.size & 7) || (data.size && !data.p))
        return Status::Invalid;
    u32 required = 0, optional = 0;
    switch (op) {
    case Op::Dial:
        required = 2;
        optional = 4;
        break;
    case Op::Listen:
        required = 2 | 64;
        break;
    case Op::HttpOpen:
        required = 2 | 8 | 16;
        optional = 4 | 32;
        break;
    case Op::HttpHead:
        optional = 32;
        break; // response only
    case Op::OpenStream:
        required = 128;
        break;
    case Op::Abort:
        required = 256;
        break;
    case Op::Policy:
        required = 512;
        optional = 1024;
        break;
    case Op::Send:
        optional = 2048;
        break;
    default:
        break;
    }
    u32 last = 0, seen = 0;
    for (u32 pos = 0; pos < data.size;) {
        auto p = data.p + pos;
        u32 tag = p[0] + 256u * p[1], n = Bytes{p + 4, 4}.le32();
        pos += 8;
        if (tag == 0 || tag > 11)
            return Status::Unsupported;
        if (p[2] || p[3] || tag < last || (tag == last && tag != 5) || n > data.size - pos ||
            !((required | optional) & (1u << tag)))
            return Status::Invalid;
        last = tag;
        seen |= 1u << tag;
        Bytes v{data.p + pos, n};
        pos += n;
        while (pos & 7)
            if (data.p[pos++])
                return Status::Invalid;
        switch (tag) {
        case 1:
            if (n != 4)
                return Status::Invalid;
            m.protocol = v.le32();
            if (!m.protocol || m.protocol > 7 || ((op == Op::HttpOpen) != (m.protocol >= 5)))
                return Status::Invalid;
            break;
        case 2:
            if (n != 8 || !(m.policy = v.le64()))
                return Status::Invalid;
            break;
        case 3:
            if (n > 32 || !v.token(false) || v.equal("CONNECT"))
                return Status::Invalid;
            m.method = v;
            break;
        case 4:
            if (!n || n > 8192 || !v.text(true))
                return Status::Invalid;
            m.url = v;
            break;
        case 5: {
            if (n < 3)
                return Status::Invalid;
            u32 k = v.p[0] + 256u * v.p[1];
            if (k > n - 2)
                return Status::Invalid;
            Bytes name{v.p + 2, k};
            if (!name.token(true) || !Bytes{v.p + 2 + k, n - 2 - k}.text())
                return Status::Invalid;
            if (op == Op::HttpOpen && (name.equal("authorization") ||
                name.equal("cookie") || name.equal("cookie2"))) m.Credentials = true;
            if (op == Op::HttpOpen && name.equal("sec-websocket-protocol"))
            {
                if (m.protocol < 6 || m.Protocols.size || n == 2 + k || n - 2 - k > 1024)
                    return Status::Invalid;
                m.Protocols = {v.p + 2 + k, n - 2 - k};
            }
            if (op == Op::HttpOpen && (name.equal("host") || name.equal("connection") ||
                                       name.equal("content-length") || name.equal("transfer-encoding") ||
                                       name.equal("upgrade") || name.equal("proxy-authorization")))
                return Status::Scope;
            break;
        }
        case 6:
            if (n != 4 || v.le32() < 1 || v.le32() > 1024)
                return Status::Invalid;
            break;
        case 7:
        case 11:
            if (n != 4 || v.le32() < 1 || v.le32() > 2)
                return Status::Invalid;
            if (tag == 11)
                m.kind = v.le32();
            break;
        case 8:
            if (n != 8)
                return Status::Invalid;
            break;
        case 9:
            if (n != 16)
                return Status::Invalid;
            m.traffic = v.le32();
            m.paths = Bytes{v.p + 4, 4}.le32();
            m.parallel = Bytes{v.p + 8, 4}.le32();
            m.privacy = Bytes{v.p + 12, 4}.le32();
            if (m.traffic > 3 || m.paths > 2 || m.parallel > 4 || m.privacy > 2)
                return Status::Invalid;
            break;
        case 10:
            if (n != 8 || m.paths != 2)
                return Status::Invalid;
            m.budget = v.le64();
            break;
        }
    }
    if ((seen & required) != required || (m.protocol >= 6 && !m.method.equal("GET")))
        return Status::Invalid;
    if (m.paths == 2 && (!m.budget || m.budget > approved_budget))
        return Status::Policy;
    return Status::Ok;
}
constexpr Status validate(const Sqe &s) {
    // Version two is opt-in for the three WebSocket operations that
    // carry a handshake, an interruptible receive or a close payload.
    bool Socket = s.version == 2 &&
        (s.op == Op::Recv || s.op == Op::Finish || s.op == Op::HttpHead);
    if (Socket && (s.aux_length || (s.op == Op::Finish && (s.length == 1 || s.length > 125))))
        return Status::Invalid;
    if (!s.id || (s.version != 1 && !Socket) || s.zero || s.flags & ~15u || (!s.deadline_ns && s.op != Op::Close))
        return Status::Invalid;
    if (s.op < Op::Dial || s.op > Op::Policy)
        return Status::Unsupported;
    bool grant = s.op == Op::Dial || s.op == Op::Listen || s.op == Op::Resolve || s.op == Op::HttpOpen;
    bool buf = Socket || s.op == Op::Read || s.op == Op::Write || s.op == Op::Send || s.op == Op::Recv ||
               s.op == Op::Accept || s.op == Op::Resolve || s.op == Op::HttpHead;
    if (grant != bool(s.grant) || (!grant && s.op != Op::Policy) != bool(s.handle))
        return Status::Invalid;
    if ((!buf && s.length) || (!s.length && (s.buffer || s.offset)) || (s.length && !s.buffer) ||
        s.length > ~u64(0) - s.offset)
        return Status::Invalid;
    if (s.aux_length > 65536 || (!s.aux_length && (s.aux || s.aux_offset)) || (s.aux_length && !s.aux) ||
        s.aux_length > ~u64(0) - s.aux_offset || (s.op == Op::HttpHead && s.aux_length))
        return Status::Invalid;
    if (s.op == Op::Read && !s.length)
        return Status::Invalid;
    if (s.op == Op::Accept && s.length < 24)
        return Status::MsgSize;
    return Status::Ok;
}
} // namespace next::nami
