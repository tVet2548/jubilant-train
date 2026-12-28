#define _GNU_SOURCE
#include "hypervm_binder_proto.h"
#include "seccomp_policy.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/android/binder.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define MAX_CONNS 512
#define MAX_CLIENTS 256
#define MAX_NODES 2048
#define MAX_HANDLES_PER_CLIENT 1024
#define MAX_PENDING_TX 1024
#define MAX_DEATH_REGS 512
#define MAX_DELAYED_HANDLE0_TX 64
#define DELAYED_TX_TIMEOUT_MS 2500LL

struct HandleEntry {
    bool used;
    uint32_t local_handle;
    uint32_t node_id;
};

struct ClientState {
    bool used;
    uint32_t pid;
    int main_fd;
    uint32_t next_handle;
    struct HandleEntry handles[MAX_HANDLES_PER_CLIENT];
};

struct BinderNode {
    bool used;
    uint32_t node_id;
    uint32_t owner_pid;
    uint64_t ptr;
    uint64_t cookie;
    bool refs_sent;
};

struct PendingTx {
    bool used;
    uint64_t tx_id;
    int caller_fd;
    uint32_t caller_pid;
    uint32_t target_pid;
    int target_fd;
};

struct DeathReg {
    bool used;
    uint32_t watcher_pid;
    uint32_t node_id;
    uint64_t cookie;
};

struct DelayedTx {
    bool used;
    uint64_t deadline_ms;
    int caller_fd;
    uint32_t caller_pid;
    struct HyperBinderMsgHdr hdr;
    uint8_t* payload;
    size_t total_payload;
    int fds[HYPERVM_MAX_PASS_FDS];
    uint32_t num_fds;
};

struct ConnState {
    bool used;
    int fd;
    uint32_t domain;
    uint32_t pid;
    uint32_t tid;
    uint32_t role;
    bool is_looper;
    bool waiting_reply;
};

struct DomainState {
    uint32_t domain_id;
    int listen_fd;
    uint32_t ctx_mgr_pid;
    uint32_t next_node_id;
    uint64_t next_tx_id;
    uint32_t rr_cursor;
    struct ClientState clients[MAX_CLIENTS];
    struct BinderNode nodes[MAX_NODES];
    struct PendingTx pending[MAX_PENDING_TX];
    struct DeathReg deaths[MAX_DEATH_REGS];
    struct DelayedTx delayed[MAX_DELAYED_HANDLE0_TX];
};

static struct DomainState g_domains[HYPERVM_DOMAIN_COUNT];
static struct ConnState g_conns[MAX_CONNS];

static uint64_t monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static int recv_all(int fd, void* buf, size_t len, int* out_fds, uint32_t* out_num_fds) {
    uint8_t* p = (uint8_t*)buf;
    size_t got = 0;
    if (out_num_fds) *out_num_fds = 0;

    while (got < len) {
        struct iovec iov = { .iov_base = p + got, .iov_len = len - got };
        uint8_t cbuf[CMSG_SPACE(sizeof(int) * HYPERVM_MAX_PASS_FDS)];
        struct msghdr msg;
        memset(&msg, 0, sizeof(msg));
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        if (out_fds && out_num_fds) {
            msg.msg_control = cbuf;
            msg.msg_controllen = sizeof(cbuf);
        }

        ssize_t n = recvmsg(fd, &msg, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) {
            return (got == 0) ? 0 : -1;
        }
        if (msg.msg_controllen > 0 && out_fds && out_num_fds) {
            struct cmsghdr* cm;
            for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
                if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS) {
                    size_t count = (cm->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                    const int* incoming = (const int*)CMSG_DATA(cm);
                    for (size_t i = 0; i < count; ++i) {
                        if (*out_num_fds < HYPERVM_MAX_PASS_FDS) {
                            out_fds[(*out_num_fds)++] = incoming[i];
                        } else if (incoming[i] >= 0) {
                            close(incoming[i]);
                        }
                    }
                }
            }
        }
        got += (size_t)n;
    }
    return 1;
}

static int send_msg_with_fds(
    int fd,
    const struct HyperBinderMsgHdr* hdr,
    const void* payload,
    size_t payload_len,
    const int* fds,
    uint32_t num_fds
) {
    struct iovec iov[2];
    int iovcnt = 1;
    iov[0].iov_base = (void*)hdr;
    iov[0].iov_len = sizeof(*hdr);
    if (payload && payload_len > 0) {
        iov[1].iov_base = (void*)payload;
        iov[1].iov_len = payload_len;
        iovcnt = 2;
    }

    uint8_t cbuf[CMSG_SPACE(sizeof(int) * HYPERVM_MAX_PASS_FDS)];
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = iov;
    msg.msg_iovlen = (size_t)iovcnt;
    if (fds && num_fds > 0) {
        uint32_t send_fds = num_fds > HYPERVM_MAX_PASS_FDS ? HYPERVM_MAX_PASS_FDS : num_fds;
        memset(cbuf, 0, sizeof(cbuf));
        msg.msg_control = cbuf;
        msg.msg_controllen = CMSG_SPACE(sizeof(int) * send_fds);
        struct cmsghdr* cm = CMSG_FIRSTHDR(&msg);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int) * send_fds);
        memcpy(CMSG_DATA(cm), fds, sizeof(int) * send_fds);
    }

    ssize_t total = (ssize_t)(sizeof(*hdr) + payload_len);
    ssize_t n = sendmsg(fd, &msg, MSG_NOSIGNAL);
    if (n < 0) return -1;
    if (n == total) return 0;

    /* Partial write fallback for large payloads */
    size_t sent = (size_t)n;
    size_t hdr_size = sizeof(*hdr);
    while (sent < (size_t)total) {
        const uint8_t* ptr;
        size_t rem;
        if (sent < hdr_size) {
            ptr = ((const uint8_t*)hdr) + sent;
            rem = hdr_size - sent;
        } else {
            size_t poff = sent - hdr_size;
            ptr = ((const uint8_t*)payload) + poff;
            rem = payload_len - poff;
        }
        ssize_t w = send(fd, ptr, rem, MSG_NOSIGNAL);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            return -1;
        }
        sent += (size_t)w;
    }
    return 0;
}

