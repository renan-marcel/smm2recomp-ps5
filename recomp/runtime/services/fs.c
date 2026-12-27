// fsp-srv: RomFS as a raw storage image, save data and SD card backed by host directories.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../hle.h"
#include "../mods.h"
#include "../romfs_build.h"
#include "../ipc.h"

#define FS_PATH_NOT_FOUND MAKE_RESULT(2, 1)
#define FS_PATH_EXISTS MAKE_RESULT(2, 2)
#define FS_TARGET_LOCKED MAKE_RESULT(2, 7)
#define FS_NOT_EMPTY MAKE_RESULT(2, 8)

const char *g_save_dir = "save";
static int romfs_fd = -1;
static uint32_t errno_result(void);

#ifdef __PROSPERO__
static char prepared_romfs[1024];
static uint64_t romfs_image_size;
enum { ROM_BLOCK_SIZE = 64 * 1024, ROM_BLOCK_COUNT = 256 };
static uint8_t *rom_blocks;
static uint64_t rom_block_tags[ROM_BLOCK_COUNT];  // block number + 1, 0 is empty
static pthread_mutex_t rom_block_lock = PTHREAD_MUTEX_INITIALIZER;
#endif

// ------------------------------------------------------------------ RomFS file index (offset -> path)
typedef struct { uint64_t start, size; char *path; int fd; const uint8_t *mem; } Overlay;
// in-image patches (copies of RomFS tables with changes): header, dir meta, file hash, file meta
typedef struct { uint64_t off, size; uint8_t *data; } Patch;
static Patch patches[8];
static int npatches;
static Overlay *ov;
static int ov_n, ov_cap;
static uint8_t *ov_meta;
static uint64_t ov_meta_off, ov_meta_size, ov_end;
// Lets the runtime see which game files are being streamed (e.g. which level is loading).
typedef struct { uint64_t off, size; char *path; uint32_t meta; } RomFile;
static RomFile *rom_files;
static int rom_nfiles;
static uint64_t rom_data_off;

// Reboot: the next seed builds its own index / overlay when the game opens the RomFS again.
RT_ON_RESET(fs_reset) {
    for (int i = 0; i < ov_n; i++) {
        if (ov[i].fd >= 0) close(ov[i].fd);
        free(ov[i].path);
    }
    for (int i = 0; i < npatches; i++) free(patches[i].data);  // (ov_meta and the extended table are among these)
    for (int i = 0; i < rom_nfiles; i++) free(rom_files[i].path);
    free(ov), free(rom_files);
    ov = NULL, ov_n = ov_cap = 0;
    ov_meta = NULL, ov_meta_off = ov_meta_size = ov_end = 0;
    npatches = 0;
    rom_files = NULL, rom_nfiles = 0, rom_data_off = 0;
    if (romfs_fd >= 0) close(romfs_fd);
    romfs_fd = -1;
#ifdef __PROSPERO__
    free(rom_blocks);
    rom_blocks = NULL;
    memset(rom_block_tags, 0, sizeof rom_block_tags);
#endif
    g_save_dir = "save";
}

static int rom_cmp(const void *a, const void *b) {
    const RomFile *x = a, *y = b;
    return x->off < y->off ? -1 : x->off > y->off;
}

static void rom_dir_path(const uint8_t *dmeta, uint32_t dsize, uint32_t dir, char *out, size_t cap) {
    char parts[16][256];
    int n = 0;
    while (dir != 0 && dir < dsize && n < 16) {  // root (offset 0) has an empty name
        uint32_t parent, namelen;
        memcpy(&parent, dmeta + dir, 4);
        memcpy(&namelen, dmeta + dir + 0x14, 4);
        if (namelen > 255) namelen = 255;
        memcpy(parts[n], dmeta + dir + 0x18, namelen);
        parts[n][namelen] = 0;
        n++;
        dir = parent;
    }
    out[0] = 0;
    for (int i = n - 1; i >= 0; i--) { strlcat(out, parts[i], cap); strlcat(out, "/", cap); }
}

// ---- files a seed ADDS (names the game's RomFS doesn't have: generated dungeon cells...). The game parses the
// RomFS tables itself, so they're extended: a copy of the file-meta table with the new entries appended (linked
// into their directory's file list and the name hash buckets) is placed past the end of the image, the header,
// directory table and hash table are patched to match. New files must go into existing directories.
static uint32_t romfs_hash(uint32_t parent, const char *name, uint32_t len) {
    uint32_t hash = parent ^ 123456789;
    for (uint32_t i = 0; i < len; i++) { hash = (hash >> 5) | (hash << 27); hash ^= (uint8_t)name[i]; }
    return hash;
}

static int path_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

typedef struct { char rel[1024]; char host[1200]; uint64_t size; } NewFile;

static void walk_new(const char *root, const char *rel, char **known, int nknown, NewFile **out, int *n, int *cap) {
    char dirp[1200];
    snprintf(dirp, sizeof dirp, "%s/%s", root, rel);
    DIR *d = opendir(dirp);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char r2[1024], h2[1200];
        snprintf(r2, sizeof r2, "%s%s%s", rel, rel[0] ? "/" : "", e->d_name);
        snprintf(h2, sizeof h2, "%s/%s", root, r2);
        struct stat sb;
        if (stat(h2, &sb)) continue;
        if (S_ISDIR(sb.st_mode)) { walk_new(root, r2, known, nknown, out, n, cap); continue; }
        const char *key = r2;
        if (bsearch(&key, known, nknown, sizeof *known, path_cmp)) continue;  // replaces an existing file
        if (*n == *cap) { *cap = *cap ? *cap * 2 : 64; *out = realloc(*out, sizeof **out * *cap); }
        strlcpy((*out)[*n].rel, r2, sizeof (*out)[*n].rel);
        strlcpy((*out)[*n].host, h2, sizeof (*out)[*n].host);
        (*out)[*n].size = (uint64_t)sb.st_size;
        (*n)++;
    }
    closedir(d);
}

