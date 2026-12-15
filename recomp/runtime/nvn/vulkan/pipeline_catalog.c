// Pipeline preparation's files (pipeline_catalog.h).
#include "pipeline_catalog.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <process.h>
#define pc_mkdir(p) _mkdir(p)
#define pc_getpid() _getpid()
#else
#include <unistd.h>
#define pc_mkdir(p) mkdir(p, 0755)
#define pc_getpid() getpid()
#endif

#define FILE_MAGIC 0x43504D53u    // "SMPC"
#define REC_MAGIC 0x31434552u     // "REC1"
#define VK_MAGIC 0x4B564D53u      // "SMVK"
#define VK_VERSION 2u
#define FILE_HEADER 16u

uint64_t pcat_hash(const void *p, size_t n) {
    const uint8_t *b = p;
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001B3ull; }
    return h;
}

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void put64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
static uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t get64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

void pcat_mkdirs(const char *dir) {
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *q = tmp + 1; *q; q++)
        if (*q == '/') { *q = 0; pc_mkdir(tmp); *q = '/'; }
    pc_mkdir(tmp);
}

#ifndef _WIN32
#define SPV_MAGIC 0x56504d53u  // SMPV
#define SPV_VERSION 1u
#define SPV_LIMIT (640u << 20)
#define SPV_RECORD_LIMIT (8u << 20)
#define SPV_SLOTS 65536u

typedef struct { uint64_t key, hash; uint32_t offset, bytes; } SpvEntry;
struct PcatSpv {
    FILE *f;
    int fd;
    pthread_mutex_t lock;
    uint32_t end;
    SpvEntry index[SPV_SLOTS];
};