static struct ClientState* get_or_create_client(struct DomainState* dom, uint32_t pid) {
    struct ClientState* free_slot = NULL;
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        if (dom->clients[i].used) {
            if (dom->clients[i].pid == pid) return &dom->clients[i];
        } else if (!free_slot) {
            free_slot = &dom->clients[i];
        }
    }
    if (!free_slot) return NULL;
    memset(free_slot, 0, sizeof(*free_slot));
    free_slot->used = true;
    free_slot->pid = pid;
    free_slot->main_fd = -1;
    free_slot->next_handle = 1;
    return free_slot;
}

static struct ClientState* find_client(struct DomainState* dom, uint32_t pid) {
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        if (dom->clients[i].used && dom->clients[i].pid == pid) {
            return &dom->clients[i];
        }
    }
    return NULL;
}

static void set_conn_waiting_reply(int fd, bool waiting) {
    if (fd < 0) return;
    for (int i = 0; i < MAX_CONNS; ++i) {
        if (g_conns[i].used && g_conns[i].fd == fd) {
            g_conns[i].waiting_reply = waiting;
            break;
        }
    }
}

static int find_looper_fd(struct DomainState* dom, uint32_t pid) {
    uint32_t start = dom->rr_cursor % MAX_CONNS;
    for (int pass = 0; pass < 2; ++pass) {
        for (int off = 0; off < MAX_CONNS; ++off) {
            int idx = (int)((start + (uint32_t)off) % MAX_CONNS);
            if (g_conns[idx].used && g_conns[idx].domain == dom->domain_id &&
                g_conns[idx].pid == pid && g_conns[idx].is_looper) {
                if (pass == 0 && g_conns[idx].waiting_reply) continue;
                dom->rr_cursor = (uint32_t)((idx + 1) % MAX_CONNS);
                return g_conns[idx].fd;
            }
        }
    }
    struct ClientState* cl = find_client(dom, pid);
    if (cl && cl->main_fd >= 0) return cl->main_fd;
    for (int i = 0; i < MAX_CONNS; ++i) {
        if (g_conns[i].used && g_conns[i].domain == dom->domain_id &&
            g_conns[i].pid == pid && g_conns[i].role != HBND_ROLE_THREAD_SOCK) {
            return g_conns[i].fd;
        }
    }
    return -1;
}

static int find_nested_caller_fd(const struct DomainState* dom, const struct ConnState* source,
                                 uint32_t target_pid, uint64_t parent_tx_id) {
    if (!parent_tx_id) return -1;
    for (int i = 0; i < MAX_PENDING_TX; ++i) {
        const struct PendingTx* parent = &dom->pending[i];
        if (!parent->used || parent->tx_id != parent_tx_id ||
            parent->caller_pid != target_pid || parent->target_pid != source->pid) continue;
        if (parent->target_fd == source->fd) return parent->caller_fd;
        /* A main looper receives on the process fd but transacts on its thread fd. */
        for (int j = 0; j < MAX_CONNS; ++j) {
            const struct ConnState* conn = &g_conns[j];
            if (conn->used && conn->fd == parent->target_fd && conn->domain == source->domain &&
                conn->pid == source->pid && conn->tid == source->tid && conn->is_looper) {
                return parent->caller_fd;
            }
        }
    }
    return -1;
}

static struct BinderNode* get_or_create_node(
    struct DomainState* dom,
    uint32_t owner_pid,
    uint64_t ptr,
    uint64_t cookie,
    bool* out_created
) {
    struct BinderNode* free_slot = NULL;
    for (int i = 0; i < MAX_NODES; ++i) {
        if (dom->nodes[i].used) {
            if (dom->nodes[i].owner_pid == owner_pid && dom->nodes[i].ptr == ptr) {
                if (out_created) *out_created = false;
                return &dom->nodes[i];
            }
        } else if (!free_slot) {
            free_slot = &dom->nodes[i];
        }
    }
    if (!free_slot) return NULL;
    memset(free_slot, 0, sizeof(*free_slot));
    free_slot->used = true;
    free_slot->node_id = dom->next_node_id++;
    if (free_slot->node_id == 0) free_slot->node_id = dom->next_node_id++;
    free_slot->owner_pid = owner_pid;
    free_slot->ptr = ptr;
    free_slot->cookie = cookie;
    free_slot->refs_sent = false;
    if (out_created) *out_created = true;
    return free_slot;
}

static struct BinderNode* find_node_by_id(struct DomainState* dom, uint32_t node_id) {
    for (int i = 0; i < MAX_NODES; ++i) {
        if (dom->nodes[i].used && dom->nodes[i].node_id == node_id) {
            return &dom->nodes[i];
        }
    }
    return NULL;
}

static uint32_t lookup_node_for_handle(struct ClientState* cl, uint32_t handle) {
    if (!cl || handle == 0) return 0;
    for (int i = 0; i < MAX_HANDLES_PER_CLIENT; ++i) {
        if (cl->handles[i].used && cl->handles[i].local_handle == handle) {
            return cl->handles[i].node_id;
        }
    }
    return 0;
}

static uint32_t alloc_handle_for_node(struct ClientState* cl, uint32_t node_id) {
    if (!cl || node_id == 0) return 0;
    struct HandleEntry* free_slot = NULL;
    for (int i = 0; i < MAX_HANDLES_PER_CLIENT; ++i) {
        if (cl->handles[i].used) {
            if (cl->handles[i].node_id == node_id) {
                return cl->handles[i].local_handle;
            }
        } else if (!free_slot) {
            free_slot = &cl->handles[i];
        }
    }
    if (!free_slot) return 0;
    free_slot->used = true;
    free_slot->local_handle = cl->next_handle++;
    if (free_slot->local_handle == 0) free_slot->local_handle = cl->next_handle++;
    free_slot->node_id = node_id;
    return free_slot->local_handle;
}

