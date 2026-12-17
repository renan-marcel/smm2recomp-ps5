/* Virtual amiibo: the game-free core of nn::nfp (amiibo_core.h).
 * Adapted from Fritchii (Frizti/Fritchii, src/core/hle/service/nfc, GPLv3) via PS5_Longshot_Plus. */
#include "amiibo_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
static SRWLOCK mu = SRWLOCK_INIT;
#define LOCK() AcquireSRWLockExclusive(&mu)
#define UNLOCK_RAW() ReleaseSRWLockExclusive(&mu)
#define MAKE_DIR(p) _mkdir(p)
#else
#include <pthread.h>
#include <sys/stat.h>
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&mu)
#define UNLOCK_RAW() pthread_mutex_unlock(&mu)
#define MAKE_DIR(p) mkdir(p, 0777)
#endif

#define YEAR 2026
#define MONTH 1
#define DAY 1
#define COUNTER_LIMIT 0xFFFFu

static int emulation = 1, random_uid = 1, auto_touch = 1;
static char dir[1024];
static void (*hook_signal)(int ev);
static void (*hook_clear)(int ev);
static void (*hook_random)(uint8_t *out, size_t n);

static int initialized;
static int state = -1;
static int selected;
static AmiiboFigure figure;
static AmiiboFigure tag;

static unsigned counter;
static unsigned date_y = YEAR, date_m = MONTH, date_d = DAY;
static int area_open;
static uint32_t area_id;
static uint8_t area[AMIIBO_AREA_SIZE];

typedef struct {
    int n;
    struct { void (*hook)(int ev); int ev; } op[8];
} Pending;
static Pending pending;

static void raise_ev(void (*hook)(int ev), int ev) {
    if (hook && pending.n < (int)(sizeof pending.op / sizeof pending.op[0])) {
        pending.op[pending.n].hook = hook;
        pending.op[pending.n].ev = ev;
        pending.n++;
    }
}

static void signal_ev(int ev) { raise_ev(hook_signal, ev); }
static void clear_ev(int ev) { raise_ev(hook_clear, ev); }

static void unlock(void) {
    const Pending run = pending;
    pending.n = 0;
    UNLOCK_RAW();
    for (int i = 0; i < run.n; i++) run.op[i].hook(run.op[i].ev);
}
#define UNLOCK() unlock()

static void put16(uint8_t *p, unsigned v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v) {
    put16(p, v & 0xFFFFu);
    put16(p + 2, v >> 16);
}

static int figure_path(char *out, size_t cap, const char *leaf) {
    if (!dir[0]) return 0;
    char id[17];
    for (int i = 0; i < 8; i++) snprintf(id + 2 * i, 3, "%02x", tag.id[i]);
    const int n = leaf ? snprintf(out, cap, "%s/%s/%s", dir, id, leaf) : snprintf(out, cap, "%s/%s", dir, id);
    return n > 0 && (size_t)n < cap;
}

static int area_path(char *out, size_t cap, uint32_t access_id) {
    char leaf[16];
    snprintf(leaf, sizeof leaf, "%08x.bin", (unsigned)access_id);
    return figure_path(out, cap, leaf);
}

static void load_state(void) {
    char path[1200];
    counter = 0;
    date_y = YEAR, date_m = MONTH, date_d = DAY;
    if (!figure_path(path, sizeof path, "state.txt")) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    unsigned c, y, m, d;
    const int got = fscanf(f, "counter=%u date=%u-%u-%u", &c, &y, &m, &d);
    fclose(f);
    if (got >= 1) counter = c > COUNTER_LIMIT ? COUNTER_LIMIT : c;
    if (got == 4 && y >= 2000 && y <= 0xFFFF && m >= 1 && m <= 12 && d >= 1 && d <= 31)
        date_y = y, date_m = m, date_d = d;
}

