// Applet manager (appletOE), apm, and lm.
#include <stdlib.h>
#include <string.h>

#include "../guide.h"
#include "../hle.h"
#include "../ipc.h"
#include "../net/netcfg.h"
#include "../net/nextendo.h"
#include "../settings.h"

#define AM_NO_MESSAGE MAKE_RESULT(128, 3)
#define AM_NO_DATA MAKE_RESULT(128, 2)

static uint32_t msg_event_r, msg_event_w;
static KEvent *msg_event;
static uint32_t msg_queue[16];
static int msg_count;

static bool preselected_popped;
RT_ON_RESET(am_reset) {  // (reboot: the message queue starts over with FocusStateChanged)
    msg_event = NULL;
    msg_event_r = msg_event_w = 0;
    msg_count = 0;
    preselected_popped = false;
}

static void am_init_once(void) {
    if (msg_event) return;
    msg_event = kernel_create_event_pair(&msg_event_w, &msg_event_r);
    msg_queue[msg_count++] = 15;  // FocusStateChanged
    pthread_mutex_lock(&g_klock);
    kernel_signal(msg_event);
    pthread_mutex_unlock(&g_klock);
}

static uint32_t new_event(void) {
    uint32_t w, r;
    kernel_create_event_pair(&w, &r);
    return r;
}

static uint32_t new_signaled_event(void) {
    uint32_t w, r;
    KEvent *e = kernel_create_event_pair(&w, &r);
    pthread_mutex_lock(&g_klock);
    kernel_signal(e);
    pthread_mutex_unlock(&g_klock);
    return r;
}

#define UNHANDLED(iface) LOG("[am] %s cmd %u (unhandled, ok)\n", iface, req->cmd)

static void common_state_getter(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    switch (req->cmd) {
    case 0: resp->copy_handles[resp->ncopy++] = msg_event_r; break;  // GetEventHandle
    case 1:  // ReceiveMessage
        pthread_mutex_lock(&g_klock);
        if (msg_count) {
            OUT(uint32_t, 0) = msg_queue[0];
            memmove(msg_queue, msg_queue + 1, --msg_count * sizeof(uint32_t));
            if (!msg_count) msg_event->signaled = false;
            resp_size(resp, 4);
        } else {
            resp->result = AM_NO_MESSAGE;
        }
        pthread_mutex_unlock(&g_klock);
        break;
    case 5: OUT(uint8_t, 0) = 1; resp_size(resp, 1); break;   // GetOperationMode: docked
    case 6: OUT(uint32_t, 0) = 1; resp_size(resp, 4); break;  // GetPerformanceMode: boost
    case 8: OUT(uint8_t, 0) = 0; resp_size(resp, 1); break;   // GetBootMode
    case 9: OUT(uint8_t, 0) = 1; resp_size(resp, 1); break;   // GetCurrentFocusState: in focus
    case 13: case 61: resp->copy_handles[resp->ncopy++] = new_event(); break;
    case 60: {  // GetDefaultDisplayResolution
        int w = getenv("LARECOMP_DISPLAY_W") ? atoi(getenv("LARECOMP_DISPLAY_W")) : 1920;
        LOG("[am] GetDefaultDisplayResolution -> %dx1080\n", w);
        OUT(int32_t, 0) = w; OUT(int32_t, 4) = 1080; resp_size(resp, 8); break;
    }
    default: UNHANDLED("ICommonStateGetter");
    }
}

static void self_controller(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    switch (req->cmd) {
    case 0: LOG("[am] application requested exit\n"); exit(0);
    case 9: resp->copy_handles[resp->ncopy++] = new_signaled_event(); break;  // GetLibraryAppletLaunchableEvent
    case 40: OUT(uint64_t, 0) = 1; resp_size(resp, 8); break;  // CreateManagedDisplayLayer
    case 69: OUT(uint8_t, 0) = 0; resp_size(resp, 1); break;
    default: UNHANDLED("ISelfController");
    }
}

static void window_controller(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    switch (req->cmd) {
    case 1: OUT(uint64_t, 0) = 0x1234; resp_size(resp, 8); break;  // GetAppletResourceUserId
    default: UNHANDLED("IWindowController");
    }
}