static void send_ref_to_owner(struct DomainState* dom, struct BinderNode* node, int owner_fd) {
    if (node->refs_sent) return;
    // Deliver references on the exporting thread before TRANSACTION_COMPLETE.
    // Sending them to an arbitrary looper races destruction of temporary reply objects.

    struct HyperBinderMsgHdr rh;
    memset(&rh, 0, sizeof(rh));
    rh.magic = HYPERVM_BINDER_MAGIC;
    rh.type = HBND_MSG_DELIVER_REF;
    rh.domain = dom->domain_id;
    rh.target_ptr = node->ptr;
    rh.cookie = node->cookie;
    rh.ref_op = HBND_REF_INCREFS;
    if (send_msg_with_fds(owner_fd, &rh, NULL, 0, NULL, 0) != 0) return;

    rh.ref_op = HBND_REF_ACQUIRE;
    node->refs_sent = send_msg_with_fds(owner_fd, &rh, NULL, 0, NULL, 0) == 0;
}

static void translate_objects(
    struct DomainState* dom,
    uint32_t sender_pid,
    int sender_fd,
    uint32_t target_pid,
    uint8_t* payload,
    uint32_t data_size,
    uint32_t offsets_size
) {
    if (offsets_size < sizeof(binder_size_t) || !payload) return;
    struct ClientState* sender_cl = get_or_create_client(dom, sender_pid);
    struct ClientState* target_cl = get_or_create_client(dom, target_pid);
    if (!sender_cl || !target_cl) return;

    binder_size_t* offsets = (binder_size_t*)(payload + data_size);
    size_t count = offsets_size / sizeof(binder_size_t);

    for (size_t i = 0; i < count; ++i) {
        binder_size_t off = offsets[i];
        if (off + sizeof(struct flat_binder_object) > data_size) continue;
        struct flat_binder_object* fbo = (struct flat_binder_object*)(payload + off);

        if (fbo->hdr.type == BINDER_TYPE_BINDER || fbo->hdr.type == BINDER_TYPE_WEAK_BINDER) {
            if (!fbo->binder || !fbo->cookie) continue; // Null Binder stays null.
            struct BinderNode* node = get_or_create_node(
                dom, sender_pid, (uint64_t)fbo->binder, (uint64_t)fbo->cookie, NULL
            );
            if (!node) continue;
            if (target_pid != sender_pid) {
                bool is_weak = (fbo->hdr.type == BINDER_TYPE_WEAK_BINDER);
                uint32_t th = alloc_handle_for_node(target_cl, node->node_id);
                fbo->hdr.type = is_weak ? BINDER_TYPE_WEAK_HANDLE : BINDER_TYPE_HANDLE;
                fbo->handle = th;
                fbo->cookie = 0;
                send_ref_to_owner(dom, node, sender_fd);
            }
        } else if (fbo->hdr.type == BINDER_TYPE_HANDLE || fbo->hdr.type == BINDER_TYPE_WEAK_HANDLE) {
            if (fbo->handle == 0) {
                /* Context manager handle 0 remains 0 for everyone except context mgr itself */
                continue;
            }
            uint32_t node_id = lookup_node_for_handle(sender_cl, fbo->handle);
            struct BinderNode* node = find_node_by_id(dom, node_id);
            if (!node) continue;
            if (node->owner_pid == target_pid) {
                bool is_weak = (fbo->hdr.type == BINDER_TYPE_WEAK_HANDLE);
                fbo->hdr.type = is_weak ? BINDER_TYPE_WEAK_BINDER : BINDER_TYPE_BINDER;
                fbo->binder = (binder_uintptr_t)node->ptr;
                fbo->cookie = (binder_uintptr_t)node->cookie;
            } else {
                uint32_t th = alloc_handle_for_node(target_cl, node->node_id);
                fbo->handle = th;
            }
        }
    }
}

static void close_fd_list(int* fds, uint32_t count) {
    if (!fds) return;
    for (uint32_t i = 0; i < count; ++i) {
        if (fds[i] >= 0) close(fds[i]);
    }
}

