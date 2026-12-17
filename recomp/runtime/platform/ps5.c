// PS5 host layer for the static SMM2 title. Guest allocations are backed by
// GPU-visible direct memory because the Vulkan renderer imports guest memory.
#include "../rt.h"

#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#include <ps5platform/kernel.h>
#include "platform/ps5/ps5_abi.h"

#define PS5_DM_UNIT ((uint64_t)0x10000)
#define PS5_GUEST_UNITS ((GUEST_HI - GUEST_LO) / PS5_DM_UNIT)
#define PS5_DM_PROT (PS5_KERNEL_PROT_CPU_READ | PS5_KERNEL_PROT_CPU_WRITE | \
                     PS5_KERNEL_PROT_GPU_READ | PS5_KERNEL_PROT_GPU_WRITE)

static pthread_mutex_t g_guest_lock = PTHREAD_MUTEX_INITIALIZER;
static int64_t g_guest_phys[PS5_GUEST_UNITS];
static uint8_t g_guest_mapped[PS5_GUEST_UNITS];
static bool g_guest_reserved;
static int32_t g_guest_commit_rc;
static uint64_t g_guest_commit_failed_addr;
static int g_guest_commit_stage;  // 1: direct-memory allocation, 2: virtual mapping, 3: invalid range

static void ps5_startup_trace(const char *message)
{
    (void)sceKernelDebugOutText(0, message);
}

static bool writable_dir(const char *path)
{
    if (mkdir(path, 0777) != 0 && errno != EEXIST) return false;
    char probe[256];
    snprintf(probe, sizeof probe, "%s/.smm2-write-test", path);
    int fd = open(probe, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return false;
    bool ok = write(fd, "ok", 2) == 2;
    close(fd);
    unlink(probe);
    return ok;
}

static void load_title_env(void)
{
    FILE *f = fopen("/app0/recomp.env", "r");
    char line[1024];
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq || eq == line || line[0] == '#') continue;
        *eq++ = 0;
        if (strncmp(line, "LARECOMP_", 9) && strncmp(line, "SMM2_", 5) &&
            strncmp(line, "RX_", 3) && strncmp(line, "HOS_", 4)) continue;
        setenv(line, eq, 1);
    }
    if (f) fclose(f);
}

bool plat_reserve_guest(uint64_t lo, uint64_t hi)
{
    if (lo != GUEST_LO || hi != GUEST_HI || (lo & (PS5_DM_UNIT - 1)) ||
        hi <= lo || ((hi - lo) / PS5_DM_UNIT) != PS5_GUEST_UNITS) return false;
    void *wanted = (void *)(uintptr_t)lo;
    int rc = sceKernelReserveVirtualRange(&wanted, (size_t)(hi - lo), PS5_KERNEL_MAP_FIXED,
                                          (size_t)PS5_DM_UNIT);
    if (rc < 0 || wanted != (void *)(uintptr_t)lo) {
        fprintf(stderr, "[ps5] reserve guest %llx-%llx failed: 0x%x (%p)\n",
                (unsigned long long)lo, (unsigned long long)hi, (unsigned)rc, wanted);
        return false;
    }
    memset(g_guest_phys, 0, sizeof g_guest_phys);
    memset(g_guest_mapped, 0, sizeof g_guest_mapped);
    g_guest_reserved = true;
    return true;
}

