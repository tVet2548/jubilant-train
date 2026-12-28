#define main hypervm_binderd_main
#include "../../app/src/main/cpp/hypervm_binderd.c"
#undef main

#include <assert.h>

static void test_export_refs(struct DomainState* dom) {
    int wire[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, wire) == 0);
    struct {
        struct flat_binder_object object;
        binder_size_t offset;
    } parcel = {.object = {.hdr.type = BINDER_TYPE_BINDER}, .offset = 0};
    translate_objects(dom, 101, wire[0], 201, (uint8_t*)&parcel, sizeof(parcel.object), sizeof(parcel.offset));
    assert(parcel.object.hdr.type == BINDER_TYPE_BINDER && parcel.object.cookie == 0);
    struct HyperBinderMsgHdr ref;
    assert(recv(wire[1], &ref, sizeof(ref), MSG_DONTWAIT) < 0 && errno == EAGAIN);

    parcel.object.binder = 0x100;
    parcel.object.cookie = 0x108;
    translate_objects(dom, 101, wire[0], 201, (uint8_t*)&parcel, sizeof(parcel.object), sizeof(parcel.offset));
    assert(parcel.object.hdr.type == BINDER_TYPE_HANDLE && parcel.object.handle != 0);
    for (unsigned op = HBND_REF_INCREFS; op <= HBND_REF_ACQUIRE; ++op) {
        assert(recv(wire[1], &ref, sizeof(ref), MSG_DONTWAIT) == sizeof(ref));
        assert(ref.type == HBND_MSG_DELIVER_REF && ref.ref_op == op && ref.cookie == 0x108);
    }
    close(wire[0]);
    close(wire[1]);
}

int main(void) {
    const uint32_t domain = HYPERVM_DOMAIN_HWBINDER;
    struct DomainState* dom = &g_domains[domain];
    dom->domain_id = domain;
    test_export_refs(dom);
    /* The SurfaceFlinger main thread waits on fd 10; its idle pool thread has fd 11. */
    g_conns[0] = (struct ConnState){.used = true, .fd = 10, .domain = domain, .pid = 101,
                                   .tid = 101, .waiting_reply = true};
    g_conns[1] = (struct ConnState){.used = true, .fd = 11, .domain = domain, .pid = 101,
                                   .tid = 102, .is_looper = true};
    g_conns[2] = (struct ConnState){.used = true, .fd = 20, .domain = domain, .pid = 201,
                                   .tid = 201, .is_looper = true, .role = HBND_ROLE_MAIN_FD};
    const struct ConnState hal_thread = {.used = true, .fd = 21, .domain = domain, .pid = 201,
                                         .tid = 201, .role = HBND_ROLE_THREAD_SOCK};
    dom->pending[0] = (struct PendingTx){.used = true, .tx_id = 42, .caller_fd = 10,
                                         .caller_pid = 101, .target_pid = 201, .target_fd = 20};
    assert(find_looper_fd(dom, 101) == 11);
    assert(find_nested_caller_fd(dom, &hal_thread, 101, 42) == 10);
    assert(find_nested_caller_fd(dom, &hal_thread, 101, 43) == -1);
    assert(find_nested_caller_fd(dom, &hal_thread, 103, 42) == -1);
    struct ConnState other_worker = hal_thread;
    other_worker.tid = 202;
    assert(find_nested_caller_fd(dom, &other_worker, 101, 42) == -1);

    /* Display queries made inside onHotplug go back to the blocked HAL thread. */
    dom->pending[1] = (struct PendingTx){.used = true, .tx_id = 43, .caller_fd = 21,
                                         .caller_pid = 201, .target_pid = 101, .target_fd = 10};
    assert(find_nested_caller_fd(dom, &g_conns[0], 201, 43) == 21);
    dom->pending[1].used = false;
    assert(find_nested_caller_fd(dom, &g_conns[0], 201, 43) == -1);
}