static size_t spv_read_at(int fd, void *data, size_t size, off_t offset) {
    size_t done = 0;
    while (done < size) {
        ssize_t n = pread(fd, (uint8_t *)data + done, size - done, offset + (off_t)done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        done += (size_t)n;
    }
    return done;
}

static SpvEntry *spv_find(PcatSpv *c, uint64_t key) {
    uint32_t start = (uint32_t)(key ^ (key >> 32)) & (SPV_SLOTS - 1);
    for (uint32_t i = 0; i < SPV_SLOTS; i++) {
        SpvEntry *e = &c->index[(start + i) & (SPV_SLOTS - 1)];
        if (!e->offset || e->key == key) return e;
    }
    return NULL;
}

PcatSpv *pcat_spv_open(const char *path) {
    PcatSpv *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    pthread_mutex_init(&c->lock, NULL);
    c->f = fopen(path, "r+b");
    if (!c->f && errno == ENOENT) c->f = fopen(path, "w+b");
    if (!c->f) goto fail;
    c->fd = fileno(c->f);
    uint8_t h[16];
    if (fread(h, 1, sizeof h, c->f) != sizeof h || get32(h) != SPV_MAGIC || get32(h + 4) != SPV_VERSION) {
        clearerr(c->f);
        if (ftruncate(fileno(c->f), 0) || fseek(c->f, 0, SEEK_SET)) goto fail;
        memset(h, 0, sizeof h);
        put32(h, SPV_MAGIC), put32(h + 4, SPV_VERSION);
        if (fwrite(h, 1, sizeof h, c->f) != sizeof h || fflush(c->f)) goto fail;
    }
    c->end = sizeof h;
    struct stat st;
    if (fstat(c->fd, &st)) goto fail;
    enum { RECORD_BYTES = 24, SCAN_BYTES = 256 * 1024 };
    uint8_t *window = malloc(SCAN_BYTES);
    uint8_t record[RECORD_BYTES];
    uint32_t window_start = 0, window_end = 0;
    while (c->end <= SPV_LIMIT - RECORD_BYTES && st.st_size >= (off_t)(c->end + RECORD_BYTES)) {
        const uint8_t *r = record;
        if (window) {
            if (c->end + RECORD_BYTES > window_end) {
                window_start = c->end;
                size_t n = (size_t)(st.st_size - window_start);
                if (n > SCAN_BYTES) n = SCAN_BYTES;
                if (spv_read_at(c->fd, window, n, window_start) != n) { free(window); goto fail; }
                window_end = window_start + (uint32_t)n;
            }
            r = window + (c->end - window_start);
        } else if (spv_read_at(c->fd, record, sizeof record, c->end) != sizeof record) goto fail;
        uint32_t bytes = get32(r + 16), offset = c->end + RECORD_BYTES;
        if (get32(r + 20) != REC_MAGIC || bytes <= 20 || bytes % 4 || bytes > SPV_RECORD_LIMIT ||
            bytes > SPV_LIMIT - offset || (off_t)(offset + bytes) > st.st_size) break;
        SpvEntry *e = spv_find(c, get64(r));
        if (e) *e = (SpvEntry){get64(r), get64(r + 8), offset, bytes};
        c->end = offset + bytes;
    }
    free(window);
    if (st.st_size != c->end && ftruncate(c->fd, c->end)) goto fail;
    return c;
fail:
    pcat_spv_close(c);
    return NULL;
}

void pcat_spv_close(PcatSpv *c) {
    if (!c) return;
    if (c->f) fclose(c->f);
    pthread_mutex_destroy(&c->lock);
    free(c);
}

bool pcat_spv_has(PcatSpv *c, uint64_t key) {
    if (!c) return false;
    pthread_mutex_lock(&c->lock);
    SpvEntry *e = spv_find(c, key);
    bool found = e && e->bytes;
    pthread_mutex_unlock(&c->lock);
    return found;
}

uint32_t *pcat_spv_load(PcatSpv *c, uint64_t key, size_t *words) {
    if (!c) return NULL;
    pthread_mutex_lock(&c->lock);
    SpvEntry *slot = spv_find(c, key);
    SpvEntry e = slot ? *slot : (SpvEntry){0};
    pthread_mutex_unlock(&c->lock);
    if (!e.bytes) return NULL;
    uint32_t *code = malloc(e.bytes);
    if (!code) return NULL;
    // The writer only appends and publishes a record after flushing it. Independent reads need no shared seek
    // and do not hold the index mutex across disk I/O or checksum verification.
    size_t done = spv_read_at(c->fd, code, e.bytes, e.offset);
    if (done == e.bytes && code[0] == 0x07230203u && pcat_hash(code, e.bytes) == e.hash) {
        *words = e.bytes / sizeof *code;
        return code;
    }
    free(code);
    pthread_mutex_lock(&c->lock);
    slot = spv_find(c, key);
    if (slot && slot->offset == e.offset) slot->bytes = 0;
    pthread_mutex_unlock(&c->lock);
    return NULL;
}

bool pcat_spv_store(PcatSpv *c, uint64_t key, const uint32_t *code, size_t words) {
    if (!c || words <= 5 || words > SPV_RECORD_LIMIT / sizeof *code || code[0] != 0x07230203u) return false;
    uint8_t r[24];
    uint32_t bytes = (uint32_t)(words * sizeof *code);
    put64(r, key), put64(r + 8, pcat_hash(code, bytes)), put32(r + 16, bytes), put32(r + 20, REC_MAGIC);
    pthread_mutex_lock(&c->lock);
    SpvEntry *e = spv_find(c, key);
    bool ok = e && e->bytes;
    if (e && !ok && c->end <= SPV_LIMIT - sizeof r - bytes) {
        uint32_t offset = c->end + sizeof r;
        ok = !fseek(c->f, c->end, SEEK_SET) && fwrite(r, 1, sizeof r, c->f) == sizeof r &&
             fwrite(code, 1, bytes, c->f) == bytes && !fflush(c->f);
        if (ok) {
            *e = (SpvEntry){key, get64(r + 8), offset, bytes};
            c->end = offset + bytes;
        } else {
            clearerr(c->f);
            ftruncate(fileno(c->f), c->end);
        }
    }
    pthread_mutex_unlock(&c->lock);
    return ok;
}

bool pcat_spv_sync(PcatSpv *c) {
    if (!c) return false;
    pthread_mutex_lock(&c->lock);
    bool ok = !fflush(c->f) && !fsync(fileno(c->f));
    pthread_mutex_unlock(&c->lock);
    return ok;
}
#endif

// ---- a recipe's body: kind, first frame, the stages, the state
#define BODY_FIXED (4 + 4 + 8 * PCAT_STAGES + 4 * PCAT_STAGES + 4)

static uint64_t recipe_id(const PcatRecipe *r) {
    uint8_t fixed[4 + 8 * PCAT_STAGES + 4 * PCAT_STAGES + 4];
    uint8_t *p = fixed;
    put32(p, r->kind), p += 4;
    for (int i = 0; i < PCAT_STAGES; i++) put64(p, r->code_hash[i]), p += 8;
    for (int i = 0; i < PCAT_STAGES; i++) put32(p, r->code_len[i]), p += 4;
    put32(p, r->state_len);
    uint64_t h = pcat_hash(fixed, sizeof fixed);
    const uint8_t *s = r->state;
    for (uint32_t i = 0; i < r->state_len; i++) { h ^= s[i]; h *= 0x100000001B3ull; }
    return h ? h : 1;
}

static bool recipe_sane(const PcatRecipe *r) {
    if (r->kind != PCAT_GRAPHICS && r->kind != PCAT_COMPUTE) return false;
    if (r->state_len > PCAT_MAX_STATE) return false;
    for (int i = 0; i < PCAT_STAGES; i++) {
        if (r->code_len[i] > PCAT_MAX_PROGRAM) return false;
        if (!r->code_hash[i] != !r->code_len[i]) return false;  // a stage has both or neither
    }
    return r->code_hash[0] != 0 && (r->kind == PCAT_COMPUTE || r->code_hash[1] != 0);
}

// Reads the file; *good_end (optional) is where the last whole record ends (the writer appends there).
static long read_file(const char *path, PcatRecipeFn fn, void *ud, long *skipped, long *good_end) {
    if (skipped) *skipped = 0;
    if (good_end) *good_end = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    uint8_t hdr[FILE_HEADER];
    if (fread(hdr, 1, FILE_HEADER, f) != FILE_HEADER || get32(hdr) != FILE_MAGIC || get32(hdr + 4) != PCAT_VERSION) {
        fclose(f);
        return -1;
    }
    long n = 0, end = FILE_HEADER;
    uint8_t *body = malloc(BODY_FIXED + PCAT_MAX_STATE);
    for (;;) {
        uint8_t rh[16];
        if (fread(rh, 1, 16, f) != 16) break;
        uint32_t magic = get32(rh), len = get32(rh + 4);
        uint64_t want = get64(rh + 8);
        if (magic != REC_MAGIC || len < BODY_FIXED || len > BODY_FIXED + PCAT_MAX_STATE) break;  // lost: no resync
        if (fread(body, 1, len, f) != len) break;  // a cut tail
        end += 16 + (long)len;
        if (pcat_hash(body, len) != want) { if (skipped) (*skipped)++; continue; }
        PcatRecipe r = {0};
        const uint8_t *p = body;
        r.kind = get32(p), p += 4;
        r.first_frame = get32(p), p += 4;
        for (int i = 0; i < PCAT_STAGES; i++) r.code_hash[i] = get64(p), p += 8;
        for (int i = 0; i < PCAT_STAGES; i++) r.code_len[i] = get32(p), p += 4;
        r.state_len = get32(p), p += 4;
        r.state = p;
        if (BODY_FIXED + r.state_len != len || !recipe_sane(&r)) { if (skipped) (*skipped)++; continue; }
        r.id = recipe_id(&r);
        n++;
        if (fn) fn(&r, ud);
    }
    free(body);
    fclose(f);
    if (good_end) *good_end = end;
    return n;
}

long pcat_read(const char *path, PcatRecipeFn fn, void *ud, long *skipped) {
    return read_file(path, fn, ud, skipped, NULL);
}

// ---- writer: the identities already written, an open-addressing set
struct PcatWriter {
    FILE *f;
    pthread_mutex_t lock;
    uint64_t *ids;
    size_t cap, count;
};

static bool ids_add(PcatWriter *w, uint64_t id) {  // false: already there
    if ((w->count + 1) * 2 > w->cap) {
        size_t ncap = w->cap ? w->cap * 2 : 1024;
        uint64_t *n = calloc(ncap, sizeof *n);
        if (!n) return false;
        for (size_t i = 0; i < w->cap; i++) {
            if (!w->ids[i]) continue;
            size_t s = (size_t)(w->ids[i] ^ (w->ids[i] >> 29)) & (ncap - 1);
            while (n[s]) s = (s + 1) & (ncap - 1);
            n[s] = w->ids[i];
        }
        free(w->ids);
        w->ids = n, w->cap = ncap;
    }
    size_t s = (size_t)(id ^ (id >> 29)) & (w->cap - 1);
    while (w->ids[s]) {
        if (w->ids[s] == id) return false;
        s = (s + 1) & (w->cap - 1);
    }
    w->ids[s] = id;
    w->count++;
    return true;
}

static void collect(const PcatRecipe *r, void *ud) { ids_add(ud, r->id); }

PcatWriter *pcat_writer_open(const char *path) {
    PcatWriter *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    pthread_mutex_init(&w->lock, NULL);
    long good_end = 0;
    long n = read_file(path, collect, w, NULL, &good_end);
    if (n < 0) {  // missing, or another format: set an old one aside and start a new file
        struct stat sb;
        if (stat(path, &sb) == 0) {
            char old[1100];
            snprintf(old, sizeof old, "%s.old", path);
            remove(old);
            rename(path, old);
        }
        w->f = fopen(path, "wb");
        if (!w->f) { free(w->ids); free(w); return NULL; }
        uint8_t hdr[FILE_HEADER] = {0};
        put32(hdr, FILE_MAGIC), put32(hdr + 4, PCAT_VERSION), put32(hdr + 8, FILE_HEADER);
        if (fwrite(hdr, 1, FILE_HEADER, w->f) != FILE_HEADER) { fclose(w->f); free(w->ids); free(w); return NULL; }
        fflush(w->f);
        return w;
    }
    w->f = fopen(path, "r+b");
    if (!w->f) { free(w->ids); free(w); return NULL; }
    // a cut record at the end (the title stopped mid-write): later records go where it began
    fseek(w->f, 0, SEEK_END);
    if (ftell(w->f) != good_end) {
        fflush(w->f);
#ifdef _WIN32
        _chsize_s(_fileno(w->f), good_end);
#else
        if (ftruncate(fileno(w->f), good_end) != 0) { fclose(w->f); free(w->ids); free(w); return NULL; }
#endif
    }
    fseek(w->f, good_end, SEEK_SET);
    return w;
}

bool pcat_writer_add(PcatWriter *w, const PcatRecipe *r) {
    if (!w || !recipe_sane(r)) return false;
    uint64_t id = recipe_id(r);
    pthread_mutex_lock(&w->lock);
    bool added = ids_add(w, id);
    if (added) {
        uint32_t len = BODY_FIXED + r->state_len;
        uint8_t *rec = malloc(16 + len);
        uint8_t *p = rec + 16;
        put32(p, r->kind), p += 4;
        put32(p, r->first_frame), p += 4;
        for (int i = 0; i < PCAT_STAGES; i++) put64(p, r->code_hash[i]), p += 8;
        for (int i = 0; i < PCAT_STAGES; i++) put32(p, r->code_len[i]), p += 4;
        put32(p, r->state_len), p += 4;
        if (r->state_len) memcpy(p, r->state, r->state_len);
        put32(rec, REC_MAGIC), put32(rec + 4, len), put64(rec + 8, pcat_hash(rec + 16, len));
        added = fwrite(rec, 1, 16 + len, w->f) == 16 + len && fflush(w->f) == 0;
        free(rec);
    }
    pthread_mutex_unlock(&w->lock);
    return added;
}

size_t pcat_writer_count(const PcatWriter *w) { return w ? w->count : 0; }

void pcat_writer_close(PcatWriter *w) {
    if (!w) return;
    if (w->f) fclose(w->f);
    pthread_mutex_destroy(&w->lock);
    free(w->ids);
    free(w);
}

// ---- files written whole: a temporary in the same directory, then renamed over the final name
static bool write_atomic(const char *path, const void *a, size_t na, const void *b, size_t nb) {
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp%d", path, (int)pc_getpid());
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(a, 1, na, f) == na && (!nb || fwrite(b, 1, nb, f) == nb) && fflush(f) == 0;
#ifndef _WIN32
    if (ok) fsync(fileno(f));
#endif
    ok = fclose(f) == 0 && ok;
    if (!ok) { remove(tmp); return false; }
#ifdef _WIN32
    remove(path);  // (rename does not replace on Windows)
#endif
    if (rename(tmp, path) != 0) { remove(tmp); return false; }
    return true;
}

static uint8_t *read_all(const char *path, size_t max, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || (size_t)n > max) { fclose(f); return NULL; }
    uint8_t *d = malloc((size_t)n);
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) { free(d); d = NULL; }
    fclose(f);
    if (d) *len = (size_t)n;
    return d;
}