static void dispatch_tx_to_target(
    struct DomainState* dom,
    int caller_fd,
    uint32_t caller_pid,
    uint32_t target_pid,
    uint64_t target_ptr,
    uint64_t target_cookie,
    int target_fd,
    const struct HyperBinderMsgHdr* hdr,
    uint8_t* payload,
    size_t total_payload,
    const int* pass_fds,
    uint32_t pass_num_fds
) {
    bool is_oneway = (hdr->flags & TF_ONE_WAY) != 0;
    translate_objects(dom, caller_pid, caller_fd, target_pid, payload, hdr->data_size, hdr->offsets_size);

    uint64_t broker_tx_id = dom->next_tx_id++;
    if (broker_tx_id == 0) broker_tx_id = dom->next_tx_id++;

    if (!is_oneway) {
        struct PendingTx* slot = NULL;
        for (int i = 0; i < MAX_PENDING_TX; ++i) {
            if (!dom->pending[i].used) {
                slot = &dom->pending[i];
                break;
            }
        }
        if (!slot) {
            struct HyperBinderMsgHdr dh;
            memset(&dh, 0, sizeof(dh));
            dh.magic = HYPERVM_BINDER_MAGIC;
            dh.type = HBND_MSG_DEAD_REPLY;
            dh.domain = dom->domain_id;
            dh.tx_id = hdr->tx_id;
            send_msg_with_fds(caller_fd, &dh, NULL, 0, NULL, 0);
            return;
        }
        slot->used = true;
        slot->tx_id = broker_tx_id;
        slot->caller_fd = caller_fd;
        slot->caller_pid = caller_pid;
        slot->target_pid = target_pid;
        slot->target_fd = target_fd;
    }

    struct HyperBinderMsgHdr fwd = *hdr;
    fwd.type = HBND_MSG_DELIVER_TX;
    fwd.tx_id = broker_tx_id;
    fwd.target_ptr = target_ptr;
    fwd.cookie = target_cookie;
    fwd.sender_pid = caller_pid;
    fwd.sender_uid = 0; /* Root identity inside container */

    if (send_msg_with_fds(target_fd, &fwd, payload, total_payload, pass_fds, pass_num_fds) != 0) {
        if (!is_oneway) {
            for (int i = 0; i < MAX_PENDING_TX; ++i) {
                if (dom->pending[i].used && dom->pending[i].tx_id == broker_tx_id) {
                    dom->pending[i].used = false;
                    break;
                }
            }
            struct HyperBinderMsgHdr dh;
            memset(&dh, 0, sizeof(dh));
            dh.magic = HYPERVM_BINDER_MAGIC;
            dh.type = HBND_MSG_DEAD_REPLY;
            dh.domain = dom->domain_id;
            dh.tx_id = hdr->tx_id;
            send_msg_with_fds(caller_fd, &dh, NULL, 0, NULL, 0);
        }
    } else {
        struct HyperBinderMsgHdr ok;
        memset(&ok, 0, sizeof(ok));
        ok.magic = HYPERVM_BINDER_MAGIC;
        ok.type = HBND_MSG_TX_COMPLETE;
        ok.domain = dom->domain_id;
        ok.tx_id = hdr->tx_id;
        send_msg_with_fds(caller_fd, &ok, NULL, 0, NULL, 0);
        if (!is_oneway) {
            set_conn_waiting_reply(caller_fd, true);
        }
    }
}

static bool enqueue_delayed_handle0_tx(
    struct DomainState* dom,
    int caller_fd,
    uint32_t caller_pid,
    const struct HyperBinderMsgHdr* hdr,
    const uint8_t* payload,
    size_t total_payload,
    const int* pass_fds,
    uint32_t pass_num_fds
) {
    struct DelayedTx* slot = NULL;
    for (int i = 0; i < MAX_DELAYED_HANDLE0_TX; ++i) {
        if (!dom->delayed[i].used) {
            slot = &dom->delayed[i];
            break;
        }
    }
    if (!slot) return false;

    uint8_t* copy_payload = NULL;
    if (total_payload > 0 && payload) {
        copy_payload = (uint8_t*)malloc(total_payload);
        if (!copy_payload) return false;
        memcpy(copy_payload, payload, total_payload);
    }

    memset(slot, 0, sizeof(*slot));
    slot->used = true;
    slot->deadline_ms = monotonic_ms() + (uint64_t)DELAYED_TX_TIMEOUT_MS;
    slot->caller_fd = caller_fd;
    slot->caller_pid = caller_pid;
    slot->hdr = *hdr;
    slot->payload = copy_payload;
    slot->total_payload = total_payload;
    slot->num_fds = (pass_num_fds > HYPERVM_MAX_PASS_FDS) ? HYPERVM_MAX_PASS_FDS : pass_num_fds;
    for (uint32_t i = 0; i < slot->num_fds; ++i) {
        slot->fds[i] = (pass_fds && pass_fds[i] >= 0) ? dup(pass_fds[i]) : -1;
    }
    return true;
}

static void flush_delayed_tx(struct DomainState* dom) {
    uint64_t now = monotonic_ms();
    int ctx_fd = (dom->ctx_mgr_pid != 0) ? find_looper_fd(dom, dom->ctx_mgr_pid) : -1;

    for (int i = 0; i < MAX_DELAYED_HANDLE0_TX; ++i) {
        if (!dom->delayed[i].used) continue;
        struct DelayedTx* d = &dom->delayed[i];
        if (ctx_fd >= 0) {
            dispatch_tx_to_target(
                dom,
                d->caller_fd,
                d->caller_pid,
                dom->ctx_mgr_pid,
                0,
                0,
                ctx_fd,
                &d->hdr,
                d->payload,
                d->total_payload,
                d->fds,
                d->num_fds
            );
            close_fd_list(d->fds, d->num_fds);
            free(d->payload);
            d->payload = NULL;
            d->used = false;
        } else if (now >= d->deadline_ms) {
            bool is_oneway = (d->hdr.flags & TF_ONE_WAY) != 0;
            struct HyperBinderMsgHdr dh;
            memset(&dh, 0, sizeof(dh));
            dh.magic = HYPERVM_BINDER_MAGIC;
            dh.type = is_oneway ? HBND_MSG_TX_COMPLETE : HBND_MSG_DEAD_REPLY;
            dh.domain = dom->domain_id;
            dh.tx_id = d->hdr.tx_id;
            send_msg_with_fds(d->caller_fd, &dh, NULL, 0, NULL, 0);
            close_fd_list(d->fds, d->num_fds);
            free(d->payload);
            d->payload = NULL;
            d->used = false;
        }
    }
}

static bool has_any_delayed_tx(void) {
    for (uint32_t d = 0; d < HYPERVM_DOMAIN_COUNT; ++d) {
        for (int i = 0; i < MAX_DELAYED_HANDLE0_TX; ++i) {
            if (g_domains[d].delayed[i].used) return true;
        }
    }
    return false;
}

