#ifndef HYPERVM_BINDER_PROTO_H
#define HYPERVM_BINDER_PROTO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HYPERVM_BINDER_MAGIC 0x48424E44u /* 'HBND' */
#define HYPERVM_MAX_PASS_FDS 64

enum HyperBinderDomain {
    HYPERVM_DOMAIN_BINDER = 0,
    HYPERVM_DOMAIN_HWBINDER = 1,
    HYPERVM_DOMAIN_VNDBINDER = 2,
    HYPERVM_DOMAIN_COUNT = 3
};

enum HyperBinderMsgType {
    HBND_MSG_HELLO = 1,
    HBND_MSG_SET_CONTEXT_MGR = 2,
    HBND_MSG_ENTER_LOOPER = 3,
    HBND_MSG_TX = 4,
    HBND_MSG_REPLY = 5,
    HBND_MSG_TX_COMPLETE = 6,
    HBND_MSG_DELIVER_TX = 7,
    HBND_MSG_DELIVER_REPLY = 8,
    HBND_MSG_DEAD_REPLY = 9,
    HBND_MSG_REF = 10,
    HBND_MSG_DELIVER_REF = 11,
    HBND_MSG_DEATH_REG = 12,
    HBND_MSG_DEAD_BINDER = 13,
    HBND_MSG_STATUS = 14,
    HBND_MSG_DEATH_UNREG = 15
};

enum HyperBinderRefOp {
    HBND_REF_INCREFS = 1,
    HBND_REF_ACQUIRE = 2,
    HBND_REF_RELEASE = 3,
    HBND_REF_DECREFS = 4
};

#define HBND_ROLE_MAIN_FD 1u
#define HBND_ROLE_THREAD_SOCK 2u

struct HyperBinderMsgHdr {
    uint32_t magic;
    uint32_t type;
    uint32_t domain;
    uint32_t role;
    uint32_t client_pid;
    uint32_t thread_tid;
    uint64_t tx_id;
    uint64_t parent_tx_id; /* Broker ID of the synchronous call this thread is handling. */
    uint32_t target_handle;
    uint64_t target_ptr;
    uint64_t cookie;
    uint32_t code;
    uint32_t flags;
    uint32_t sender_pid;
    uint32_t sender_uid;
    uint32_t data_size;
    uint32_t offsets_size;
    uint32_t sg_size;
    uint32_t num_fds;
    int32_t status;
    uint32_t ref_op;
};

static inline const char* HyperBinderSocketPath(uint32_t domain) {
    switch (domain) {
        case HYPERVM_DOMAIN_HWBINDER: return "/dev/socket/hypervm_hwbinder";
        case HYPERVM_DOMAIN_VNDBINDER: return "/dev/socket/hypervm_vndbinder";
        case HYPERVM_DOMAIN_BINDER:
        default: return "/dev/socket/hypervm_binder";
    }
}

#ifdef __cplusplus
}
#endif

#endif /* HYPERVM_BINDER_PROTO_H */