static void generic_ok(Service *s, IpcReq *req, IpcResp *resp) {
    LOG("[am] %s cmd %u (ok)\n", s->name, req->cmd);
    resp_size(resp, 0x10);
}

// ------------------------------------------------------------------ IStorage / IStorageAccessor
typedef struct { uint8_t *data; uint64_t size; } AmStorage;

static void storage_accessor(Service *s, IpcReq *req, IpcResp *resp) {
    AmStorage *st = s->state;
    switch (req->cmd) {
    case 0: OUT(int64_t, 0) = (int64_t)st->size; resp_size(resp, 8); break;  // GetSize
    case 10: {  // Write(offset, A)
        int64_t off = IN(int64_t, 0);
        IpcBuf *a = in_buf(req, 0);
        uint64_t n = a->size;
        if ((uint64_t)off + n > st->size) n = st->size - (uint64_t)off;
        memcpy(st->data + off, (void *)(uintptr_t)a->addr, n);
        break;
    }
    case 11: {  // Read(offset, B)
        int64_t off = IN(int64_t, 0);
        IpcBuf *b = out_buf(req, 0);
        uint64_t n = b->size;
        if ((uint64_t)off + n > st->size) n = st->size - (uint64_t)off;
        memcpy((void *)(uintptr_t)b->addr, st->data + off, n);
        break;
    }
    default: LOG("[am] IStorageAccessor cmd %u (ok)\n", req->cmd);
    }
}

static void am_storage(Service *s, IpcReq *req, IpcResp *resp) {
    if (req->cmd == 0) ipc_return_object(resp, service_new("IStorageAccessor", storage_accessor, s->state));
    else LOG("[am] IStorage cmd %u (ok)\n", req->cmd);
}

static Service *new_am_storage(const void *data, uint64_t size) {
    AmStorage *st = calloc(1, sizeof *st);
    st->data = calloc(1, size);
    st->size = size;
    if (data) memcpy(st->data, data, size);
    return service_new("IStorage", am_storage, st);
}

// ------------------------------------------------------------------ library applets
// ILibraryAppletCreator / ILibraryAppletAccessor: an applet the game launches ends at once, with no output. The error
// applet (0x0E: the system's error dialog) shows its message as a notice over the game (runtime/ui/menu.mm) instead:
// the game waits for it (Super Mario Bros. 35 froze on the matching screen when Nextendo refused a login).
// The error applet's argument [obs: Ryujinx ErrorApplet, MIT]: a common header (type u8, ..., message flag at 6), then
// type 0 (ErrorCommonArg) module u32 @8, description u32 @12, result u32 @16 (used when the message flag is 0);
// type 2 (ApplicationErrorArg) error number u32 @8, the dialog message (UTF-8, 0x800) @0x14.
#define APPLET_ERROR 0x0E

// The offline web applet (0x17: the pages of the game's own manual, SMM2's Play Guide). The PS5 shows its own
// guide in their place (runtime/guide.h); elsewhere it is closed at once. When it ends, nn::web aborts the game unless the output is one storage of exactly 0x1010 bytes [obs: sdk
// CommonApi::JoinAndFinishLibraryApplet]: exit reason u32 @0 (0: the exit button), last URL @8, its size u64 @0x1008.
#define APPLET_OFFLINE_WEB 0x17
#define WEB_RETURN_SIZE 0x1010
#define WEB_TLV_DOCUMENT_PATH 6

typedef struct {
    uint32_t id;
    bool started, popped;
    bool open;            // (the guide is shown: the applet ends when the player leaves it)
    KEvent *ended;        // GetAppletStateChangedEvent's, of an applet that may stay open
    uint32_t ended_r;
    char page[0x200];
} AmApplet;

static void web_closed(void *arg) {  // (the pads' thread)
    AmApplet *ap = arg;
    pthread_mutex_lock(&g_klock);
    ap->open = false;
    if (ap->ended) kernel_signal(ap->ended);
    pthread_mutex_unlock(&g_klock);
}

static void web_start(AmApplet *ap) {
    extern void menu_notice(const char *text, double seconds);
    ap->open = true;  // (before: the player may leave it from another thread)
    if (guide_open(web_closed, ap)) return;
    menu_notice("The Play Guide isn't available here.", 6);
    web_closed(ap);
}