static void handle_disconnect(struct ConnState* c) {
    struct DomainState* dom = &g_domains[c->domain];
    uint32_t dead_pid = c->pid;
    int dead_fd = c->fd;

    close(c->fd);
    memset(c, 0, sizeof(*c));
    c->fd = -1;

    if (dead_pid == 0) return;

    /* Purge any delayed handle-0 TX from dead_fd */
    for (int i = 0; i < MAX_DELAYED_HANDLE0_TX; ++i) {
        if (dom->delayed[i].used && dom->delayed[i].caller_fd == dead_fd) {
            close_fd_list(dom->delayed[i].fds, dom->delayed[i].num_fds);
            free(dom->delayed[i].payload);
            dom->delayed[i].payload = NULL;
            dom->delayed[i].used = false;
        }
    }

    /* Check if any other sockets remain for this pid in this domain */
    bool still_alive = false;
    for (int i = 0; i < MAX_CONNS; ++i) {
        if (g_conns[i].used && g_conns[i].domain == dom->domain_id && g_conns[i].pid == dead_pid) {
            still_alive = true;
            break;
        }
    }

    /* Fail any pending transactions waiting on dead_fd or dead_pid */
    for (int i = 0; i < MAX_PENDING_TX; ++i) {
        if (!dom->pending[i].used) continue;
        if (dom->pending[i].caller_fd == dead_fd) {
            dom->pending[i].used = false;
        } else if (dom->pending[i].target_fd == dead_fd ||
                   (!still_alive && dom->pending[i].target_pid == dead_pid)) {
            struct HyperBinderMsgHdr dh;
            memset(&dh, 0, sizeof(dh));
            dh.magic = HYPERVM_BINDER_MAGIC;
            dh.type = HBND_MSG_DEAD_REPLY;
            dh.domain = dom->domain_id;
            dh.tx_id = dom->pending[i].tx_id;
            send_msg_with_fds(dom->pending[i].caller_fd, &dh, NULL, 0, NULL, 0);
            set_conn_waiting_reply(dom->pending[i].caller_fd, false);
            dom->pending[i].used = false;
        }
    }

    if (!still_alive) {
        if (dom->ctx_mgr_pid == dead_pid) {
            dom->ctx_mgr_pid = 0;
        }
        /* Notify death watchers and purge nodes owned by dead_pid */
        for (int n = 0; n < MAX_NODES; ++n) {
            if (!dom->nodes[n].used || dom->nodes[n].owner_pid != dead_pid) continue;
            uint32_t nid = dom->nodes[n].node_id;
            for (int d = 0; d < MAX_DEATH_REGS; ++d) {
                if (dom->deaths[d].used && dom->deaths[d].node_id == nid) {
                    int wfd = find_looper_fd(dom, dom->deaths[d].watcher_pid);
                    if (wfd >= 0) {
                        struct HyperBinderMsgHdr mh;
                        memset(&mh, 0, sizeof(mh));
                        mh.magic = HYPERVM_BINDER_MAGIC;
                        mh.type = HBND_MSG_DEAD_BINDER;
                        mh.domain = dom->domain_id;
                        mh.cookie = dom->deaths[d].cookie;
                        send_msg_with_fds(wfd, &mh, NULL, 0, NULL, 0);
                    }
                    dom->deaths[d].used = false;
                }
            }
            dom->nodes[n].used = false;
        }
        struct ClientState* cl = find_client(dom, dead_pid);
        if (cl) {
            memset(cl, 0, sizeof(*cl));
            cl->main_fd = -1;
        }
    }
}