static int write_area(uint32_t access_id) {
    char path[1200];
    if (!figure_path(path, sizeof path, NULL)) return 0;
    (void)MAKE_DIR(dir);
    (void)MAKE_DIR(path);
    if (!area_path(path, sizeof path, access_id)) return 0;
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    const int ok = fwrite(area, 1, sizeof area, f) == sizeof area;
    if (fclose(f) != 0 || !ok) return 0;
    if (counter < COUNTER_LIMIT) counter++;
    date_y = YEAR, date_m = MONTH, date_d = DAY;
    if (figure_path(path, sizeof path, "state.txt") && (f = fopen(path, "wb"))) {
        fprintf(f, "counter=%u date=%04u-%02u-%02u\n", counter, date_y, date_m, date_d);
        fclose(f);
    }
    return 1;
}

static int read_area(uint32_t access_id, uint8_t *out) {
    char path[1200];
    if (!area_path(path, sizeof path, access_id)) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    memset(out, 0, AMIIBO_AREA_SIZE);
    const size_t got = fread(out, 1, AMIIBO_AREA_SIZE, f);
    fclose(f);
    (void)got;
    return 1;
}

static int area_exists(uint32_t access_id) {
    uint8_t scratch[AMIIBO_AREA_SIZE];
    return read_area(access_id, scratch);
}

static uint32_t device_ok(void) {
    if (!initialized) return AMIIBO_RC_NFC_DISABLED;
    if (!emulation) return AMIIBO_RC_DEVICE_NOT_FOUND;
    return 0;
}

static uint32_t need_mounted(void) {
    const uint32_t rc = device_ok();
    if (rc) return rc;
    if (state == AMIIBO_STATE_TAG_MOUNTED) return 0;
    return state == AMIIBO_STATE_TAG_REMOVED ? AMIIBO_RC_TAG_REMOVED : AMIIBO_RC_WRONG_DEVICE_STATE;
}

static void touch_locked(void) {
    if (!initialized || !emulation || !selected || state != AMIIBO_STATE_SEARCHING_FOR_TAG) return;
    tag = figure;
    state = AMIIBO_STATE_TAG_FOUND;
    clear_ev(AMIIBO_EV_DEACTIVATE);
    signal_ev(AMIIBO_EV_ACTIVATE);
}

static void remove_locked(void) {
    if (state != AMIIBO_STATE_TAG_FOUND && state != AMIIBO_STATE_TAG_MOUNTED) return;
    area_open = 0;
    state = AMIIBO_STATE_TAG_REMOVED;
    clear_ev(AMIIBO_EV_ACTIVATE);
    signal_ev(AMIIBO_EV_DEACTIVATE);
}

void amiibo_config(int emulation_on, int random_on, int auto_touch_on) {
    LOCK();
    const int changed = !emulation != !emulation_on;
    if (changed && !emulation_on) remove_locked();
    emulation = emulation_on != 0;
    random_uid = random_on != 0;
    auto_touch = auto_touch_on != 0;
    if (changed && initialized) signal_ev(AMIIBO_EV_AVAILABILITY);
    UNLOCK();
}

