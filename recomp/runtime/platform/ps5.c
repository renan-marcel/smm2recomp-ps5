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