// directory entry offset for "a/b/c" (NULL-terminated walk from the root, offset 0), -1 if missing
static int64_t dir_lookup(const uint8_t *dm, uint64_t dsz, const char *path) {
    uint32_t cur = 0;
    char buf[1024];
    strlcpy(buf, path, sizeof buf);
    for (char *tok = strtok(buf, "/"); tok; tok = strtok(NULL, "/")) {
        uint32_t child;
        memcpy(&child, dm + cur + 8, 4);
        while (child != 0xFFFFFFFFu && child + 0x18 <= dsz) {
            uint32_t nl;
            memcpy(&nl, dm + child + 0x14, 4);
            if (nl == strlen(tok) && !memcmp(dm + child + 0x18, tok, nl)) break;
            memcpy(&child, dm + child + 4, 4);
        }
        if (child == 0xFFFFFFFFu || child + 0x18 > dsz) return -1;
        cur = child;
    }
    return cur;
}

static void add_new_files(int fd, const uint64_t *h, const uint8_t *dmeta, uint64_t dsz, uint64_t fsz) {
    const char *seed = mods_dir();
    if (!seed) return;
    char root[1100];
    snprintf(root, sizeof root, "%s/romfs", seed);
    char **known = malloc(sizeof *known * rom_nfiles);
    for (int i = 0; i < rom_nfiles; i++) known[i] = rom_files[i].path;
    qsort(known, rom_nfiles, sizeof *known, path_cmp);
    NewFile *nf = NULL;
    int n = 0, cap = 0;
    walk_new(root, "", known, rom_nfiles, &nf, &n, &cap);
    free(known);
    if (!n) return;
    rom_files = realloc(rom_files, sizeof(RomFile) * (rom_nfiles + n));
    uint64_t hoff = h[5], hsz = h[6];
    uint8_t *dcopy = malloc(dsz), *hcopy = malloc(hsz), *head = malloc(0x50);
    memcpy(dcopy, dmeta, dsz);
    if (pread(fd, hcopy, hsz, (off_t)hoff) != (ssize_t)hsz || pread(fd, head, 0x50, 0) != 0x50) return;
    // the file-meta table to extend: the override-patched copy if there is one
    const uint8_t *base_meta = ov_meta;
    uint8_t *tmp = NULL;
    if (!base_meta) { tmp = malloc(fsz); pread(fd, tmp, fsz, (off_t)h[7]); base_meta = tmp; }
    uint64_t extra = 0;
    for (int i = 0; i < n; i++) {
        const char *name = strrchr(nf[i].rel, '/');
        name = name ? name + 1 : nf[i].rel;
        extra += 0x20 + ((strlen(name) + 3) & ~3u);
    }
    uint64_t nsz = fsz + extra;
    uint8_t *meta = calloc(1, nsz);
    memcpy(meta, base_meta, fsz);
    free(tmp);
    if (!ov_end) {
        struct stat rs;
        fstat(fd, &rs);
        ov_end = (rs.st_size + 0xF) & ~0xFull;
    }
    uint64_t meta_at = ov_end;  // the new table first, then the new files' data
    uint64_t data_at = (meta_at + nsz + 0xF) & ~0xFull;
    uint32_t nb = (uint32_t)(hsz / 4);
    uint64_t o = fsz;
    int added = 0;
    for (int i = 0; i < n; i++) {
        char dirp[1024];
        strlcpy(dirp, nf[i].rel, sizeof dirp);
        char *slash = strrchr(dirp, '/');
        const char *name = slash ? slash + 1 : nf[i].rel;
        if (slash) *slash = 0; else dirp[0] = 0;
        int64_t dir = dir_lookup(dcopy, dsz, dirp);
        if (dir < 0) { LOG("[fs] seed file %s: directory not in the game's RomFS, skipped\n", nf[i].rel); continue; }
        uint32_t nl = (uint32_t)strlen(name), d32 = (uint32_t)dir, entry = (uint32_t)o, child;
        memcpy(&child, dcopy + dir + 0xC, 4);  // dir's first file -> becomes our sibling
        uint64_t rel = data_at - rom_data_off, size = nf[i].size;
        uint32_t bucket = romfs_hash(d32, name, nl) % nb, prev;
        memcpy(&prev, hcopy + 4 * bucket, 4);
        memcpy(meta + o, &d32, 4);
        memcpy(meta + o + 4, &child, 4);
        memcpy(meta + o + 8, &rel, 8);
        memcpy(meta + o + 0x10, &size, 8);
        memcpy(meta + o + 0x18, &prev, 4);
        memcpy(meta + o + 0x1C, &nl, 4);
        memcpy(meta + o + 0x20, name, nl);
        memcpy(dcopy + dir + 0xC, &entry, 4);
        memcpy(hcopy + 4 * bucket, &entry, 4);
        o += 0x20 + ((nl + 3) & ~3u);
        if (ov_n == ov_cap) { ov_cap = ov_cap ? ov_cap * 2 : 256; ov = realloc(ov, sizeof *ov * ov_cap); }
        ov[ov_n++] = (Overlay){data_at, size, strdup(nf[i].host), -1, NULL};
        rom_files[rom_nfiles++] = (RomFile){data_at, size, strdup(nf[i].rel), entry};
        data_at = (data_at + size + 0xF) & ~0xFull;
        added++;
    }
    // the new table goes before the new data (keep the overlay list sorted by start)
    if (ov_n == ov_cap) { ov_cap = ov_cap ? ov_cap * 2 : 256; ov = realloc(ov, sizeof *ov * ov_cap); }
    memmove(ov + (ov_n - added) + 1, ov + (ov_n - added), sizeof *ov * added);
    ov[ov_n - added] = (Overlay){meta_at, nsz, NULL, -1, meta};
    ov_n++;
    ov_end = data_at;
    uint64_t fmeta_off = meta_at, fmeta_size = o;
    memcpy(head + 7 * 8, &fmeta_off, 8);
    memcpy(head + 8 * 8, &fmeta_size, 8);
    patches[npatches++] = (Patch){0, 0x50, head};
    patches[npatches++] = (Patch){h[3], dsz, dcopy};
    patches[npatches++] = (Patch){hoff, hsz, hcopy};
    LOG("[fs] mod: %d new romfs files\n", added);
}

