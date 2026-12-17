/* Horizon nfp:user IPC service backed by amiibo_core.c (virtual Amiibo reader). */
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../hle.h"
#include "../ipc.h"
#include "../kernel.h"
#include "amiibo_core.h"

static KEvent *g_nfp_ev[3];
static uint32_t g_nfp_ev_handle[3];

static void nfp_signal(int ev) {
    if (ev < 0 || ev >= 3 || !g_nfp_ev[ev]) return;
    pthread_mutex_lock(&g_klock);
    kernel_signal(g_nfp_ev[ev]);
    pthread_mutex_unlock(&g_klock);
}

static void nfp_clear(int ev) {
    if (ev < 0 || ev >= 3 || !g_nfp_ev[ev]) return;
    pthread_mutex_lock(&g_klock);
    g_nfp_ev[ev]->signaled = false;
    pthread_mutex_unlock(&g_klock);
}

static void nfp_random(uint8_t *out, size_t n) {
    static uint64_t seed = 0x9E3779B97F4A7C15ull;
    seed ^= (uint64_t)time(NULL) * 0xBF58476D1CE4E5B9ull;
    for (size_t i = 0; i < n; i++) {
        seed ^= seed >> 12;
        seed ^= seed << 25;
        seed ^= seed >> 27;
        out[i] = (uint8_t)((seed * 0x2545F4914F6CDD1Dull) >> 56);
    }
}

static uint32_t nfp_ensure_event(int ev) {
    if (!g_nfp_ev[ev]) {
        uint32_t w = 0;
        g_nfp_ev[ev] = kernel_create_event_pair(&w, &g_nfp_ev_handle[ev]);
    }
    return g_nfp_ev_handle[ev];
}

static bool valid_handle(uint64_t h) { return h == AMIIBO_DEVICE_HANDLE; }