// The page asked for: a header (entry count u16, shim kind u32 @4), then entries of type u16, size u16, 4 bytes, data
static void web_page(AmApplet *ap, const uint8_t *a, uint64_t n) {
    uint32_t count = *(const uint16_t *)a;
    for (uint64_t off = 8; count && off + 8 <= n; count--) {
        uint32_t type = *(const uint16_t *)(a + off), size = *(const uint16_t *)(a + off + 2);
        off += 8;
        if (size > n - off) return;
        if (type == WEB_TLV_DOCUMENT_PATH) {
            snprintf(ap->page, sizeof ap->page, "%.*s", (int)size, (const char *)a + off);
            LOG("[am] offline web page \"%s\"\n", ap->page);
            return;
        }
        off += size;
    }
}

// The notice, with Nextendo's reason when the backend is Nextendo and it refuses this account (its own thread: the
// question goes over the network)
static void *explain_thread(void *arg) {
    extern void menu_notice(const char *text, double seconds);
    char *t = arg, full[900], reason[64] = "";
    bool allow = true;
    const char *why = NULL;
    if (net_backend() == NET_BACKEND_NEXTENDO && nextendo_online_status(5000, &allow, reason, sizeof reason) && !allow) {
        why = !strcmp(reason, "unverified") ? "Nextendo Network refuses this account online: its e-mail address isn't "
                                              "verified yet (see the e-mail from Nextendo, or nextendo.network)."
            : !strcmp(reason, "discord_unlinked") ? "Nextendo Network refuses this account online: it needs a linked "
                                                    "Discord account (nextendo.network, your account page)."
            : !strcmp(reason, "elsewhere") ? "Nextendo Network refuses this account online: it is playing on another "
                                             "device right now."
            : !strcmp(reason, "disabled") ? "Nextendo Network refuses this account online: the account is disabled."
            : !strcmp(reason, "unknown") ? "Nextendo Network doesn't know this account: sign out and in again (menu, Online)."
            : NULL;
        if (!why) why = "Nextendo Network refuses this account online.";
    }
    // (the Nextendo hint only with Nextendo chosen: with our server or TGRCode an online error has nothing to do with it,
    // and a player read the hint as "Course World needs a Nextendo account", owner 2026-10-23)
    if (why) snprintf(full, sizeof full, "%s %s", t, why);
    else if (net_backend_setting() == NET_BACKEND_NEXTENDO)
        snprintf(full, sizeof full, "%s If it's an online error: check that you're online and that your Nextendo account "
                 "can play (a verified e-mail on nextendo.network).", t);
    else snprintf(full, sizeof full, "%s If it's an online error: check that you're online, and that your online "
                  "service answers (menu, Online, Choose a service).", t);
    menu_notice(full, 12);
    free(t);
    return NULL;
}

static void error_notice(const uint8_t *a, uint64_t n) {
    char t[600] = "";
    uint32_t module = 0, desc = 0;
    if (n >= 20 && a[0] == 0) {
        uint32_t res = *(const uint32_t *)(a + 16);
        module = *(const uint32_t *)(a + 8), desc = *(const uint32_t *)(a + 12);
        if (!a[6]) module = (res & 0x1FF) + 2000, desc = (res >> 9) & 0x3FFF;
        snprintf(t, sizeof t, "The game reports error %04u-%04u.", module, desc);
    } else if (n >= 0x14 + 1 && a[0] == 2) {
        char msg[0x200];
        snprintf(msg, sizeof msg, "%.*s", (int)(n - 0x14 < sizeof msg - 1 ? n - 0x14 : sizeof msg - 1), (const char *)a + 0x14);
        snprintf(t, sizeof t, "The game reports error %u: %s", *(const uint32_t *)(a + 8), msg);
    } else {
        snprintf(t, sizeof t, "The game reports an error (type %u).", n ? a[0] : 0);
    }
    LOG("[am] error applet: %s\n", t);
    extern void menu_notice(const char *text, double seconds);
    extern bool game_online_error(uint32_t module, uint32_t desc, char *msg, size_t cap);  // runtime/game_hooks.c
    char own[400];
    if (game_online_error(module, desc, own, sizeof own)) { menu_notice(own, 15); return; }
    pthread_t th;
    char *copy = strdup(t);
    if (pthread_create(&th, NULL, explain_thread, copy) == 0) pthread_detach(th);
    else free(copy);
}