static int hex_digit(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

void amiibo_load_options(const char *ini_path) {
    int on = 1, random_on = 1, auto_on = 1, have_figure = 0;
    AmiiboFigure f;
    memset(&f, 0, sizeof f);
    FILE *file = ini_path && ini_path[0] ? fopen(ini_path, "r") : NULL;
    if (file) {
        static const char *const keys[3] = {"amiibo_emulation", "random_tag_id", "touch_when_the_game_asks"};
        int *const values[3] = {&on, &random_on, &auto_on};
        char line[160];
        while (fgets(line, sizeof line, file)) {
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            char *k = line, *v = eq + 1;
            while (*k == ' ' || *k == '\t') k++;
            char *ke = k + strlen(k);
            while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t')) *--ke = 0;
            while (*v == ' ' || *v == '\t') v++;
            for (int i = 0; i < 3; i++)
                if (!strcmp(k, keys[i])) *values[i] = atoi(v) != 0;
            if (!strcmp(k, "amiibo_figure_id")) {
                int ok = 1;
                for (int i = 0; i < 16 && ok; i++) ok = hex_digit((unsigned char)v[i]) >= 0;
                ok = ok && (v[16] == 0 || v[16] == '\r' || v[16] == '\n' || v[16] == ' ' || v[16] == '\t');
                have_figure = ok;
                if (ok) {
                    for (int i = 0; i < 8; i++)
                        f.id[i] = (uint8_t)(hex_digit((unsigned char)v[2 * i]) << 4 | hex_digit((unsigned char)v[2 * i + 1]));
                    for (int i = 0; i < 8; i++) snprintf(f.name + 2 * i, 3, "%02x", f.id[i]);
                }
            }
        }
        fclose(file);
    }
    amiibo_config(on, random_on, auto_on);
    amiibo_select(have_figure ? &f : NULL);
}

void amiibo_set_dir(const char *d) {
    LOCK();
    const char *s = d ? d : "";
    if (strlen(s) < sizeof dir) memcpy(dir, s, strlen(s) + 1);
    else dir[0] = 0;
    UNLOCK();
}

void amiibo_set_hooks(void (*signal)(int ev), void (*clear)(int ev), void (*random)(uint8_t *out, size_t n)) {
    LOCK();
    hook_signal = signal;
    hook_clear = clear;
    hook_random = random;
    UNLOCK();
}

void amiibo_select(const AmiiboFigure *f) {
    LOCK();
    const int on_reader = state == AMIIBO_STATE_TAG_FOUND || state == AMIIBO_STATE_TAG_MOUNTED;
    if (on_reader && (!f || memcmp(f->id, tag.id, sizeof tag.id) != 0)) remove_locked();
    selected = f != NULL;
    if (f) {
        figure = *f;
        figure.name[sizeof figure.name - 1] = 0;
        if (on_reader && state != AMIIBO_STATE_TAG_REMOVED) tag = figure;
    } else {
        memset(&figure, 0, sizeof figure);
    }
    UNLOCK();
}

void amiibo_touch(void) { LOCK(); touch_locked(); UNLOCK(); }
void amiibo_remove(void) { LOCK(); remove_locked(); UNLOCK(); }
int amiibo_emulation_on(void) { LOCK(); const int on = emulation; UNLOCK(); return on; }
int amiibo_device_state(void) { LOCK(); const int s = state; UNLOCK(); return s; }

uint32_t amiibo_initialize(void) {
    LOCK();
    initialized = 1;
    state = AMIIBO_STATE_INITIALIZED;
    area_open = 0;
    UNLOCK();
    return 0;
}

uint32_t amiibo_finalize(void) {
    LOCK();
    if (initialized) {
        remove_locked();
        state = AMIIBO_STATE_INITIALIZED;
        area_open = 0;
        initialized = 0;
    }
    UNLOCK();
    return 0;
}

uint32_t amiibo_list_devices(uint64_t *out, int max, int *count) {
    if (!out || !count || max < 1) return AMIIBO_RC_INVALID_ARGUMENT;
    LOCK();
    uint32_t rc = initialized ? 0 : AMIIBO_RC_NFC_DISABLED;
    if (!rc) {
        *count = 0;
        if (emulation) out[(*count)++] = AMIIBO_DEVICE_HANDLE;
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_start_detection(void) {
    LOCK();
    uint32_t rc = device_ok();
    if (!rc && state != AMIIBO_STATE_INITIALIZED && state != AMIIBO_STATE_TAG_REMOVED) rc = AMIIBO_RC_WRONG_DEVICE_STATE;
    if (!rc) {
        state = AMIIBO_STATE_SEARCHING_FOR_TAG;
        if (auto_touch) touch_locked();
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_stop_detection(void) {
    LOCK();
    uint32_t rc = device_ok();
    if (!rc && state != AMIIBO_STATE_INITIALIZED) {
        remove_locked();
        if (state == AMIIBO_STATE_SEARCHING_FOR_TAG || state == AMIIBO_STATE_TAG_REMOVED) state = AMIIBO_STATE_INITIALIZED;
        else rc = AMIIBO_RC_WRONG_DEVICE_STATE;
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_mount(void) {
    LOCK();
    uint32_t rc = device_ok();
    if (!rc && state != AMIIBO_STATE_TAG_FOUND) rc = AMIIBO_RC_WRONG_DEVICE_STATE;
    if (!rc) {
        load_state();
        area_open = 0;
        state = AMIIBO_STATE_TAG_MOUNTED;
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_unmount(void) {
    LOCK();
    const uint32_t rc = need_mounted();
    if (!rc) {
        area_open = 0;
        state = AMIIBO_STATE_TAG_FOUND;
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_tag_info(uint8_t out[0x58]) {
    if (!out) return AMIIBO_RC_INVALID_ARGUMENT;
    LOCK();
    uint32_t rc = device_ok();
    if (!rc && state != AMIIBO_STATE_TAG_FOUND && state != AMIIBO_STATE_TAG_MOUNTED)
        rc = state == AMIIBO_STATE_TAG_REMOVED ? AMIIBO_RC_TAG_REMOVED : AMIIBO_RC_WRONG_DEVICE_STATE;
    if (!rc) {
        memset(out, 0, AMIIBO_TAG_INFO_SIZE);
        if (random_uid && hook_random) {
            hook_random(out, 7);
        } else {
            uint64_t h = 1469598103934665603ull;
            for (int i = 0; i < 8; i++) h = (h ^ tag.id[i]) * 1099511628211ull;
            for (int i = 0; i < 7; i++) out[i] = (uint8_t)(h >> (8 * i));
        }
        out[0x0A] = 7;
        put32(out + 0x20, 1);
        put32(out + 0x24, 2);
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_model_info(uint8_t out[0x40]) {
    if (!out) return AMIIBO_RC_INVALID_ARGUMENT;
    LOCK();
    const uint32_t rc = need_mounted();
    if (!rc) {
        memset(out, 0, AMIIBO_MODEL_INFO_SIZE);
        out[0] = tag.id[0];
        out[1] = tag.id[1];
        out[2] = tag.id[2];
        out[3] = tag.id[3];
        put16(out + 4, (unsigned)tag.id[4] << 8 | tag.id[5]);
        out[6] = tag.id[6];
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_common_info(uint8_t out[0x40]) {
    if (!out) return AMIIBO_RC_INVALID_ARGUMENT;
    LOCK();
    const uint32_t rc = need_mounted();
    if (!rc) {
        memset(out, 0, AMIIBO_COMMON_INFO_SIZE);
        put16(out, date_y);
        out[2] = (uint8_t)date_m;
        out[3] = (uint8_t)date_d;
        put16(out + 4, counter);
        put32(out + 8, AMIIBO_AREA_SIZE);
    }
    UNLOCK();
    return rc;
}

static const uint8_t default_mii[0x58] = {
    0x4c, 0x6f, 0x6e, 0x67, 0x73, 0x68, 0x4f, 0x74, 0xa0, 0x6d, 0x69, 0x69, 0x62, 0x6f, 0x00, 0x01,
    'n', 0, 'o', 0, ' ', 0, 'n', 0, 'a', 0, 'm', 0, 'e', 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 64, 64, 0, 0,
    0, 0, 0, 0, 33, 1, 0,
    2, 8, 4, 3, 4, 2, 12,
    6, 1, 4, 3, 6, 2, 7,
    1, 4, 9, 23, 19, 4, 3, 13,
    8, 0, 0, 4, 10,
    0, 8, 4, 10, 0, 4, 2, 20, 0,
};
typedef char default_mii_is_0x58[sizeof default_mii == 0x58 ? 1 : -1];

uint32_t amiibo_register_info(uint8_t out[0x100]) {
    if (!out) return AMIIBO_RC_INVALID_ARGUMENT;
    LOCK();
    const uint32_t rc = need_mounted();
    if (!rc) {
        memset(out, 0, AMIIBO_REGISTER_INFO_SIZE);
        memcpy(out, default_mii, sizeof default_mii);
        put16(out + 0x58, YEAR);
        out[0x5A] = MONTH;
        out[0x5B] = DAY;
        const unsigned char *s = (const unsigned char *)tag.name;
        size_t at = 0;
        for (int chars = 0; chars < 10 && s[at]; chars++) {
            size_t len = 1;
            while (len < 4 && (s[at + len] & 0xC0) == 0x80) len++;
            if (at + len > 40) break;
            memcpy(out + 0x5C + at, s + at, len);
            at += len;
        }
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_open_area(uint32_t access_id) {
    LOCK();
    uint32_t rc = need_mounted();
    if (!rc && !read_area(access_id, area)) rc = AMIIBO_RC_APPLICATION_AREA_IS_NOT_INITIALIZED;
    if (!rc) {
        area_open = 1;
        area_id = access_id;
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_get_area(void *out, size_t cap, size_t *got) {
    if ((!out && cap) || !got) return AMIIBO_RC_INVALID_ARGUMENT;
    LOCK();
    uint32_t rc = need_mounted();
    if (!rc && !area_open) rc = AMIIBO_RC_WRONG_DEVICE_STATE;
    if (!rc) {
        *got = cap < sizeof area ? cap : sizeof area;
        if (*got) memcpy(out, area, *got);
    }
    UNLOCK();
    return rc;
}

uint32_t amiibo_set_area(const void *in, size_t n) {
    if (!in && n) return AMIIBO_RC_INVALID_ARGUMENT;
    LOCK();
    uint32_t rc = need_mounted();
    if (!rc && !area_open) rc = AMIIBO_RC_WRONG_DEVICE_STATE;
    if (!rc && n > sizeof area) rc = AMIIBO_RC_WRONG_APPLICATION_AREA_SIZE;
    if (!rc) {
        memset(area, 0, sizeof area);
        if (n) memcpy(area, in, n);
        if (!write_area(area_id)) rc = AMIIBO_RC_WRONG_DEVICE_STATE;
    }
    UNLOCK();
    return rc;
}

static uint32_t recreate_locked(uint32_t access_id, const void *in, size_t n) {
    if (area_open) return AMIIBO_RC_WRONG_DEVICE_STATE;
    if (n > sizeof area) return AMIIBO_RC_WRONG_APPLICATION_AREA_SIZE;
    memset(area, 0, sizeof area);
    if (n) memcpy(area, in, n);
    return write_area(access_id) ? 0 : AMIIBO_RC_WRONG_DEVICE_STATE;
}

uint32_t amiibo_create_area(uint32_t access_id, const void *in, size_t n) {
    if (!in && n) return AMIIBO_RC_INVALID_ARGUMENT;
    LOCK();
    uint32_t rc = need_mounted();
    if (!rc && area_exists(access_id)) rc = AMIIBO_RC_APPLICATION_AREA_EXIST;
    if (!rc) rc = recreate_locked(access_id, in, n);
    UNLOCK();
    return rc;
}

uint32_t amiibo_recreate_area(uint32_t access_id, const void *in, size_t n) {
    if (!in && n) return AMIIBO_RC_INVALID_ARGUMENT;
    LOCK();
    uint32_t rc = need_mounted();
    if (!rc) rc = recreate_locked(access_id, in, n);
    UNLOCK();
    return rc;
}

uint32_t amiibo_area_size(uint32_t *out) {
    if (!out) return AMIIBO_RC_INVALID_ARGUMENT;
    *out = AMIIBO_AREA_SIZE;
    return 0;
}

uint32_t amiibo_flush(void) {
    LOCK();
    const uint32_t rc = need_mounted();
    UNLOCK();
    return rc;
}

uint32_t amiibo_restore(void) {
    LOCK();
    uint32_t rc = device_ok();
    if (!rc && state != AMIIBO_STATE_TAG_FOUND)
        rc = state == AMIIBO_STATE_TAG_REMOVED ? AMIIBO_RC_TAG_REMOVED : AMIIBO_RC_WRONG_DEVICE_STATE;
    if (!rc) {
        load_state();
        area_open = 0;
        state = AMIIBO_STATE_TAG_MOUNTED;
    }
    UNLOCK();
    return rc;
}