// ---- programs
static void program_path(const char *dir, uint64_t hash, char *out, size_t n) {
    snprintf(out, n, "%s/%016llx.bin", dir, (unsigned long long)hash);
}

bool pcat_program_has(const char *dir, uint64_t hash) {
    char p[1100];
    program_path(dir, hash, p, sizeof p);
    struct stat sb;
    return stat(p, &sb) == 0 && sb.st_size > 0;
}

bool pcat_program_put(const char *dir, uint64_t hash, const void *code, size_t len) {
    if (!len || len > PCAT_MAX_PROGRAM || pcat_hash(code, len) != hash) return false;
    if (pcat_program_has(dir, hash)) return true;
    char p[1100];
    program_path(dir, hash, p, sizeof p);
    return write_atomic(p, code, len, NULL, 0);
}

uint8_t *pcat_program_get(const char *dir, uint64_t hash, size_t *len) {
    char p[1100];
    program_path(dir, hash, p, sizeof p);
    size_t n = 0;
    uint8_t *d = read_all(p, PCAT_MAX_PROGRAM, &n);
    if (d && pcat_hash(d, n) != hash) { free(d); d = NULL; }
    if (d) *len = n;
    return d;
}

// ---- the VkPipelineCache blob: our header (magic, version, device, size, hash), then the driver's data
#define VKH (4 + 4 + 4 + 4 + 4 + 16 + 8 + 8)
#define VKH_GENERATION (VKH + 8)