static void rom_index(int fd) {
    uint64_t h[10];
    if (pread(fd, h, sizeof h, 0) != (ssize_t)sizeof h) return;
    // header: size, dir hash (off,size), dir meta (off,size), file hash (off,size), file meta (off,size), data off
    uint64_t doff = h[3], dsz = h[4], foff = h[7], fsz = h[8];
    rom_data_off = h[9];
    uint8_t *dmeta = malloc(dsz), *fmeta = malloc(fsz);
    if (pread(fd, dmeta, dsz, (off_t)doff) != (ssize_t)dsz || pread(fd, fmeta, fsz, (off_t)foff) != (ssize_t)fsz) return;
    int cap = 4096;
    rom_files = malloc(sizeof(RomFile) * cap);
    for (uint64_t o = 0; o + 0x20 <= fsz;) {
        uint32_t parent, namelen;
        uint64_t data, size;
        memcpy(&parent, fmeta + o, 4);
        memcpy(&data, fmeta + o + 8, 8);
        memcpy(&size, fmeta + o + 0x10, 8);
        memcpy(&namelen, fmeta + o + 0x1C, 4);
        char dir[1024], name[256];
        rom_dir_path(dmeta, (uint32_t)dsz, parent, dir, sizeof dir);
        uint32_t nl = namelen > 255 ? 255 : namelen;
        memcpy(name, fmeta + o + 0x20, nl);
        name[nl] = 0;
        if (rom_nfiles == cap) { cap *= 2; rom_files = realloc(rom_files, sizeof(RomFile) * cap); }
        char *path = malloc(strlen(dir) + nl + 1);
        strcpy(path, dir);
        strcat(path, name);
        rom_files[rom_nfiles++] = (RomFile){rom_data_off + data, size, path, (uint32_t)o};
        o += 0x20 + ((namelen + 3) & ~3u);
    }
    // Randomizer seed: replacement files are served from the seed folder. The file-meta table is patched
    // (in a copy) to point them at data appended past the end of the image; reads there go to host files.
    for (int i = 0; i < rom_nfiles; i++) {
        char host[1200];
        if (!mods_romfs_override(rom_files[i].path, host, sizeof host)) continue;
        struct stat sb;
        if (stat(host, &sb)) continue;
        if (!ov_meta) {
            ov_meta = malloc(fsz);
            memcpy(ov_meta, fmeta, fsz);
            ov_meta_off = foff;
            ov_meta_size = fsz;
            struct stat rs;
            fstat(fd, &rs);
            ov_end = (rs.st_size + 0xF) & ~0xFull;
        }
        uint64_t rel = ov_end - rom_data_off, size = (uint64_t)sb.st_size;
        memcpy(ov_meta + rom_files[i].meta + 8, &rel, 8);
        memcpy(ov_meta + rom_files[i].meta + 0x10, &size, 8);
        if (ov_n == ov_cap) { ov_cap = ov_cap ? ov_cap * 2 : 256; ov = realloc(ov, sizeof *ov * ov_cap); }
        ov[ov_n].start = ov_end;
        ov[ov_n].size = size;
        ov[ov_n].path = strdup(host);
        ov[ov_n].fd = -1;
        ov[ov_n].mem = NULL;
        ov_n++;
        ov_end = (ov_end + size + 0xF) & ~0xFull;
    }
    if (ov_n) LOG("[fs] mod: %d romfs files replaced\n", ov_n);
    if (ov_meta) { patches[npatches++] = (Patch){ov_meta_off, ov_meta_size, ov_meta}; }
    add_new_files(fd, h, dmeta, dsz, fsz);
    qsort(rom_files, rom_nfiles, sizeof *rom_files, rom_cmp);
    free(dmeta);
    free(fmeta);
    LOG("[fs] romfs index: %d files\n", rom_nfiles);
}

// ---- RomFS served from a folder (no romfs.bin): the image's tables in memory, file data read from the host files
// (runtime/romfs_build.h romfs_index). A mod's replacement files take their place in the index.
static RomfsIndex g_rix;
static bool g_rix_on;

#ifdef __PROSPERO__
// Loose RomFS contents can span thousands of files. Share a bounded cache across the game and system
// archives on PS5, leaving descriptors for saves, audio and the rest of the title.
static struct RomfsFd {
    const char *path;
    int fd;
    unsigned readers;
    uint64_t used;
} romfs_fds[32];
static pthread_mutex_t romfs_fds_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t romfs_fds_ready = PTHREAD_COND_INITIALIZER;
static uint64_t romfs_fd_clock;

static uint64_t romfs_stamp_bytes(uint64_t hash, const void *data, size_t size) {
    const uint8_t *bytes = data;
    while (size--) hash = (hash ^ *bytes++) * UINT64_C(0x100000001b3);
    return hash;
}

static bool romfs_image_valid(int fd, uint64_t size) {
    uint64_t h[10];
    if (pread(fd, h, sizeof h, 0) != sizeof h || h[0] != sizeof h || h[9] < sizeof h || h[9] > size) return false;
    uint64_t end = h[9];
    for (int i = 1; i < 9; i += 2) {
        if (h[i] < end || h[i] > size || h[i + 1] > size - h[i] || h[i + 1] > (64u << 20)) return false;
        end = h[i] + h[i + 1];
    }
    return true;
}