static void process_conn_message(struct ConnState* c) {
    struct HyperBinderMsgHdr hdr;
    int ctrl_fds[HYPERVM_MAX_PASS_FDS];
    uint32_t ctrl_num_fds = 0;

    int rc = recv_all(c->fd, &hdr, sizeof(hdr), ctrl_fds, &ctrl_num_fds);
    if (rc <= 0 || hdr.magic != HYPERVM_BINDER_MAGIC) {
        close_fd_list(ctrl_fds, ctrl_num_fds);
        handle_disconnect(c);
        return;
    }

    size_t total_payload = (size_t)hdr.data_size + (size_t)hdr.offsets_size + (size_t)hdr.sg_size;
    if (total_payload > 16u * 1024u * 1024u) {
        close_fd_list(ctrl_fds, ctrl_num_fds);
        handle_disconnect(c);
        return;
    }

    uint8_t* payload = NULL;
    int payload_fds[HYPERVM_MAX_PASS_FDS];
    uint32_t payload_num_fds = 0;
    if (total_payload > 0) {
        payload = (uint8_t*)malloc(total_payload);
        if (!payload) {
            close_fd_list(ctrl_fds, ctrl_num_fds);
            handle_disconnect(c);
            return;
        }
        if (recv_all(c->fd, payload, total_payload, payload_fds, &payload_num_fds) <= 0) {
            free(payload);
            close_fd_list(ctrl_fds, ctrl_num_fds);
            close_fd_list(payload_fds, payload_num_fds);
            handle_disconnect(c);
            return;
        }
    }

    int merged_fds[HYPERVM_MAX_PASS_FDS];
    uint32_t pass_num_fds = 0;
    for (uint32_t i = 0; i < ctrl_num_fds; ++i) {
        if (pass_num_fds < HYPERVM_MAX_PASS_FDS) {
            merged_fds[pass_num_fds++] = ctrl_fds[i];
        } else if (ctrl_fds[i] >= 0) {
            close(ctrl_fds[i]);
        }
    }
    for (uint32_t i = 0; i < payload_num_fds; ++i) {
        if (pass_num_fds < HYPERVM_MAX_PASS_FDS) {
            merged_fds[pass_num_fds++] = payload_fds[i];
        } else if (payload_fds[i] >= 0) {
            close(payload_fds[i]);
        }
    }
    int* pass_fds = merged_fds;

    struct DomainState* dom = &g_domains[c->domain];

    switch (hdr.type) {
        case HBND_MSG_HELLO: {
            c->pid = hdr.client_pid;
            c->tid = hdr.thread_tid;
            c->role = hdr.role;
            struct ClientState* cl = get_or_create_client(dom, c->pid);
            if (cl && c->role == HBND_ROLE_MAIN_FD) {
                cl->main_fd = c->fd;
            }
            break;
        }

        case HBND_MSG_ENTER_LOOPER: {
            c->is_looper = true;
            c->tid = hdr.thread_tid;
            if (dom->ctx_mgr_pid == c->pid) {
                flush_delayed_tx(dom);
            }
            break;
        }

        case HBND_MSG_SET_CONTEXT_MGR: {
            struct HyperBinderMsgHdr resp;
            memset(&resp, 0, sizeof(resp));
            resp.magic = HYPERVM_BINDER_MAGIC;
            resp.type = HBND_MSG_STATUS;
            resp.domain = dom->domain_id;
            if (dom->ctx_mgr_pid != 0 && dom->ctx_mgr_pid != c->pid) {
                resp.status = -EBUSY;
            } else {
                dom->ctx_mgr_pid = c->pid;
                c->is_looper = true;
                resp.status = 0;
            }
            send_msg_with_fds(c->fd, &resp, NULL, 0, NULL, 0);
            if (resp.status == 0) {
                flush_delayed_tx(dom);
            }
            break;
        }

        case HBND_MSG_TX: {
            uint32_t target_pid = 0;
            uint64_t target_ptr = 0;
            uint64_t target_cookie = 0;

            if (hdr.target_handle == 0) {
                target_pid = dom->ctx_mgr_pid;
            } else {
                struct ClientState* scl = get_or_create_client(dom, c->pid);
                uint32_t nid = lookup_node_for_handle(scl, hdr.target_handle);
                struct BinderNode* node = find_node_by_id(dom, nid);
                if (node) {
                    target_pid = node->owner_pid;
                    target_ptr = node->ptr;
                    target_cookie = node->cookie;
                }
            }

            bool is_oneway = (hdr.flags & TF_ONE_WAY) != 0;
            int target_fd = -1;
            if (target_pid != 0) {
                // Binder sends synchronous callbacks to the thread waiting for this call.
                if (!is_oneway) target_fd = find_nested_caller_fd(dom, c, target_pid, hdr.parent_tx_id);
                if (target_fd < 0) target_fd = find_looper_fd(dom, target_pid);
            }

            if (target_fd < 0) {
                if (hdr.target_handle == 0 &&
                    enqueue_delayed_handle0_tx(dom, c->fd, c->pid, &hdr, payload, total_payload, pass_fds, pass_num_fds)) {
                    break;
                }
                struct HyperBinderMsgHdr dh;
                memset(&dh, 0, sizeof(dh));
                dh.magic = HYPERVM_BINDER_MAGIC;
                dh.type = is_oneway ? HBND_MSG_TX_COMPLETE : HBND_MSG_DEAD_REPLY;
                dh.domain = dom->domain_id;
                dh.tx_id = hdr.tx_id;
                send_msg_with_fds(c->fd, &dh, NULL, 0, NULL, 0);
                break;
            }

            dispatch_tx_to_target(
                dom, c->fd, c->pid, target_pid, target_ptr, target_cookie, target_fd,
                &hdr, payload, total_payload, pass_fds, pass_num_fds
            );
            break;
        }

        case HBND_MSG_REPLY: {
            struct PendingTx* ptx = NULL;
            for (int i = 0; i < MAX_PENDING_TX; ++i) {
                if (dom->pending[i].used && dom->pending[i].tx_id == hdr.tx_id) {
                    ptx = &dom->pending[i];
                    break;
                }
            }
            if (!ptx) break;

            translate_objects(dom, c->pid, c->fd, ptx->caller_pid, payload, hdr.data_size, hdr.offsets_size);

            struct HyperBinderMsgHdr rh = hdr;
            rh.type = HBND_MSG_DELIVER_REPLY;
            rh.tx_id = ptx->tx_id;
            set_conn_waiting_reply(ptx->caller_fd, false);
            send_msg_with_fds(ptx->caller_fd, &rh, payload, total_payload, pass_fds, pass_num_fds);

            /* Acknowledge BC_REPLY to replying thread */
            struct HyperBinderMsgHdr ok;
            memset(&ok, 0, sizeof(ok));
            ok.magic = HYPERVM_BINDER_MAGIC;
            ok.type = HBND_MSG_TX_COMPLETE;
            ok.domain = dom->domain_id;
            ok.tx_id = hdr.tx_id;
            send_msg_with_fds(c->fd, &ok, NULL, 0, NULL, 0);

            ptx->used = false;
            break;
        }

        case HBND_MSG_DEATH_REG: {
            struct ClientState* cl = get_or_create_client(dom, c->pid);
            uint32_t nid = lookup_node_for_handle(cl, hdr.target_handle);
            if (nid != 0) {
                for (int d = 0; d < MAX_DEATH_REGS; ++d) {
                    if (!dom->deaths[d].used) {
                        dom->deaths[d].used = true;
                        dom->deaths[d].watcher_pid = c->pid;
                        dom->deaths[d].node_id = nid;
                        dom->deaths[d].cookie = hdr.cookie;
                        break;
                    }
                }
            }
            break;
        }

        case HBND_MSG_DEATH_UNREG: {
            struct ClientState* cl = find_client(dom, c->pid);
            uint32_t nid = lookup_node_for_handle(cl, hdr.target_handle);
            if (nid != 0) {
                for (int d = 0; d < MAX_DEATH_REGS; ++d) {
                    if (dom->deaths[d].used &&
                        dom->deaths[d].watcher_pid == c->pid &&
                        dom->deaths[d].node_id == nid &&
                        dom->deaths[d].cookie == hdr.cookie) {
                        dom->deaths[d].used = false;
                        break;
                    }
                }
            }
            break;
        }

        case HBND_MSG_REF:
        default:
            break;
    }

    close_fd_list(pass_fds, pass_num_fds);
    free(payload);
}

