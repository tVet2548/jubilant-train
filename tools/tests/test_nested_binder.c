#define main hypervm_binderd_main
#include "../../app/src/main/cpp/hypervm_binderd.c"
#undef main

#include <assert.h>

int main(void) {
    const uint32_t domain = HYPERVM_DOMAIN_HWBINDER;
    struct DomainState* dom = &g_domains[domain];
    dom->domain_id = domain;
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