uint64_t fs_prepare_ps5_romfs(void (*progress)(uint64_t, uint64_t)) {
    if (!g_romfs_dir) return 0;
    char packaged[1024];
    if (snprintf(packaged, sizeof packaged, "%s.bin", g_romfs_dir) >= (int)sizeof packaged) return 0;
    struct stat sb;
    int fd = open(packaged, O_RDONLY);
    if (fd >= 0) {
        bool valid = !fstat(fd, &sb) && romfs_image_valid(fd, sb.st_size);
        close(fd);
        if (valid) {
            const uint64_t sig[] = {1, sb.st_size, sb.st_ino, sb.st_mtime, sb.st_ctime};
            return romfs_stamp_bytes(UINT64_C(0xcbf29ce484222325), sig, sizeof sig);
        }
    }
    char why[256] = {0};
    RomfsIndex ix;
    if (!romfs_index(g_romfs_dir, NULL, &ix, why, sizeof why)) {
        LOG("[startup] RomFS source unavailable: %s\n", why);
        return 0;
    }
    uint64_t source = romfs_stamp_bytes(UINT64_C(0xcbf29ce484222325), GAME_DISPLAY_VERSION, sizeof GAME_DISPLAY_VERSION);
    bool valid = ix.nfiles > 0;
    for (int i = 0; i < ix.nfiles; i++) {
        RomfsIndexFile *f = &ix.files[i];
        if (stat(f->host, &sb) || (uint64_t)sb.st_size != f->size) valid = false;
        else {
            const uint64_t sig[] = {f->size, sb.st_mtime, sb.st_mtim.tv_nsec, sb.st_ctime, sb.st_ctim.tv_nsec};
            source = romfs_stamp_bytes(source, f->path, strlen(f->path) + 1);
            source = romfs_stamp_bytes(source, sig, sizeof sig);
        }
        free(f->host);
        free(f->path);
    }
    free(ix.files);
    free(ix.tables);
    if (!valid) return 0;
    char path[1024], dir[1024], state[1024], tmp[1056], state_tmp[1056];
    snprintf(path, sizeof path, "%s", rt_data_file(dir, sizeof dir, "cache/romfs.bin"));
    mkdir(rt_data_file(dir, sizeof dir, "cache"), 0755);
    snprintf(state, sizeof state, "%s", rt_data_file(dir, sizeof dir, "cache/romfs.source"));
    snprintf(tmp, sizeof tmp, "%s.partial", path);
    snprintf(state_tmp, sizeof state_tmp, "%s.partial", state);
    uint64_t record[4] = {0};  // version, source, image length and inode
    FILE *sf = fopen(state, "rb");
    if (sf) {
        size_t read = fread(record, sizeof record, 1, sf);
        fclose(sf);
        if (read != 1) record[0] = 0;
    }
    fd = open(path, O_RDONLY);
    bool ready = fd >= 0 && !fstat(fd, &sb) && record[0] == 1 && record[1] == source &&
                 record[2] == ix.size && record[2] == (uint64_t)sb.st_size && record[3] == (uint64_t)sb.st_ino &&
                 romfs_image_valid(fd, ix.size);
    bool reused = ready;
    if (fd >= 0) close(fd);
    if (!ready && romfs_build(g_romfs_dir, tmp, progress, why, sizeof why)) {
        fd = open(tmp, O_RDWR);
        ready = fd >= 0 && !fstat(fd, &sb) && (uint64_t)sb.st_size == ix.size && romfs_image_valid(fd, ix.size) && !fsync(fd);
        if (fd >= 0) close(fd);
        if (ready) {
            record[0] = 1, record[1] = source, record[2] = ix.size, record[3] = sb.st_ino;
            sf = fopen(state_tmp, "wb");
            bool saved = sf && fwrite(record, sizeof record, 1, sf) == 1 && !fflush(sf) && !fsync(fileno(sf));
            if (sf && fclose(sf)) saved = false;
            ready = saved && !rename(tmp, path) && !rename(state_tmp, state);
        }
    }
    if (!ready) {
        remove(tmp);
        remove(state_tmp);
        LOG("[startup] RomFS image unavailable; using loose files (%s)\n", why[0] ? why : "publication failed");
    } else {
        snprintf(prepared_romfs, sizeof prepared_romfs, "%s", path);
        LOG("[startup] RomFS image %s: %s (%llu bytes)\n", reused ? "reused" : "built", path, (unsigned long long)ix.size);
    }
    return source;
}

static ssize_t romfs_read_blocks(int fd, uint8_t *dst, size_t size, uint64_t off) {
    if (!size || size > 256 * 1024 || off > romfs_image_size || size > romfs_image_size - off)
        return pread(fd, dst, size, (off_t)off);
    pthread_mutex_lock(&rom_block_lock);
    if (!rom_blocks) rom_blocks = malloc(ROM_BLOCK_SIZE * ROM_BLOCK_COUNT);
    if (!rom_blocks) {
        pthread_mutex_unlock(&rom_block_lock);
        return pread(fd, dst, size, (off_t)off);
    }
    size_t done = 0;
    while (done < size) {
        uint64_t at = off + done, block = at / ROM_BLOCK_SIZE;
        size_t i = block % ROM_BLOCK_COUNT, within = at % ROM_BLOCK_SIZE;
        uint8_t *slot = rom_blocks + i * ROM_BLOCK_SIZE;
        if (rom_block_tags[i] != block + 1) {
            uint64_t start = block * ROM_BLOCK_SIZE, available = romfs_image_size - start;
            size_t n = available < ROM_BLOCK_SIZE ? (size_t)available : ROM_BLOCK_SIZE;
            rom_block_tags[i] = 0;
            ssize_t read = pread(fd, slot, n, (off_t)start);
            if (read != (ssize_t)n) {
                int error = read < 0 ? errno : EIO;
                pthread_mutex_unlock(&rom_block_lock);
                errno = error;
                return -1;
            }
            rom_block_tags[i] = block + 1;
        }
        size_t n = ROM_BLOCK_SIZE - within;
        if (n > size - done) n = size - done;
        memcpy(dst + done, slot + within, n);
        done += n;
    }
    pthread_mutex_unlock(&rom_block_lock);
    return (ssize_t)done;
}

static struct RomfsFd *romfs_fd_acquire(const char *path) {
    pthread_mutex_lock(&romfs_fds_lock);
    for (;;) {
        struct RomfsFd *slot = NULL;
        for (size_t i = 0; i < sizeof romfs_fds / sizeof romfs_fds[0]; i++) {
            struct RomfsFd *f = &romfs_fds[i];
            if (f->path == path) {
                slot = f;
                break;
            }
            if (!f->readers && (!slot || f->used < slot->used)) slot = f;
        }
        if (!slot) {
            pthread_cond_wait(&romfs_fds_ready, &romfs_fds_lock);
            continue;
        }
        if (slot->path != path) {
            if (slot->path) close(slot->fd);
            *slot = (struct RomfsFd){0};
            int fd = open(path, O_RDONLY);
            if (fd < 0) {
                int error = errno;
                pthread_cond_signal(&romfs_fds_ready);
                pthread_mutex_unlock(&romfs_fds_lock);
                errno = error;
                return NULL;
            }
            slot->path = path;
            slot->fd = fd;
        }
        slot->readers++;
        slot->used = ++romfs_fd_clock;
        pthread_mutex_unlock(&romfs_fds_lock);
        return slot;
    }
}
#endif