static void applet_accessor(Service *s, IpcReq *req, IpcResp *resp) {
    AmApplet *ap = s->state;
    switch (req->cmd) {
    case 0:  // GetAppletStateChangedEvent: ended
        if (ap->id == APPLET_OFFLINE_WEB) {
            if (!ap->ended) {
                uint32_t w;
                ap->ended = kernel_create_event_pair(&w, &ap->ended_r);
                if (ap->started && !ap->open) web_closed(ap);
            }
            resp->copy_handles[resp->ncopy++] = ap->ended_r;
            break;
        }
        resp->copy_handles[resp->ncopy++] = new_signaled_event();
        break;
    case 1: OUT(uint8_t, 0) = !ap->open; resp_size(resp, 1); break;             // IsCompleted
    case 10:                                                                    // Start
        ap->started = true;
        if (ap->id == APPLET_OFFLINE_WEB) web_start(ap);
        break;
    case 20: case 25: break;                                                    // RequestExit, Terminate
    case 30: break;                                                             // GetResult: success
    case 100: case 103: {  // PushInData / PushInteractiveInData(IStorage)
        Service *st = ipc_in_object(req, 0);
        if (st && st->handler == am_storage && ap->id == APPLET_ERROR) {
            AmStorage *d = st->state;
            if (d->size >= 8 && d->data[0] <= 8 && d->size != 0x20) error_notice(d->data, d->size);  // (0x20: the common arguments)
        }
        if (st && st->handler == am_storage && ap->id == APPLET_OFFLINE_WEB) {
            AmStorage *d = st->state;
            if (d->size > 0x20) web_page(ap, d->data, d->size);
        }
        break;
    }
    case 101:  // PopOutData
        if (ap->id == APPLET_OFFLINE_WEB && !ap->popped) {
            ap->popped = true;
            ipc_return_object(resp, new_am_storage(NULL, WEB_RETURN_SIZE));
            break;
        }
        resp->result = AM_NO_DATA;
        break;
    case 104: resp->result = AM_NO_DATA; break;                                 // PopInteractiveOutData
    case 105: case 106: resp->copy_handles[resp->ncopy++] = new_event(); break; // Get(Interactive)OutDataEvent
    default: LOG("[am] ILibraryAppletAccessor (applet %#x) cmd %u (ok)\n", ap->id, req->cmd);
    }
}

static void library_applet_creator(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    switch (req->cmd) {
    case 0: {  // CreateLibraryApplet(applet id, mode)
        AmApplet *ap = calloc(1, sizeof *ap);
        ap->id = IN(uint32_t, 0);
        LOG("[am] library applet %#x (mode %u): ends at once\n", ap->id, IN(uint32_t, 4));
        ipc_return_object(resp, service_new("ILibraryAppletAccessor", applet_accessor, ap));
        break;
    }
    case 10: {  // CreateStorage(size)
        int64_t n = IN(int64_t, 0);
        ipc_return_object(resp, new_am_storage(NULL, n > 0 && n < (1 << 24) ? (uint64_t)n : 0));
        break;
    }
    case 11: {  // CreateTransferMemoryStorage(writable, size, handle): a copy-less stand-in of that size
        int64_t n = IN(int64_t, 8);
        ipc_return_object(resp, new_am_storage(NULL, n > 0 && n < (1 << 24) ? (uint64_t)n : 0));
        break;
    }
    default: UNHANDLED("ILibraryAppletCreator");
    }
}

extern const uint8_t g_user_id[16];