static int create_unix_server(const char* sock_path) {
    unlink(sock_path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);

    if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    chmod(sock_path, 0666);
    if (listen(fd, 64) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void close_inherited_fds_except(const int* keep_fds, size_t keep_count) {
    long max_fd_l = sysconf(_SC_OPEN_MAX);
    int max_fd = (max_fd_l > 3 && max_fd_l <= 4096) ? (int)max_fd_l : 4096;
    for (int fd = 3; fd < max_fd; ++fd) {
        bool keep = false;
        for (size_t k = 0; k < keep_count; ++k) {
            if (keep_fds && keep_fds[k] == fd) {
                keep = true;
                break;
            }
        }
        if (!keep) {
            close(fd);
        }
    }
}

static int run_exec_socket_mode(int argc, char** argv) {
    /* Syntax: --exec-socket <path> <env_name> [--exec-socket <path2> <env2> ...] [--seccomp-exec] [--proot-mode] -- <bin> [args...] */
    int i = 1;
    int sep = -1;
    for (int k = 1; k < argc; ++k) {
        if (strcmp(argv[k], "--") == 0) {
            sep = k;
            break;
        }
    }
    if (sep < 0 || sep + 1 >= argc) {
        fprintf(stderr, "hypervm_binderd: invalid --exec-socket syntax\n");
        return 2;
    }

    bool enable_seccomp = false;
    bool proot_mode = (getenv("HYPERVM_PROOT") && strcmp(getenv("HYPERVM_PROOT"), "1") == 0);
    int keep_fds[32];
    size_t keep_count = 0;

    while (i < sep) {
        if (strcmp(argv[i], "--exec-socket") == 0 && i + 2 < sep) {
            const char* sock_path = argv[i + 1];
            const char* env_name = argv[i + 2];
            unlink(sock_path);
            int fd = socket(AF_UNIX, SOCK_STREAM, 0);
            if (fd < 0) {
                fprintf(stderr, "hypervm_binderd: socket(%s) failed: %s\n", sock_path, strerror(errno));
                return 3;
            }
            if (fd < 3) {
                int nfd = fcntl(fd, F_DUPFD, 3);
                close(fd);
                if (nfd < 0) {
                    fprintf(stderr, "hypervm_binderd: dupfd(%s) failed: %s\n", sock_path, strerror(errno));
                    return 3;
                }
                fd = nfd;
            }
            struct sockaddr_un addr;
            memset(&addr, 0, sizeof(addr));
            addr.sun_family = AF_UNIX;
            snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);
            if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
                fprintf(stderr, "hypervm_binderd: bind(%s) failed: %s\n", sock_path, strerror(errno));
                close(fd);
                return 4;
            }
            chmod(sock_path, 0666);
            if (listen(fd, 32) != 0) {
                fprintf(stderr, "hypervm_binderd: listen(%s) failed: %s\n", sock_path, strerror(errno));
                close(fd);
                return 5;
            }
            int fd_flags = fcntl(fd, F_GETFD);
            if (fd_flags >= 0 && (fd_flags & FD_CLOEXEC)) {
                fcntl(fd, F_SETFD, fd_flags & ~FD_CLOEXEC);
            } else {
                fcntl(fd, F_SETFD, 0); /* Keep open across execv */
            }
            if (keep_count < (sizeof(keep_fds) / sizeof(keep_fds[0]))) {
                keep_fds[keep_count++] = fd;
            }
            char fdbuf[16];
            snprintf(fdbuf, sizeof(fdbuf), "%d", fd);
            setenv(env_name, fdbuf, 1);
            i += 3;
        } else if (strcmp(argv[i], "--seccomp-exec") == 0) {
            enable_seccomp = true;
            i++;
        } else if (strcmp(argv[i], "--proot-mode") == 0) {
            proot_mode = true;
            i++;
        } else {
            i++;
        }
    }

    close_inherited_fds_except(keep_fds, keep_count);

    if (enable_seccomp) {
        if (hypervm_install_seccomp_whitelist(proot_mode) != 0) {
            fprintf(stderr, "hypervm_binderd: FATAL refusing to exec without seccomp filter (%s)\n", strerror(errno));
            return 126;
        }
    }

    execvp(argv[sep + 1], &argv[sep + 1]);
    fprintf(stderr, "hypervm_binderd: execvp(%s) failed: %s\n", argv[sep + 1], strerror(errno));
    return 127;
}

static int run_seccomp_exec_mode(int argc, char** argv) {
    /* Syntax: --seccomp-exec [--proot-mode] -- <bin> [args...] */
    bool proot_mode = (getenv("HYPERVM_PROOT") && strcmp(getenv("HYPERVM_PROOT"), "1") == 0);
    int sep = -1;
    for (int k = 1; k < argc; ++k) {
        if (strcmp(argv[k], "--proot-mode") == 0) {
            proot_mode = true;
        } else if (strcmp(argv[k], "--") == 0) {
            sep = k;
            break;
        }
    }
    if (sep < 0 || sep + 1 >= argc) {
        fprintf(stderr, "hypervm_binderd: invalid --seccomp-exec syntax\n");
        return 2;
    }
    close_inherited_fds_except(NULL, 0);
    if (hypervm_install_seccomp_whitelist(proot_mode) != 0) {
        fprintf(stderr, "hypervm_binderd: FATAL installing seccomp whitelist failed (%s)\n", strerror(errno));
        return 126;
    }
    execvp(argv[sep + 1], &argv[sep + 1]);
    fprintf(stderr, "hypervm_binderd: execvp(%s) failed: %s\n", argv[sep + 1], strerror(errno));
    return 127;
}