static bool romfs_read_file(const char *path, int *persistent_fd, uint8_t *dst, size_t size, off_t off) {
#ifdef __PROSPERO__
    (void)persistent_fd;
    struct RomfsFd *slot = romfs_fd_acquire(path);
    int fd = slot ? slot->fd : -1;
#else
    if (*persistent_fd < 0) *persistent_fd = open(path, O_RDONLY);
    int fd = *persistent_fd;
#endif
    int error = fd < 0 ? errno : 0;
    for (size_t done = 0; !error && done < size;) {
        ssize_t n = pread(fd, dst + done, size - done, off + (off_t)done);
        if (n > 0) done += (size_t)n;
        else if (n == 0) error = EIO;
        else if (errno != EINTR) error = errno;
    }
#ifdef __PROSPERO__
    if (slot) {
        pthread_mutex_lock(&romfs_fds_lock);
        if (--slot->readers == 0) pthread_cond_signal(&romfs_fds_ready);
        pthread_mutex_unlock(&romfs_fds_lock);
    }
#endif
    if (!error) return true;
    LOG("[fs] cannot read %s: %s\n", path, strerror(error));
    errno = error;
    return false;
}

static void rix_open(const char *dir) {
    char why[256];
    uint64_t t0 = plat_now_ns();
    char overlay[16384 + 1100] = "";  // (the mod folder's romfs/, the player's mods, a game's generated files: mods.h)
    if (mods_overlay()) snprintf(overlay, sizeof overlay, "%s", mods_overlay());
    bool have_overlay = overlay[0] != 0;  // (folders, one per line; a missing one is skipped)
    if (!romfs_index(dir, have_overlay ? overlay : NULL, &g_rix, why, sizeof why)) FATAL("RomFS %s: %s\n", dir, why);
    g_rix_on = true;
    rom_files = malloc(sizeof(RomFile) * (size_t)g_rix.nfiles);
    for (int i = 0; i < g_rix.nfiles; i++) {
        RomfsIndexFile *f = &g_rix.files[i];
        rom_files[i] = (RomFile){f->off, f->size, strdup(f->path), 0};
    }
    rom_nfiles = g_rix.nfiles;
    for (char *p = overlay; (p = strchr(p, '\n'));) *p = ',';  // (one log line)
    LOG("[fs] romfs index of %s%s%s: %d files, %.1f MB of tables, image %.2f GB (%llums)\n", dir,
        have_overlay ? " + " : "", have_overlay ? overlay : "", g_rix.nfiles, g_rix.tables_size / 1e6, g_rix.size / 1e9,
        (unsigned long long)((plat_now_ns() - t0) / 1000000));
}

static ssize_t rix_read(RomfsIndex *ix, uint8_t *dst, uint64_t size, uint64_t off) {
    memset(dst, 0, size);
    uint64_t end = off + size;
    if (off < sizeof ix->header) {
        uint64_t n = (end < sizeof ix->header ? end : sizeof ix->header) - off;
        memcpy(dst, ix->header + off, n);
    }
    uint64_t ta = ix->tables_off, tb = ta + ix->tables_size;
    if (end > ta && off < tb) {
        uint64_t a = off > ta ? off : ta, b = end < tb ? end : tb;
        memcpy(dst + (a - off), ix->tables + (a - ta), b - a);
    }
    // files overlapping [off, end): binary search for the first one ending after off
    int lo = 0, hi = ix->nfiles;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (ix->files[mid].off + ix->files[mid].size <= off) lo = mid + 1;
        else hi = mid;
    }
    for (int i = lo; i < ix->nfiles && ix->files[i].off < end; i++) {
        RomfsIndexFile *f = &ix->files[i];
        uint64_t a = off > f->off ? off : f->off, b = end < f->off + f->size ? end : f->off + f->size;
        if (a >= b) continue;
        if (!romfs_read_file(f->host, &f->fd, dst + (a - off), b - a, (off_t)(a - f->off))) return -1;
    }
    return (ssize_t)size;
}

RT_ON_RESET(rix_reset) {
#ifdef __PROSPERO__
    // Guest threads have stopped before reset callbacks run.
    for (size_t i = 0; i < sizeof romfs_fds / sizeof romfs_fds[0]; i++) {
        if (romfs_fds[i].path) close(romfs_fds[i].fd);
    }
    memset(romfs_fds, 0, sizeof romfs_fds);
    romfs_fd_clock = 0;
#endif
    for (int i = 0; i < g_rix.nfiles; i++) {
        if (g_rix.files[i].fd >= 0) close(g_rix.files[i].fd);
        free(g_rix.files[i].host), free(g_rix.files[i].path);
    }
    free(g_rix.files), free(g_rix.tables);
    memset(&g_rix, 0, sizeof g_rix);
    g_rix_on = false;
}

// Virtual RomFS image read: original bytes, with the patched file table and appended replacement files.
static ssize_t romfs_read(int fd, uint8_t *dst, uint64_t size, uint64_t off) {
    if (g_rix_on) return rix_read(&g_rix, dst, size, off);
#ifdef __PROSPERO__
    if (!ov_n) return romfs_read_blocks(fd, dst, size, off);
#else
    if (!ov_n) return pread(fd, dst, size, (off_t)off);
#endif
    uint64_t done = 0;
    while (done < size) {
        uint64_t o = off + done, n = size - done;
        if (o >= ov[0].start) {  // appended region
            int i = 0;
            while (i < ov_n && !(o >= ov[i].start && o < ov[i].start + ((ov[i].size + 0xF) & ~0xFull))) i++;
            if (i == ov_n) { memset(dst + done, 0, n); done += n; break; }
            uint64_t in = o - ov[i].start, avail = ((ov[i].size + 0xF) & ~0xFull) - in;
            if (n > avail) n = avail;
            ssize_t r;
            if (ov[i].mem) {  // in-memory blob (the extended file table)
                r = in < ov[i].size ? (ssize_t)(n < ov[i].size - in ? n : ov[i].size - in) : 0;
                memcpy(dst + done, ov[i].mem + in, (size_t)r);
            } else {
                uint64_t payload = in < ov[i].size ? ov[i].size - in : 0;
                r = (ssize_t)(n < payload ? n : payload);
                if (r && !romfs_read_file(ov[i].path, &ov[i].fd, dst + done, (size_t)r, (off_t)in)) return -1;
            }
            if (r < 0) r = 0;
            if ((uint64_t)r < n) memset(dst + done + r, 0, n - r);
        } else {
            if (o + n > ov[0].start) n = ov[0].start - o;
            ssize_t r = pread(fd, dst + done, n, (off_t)o);
            if (r < 0) r = 0;
            if ((uint64_t)r < n) memset(dst + done + r, 0, n - r);
            // overlay the patched tables (file meta, and with added files: header, dir meta, file hash)
            for (int k = 0; k < npatches; k++) {
                uint64_t a = o > patches[k].off ? o : patches[k].off;
                uint64_t b = o + n < patches[k].off + patches[k].size ? o + n : patches[k].off + patches[k].size;
                if (a < b) memcpy(dst + done + (a - o), patches[k].data + (a - patches[k].off), b - a);
            }
        }
        done += n;
    }
    return (ssize_t)done;
}

