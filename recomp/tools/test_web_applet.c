// The offline web applet's reply (runtime/services/am.c): nn::web aborts the game unless it is one 0x1010-byte storage.
// clang -std=gnu11 -w -Iruntime tools/test_web_applet.c -lpthread -o t && ./t
#include "../runtime/services/am.c"
#include <stdarg.h>
#include <stdio.h>

static Service *g_out, *g_in;
static int g_notices, g_failed;
static char g_log[4096];
pthread_mutex_t g_klock = PTHREAD_MUTEX_INITIALIZER;
const uint8_t g_user_id[16];
void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_log, sizeof g_log, fmt, ap);
    va_end(ap);
}
// (what else am.c links against; not called here)
void rt_boot_trace(const char *fmt, ...) { (void)fmt; }
static KEvent g_event;
static int g_signals;
void kernel_signal(KObject *o) { g_signals += o == &g_event; }
KEvent *kernel_create_event_pair(uint32_t *w, uint32_t *r) { *w = 1, *r = 2; return &g_event; }
NetBackend net_backend(void) { return 0; }
NetBackend net_backend_setting(void) { return 0; }
bool nextendo_online_status(int ms, bool *allow, char *reason, size_t cap) { (void)ms, (void)allow, (void)reason, (void)cap; return false; }
const char *settings_language(void) { return ""; }
bool game_online_error(uint32_t module, uint32_t desc, char *msg, size_t cap) { (void)module, (void)desc, (void)msg, (void)cap; return false; }

// the guide: something draws it or not, and left by the player when the test says so
static bool g_installed;
static void (*g_leave)(void *);
static void *g_leave_arg;
bool guide_open(void (*closed)(void *), void *arg) {
    g_leave = closed, g_leave_arg = arg;
    return g_installed;
}

Service *service_new(const char *name, ServiceHandler h, void *state) {
    Service *s = calloc(1, sizeof *s);
    s->name = name, s->handler = h, s->state = state;
    return s;
}
void ipc_return_object(IpcResp *resp, Service *s) { (void)resp; g_out = s; }
Service *ipc_in_object(IpcReq *req, int i) { (void)req, (void)i; return g_in; }
void menu_notice(const char *text, double seconds) { (void)text, (void)seconds; g_notices++; }

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); g_failed++; } } while (0)

static uint32_t call(Service *s, uint32_t cmd, const void *data) {
    IpcReq q = {.cmd = cmd, .data = data};
    IpcResp p = {0};
    g_out = NULL;
    s->handler(s, &q, &p);
    return p.result;
}
static Service *create(uint32_t id) {
    uint32_t in[2] = {id, 0};
    Service c = {.handler = library_applet_creator};
    call(&c, 0, in);
    return g_out;
}

static bool completed(Service *s) {
    IpcReq q = {.cmd = 1};
    IpcResp p = {0};
    s->handler(s, &q, &p);
    return p.data[0];
}

int main(void) {
    Service *web = create(APPLET_OFFLINE_WEB);
    uint8_t arg[0x2000] = {2, 0, 0, 0, 3};             // two entries: a flag, then the path
    memcpy(arg + 8, "\x27\0\1\0\0\0\0\0\1", 9);
    memcpy(arg + 17, "\6\0\5\0\0\0\0\0a.htm", 13);
    g_in = new_am_storage(arg, 0x20); call(web, 100, NULL);
    CHECK(!g_log[0] || !strstr(g_log, "web page"));    // the common arguments: no page
    g_in = new_am_storage(arg, sizeof arg); call(web, 100, NULL);
    CHECK(strstr(g_log, "\"a.htm\""));                 // the page's path, from the second entry
    memset(arg, 0xff, sizeof arg);                     // entries that run past the end are not read
    g_in = new_am_storage(arg, sizeof arg); call(web, 100, NULL);

    // nothing draws it: a notice, and the applet ends at once
    call(web, 0, NULL);
    CHECK(g_signals == 0);
    call(web, 10, NULL);
    CHECK(g_notices == 1 && g_signals == 1);
    CHECK(completed(web));
    // drawn: it ends when the player leaves the guide, whichever of the event and the start came first
    for (int first = 0; first < 2; first++) {
        Service *w = create(APPLET_OFFLINE_WEB);
        g_installed = true, g_signals = 0;
        if (first) call(w, 0, NULL);
        call(w, 10, NULL);
        CHECK(g_signals == 0 && !completed(w) && g_notices == 1);
        if (!first) call(w, 0, NULL);
        CHECK(g_signals == 0);
        g_leave(g_leave_arg);
        CHECK(g_signals == 1 && completed(w));
    }

    CHECK(call(web, 101, NULL) == 0);
    CHECK(g_out != NULL);
    if (g_out) {
        AmStorage *st = g_out->state;
        CHECK(st->size == 0x1010);
        for (uint64_t i = 0; i < st->size; i++) if (st->data[i]) { CHECK(!"zero reply"); break; }
    }
    CHECK(call(web, 101, NULL) == AM_NO_DATA && !g_out);  // one reply only
    CHECK(call(web, 104, NULL) == AM_NO_DATA);
    CHECK(call(create(0x0c), 101, NULL) == AM_NO_DATA);   // the other applets: as before
    puts(g_failed ? "FAILED" : "ok");
    return g_failed != 0;
}