void pcat_device_dir(const PcatDevice *d, char *out, size_t n) {
    char u[33];
    for (int i = 0; i < 16; i++) snprintf(u + i * 2, 3, "%02x", d->uuid[i]);
    snprintf(out, n, "%04x-%04x-%08x-%s", d->vendor_id, d->device_id, d->driver_version, u);
}

uint8_t *pcat_vkcache_read_generation(const char *path, const PcatDevice *d, size_t *size, uint64_t *generation) {
    size_t n = 0;
    if (generation) *generation = 0;
    uint8_t *f = read_all(path, (size_t)PCAT_VK_MAX_BLOB + VKH_GENERATION, &n);
    if (!f) return NULL;
    uint32_t version = n >= 8 ? get32(f + 4) : 0;
    size_t header = version == VK_VERSION ? VKH_GENERATION : VKH;
    if (n <= header || (version != 1 && version != VK_VERSION)) { free(f); return NULL; }
    bool ok = get32(f) == VK_MAGIC && get32(f + 8) == d->vendor_id &&
              get32(f + 12) == d->device_id && get32(f + 16) == d->driver_version && !memcmp(f + 20, d->uuid, 16) &&
              get64(f + 36) == n - header && pcat_hash(f + header, n - header) == get64(f + 44);
    const uint8_t *v = f + header;
    size_t vn = n - header;
    ok = ok && vn >= 32 && get32(v) == 32 && get32(v + 4) == 1 && get32(v + 8) == d->vendor_id &&
         get32(v + 12) == d->device_id && !memcmp(v + 16, d->uuid, 16);
    if (!ok) { free(f); return NULL; }
    if (generation && version == VK_VERSION) *generation = get64(f + VKH);
    memmove(f, f + header, vn);
    *size = vn;
    return f;
}

bool pcat_vkcache_write_generation(const char *path, const PcatDevice *d, const void *data, size_t size,
                                   uint64_t generation) {
    if (!size || size > PCAT_VK_MAX_BLOB) return false;
    uint8_t h[VKH_GENERATION];
    put32(h, VK_MAGIC), put32(h + 4, generation ? VK_VERSION : 1), put32(h + 8, d->vendor_id), put32(h + 12, d->device_id);
    put32(h + 16, d->driver_version);
    memcpy(h + 20, d->uuid, 16);
    put64(h + 36, size), put64(h + 44, pcat_hash(data, size));
    put64(h + VKH, generation);
    return write_atomic(path, h, generation ? VKH_GENERATION : VKH, data, size);
}

uint8_t *pcat_vkcache_read(const char *path, const PcatDevice *d, size_t *size) {
    return pcat_vkcache_read_generation(path, d, size, NULL);
}

bool pcat_vkcache_write(const char *path, const PcatDevice *d, const void *data, size_t size) {
    return pcat_vkcache_write_generation(path, d, data, size, 0);
}