// Path of the RomFS file containing image offset `off` (NULL if none).
const char *romfs_file_at(uint64_t off) {
    int lo = 0, hi = rom_nfiles - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (off < rom_files[mid].off) hi = mid - 1;
        else if (off >= rom_files[mid].off + rom_files[mid].size) lo = mid + 1;
        else return rom_files[mid].path;
    }
    return NULL;
}

// Probe/debug helper: locate a packaged RomFS file in the active image index.
bool fs_romfs_file_info(const char *path, uint64_t *off, uint64_t *size) {
    if (!path || !off || !size) return false;
    for (int i = 0; i < rom_nfiles; i++) {
        if (!strcmp(rom_files[i].path, path)) {
            *off = rom_files[i].off;
            *size = rom_files[i].size;
            return true;
        }
    }
    return false;
}

void romfs_file_read_hook(const char *path);
void shader_ahead_prefer(const char *rel);

// ------------------------------------------------------------------ IStorage (raw RomFS image)
typedef struct { int fd; uint64_t size; } Storage;

static void storage(Service *s, IpcReq *req, IpcResp *resp) {
    Storage *st = s->state;
    switch (req->cmd) {
    case 0: {  // Read(offset, size) -> B buffer
        uint64_t off = IN(uint64_t, 0), size = IN(uint64_t, 8);
        IpcBuf *b = out_buf(req, 0);
        if (!b) { resp->result = MAKE_RESULT(2, 6001); break; }
        if (size > b->size) size = b->size;
        ssize_t n = romfs_read(st->fd, (uint8_t *)(uintptr_t)b->addr, size, off);
        if (n < 0 || (uint64_t)n != size) {
            int error = n < 0 ? errno : EIO;
            LOG("[fs] storage read at %llx failed: %s\n", (unsigned long long)off, strerror(error));
            errno = error;
            resp->result = errno_result();
            break;
        }
        {
            const char *path = romfs_file_at(off);
            static const char *last;
            if (path && path != last) {
                last = path;
                if (getenv("LARECOMP_LOG_FILES")) LOG("[fs] read %s\n", path);
                romfs_file_read_hook(path);
                shader_ahead_prefer(path);  // (a model being loaded: its shaders compile ahead next, nvn/shader_ahead.h)
            }
        }
        static uint64_t reads, bytes;
        reads++;
        bytes += size;
        if ((reads & (reads - 1)) == 0) LOG("[fs] romfs reads: %llu (%llu KB)\n", reads, bytes >> 10);
        break;
    }
    case 4: OUT(uint64_t, 0) = g_rix_on ? g_rix.size : ov_n ? ov_end : st->size; resp_size(resp, 8); break;  // GetSize
    default: LOG("[fs] IStorage cmd %u (ok)\n", req->cmd);
    }
}

static Service *open_romfs_storage(void) {
    if (romfs_fd < 0 && !g_rix_on) {
        char path[1024];
        struct stat ds;
        snprintf(path, sizeof path, "%s.bin", g_romfs_dir);  // extracted/romfs.bin
#ifdef __PROSPERO__
        if (prepared_romfs[0]) snprintf(path, sizeof path, "%s", prepared_romfs);
        bool cache_test = getenv("SMM2_PS5_SHADER_CACHE_ONLY") || getenv("SMM2_PS5_PIPELINE_CACHE_TEST");
        if (cache_test && !stat(g_romfs_dir, &ds) && S_ISDIR(ds.st_mode)) {
            LOG("[fs] cache test: using loose RomFS files\n");
            rix_open(g_romfs_dir);
        }
#endif
        if (!g_rix_on) {
            romfs_fd = open(path, O_RDONLY);
#ifdef __PROSPERO__
            if (romfs_fd >= 0) {
                if (!fstat(romfs_fd, &ds) && romfs_image_valid(romfs_fd, ds.st_size)) romfs_image_size = ds.st_size;
                else close(romfs_fd), romfs_fd = -1;
            }
#endif
            if (romfs_fd >= 0) rom_index(romfs_fd);
            else if (!stat(g_romfs_dir, &ds) && S_ISDIR(ds.st_mode)) rix_open(g_romfs_dir);  // extracted/romfs/
            else FATAL("cannot open %s or %s (set up the game files first)\n", path, g_romfs_dir);
        }
    }
    Storage *st = calloc(1, sizeof *st);
    st->fd = romfs_fd;
    struct stat sb;
    if (romfs_fd >= 0 && !fstat(romfs_fd, &sb)) st->size = sb.st_size;
    else st->size = g_rix.size;
    return service_new("IStorage(romfs)", storage, st);
}

// What a fatal error is likely about, for the error message (runtime/platform: plat_fatal_notice); "" when unknown
char g_fatal_hint[400];

const char *g_data_dir;  // (rt.h: the absolute data root where chdir is refused; NULL elsewhere)

// ---- system data archives (OpenDataStorageByDataId): the RomFS of each, from the player's own firmware, in
// sysdata/<data id>/ of the data root (games/<game>/sysdata.py extracts them), served through an index like the game's
static void data_storage(Service *s, IpcReq *req, IpcResp *resp) {
    RomfsIndex *ix = s->state;
    switch (req->cmd) {
    case 0: {  // Read(offset, size) -> B buffer
        uint64_t off = IN(uint64_t, 0), size = IN(uint64_t, 8);
        IpcBuf *b = out_buf(req, 0);
        if (!b) { resp->result = MAKE_RESULT(2, 6001); break; }
        if (size > b->size) size = b->size;
        if (rix_read(ix, (uint8_t *)(uintptr_t)b->addr, size, off) < 0) resp->result = errno_result();
        break;
    }
    case 4: OUT(uint64_t, 0) = ix->size; resp_size(resp, 8); break;  // GetSize
    default: LOG("[fs] IStorage(data) cmd %u (ok)\n", req->cmd);
    }
}