void plat_commit(uint64_t addr, uint64_t size)
{
    pthread_mutex_lock(&g_guest_lock);
    g_guest_commit_rc = 0;
    g_guest_commit_failed_addr = 0;
    g_guest_commit_stage = 0;
    pthread_mutex_unlock(&g_guest_lock);
    if (!size || !g_guest_reserved || addr < GUEST_LO || addr >= GUEST_HI || size > GUEST_HI - addr) {
        pthread_mutex_lock(&g_guest_lock);
        g_guest_commit_rc = -1;
        g_guest_commit_failed_addr = addr;
        g_guest_commit_stage = 3;
        pthread_mutex_unlock(&g_guest_lock);
        return;
    }
    uint64_t first = (addr - GUEST_LO) / PS5_DM_UNIT;
    uint64_t last = (addr + size - GUEST_LO + PS5_DM_UNIT - 1) / PS5_DM_UNIT;
    pthread_mutex_lock(&g_guest_lock);
    for (uint64_t unit = first; unit < last; ++unit) {
        if (g_guest_mapped[unit]) continue;
        int64_t physical = 0;
        // This code runs inside the title, so take pages from its own direct-memory
        // pool first. The *ForApp variant is the fallback used by an external payload
        // that must borrow the running title's pool.
        int rc = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(),
                (size_t)PS5_DM_UNIT, (size_t)PS5_DM_UNIT, PS5_KERNEL_DIRECT_TYPE_CPU, &physical);
        if (rc < 0)
            rc = sceKernelAllocateDirectMemoryForApp(0, sceKernelGetDirectMemorySize(),
                    (size_t)PS5_DM_UNIT, (size_t)PS5_DM_UNIT, PS5_KERNEL_DIRECT_TYPE_CPU, &physical);
        if (rc < 0) {
            fprintf(stderr, "[ps5] allocate guest unit %llx failed: 0x%x\n",
                    (unsigned long long)(GUEST_LO + unit * PS5_DM_UNIT), (unsigned)rc);
            g_guest_commit_rc = rc;
            g_guest_commit_failed_addr = GUEST_LO + unit * PS5_DM_UNIT;
            g_guest_commit_stage = 1;
            break;
        }
        void *mapped = (void *)(uintptr_t)(GUEST_LO + unit * PS5_DM_UNIT);
        rc = sceKernelMapDirectMemory(&mapped, (size_t)PS5_DM_UNIT, PS5_DM_PROT,
                PS5_KERNEL_MAP_FIXED, physical, (size_t)PS5_DM_UNIT);
        if (rc < 0 || mapped != (void *)(uintptr_t)(GUEST_LO + unit * PS5_DM_UNIT)) {
            sceKernelReleaseDirectMemory(physical, (size_t)PS5_DM_UNIT);
            fprintf(stderr, "[ps5] map guest unit %llx failed: 0x%x\n",
                    (unsigned long long)(GUEST_LO + unit * PS5_DM_UNIT), (unsigned)rc);
            g_guest_commit_rc = rc < 0 ? rc : -1;
            g_guest_commit_failed_addr = GUEST_LO + unit * PS5_DM_UNIT;
            g_guest_commit_stage = 2;
            break;
        }
        g_guest_phys[unit] = physical;
        g_guest_mapped[unit] = 1;
        memset(mapped, 0, (size_t)PS5_DM_UNIT);
    }
    pthread_mutex_unlock(&g_guest_lock);
}

int plat_guest_commit_error(uint64_t *failed_addr, int32_t *kernel_rc)
{
    pthread_mutex_lock(&g_guest_lock);
    int stage = g_guest_commit_stage;
    if (failed_addr) *failed_addr = g_guest_commit_failed_addr;
    if (kernel_rc) *kernel_rc = g_guest_commit_rc;
    pthread_mutex_unlock(&g_guest_lock);
    return stage;
}

// Used by the NSO loader before it writes into a direct-memory-backed guest segment.
bool plat_guest_range_committed(uint64_t addr, uint64_t size)
{
    if (!size || !g_guest_reserved || addr < GUEST_LO || addr >= GUEST_HI || size > GUEST_HI - addr)
        return false;
    uint64_t first = (addr - GUEST_LO) / PS5_DM_UNIT;
    uint64_t last = (addr + size - GUEST_LO + PS5_DM_UNIT - 1) / PS5_DM_UNIT;
    bool ready = true;
    pthread_mutex_lock(&g_guest_lock);
    for (uint64_t unit = first; unit < last; ++unit) {
        if (!g_guest_mapped[unit]) { ready = false; break; }
    }
    pthread_mutex_unlock(&g_guest_lock);
    return ready;
}

bool plat_reset_guest(uint64_t lo, uint64_t hi)
{
    if (!g_guest_reserved || lo != GUEST_LO || hi != GUEST_HI) return false;
    pthread_mutex_lock(&g_guest_lock);
    for (uint64_t unit = 0; unit < PS5_GUEST_UNITS; ++unit)
        if (g_guest_mapped[unit]) memset((void *)(uintptr_t)(GUEST_LO + unit * PS5_DM_UNIT), 0,
                                         (size_t)PS5_DM_UNIT);
    pthread_mutex_unlock(&g_guest_lock);
    return true;
}

int plat_written_pages(uint64_t addr, uint64_t size, uint64_t *pages, int max, uint64_t *page)
{
    (void)addr; (void)size; (void)pages; (void)max; (void)page;
    return -1;
}

int plat_protect(uint64_t addr, uint64_t size, int prot)
{
    plat_commit(addr, size);
    int mode = prot == PLAT_PROT_NONE ? 0 : PS5_KERNEL_PROT_CPU_READ |
        PS5_KERNEL_PROT_GPU_READ | PS5_KERNEL_PROT_GPU_WRITE |
        (prot == PLAT_PROT_RW ? PS5_KERNEL_PROT_CPU_WRITE : 0);
    return sceKernelMprotect((void *)(uintptr_t)addr, (size_t)size, mode) < 0 ? -1 : 0;
}