static int run_net_stub_mode(int argc, char** argv) {
    /* Syntax: --net-stub <tool_basename> [orig_args...] */
    signal(SIGPIPE, SIG_IGN);
    const char* raw_tool = (argc >= 3 && argv[2]) ? argv[2] : "iptables";
    const char* slash = strrchr(raw_tool, '/');
    const char* tool = slash ? (slash + 1) : raw_tool;

    if (strcmp(tool, "iptables-restore") == 0 || strcmp(tool, "ip6tables-restore") == 0) {
        char line[4096];
        while (fgets(line, sizeof(line), stdin) != NULL) {
            if (strstr(line, "#PING") != NULL) {
                fputs("#PING\n", stdout);
                fflush(stdout);
            }
        }
        return 0;
    }

    if (strcmp(tool, "iptables") == 0 || strcmp(tool, "ip6tables") == 0) {
        bool want_save = false;
        bool want_list = false;
        const char* chain_name = NULL;
        for (int i = 3; i < argc; ++i) {
            if (strcmp(argv[i], "-S") == 0 || strcmp(argv[i], "--list-rules") == 0) {
                want_save = true;
                if (i + 1 < argc && argv[i + 1][0] != '-') chain_name = argv[i + 1];
            } else if (strcmp(argv[i], "-L") == 0 || strcmp(argv[i], "--list") == 0) {
                want_list = true;
                if (i + 1 < argc && argv[i + 1][0] != '-') chain_name = argv[i + 1];
            }
        }
        if (want_save) {
            if (chain_name) {
                printf("-N %s\n", chain_name);
            } else {
                fputs("-P INPUT ACCEPT\n-P FORWARD ACCEPT\n-P OUTPUT ACCEPT\n", stdout);
            }
            fflush(stdout);
        } else if (want_list) {
            if (chain_name) {
                printf("Chain %s (1 references)\ntarget     prot opt source               destination\n", chain_name);
            } else {
                fputs("Chain INPUT (policy ACCEPT)\ntarget     prot opt source               destination\n\n"
                      "Chain FORWARD (policy ACCEPT)\ntarget     prot opt source               destination\n\n"
                      "Chain OUTPUT (policy ACCEPT)\ntarget     prot opt source               destination\n", stdout);
            }
            fflush(stdout);
        }
        return 0;
    }

    /* tc and other networking control tools succeed cleanly */
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && strcmp(argv[1], "--noop-ok") == 0) {
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "--net-stub") == 0) {
        return run_net_stub_mode(argc, argv);
    }
    if (argc > 1 && strcmp(argv[1], "--exec-socket") == 0) {
        return run_exec_socket_mode(argc, argv);
    }
    if (argc > 1 && strcmp(argv[1], "--seccomp-exec") == 0) {
        return run_seccomp_exec_mode(argc, argv);
    }

    // The guest supervisor already installed the filter before starting this broker.
    signal(SIGPIPE, SIG_IGN);

    for (int i = 0; i < MAX_CONNS; ++i) {
        g_conns[i].used = false;
        g_conns[i].fd = -1;
    }

    for (uint32_t d = 0; d < HYPERVM_DOMAIN_COUNT; ++d) {
        memset(&g_domains[d], 0, sizeof(struct DomainState));
        g_domains[d].domain_id = d;
        g_domains[d].next_node_id = 1;
        g_domains[d].next_tx_id = 1;
        for (int c = 0; c < MAX_CLIENTS; ++c) g_domains[d].clients[c].main_fd = -1;

        const char* spath = HyperBinderSocketPath(d);
        g_domains[d].listen_fd = create_unix_server(spath);
        if (g_domains[d].listen_fd < 0) {
            fprintf(stderr, "[hypervm_binderd] Failed creating %s: %s\n", spath, strerror(errno));
            return 1;
        }
    }

    fprintf(stderr, "[hypervm_binderd] Ready on binder/hwbinder/vndbinder userspace sockets.\n");
    fflush(stderr);

    struct pollfd pfds[HYPERVM_DOMAIN_COUNT + MAX_CONNS];
    int pfd_conn_idx[HYPERVM_DOMAIN_COUNT + MAX_CONNS];

    while (1) {
        int nfds = 0;
        for (uint32_t d = 0; d < HYPERVM_DOMAIN_COUNT; ++d) {
            pfds[nfds].fd = g_domains[d].listen_fd;
            pfds[nfds].events = POLLIN;
            pfds[nfds].revents = 0;
            pfd_conn_idx[nfds] = -1;
            nfds++;
        }
        for (int i = 0; i < MAX_CONNS; ++i) {
            if (g_conns[i].used) {
                pfds[nfds].fd = g_conns[i].fd;
                pfds[nfds].events = POLLIN;
                pfds[nfds].revents = 0;
                pfd_conn_idx[nfds] = i;
                nfds++;
            }
        }

        int timeout_ms = has_any_delayed_tx() ? 100 : -1;
        int ready = poll(pfds, (nfds_t)nfds, timeout_ms);
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }

        for (int d = 0; d < HYPERVM_DOMAIN_COUNT; ++d) {
            if (pfds[d].revents & POLLIN) {
                int cfd = accept4(g_domains[d].listen_fd, NULL, NULL, SOCK_CLOEXEC);
                if (cfd >= 0) {
                    int slot = -1;
                    for (int k = 0; k < MAX_CONNS; ++k) {
                        if (!g_conns[k].used) {
                            slot = k;
                            break;
                        }
                    }
                    if (slot >= 0) {
                        memset(&g_conns[slot], 0, sizeof(struct ConnState));
                        g_conns[slot].used = true;
                        g_conns[slot].fd = cfd;
                        g_conns[slot].domain = (uint32_t)d;
                    } else {
                        close(cfd);
                    }
                }
            }
        }

        for (int p = HYPERVM_DOMAIN_COUNT; p < nfds; ++p) {
            int idx = pfd_conn_idx[p];
            if (idx < 0 || !g_conns[idx].used) continue;
            if (pfds[p].revents & (POLLIN | POLLERR | POLLHUP)) {
                process_conn_message(&g_conns[idx]);
            }
        }

        for (uint32_t d = 0; d < HYPERVM_DOMAIN_COUNT; ++d) {
            flush_delayed_tx(&g_domains[d]);
        }
    }

    return 0;
}