static void application_functions(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    switch (req->cmd) {
    case 1:  // PopLaunchParameter(kind)
        if (IN(uint32_t, 0) == 2 && !preselected_popped) {  // PreselectedUser
            uint8_t p[0x88] = {0};
            *(uint32_t *)p = 0xC79497CA;
            *(uint32_t *)(p + 4) = 1;
            memcpy(p + 8, g_user_id, 16);
            preselected_popped = true;
            ipc_return_object(resp, new_am_storage(p, sizeof p));
        } else {
            resp->result = AM_NO_DATA;
        }
        break;
    case 20: OUT(uint64_t, 0) = 0; resp_size(resp, 8); break;  // EnsureSaveData
    case 21: {  // GetDesiredLanguage: the game's text language (settings: runtime/settings.c, "language")
        char lang[8] = {0};
        snprintf(lang, sizeof lang, "%s", settings_language());
        memcpy(resp->data, lang, 8);
        resp_size(resp, 8);
        break;
    }
    case 22:  // SetTerminateResult(result): the game is about to stop with an error (its lm lines say why)
        rt_boot_trace("boot.terminate_result=0x%x (module %u, description %u)", IN(uint32_t, 0), IN(uint32_t, 0) & 0x1ff,
                      (IN(uint32_t, 0) >> 9) & 0x1fff);
        LOG("[am] SetTerminateResult 0x%x\n", IN(uint32_t, 0));
        break;
    case 23:  // GetDisplayVersion (the title screen shows it)
        memset(resp->data, 0, 0x10);
        snprintf((char *)resp->data, 0x10, "%s", GAME_DISPLAY_VERSION);
        resp_size(resp, 0x10);
        break;
    case 40: OUT(uint8_t, 0) = 0; resp_size(resp, 1); break;  // NotifyRunning
    case 130: case 140: resp->copy_handles[resp->ncopy++] = new_event(); break;
    default: UNHANDLED("IApplicationFunctions");
    }
}

static void application_proxy(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    static const struct { int cmd; const char *name; ServiceHandler h; } subs[] = {
        {0, "ICommonStateGetter", common_state_getter},
        {1, "ISelfController", self_controller},
        {2, "IWindowController", window_controller},
        {3, "IAudioController", generic_ok},
        {4, "IDisplayController", generic_ok},
        {10, "IProcessWindingController", generic_ok},
        {11, "ILibraryAppletCreator", library_applet_creator},
        {20, "IApplicationFunctions", application_functions},
        {1000, "IDebugFunctions", generic_ok},
    };
    for (unsigned i = 0; i < sizeof subs / sizeof *subs; i++) {
        if (subs[i].cmd == (int)req->cmd) {
            ipc_return_object(resp, service_new(subs[i].name, subs[i].h, NULL));
            return;
        }
    }
    UNHANDLED("IApplicationProxy");
}

SERVICE("appletOE", applet_oe) {
    (void)s;
    am_init_once();
    if (req->cmd == 0) ipc_return_object(resp, service_new("IApplicationProxy", application_proxy, NULL));
    else UNHANDLED("appletOE");
}

// ------------------------------------------------------------------ apm
static void apm_session(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s;
    if (req->cmd == 1) { OUT(uint32_t, 0) = 0x92220008; resp_size(resp, 4); }  // GetPerformanceConfiguration
}

SERVICE("apm", apm) {
    (void)s;
    if (req->cmd == 0) ipc_return_object(resp, service_new("apm:ISession", apm_session, NULL));
    else if (req->cmd == 1) { OUT(uint32_t, 0) = 1; resp_size(resp, 4); }
}

// ------------------------------------------------------------------ lm (guest log output)
static void lm_logger(Service *s, IpcReq *req, IpcResp *resp) {
    (void)s; (void)resp;
    if (req->cmd != 0) return;
    IpcBuf *b = in_buf(req, 0);
    if (!b || !b->size) return;
    // Log packets are TLV chunks after a 0x18-byte header; print the string chunks.
    const uint8_t *p = (const uint8_t *)(uintptr_t)b->addr, *end = p + b->size;
    p += 0x18;
    char line[1024];
    int n = 0;
    while (p + 2 <= end) {
        uint8_t key = p[0], len = p[1];
        p += 2;
        if (p + len > end) break;
        if (key == 2 || key == 4 || key == 5 || key == 6 || key == 7) {  // message, file, function, module, thread
            n += snprintf(line + n, sizeof line - n, "%s%.*s", n ? " | " : "", len, (const char *)p);
            if (n >= (int)sizeof line) break;
        }
        p += len;
    }
    if (n) LOG("[lm] %s\n", line), rt_boot_trace("boot.lm %s", line);  // (the boot trace: on the PS5 the only log)
}

SERVICE("lm", lm) {
    (void)s;
    if (req->cmd == 0) ipc_return_object(resp, service_new("lm:ILogger", lm_logger, NULL));
}