uint64_t plat_now_ns(void)
{
    static uint64_t frequency;
    if (!frequency) frequency = sceKernelGetTscFrequency();
    uint64_t tsc = sceKernelReadTsc();
    if (frequency) return (uint64_t)(((__uint128_t)tsc * 1000000000ull) / frequency);
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

void plat_sleep_until_ns(uint64_t target)
{
    while (plat_now_ns() < target) {
        uint64_t remain = target - plat_now_ns();
        struct timespec ts = {.tv_sec = (time_t)(remain / 1000000000ull),
                              .tv_nsec = (long)(remain % 1000000000ull)};
        nanosleep(&ts, NULL);
    }
}

void plat_thread_realtime(uint64_t period_ns) { (void)period_ns; }

void plat_init(void)
{
    ps5_startup_trace("[smm2] plat_init: enter\n");
    load_title_env();
    ps5_startup_trace("[smm2] plat_init: env loaded\n");
    setenv("RECOMP_NO_LAUNCHER", "1", 1);
    const char *data = getenv("LARECOMP_DATA_ROOT");
    if (!data || !*data) {
        static char root[256];
        snprintf(root, sizeof root, "/data/homebrew/PPSA99015");
        if (!writable_dir(root)) {
            snprintf(root, sizeof root, "/download0/SMM2Recomp");
            (void)writable_dir(root);
        }
        setenv("LARECOMP_DATA_ROOT", root, 1);
        data = root;
    }
    ps5_startup_trace("[smm2] plat_init: data root selected\n");
    // the data root is the working directory, as the desktop's data folder is: the network's and the mods' files are
    // named relative to it (runtime/net/secure_store.c net/nextendo.txt, games/smm2/mods/ocw.c ocw-config.json)
    if (chdir(data) != 0) ps5_startup_trace("[smm2] plat_init: chdir to the data root failed\n");
    char logs[300];
    snprintf(logs, sizeof logs, "%s/logs", data);
    int mkdir_result = mkdir(logs, 0777);
    ps5_startup_trace(mkdir_result == 0 || errno == EEXIST
        ? "[smm2] plat_init: logs directory ready\n"
        : "[smm2] plat_init: logs mkdir failed\n");
    char current[360], previous[360];
    snprintf(current, sizeof current, "%s/smm2recomp.log", logs);
    snprintf(previous, sizeof previous, "%s/smm2recomp.previous.log", logs);
    plat_keep_logs(previous);
    (void)rename(current, previous);
    if (freopen(current, "w", stderr)) {
        setvbuf(stderr, NULL, _IONBF, 0);
        ps5_startup_trace("[smm2] plat_init: stderr redirected\n");
    } else {
        ps5_startup_trace("[smm2] plat_init: stderr redirect failed\n");
    }
    fprintf(stderr, "[ps5] SMM2 Recomp startup; data root %s\n", data);
}

bool plat_exe_path(char *buf, size_t size)
{
    return snprintf(buf, size, "/app0/eboot.bin") < (int)size;
}

void plat_exec(char *const argv[]) { (void)argv; }

uint64_t plat_memory_used(uint64_t *left)
{
    size_t available = 0, configured = 0;
    (void)sceKernelAvailableFlexibleMemorySize(&available);
    (void)sceKernelConfiguredFlexibleMemorySize(&configured);
    if (left) *left = available;  // (NULL: the caller wants only the use)
    return configured > available ? configured - available : 0;
}

uint64_t plat_memory_available(void)
{
    int64_t start = 0;
    size_t available = 0;
    if (sceKernelAvailableDirectMemorySize(0, sceKernelGetDirectMemorySize(), PS5_DM_UNIT,
                                           &start, &available) < 0) return 0;
    return available;
}

PlatProc plat_spawn(const char *const argv[], const char *log_path, bool append_log)
{ (void)argv; (void)log_path; (void)append_log; return 0; }
int plat_proc_wait(PlatProc p, bool block) { (void)p; (void)block; return 255; }
void plat_proc_kill(PlatProc p) { (void)p; }

static bool remove_tree(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0) return errno == ENOENT;
    if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return unlink(path) == 0;
    DIR *dir = opendir(path);
    if (!dir) return false;
    bool ok = true;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        char child[PATH_MAX];
        if (snprintf(child, sizeof child, "%s/%s", path, entry->d_name) >= (int)sizeof child ||
            !remove_tree(child)) ok = false;
    }
    closedir(dir);
    return rmdir(path) == 0 && ok;
}
bool plat_remove_tree(const char *dir) { return remove_tree(dir); }
void plat_terminate(void) { sceSystemServiceLoadExec("exit", NULL); _exit(0); }
uint64_t plat_free_bytes(const char *path) { (void)path; return 0; }
bool plat_exclude_from_backup(const char *path) { (void)path; return true; }
const char *plat_symbol(uint64_t pc, uint64_t *offset) { (void)pc; (void)offset; return NULL; }
void plat_print_backtrace(void) { }
void plat_fatal_notice(void) { }
void plat_crash_handler_install(void) { }

