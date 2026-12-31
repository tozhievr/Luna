#ifndef NEXTOS_NAMI_H
#define NEXTOS_NAMI_H
typedef __UINT8_TYPE__ nami_u8;
typedef __UINT16_TYPE__ nami_u16;
typedef __UINT32_TYPE__ nami_u32;
typedef __UINT64_TYPE__ nami_u64;

typedef struct {
    nami_u64 id;
    nami_u16 op, flags;
    nami_u32 version;
    nami_u64 handle, grant, deadline_ns, buffer, offset, length, aux, aux_offset;
    nami_u32 aux_length, zero;
    nami_u64 cookie;
} nami_sqe;
typedef struct {
    nami_u64 id, cookie;
    nami_u32 status, flags;
    nami_u64 transferred, result, detail, finished_ns, path_epoch;
} nami_cqe;
typedef struct {
    nami_u16 family, port;
    nami_u32 interface_id;
    nami_u8 bytes[16];
} nami_address;

static_assert(sizeof(nami_sqe) == 96 && __builtin_offsetof(nami_sqe, cookie) == 88);
static_assert(sizeof(nami_cqe) == 64 && __builtin_offsetof(nami_cqe, finished_ns) == 48);
static_assert(sizeof(nami_address) == 24);

typedef struct {
    nami_u64 id, observed_tail;
} nami_queue;
enum { NAMI_READ = 1, NAMI_WRITE = 2 };
enum nami_op {
    NAMI_OP_DIAL = 1, NAMI_OP_READ, NAMI_OP_WRITE, NAMI_OP_SEND, NAMI_OP_RECV, NAMI_OP_FINISH,
    NAMI_OP_CLOSE, NAMI_OP_LISTEN, NAMI_OP_ACCEPT, NAMI_OP_RESOLVE, NAMI_OP_HTTP_OPEN,
    NAMI_OP_HTTP_HEAD, NAMI_OP_OPEN_STREAM, NAMI_OP_ACCEPT_STREAM, NAMI_OP_ABORT, NAMI_OP_POLICY
};
enum nami_status {
    NAMI_OK, NAMI_E_INVALID, NAMI_E_UNSUPPORTED, NAMI_E_AGAIN, NAMI_E_BUSY, NAMI_E_ALREADY,
    NAMI_E_QUOTA, NAMI_E_CANCELLED, NAMI_E_TIMEOUT, NAMI_E_SERVICE_RESTART,
    NAMI_E_SCOPE, NAMI_E_POLICY, NAMI_E_REVOKED, NAMI_E_EXPIRED, NAMI_E_ROUTE_BLOCKED,
    NAMI_E_METERED, NAMI_E_OFFLINE, NAMI_E_CAPTIVE, NAMI_E_NO_ROUTE, NAMI_E_CLOCK,
    NAMI_E_DNS, NAMI_E_DNS_PRIVATE, NAMI_E_DNS_BOGUS, NAMI_E_ECH_REQUIRED, NAMI_E_CERT,
    NAMI_E_TLS, NAMI_E_ALPN, NAMI_E_REFUSED, NAMI_E_RESET, NAMI_E_TRUNCATED,
    NAMI_E_MTU, NAMI_E_MSGSIZE, NAMI_E_PROTOCOL, NAMI_E_FLOW, NAMI_E_OUTCOME_UNKNOWN,
    NAMI_E_CHANGED, NAMI_E_INTEGRITY, NAMI_E_COMMIT_SCOPE, NAMI_E_STORAGE, NAMI_E_LIMIT,
    NAMI_E_UNKNOWN = 0xffffffffu
};
#ifdef __cplusplus
extern "C" {
#endif
nami_u32 nami_create(nami_queue *q, nami_u32 capacity);
nami_u32 nami_register(nami_queue *q, const void *region, nami_u64 bytes, nami_u32 access, nami_u64 *buffer);
nami_u32 nami_unregister(nami_queue *q, nami_u64 buffer);
nami_u32 nami_submit(nami_queue *q, const nami_sqe *items, nami_u32 count, nami_u32 *accepted);
nami_u32 nami_poll(nami_queue *q, nami_cqe *out, nami_u32 capacity, nami_u32 *received);
nami_u32 nami_cancel(nami_queue *q, nami_u64 id);
nami_u32 nami_arm(nami_queue *q, nami_u64 observed_tail);
nami_u32 nami_wait(nami_queue *q, nami_u64 observed_tail, nami_u64 deadline_ns);
nami_u32 nami_destroy(nami_queue *q);
#ifdef __cplusplus
}
#endif
#endif