static Service *open_data_storage(uint64_t data_id) {
    static struct { uint64_t id; RomfsIndex *ix; } open_[16];
    static int n;
    for (int i = 0; i < n; i++)
        if (open_[i].id == data_id) return service_new("IStorage(data)", data_storage, open_[i].ix);
    char rel[64], buf[1024], why[256];
    snprintf(rel, sizeof rel, "sysdata/%016llx", (unsigned long long)data_id);
    const char *dir = rt_data_file(buf, sizeof buf, rel);
    struct stat st;
    if (stat(dir, &st) || !S_ISDIR(st.st_mode) || n == 16) return NULL;
    RomfsIndex *ix = calloc(1, sizeof *ix);
    if (!romfs_index(dir, NULL, ix, why, sizeof why)) { LOG("[fs] %s: %s\n", dir, why); free(ix); return NULL; }
    open_[n].id = data_id, open_[n].ix = ix, n++;
    LOG("[fs] system data %016llx: %s (%d files)\n", (unsigned long long)data_id, dir, ix->nfiles);
    return service_new("IStorage(data)", data_storage, ix);
}

// ------------------------------------------------------------------ host-directory filesystem
typedef struct { char root[1024]; } HostFs;
typedef struct { int fd; char path[1100]; } HostFile;
typedef struct { DIR *d; char path[1024]; int mode; } HostDir;

static const char *in_path(IpcReq *req, int i) {
    if (i < req->nx) return (const char *)(uintptr_t)req->x[i].addr;
    if (i < req->na) return (const char *)(uintptr_t)req->a[i].addr;
    return "";
}

static void host_path(HostFs *fs, const char *p, char *out, size_t n) {
    snprintf(out, n, "%s%s%s", fs->root, p[0] == '/' ? "" : "/", p);
}

static uint32_t errno_result(void) {
    if (errno == ENOENT || errno == ENOTDIR) return FS_PATH_NOT_FOUND;
    if (errno == EEXIST) return FS_PATH_EXISTS;
    if (errno == ENOTEMPTY) return FS_NOT_EMPTY;
    rt_boot_trace("boot.fs host_error errno=%d (%s)", errno, strerror(errno));  // (the PS5's only log)
    return MAKE_RESULT(2, 4000);
}

static void file(Service *s, IpcReq *req, IpcResp *resp) {
    HostFile *f = s->state;
    switch (req->cmd) {
    case 0: {  // Read(option, offset, size) -> B
        int64_t off = IN(int64_t, 8), size = IN(int64_t, 16);
        IpcBuf *b = out_buf(req, 0);
        if ((uint64_t)size > b->size) size = (int64_t)b->size;
        ssize_t n = pread(f->fd, (void *)(uintptr_t)b->addr, (size_t)size, off);
        if (ENV("LARECOMP_LOG_SAVE"))
            LOG("[save] read %s off %lld size %lld -> guest %llx\n", f->path, (long long)off, (long long)size, (unsigned long long)b->addr);
        OUT(int64_t, 0) = n < 0 ? 0 : n;
        resp_size(resp, 8);
        break;
    }
    case 1: {  // Write(option, offset, size) <- A
        int64_t off = IN(int64_t, 8), size = IN(int64_t, 16);
        IpcBuf *a = in_buf(req, 0);
        if (strstr(f->path, "savedata"))
            LOG("[save] write %s off %lld size %lld <- guest %llx\n", f->path, (long long)off, (long long)size, (unsigned long long)a->addr);
        if (pwrite(f->fd, (void *)(uintptr_t)a->addr, (size_t)size, off) < 0) resp->result = errno_result();
        else if (strstr(f->path, "savedata")) {
            extern void flags_ext_save_written(const char *path, uint64_t addr, int64_t off, int64_t size);
            flags_ext_save_written(f->path, a->addr, off, size);
        }
        break;
    }
    case 2: fsync(f->fd); break;
    case 3: if (ftruncate(f->fd, IN(int64_t, 0))) resp->result = errno_result(); break;
    case 4: {
        struct stat sb;
        fstat(f->fd, &sb);
        OUT(int64_t, 0) = sb.st_size;
        resp_size(resp, 8);
        break;
    }
    default: LOG("[fs] IFile cmd %u (ok)\n", req->cmd);
    }
}