// BSD wide-string helpers used by SDL's generic string layer are not exported
// by Prospero's title ABI.
size_t wcsnlen(const wchar_t *src, size_t limit)
{
    size_t length = 0;
    while (length < limit && src[length]) ++length;
    return length;
}

size_t wcslcpy(wchar_t *dst, const wchar_t *src, size_t size)
{
    size_t length = wcslen(src);
    if (size) {
        size_t copy = length < size - 1 ? length : size - 1;
        wmemcpy(dst, src, copy);
        dst[copy] = L'\0';
    }
    return length;
}

size_t wcslcat(wchar_t *dst, const wchar_t *src, size_t size)
{
    size_t current = wcsnlen(dst, size);
    size_t source = wcslen(src);
    if (current < size) {
        size_t room = size - current;
        size_t copy = source < room - 1 ? source : room - 1;
        wmemcpy(dst + current, src, copy);
        dst[current + copy] = L'\0';
    }
    return current + source;
}

// ---- PS5 system keyboard (libSceImeDialog) and web browser (libSceSystemService) ----
#define PS5_SYSMODULE_IME_DIALOG 0x0096u
#define PS5_IME_TYPE_DEFAULT     0u
#define PS5_IME_TYPE_BASIC_LATIN 1u
#define PS5_IME_OPTION_PASSWORD             0x0002u
#define PS5_IME_OPTION_NO_AUTO_CAP          0x0004u
#define PS5_IME_OPTION_NO_AUTO_COMPLETION   0x0008u
#define PS5_IME_STATUS_NONE     0
#define PS5_IME_STATUS_RUNNING  1
#define PS5_IME_STATUS_FINISHED 2
#define PS5_IME_END_OK          0

typedef struct {
    int32_t  userId;
    uint32_t type;
    uint64_t supportedLanguages;
    uint32_t enterLabel;
    uint32_t inputMethod;
    void    *filter;
    uint32_t option;
    uint32_t maxTextLength;
    uint16_t *inputTextBuffer;
    float    posx;
    float    posy;
    uint32_t horizontalAlignment;
    uint32_t verticalAlignment;
    const uint16_t *placeholder;
    const uint16_t *title;
    int8_t   reserved[16];
} Ps5ImeDialogParam;

typedef struct {
    int32_t endstatus;
    int8_t  reserved[12];
} Ps5ImeDialogResult;

extern int sceSysmoduleLoadModule(uint16_t id);
extern int sceUserServiceGetInitialUser(int32_t *userId);
extern int sceImeDialogInit(const Ps5ImeDialogParam *param, const void *extendedParam);
extern int sceImeDialogGetStatus(void);
extern int sceImeDialogGetResult(Ps5ImeDialogResult *result);
extern int sceImeDialogTerm(void);
extern int sceSystemServiceLaunchWebBrowser(const char *uri, const void *param);

static size_t ps5_utf8_to_utf16(const char *src, uint16_t *dst, size_t cap)
{
    if (!dst || cap == 0) return 0;
    size_t k = 0;
    const unsigned char *s = (const unsigned char *)(src ? src : "");
    while (*s && k + 1 < cap) {
        uint32_t ch = *s++;
        int more = ch >= 0xf0 ? 3 : ch >= 0xe0 ? 2 : ch >= 0xc0 ? 1 : 0;
        if (more) ch &= 0x3fu >> more;
        for (; more && (*s & 0xc0) == 0x80; more--) ch = (ch << 6) | (*s++ & 0x3fu);
        if (ch >= 0x10000) {
            if (k + 2 >= cap) break;
            ch -= 0x10000;
            dst[k++] = (uint16_t)(0xd800 | (ch >> 10));
            dst[k++] = (uint16_t)(0xdc00 | (ch & 0x3ff));
        } else {
            dst[k++] = (uint16_t)ch;
        }
    }
    dst[k] = 0;
    return k;
}