static void iuser(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    switch (req->cmd) {
    case 0: {  /* Initialize */
        amiibo_set_hooks(nfp_signal, nfp_clear, nfp_random);
        resp->result = amiibo_initialize();
        LOG("[nfp] Initialize -> 0x%x (emulation=%d)\n", resp->result, amiibo_emulation_on());
        return;
    }
    case 1: {  /* Finalize */
        resp->result = amiibo_finalize();
        LOG("[nfp] Finalize -> 0x%x\n", resp->result);
        return;
    }
    case 2: {  /* ListDevices */
        IpcBuf *b = out_buf(req, 0);
        int count = 0;
        uint64_t handles[8];
        int max = b && b->size >= 8 ? (int)(b->size / 8) : 0;
        if (max > 8) max = 8;
        resp->result = max > 0 ? amiibo_list_devices(handles, max, &count) : AMIIBO_RC_INVALID_ARGUMENT;
        if (!resp->result && b && count > 0) memcpy((void *)(uintptr_t)b->addr, handles, (size_t)count * 8);
        OUT(int32_t, 0) = count;
        resp_size(resp, 4);
        return;
    }
    case 3: {  /* StartDetection(handle) */
        resp->result = valid_handle(IN(uint64_t, 0)) ? amiibo_start_detection() : AMIIBO_RC_DEVICE_NOT_FOUND;
        LOG("[nfp] StartDetection -> 0x%x (state=%d)\n", resp->result, amiibo_device_state());
        return;
    }
    case 4: {  /* StopDetection(handle) */
        resp->result = valid_handle(IN(uint64_t, 0)) ? amiibo_stop_detection() : AMIIBO_RC_DEVICE_NOT_FOUND;
        LOG("[nfp] StopDetection -> 0x%x\n", resp->result);
        return;
    }
    case 5: {  /* Mount(handle, model_type, mount_target) */
        resp->result = valid_handle(IN(uint64_t, 0)) ? amiibo_mount() : AMIIBO_RC_DEVICE_NOT_FOUND;
        LOG("[nfp] Mount -> 0x%x\n", resp->result);
        return;
    }
    case 6: {  /* Unmount(handle) */
        resp->result = valid_handle(IN(uint64_t, 0)) ? amiibo_unmount() : AMIIBO_RC_DEVICE_NOT_FOUND;
        return;
    }
    case 7: {  /* OpenApplicationArea(handle, access_id) */
        resp->result = valid_handle(IN(uint64_t, 0)) ? amiibo_open_area(IN(uint32_t, 8)) : AMIIBO_RC_DEVICE_NOT_FOUND;
        return;
    }
    case 8: {  /* GetApplicationArea(handle) -> out buf, u32 size */
        IpcBuf *b = out_buf(req, 0);
        size_t got = 0;
        resp->result = valid_handle(IN(uint64_t, 0)) && b
                           ? amiibo_get_area((void *)(uintptr_t)b->addr, (size_t)b->size, &got)
                           : AMIIBO_RC_INVALID_ARGUMENT;
        OUT(uint32_t, 0) = (uint32_t)got;
        resp_size(resp, 4);
        return;
    }
    case 9: {  /* SetApplicationArea(handle, in buf) */
        IpcBuf *b = in_buf(req, 0);
        resp->result = valid_handle(IN(uint64_t, 0)) && b
                           ? amiibo_set_area((const void *)(uintptr_t)b->addr, (size_t)b->size)
                           : AMIIBO_RC_INVALID_ARGUMENT;
        return;
    }
    case 10: { /* Flush(handle) */
        resp->result = valid_handle(IN(uint64_t, 0)) ? amiibo_flush() : AMIIBO_RC_DEVICE_NOT_FOUND;
        return;
    }
    case 11: { /* Restore(handle) */
        resp->result = valid_handle(IN(uint64_t, 0)) ? amiibo_restore() : AMIIBO_RC_DEVICE_NOT_FOUND;
        return;
    }
    case 12: { /* CreateApplicationArea(handle, access_id, in buf) */
        IpcBuf *b = in_buf(req, 0);
        resp->result = valid_handle(IN(uint64_t, 0)) && b
                           ? amiibo_create_area(IN(uint32_t, 8), (const void *)(uintptr_t)b->addr, (size_t)b->size)
                           : AMIIBO_RC_INVALID_ARGUMENT;
        return;
    }
    case 13: { /* GetTagInfo(handle) -> out buf 0x58 */
        IpcBuf *b = out_buf(req, 0);
        uint8_t info[AMIIBO_TAG_INFO_SIZE];
        resp->result = valid_handle(IN(uint64_t, 0)) && b && b->size >= sizeof info
                           ? amiibo_tag_info(info) : AMIIBO_RC_INVALID_ARGUMENT;
        if (!resp->result) memcpy((void *)(uintptr_t)b->addr, info, sizeof info);
        return;
    }
    case 14: { /* GetRegisterInfo(handle) -> out buf 0x100 */
        IpcBuf *b = out_buf(req, 0);
        uint8_t info[AMIIBO_REGISTER_INFO_SIZE];
        resp->result = valid_handle(IN(uint64_t, 0)) && b && b->size >= sizeof info
                           ? amiibo_register_info(info) : AMIIBO_RC_INVALID_ARGUMENT;
        if (!resp->result) memcpy((void *)(uintptr_t)b->addr, info, sizeof info);
        return;
    }
    case 15: { /* GetCommonInfo(handle) -> out buf 0x40 */
        IpcBuf *b = out_buf(req, 0);
        uint8_t info[AMIIBO_COMMON_INFO_SIZE];
        resp->result = valid_handle(IN(uint64_t, 0)) && b && b->size >= sizeof info
                           ? amiibo_common_info(info) : AMIIBO_RC_INVALID_ARGUMENT;
        if (!resp->result) memcpy((void *)(uintptr_t)b->addr, info, sizeof info);
        return;
    }
    case 16: { /* GetModelInfo(handle) -> out buf 0x40 */
        IpcBuf *b = out_buf(req, 0);
        uint8_t info[AMIIBO_MODEL_INFO_SIZE];
        resp->result = valid_handle(IN(uint64_t, 0)) && b && b->size >= sizeof info
                           ? amiibo_model_info(info) : AMIIBO_RC_INVALID_ARGUMENT;
        if (!resp->result) memcpy((void *)(uintptr_t)b->addr, info, sizeof info);
        return;
    }
    case 17: { /* AttachActivateEvent(handle) */
        resp->copy_handles[resp->ncopy++] = nfp_ensure_event(AMIIBO_EV_ACTIVATE);
        return;
    }
    case 18: { /* AttachDeactivateEvent(handle) */
        resp->copy_handles[resp->ncopy++] = nfp_ensure_event(AMIIBO_EV_DEACTIVATE);
        return;
    }
    case 19: { /* GetState() -> u32 (0 NonInitialized, 1 Initialized) */
        OUT(uint32_t, 0) = amiibo_device_state() >= 0 ? 1u : 0u;
        resp_size(resp, 4);
        return;
    }
    case 20: { /* GetDeviceState(handle) -> u32 */
        int st = valid_handle(IN(uint64_t, 0)) && amiibo_emulation_on() ? amiibo_device_state() : AMIIBO_STATE_UNAVAILABLE;
        OUT(uint32_t, 0) = (uint32_t)(st < 0 ? AMIIBO_STATE_UNAVAILABLE : st);
        resp_size(resp, 4);
        return;
    }
    case 21: { /* GetNpadId(handle) -> u32 (0 = Player 1) */
        OUT(uint32_t, 0) = 0u;
        resp_size(resp, 4);
        return;
    }
    case 22: { /* GetApplicationAreaSize(handle) -> u32 */
        uint32_t sz = 0;
        resp->result = amiibo_area_size(&sz);
        OUT(uint32_t, 0) = sz;
        resp_size(resp, 4);
        return;
    }
    case 23: { /* AttachAvailabilityChangeEvent() */
        resp->copy_handles[resp->ncopy++] = nfp_ensure_event(AMIIBO_EV_AVAILABILITY);
        return;
    }
    case 24: { /* RecreateApplicationArea(handle, access_id, in buf) */
        IpcBuf *b = in_buf(req, 0);
        resp->result = valid_handle(IN(uint64_t, 0)) && b
                           ? amiibo_recreate_area(IN(uint32_t, 8), (const void *)(uintptr_t)b->addr, (size_t)b->size)
                           : AMIIBO_RC_INVALID_ARGUMENT;
        return;
    }
    default:
        LOG("[nfp] unhandled cmd %u\n", req->cmd);
        return;
    }
}

static void root(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    if (req->cmd == 0) {  /* CreateUserInterface */
        ipc_return_object(resp, service_new("nfp:IUser", iuser, NULL));
        return;
    }
    LOG("[nfp] root cmd %u\n", req->cmd);
}

SERVICE("nfp:user", nfp_user) { root(s, req, resp); }