static void directory(Service *s, IpcReq *req, IpcResp *resp) {
    HostDir *d = s->state;
    switch (req->cmd) {
    case 0: {  // Read -> B buffer of 0x310-byte entries
        IpcBuf *b = out_buf(req, 0);
        uint8_t *out = (uint8_t *)(uintptr_t)b->addr;
        int64_t max = (int64_t)(b->size / 0x310), n = 0;
        struct dirent *e;
        while (n < max && (e = readdir(d->d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
#ifdef _WIN32  // no d_type
            char full[2048];
            struct stat es;
            snprintf(full, sizeof full, "%s/%s", d->path, e->d_name);
            bool isdir = !stat(full, &es) && S_ISDIR(es.st_mode);
#else
            bool isdir = e->d_type == DT_DIR;
#endif
            if ((isdir && !(d->mode & 1)) || (!isdir && !(d->mode & 2))) continue;
            uint8_t *ent = out + n * 0x310;
            memset(ent, 0, 0x310);
            strncpy((char *)ent, e->d_name, 0x300);
            ent[0x304] = isdir ? 0 : 1;
            if (!isdir) {
                char p[2048];
                struct stat sb;
                snprintf(p, sizeof p, "%s/%s", d->path, e->d_name);
                if (!stat(p, &sb)) *(int64_t *)(ent + 0x308) = sb.st_size;
            }
            n++;
        }
        OUT(int64_t, 0) = n;
        resp_size(resp, 8);
        break;
    }
    case 1: {  // GetEntryCount
        long pos = telldir(d->d);
        rewinddir(d->d);
        int64_t n = 0;
        struct dirent *e;
        while ((e = readdir(d->d)))
            if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n++;
        seekdir(d->d, pos);
        OUT(int64_t, 0) = n;
        resp_size(resp, 8);
        break;
    }
    }
}

static int rm_rf(const char *p, bool keep_root) {
    DIR *d = opendir(p);
    if (!d) return unlink(p);
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char c[2048];
        snprintf(c, sizeof c, "%s/%s", p, e->d_name);
        rm_rf(c, false);
    }
    closedir(d);
    return keep_root ? 0 : rmdir(p);
}

static void filesystem(Service *s, IpcReq *req, IpcResp *resp) {
    HostFs *fs = s->state;
    char p[2048], p2[2048];
    host_path(fs, in_path(req, 0), p, sizeof p);
    switch (req->cmd) {
    case 0: {  // CreateFile(option, size)
        int fd = open(p, O_CREAT | O_EXCL | O_RDWR, 0666);
        if (fd < 0) { resp->result = errno_result(); break; }
        if (ftruncate(fd, IN(int64_t, 8))) resp->result = errno_result();
        close(fd);
        break;
    }
    case 1: if (unlink(p)) resp->result = errno_result(); break;
    case 2: if (mkdir(p, 0755)) resp->result = errno_result(); break;
    case 3: if (rmdir(p)) resp->result = errno_result(); break;
    case 4: if (rm_rf(p, false)) resp->result = errno_result(); break;
    case 5: case 6:
        host_path(fs, in_path(req, 1), p2, sizeof p2);
        if (rename(p, p2)) resp->result = errno_result();
        break;
    case 7: {  // GetEntryType
        struct stat sb;
        if (stat(p, &sb)) { resp->result = FS_PATH_NOT_FOUND; break; }
        OUT(uint32_t, 0) = S_ISDIR(sb.st_mode) ? 0 : 1;
        resp_size(resp, 4);
        break;
    }
    case 8: {  // OpenFile(mode)
        uint32_t mode = IN(uint32_t, 0);
        int fd = open(p, (mode & 2) ? O_RDWR : O_RDONLY);
        if (fd < 0) { resp->result = errno_result(); break; }
        HostFile *f = calloc(1, sizeof *f);
        f->fd = fd;
        strlcpy(f->path, p, sizeof f->path);
        ipc_return_object(resp, service_new("IFile", file, f));
        break;
    }
    case 9: {  // OpenDirectory(mode)
        DIR *d = opendir(p);
        if (!d) { resp->result = errno_result(); break; }
        HostDir *hd = calloc(1, sizeof *hd);
        hd->d = d;
        hd->mode = (int)IN(uint32_t, 0);
        snprintf(hd->path, sizeof hd->path, "%s", p);
        ipc_return_object(resp, service_new("IDirectory", directory, hd));
        break;
    }
    case 10: break;  // Commit
    case 11: case 12: OUT(int64_t, 0) = 0x40000000; resp_size(resp, 8); break;
    case 13: rm_rf(p, true); break;
    case 14: memset(resp->data, 0, 0x20); resp_size(resp, 0x20); break;
    default: LOG("[fs] IFileSystem cmd %u (ok)\n", req->cmd);
    }
}

static Service *open_host_fs(const char *sub) {
    HostFs *fs = calloc(1, sizeof *fs);
    if (getenv("LARECOMP_SAVE_DIR")) g_save_dir = getenv("LARECOMP_SAVE_DIR");  // test runs use a scratch copy
    else if (mods_dir()) {  // a mod has its own save slots
        static char seed_save[600];
        snprintf(seed_save, sizeof seed_save, "%s/save", mods_dir());
        g_save_dir = seed_save;
    }
    char save_buf[1024];  // (relative to the data root: g_data_dir where the host refuses chdir, rt.h)
    const char *save = rt_data_file(save_buf, sizeof save_buf, g_save_dir);
#ifdef __PROSPERO__
    if (!strcmp(g_save_dir, "save")) {  // (the player's own saves: platform/ps5/files.h)
        save = PS5_USER_PATH("save");
        if (!ps5_user_data()) LOG("[fs] " PS5_USER_DATA " can't be written: the saves and settings are in /app0\n");
    }
#endif
    snprintf(fs->root, sizeof fs->root, "%s/%s", save, sub);
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "%s", fs->root);
    for (char *q = cmd + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(cmd, 0755); *q = '/'; }
    mkdir(cmd, 0755);
    LOG("[fs] mounted host directory %s\n", fs->root);
    rt_boot_trace("boot.fs mount %s", fs->root);
    return service_new("IFileSystem", filesystem, fs);
}

// ------------------------------------------------------------------ fsp-srv
SERVICE("fsp-srv", fsp_srv) {
    (void)s;
    switch (req->cmd) {
    case 1: break;  // SetCurrentProcess
    case 18: ipc_return_object(resp, open_host_fs("sdcard")); break;
    case 22: break;  // CreateSaveDataFileSystem
    case 51: case 53: {  // OpenSaveDataFileSystem(space, attribute)
        uint8_t type = IN(uint8_t, 0x8 + 0x18);  // attribute.type
        char sub[64];
        snprintf(sub, sizeof sub, "save_%u", type);
        ipc_return_object(resp, open_host_fs(sub));
        break;
    }
    case 200: ipc_return_object(resp, open_romfs_storage()); break;  // OpenDataStorageByCurrentProcess
    case 202: {  // OpenDataStorageByDataId(u8 storage, u64 data id) (system data archives)
        Service *d = open_data_storage(IN(uint64_t, 8));
        if (d) { ipc_return_object(resp, d); break; }
        LOG("[fs] OpenDataStorageByDataId %llx (not available: run games/<game>/sysdata.py)\n", IN(uint64_t, 8));
        if (IN(uint64_t, 8) == 0x0100000000000802ull)  // (games draw Miis with it: SMM2 stops at once without it)
            snprintf(g_fatal_hint, sizeof g_fatal_hint, "The console's Mii data (system title 0100000000000802) is missing "
                     "from the data folder's sysdata: set the game up again with your firmware and that firmware's "
                     "prod.keys (Settings > Game files).");
        resp->result = MAKE_RESULT(2, 1001);
        break;
    }
    case 1005: OUT(uint32_t, 0) = 0; resp_size(resp, 4); break;  // GetGlobalAccessLogMode
    case 1003: case 1004: case 1006: break;
    case 1011: memset(resp->data, 0, 0x10); resp_size(resp, 0x10); break;
    default: LOG("[fs] fsp-srv cmd %u (ok)\n", req->cmd);
    }
}