static void ps5_utf16_to_utf8(const uint16_t *src, char *dst, size_t cap)
{
    if (!dst || cap == 0) return;
    size_t o = 0;
    for (size_t i = 0; src && src[i] && o + 5 < cap; i++) {
        uint32_t ch = src[i];
        if (ch >= 0xd800 && ch < 0xdc00 && src[i + 1] >= 0xdc00 && src[i + 1] < 0xe000) {
            ch = 0x10000 + ((ch - 0xd800) << 10) + (src[i + 1] - 0xdc00);
            i++;
        }
        if (ch < 0x80) dst[o++] = (char)ch;
        else if (ch < 0x800) { dst[o++] = (char)(0xc0 | (ch >> 6)); dst[o++] = (char)(0x80 | (ch & 0x3f)); }
        else if (ch < 0x10000) {
            dst[o++] = (char)(0xe0 | (ch >> 12)); dst[o++] = (char)(0x80 | ((ch >> 6) & 0x3f));
            dst[o++] = (char)(0x80 | (ch & 0x3f));
        } else {
            dst[o++] = (char)(0xf0 | (ch >> 18)); dst[o++] = (char)(0x80 | ((ch >> 12) & 0x3f));
            dst[o++] = (char)(0x80 | ((ch >> 6) & 0x3f)); dst[o++] = (char)(0x80 | (ch & 0x3f));
        }
    }
    dst[o] = 0;
}

static char g_kbd_title[200];

void menu_keyboard_title(const char *title)
{
    snprintf(g_kbd_title, sizeof g_kbd_title, "%s", title ? title : "");
}

void menu_kbd_test_answer(const char *text) { (void)text; }

int ps5_keyboard_run(const char *title, const char *initial, int max_len, bool secret, char *out, int cap)
{
    if (!out || cap <= 0) return 0;
    static bool ime_loaded;
    if (!ime_loaded) {
        int rc = sceSysmoduleLoadModule(PS5_SYSMODULE_IME_DIALOG);
        fprintf(stderr, "[ps5] sceSysmoduleLoadModule(IME_DIALOG) -> 0x%x\n", (unsigned)rc);
        ime_loaded = true;
    }
    int32_t uid = 0xff;
    (void)sceUserServiceGetInitialUser(&uid);

    if (max_len <= 0 || max_len > 512) max_len = 512;
    if (max_len >= cap) max_len = cap - 1;

    uint16_t buf[514];
    uint16_t title16[200];
    memset(buf, 0, sizeof buf);
    memset(title16, 0, sizeof title16);
    ps5_utf8_to_utf16(initial, buf, (size_t)max_len + 1);
    ps5_utf8_to_utf16(title && *title ? title : g_kbd_title, title16, sizeof title16 / sizeof title16[0]);

    Ps5ImeDialogParam param;
    memset(&param, 0, sizeof param);
    param.userId = uid;
    param.type = secret ? PS5_IME_TYPE_BASIC_LATIN : PS5_IME_TYPE_DEFAULT;
    param.option = PS5_IME_OPTION_NO_AUTO_CAP | PS5_IME_OPTION_NO_AUTO_COMPLETION |
                   (secret ? PS5_IME_OPTION_PASSWORD : 0u);
    param.maxTextLength = (uint32_t)max_len;
    param.inputTextBuffer = buf;
    param.horizontalAlignment = 1;
    param.verticalAlignment = 1;
    param.title = title16[0] ? title16 : NULL;

    int rc = sceImeDialogInit(&param, NULL);
    if (rc < 0) {
        fprintf(stderr, "[ps5] sceImeDialogInit failed: 0x%x\n", (unsigned)rc);
        return 0;
    }
    for (;;) {
        int st = sceImeDialogGetStatus();
        if (st == PS5_IME_STATUS_FINISHED || st == PS5_IME_STATUS_NONE) break;
        struct timespec ts = {0, 16000000L};
        nanosleep(&ts, NULL);
    }
    Ps5ImeDialogResult res;
    memset(&res, 0, sizeof res);
    (void)sceImeDialogGetResult(&res);
    (void)sceImeDialogTerm();

    if (res.endstatus != PS5_IME_END_OK) return 0;
    ps5_utf16_to_utf8(buf, out, (size_t)cap);
    return 1;
}

int menu_keyboard_run(const char *initial, int max_len, char *out, int cap)
{
    int ok = ps5_keyboard_run(g_kbd_title, initial, max_len, false, out, cap);
    g_kbd_title[0] = 0;
    return ok;
}

bool ps5_open_url(const char *url)
{
    if (!url || !*url) return false;
    int rc = sceSystemServiceLaunchWebBrowser(url, NULL);
    fprintf(stderr, "[ps5] sceSystemServiceLaunchWebBrowser -> 0x%x\n", (unsigned)rc);
    return rc >= 0;
}
