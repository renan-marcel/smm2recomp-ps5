// NSO loading, relocation, and symbol resolution.
#include <stdlib.h>
#include <errno.h>
#include <string.h>

#include "rt.h"

#ifdef __PROSPERO__
bool plat_guest_range_committed(uint64_t addr, uint64_t size);
int plat_guest_commit_error(uint64_t *failed_addr, int32_t *kernel_rc);
#endif

Module g_modules[4];
int g_nmodules;
#define MAX_UNIMPLEMENTED_IMPORTS 4096
static const char *unimplemented_imports[MAX_UNIMPLEMENTED_IMPORTS];
static size_t unimplemented_import_count;

size_t loader_unimplemented_import_count(void) { return unimplemented_import_count; }
const char *loader_unimplemented_import(size_t index) {
    return index < unimplemented_import_count ? unimplemented_imports[index] : NULL;
}

static void record_unimplemented_import(uint64_t addr) {
    const char *name = hle_name_of(addr);
    if (!name || hle_is_implemented(addr)) return;
    for (size_t i = 0; i < unimplemented_import_count; i++)
        if (!strcmp(unimplemented_imports[i], name)) return;
    if (unimplemented_import_count < MAX_UNIMPLEMENTED_IMPORTS)
        unimplemented_imports[unimplemented_import_count++] = name;
}

enum { DT_NULL = 0, DT_PLTRELSZ = 2, DT_HASH = 4, DT_STRTAB = 5, DT_SYMTAB = 6, DT_RELA = 7, DT_RELASZ = 8,
       DT_JMPREL = 23, DT_INIT_ARRAY = 25, DT_FINI_ARRAY = 26, DT_INIT_ARRAYSZ = 27, DT_FINI_ARRAYSZ = 28 };
enum { R_ABS64 = 257, R_GLOB_DAT = 1025, R_JUMP_SLOT = 1026, R_RELATIVE = 1027 };

typedef struct { uint32_t name; uint8_t info, other; uint16_t shndx; uint64_t value, size; } Elf64Sym;
typedef struct { uint64_t off, info; int64_t addend; } Elf64Rela;

static size_t lz4_decompress(const uint8_t *src, size_t srclen, uint8_t *dst, size_t dstlen) {
    const uint8_t *s = src, *se = src + srclen;
    uint8_t *d = dst, *de = dst + dstlen;
    while (s < se) {
        uint8_t tok = *s++;
        size_t lit = tok >> 4;
        if (lit == 15) { uint8_t b; do { b = *s++; lit += b; } while (b == 255); }
        if (d + lit > de || s + lit > se) break;
        memcpy(d, s, lit);
        d += lit; s += lit;
        if (s >= se) break;
        size_t off = s[0] | (s[1] << 8);
        s += 2;
        size_t ml = tok & 15;
        if (ml == 15) { uint8_t b; do { b = *s++; ml += b; } while (b == 255); }
        ml += 4;
        uint8_t *m = d - off;
        if (m < dst || d + ml > de) break;
        while (ml--) *d++ = *m++;
    }
    return d - dst;
}

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long end = ftell(f);
    if (end < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    *len = (size_t)end;
    uint8_t *p = malloc(*len);
    if (!p || fread(p, 1, *len, f) != *len) { free(p); fclose(f); return NULL; }
    fclose(f);
    return p;
}

static bool load_nso(Module *m, const char *path, uint64_t base, char *why, size_t why_size) {
    size_t len;
    uint8_t *raw = read_file(path, &len);
    if (!raw) {
        snprintf(why, why_size, "cannot read %s: %s", path, strerror(errno));
        return false;
    }
    if (len < 0x100 || memcmp(raw, "NSO0", 4)) {
        snprintf(why, why_size, "%s is not a valid NSO", path);
        free(raw);
        return false;
    }
    uint32_t flags = *(uint32_t *)(raw + 0xC);
    uint32_t seg[3][3];  // file_off, mem_off, size
    for (int i = 0; i < 3; i++) memcpy(seg[i], raw + 0x10 + i * 0x10, 12);
    uint32_t bss = *(uint32_t *)(raw + 0x3C);
    uint64_t size = (seg[2][1] + seg[2][2] + bss + 0x3FFF) & ~0x3FFFull;
    if (!size || base < GUEST_LO || base >= GUEST_HI || size > GUEST_HI - base) {
        snprintf(why, why_size, "%s segment range is outside guest memory", path);
        free(raw);
        return false;
    }
    uint32_t compressed[3];
    for (int i = 0; i < 3; i++) {
        memcpy(&compressed[i], raw + 0x60 + i * 4, sizeof(compressed[i]));
        if (seg[i][0] > len || compressed[i] > len - seg[i][0] ||
            seg[i][1] > size || seg[i][2] > size - seg[i][1]) {
            snprintf(why, why_size, "%s segment %d exceeds its file or guest range", path, i);
            free(raw);
            return false;
        }
    }
    plat_commit(base, size);  // inside the guest window: zero-filled, read/write
#ifdef __PROSPERO__
    if (!plat_guest_range_committed(base, size)) {
        uint64_t failed_addr = 0;
        int32_t kernel_rc = 0;
        int stage = plat_guest_commit_error(&failed_addr, &kernel_rc);
        if (stage == 1 || stage == 2) {
            snprintf(why, why_size, "%s failed at %llx (rc 0x%x; direct free %llu MiB)",
                     stage == 1 ? "direct-memory allocation" : "direct-memory map",
                     (unsigned long long)failed_addr, (unsigned)kernel_rc,
                     (unsigned long long)(plat_memory_available() >> 20));
        } else {
            snprintf(why, why_size, "cannot map guest memory for %s (%llx bytes)", path,
                     (unsigned long long)size);
        }
        free(raw);
        return false;
    }
#endif
    for (int i = 0; i < 3; i++) {
        uint8_t *dst = (uint8_t *)base + seg[i][1];
        if (flags & (1 << i)) {
            size_t got = lz4_decompress(raw + seg[i][0], compressed[i], dst, seg[i][2]);
            if (got != seg[i][2]) {
                snprintf(why, why_size, "LZ4 decode failed for %s segment %d (%zu of %u bytes)",
                         path, i, got, seg[i][2]);
                free(raw);
                return false;
            }
        } else {
            if (seg[i][2]) memcpy(dst, raw + seg[i][0], seg[i][2]);
        }
    }
    free(raw);
    m->base = base;
    m->size = size;
    m->text_off = seg[0][1]; m->text_size = seg[0][2];
    m->ro_off = seg[1][1];   m->ro_size = seg[1][2];
    m->data_off = seg[2][1]; m->data_size = seg[2][2] + bss;

    uint32_t mod0 = *(uint32_t *)(base + 4);
    uint64_t mod = base + mod0;
    m->dynamic = mod + *(int32_t *)(mod + 4);
    for (uint64_t *d = (uint64_t *)m->dynamic; d[0] != DT_NULL; d += 2) {
        switch (d[0]) {
        case DT_SYMTAB: m->symtab = base + d[1]; break;
        case DT_STRTAB: m->strtab = base + d[1]; break;
        case DT_HASH: m->nsyms = *(uint32_t *)(base + d[1] + 4); break;
        case 12: m->init = base + d[1]; break;  // DT_INIT
        case 13: m->fini = base + d[1]; break;  // DT_FINI
        case DT_INIT_ARRAY: m->init_array = base + d[1]; break;
        case DT_INIT_ARRAYSZ: m->init_array_sz = d[1]; break;
        case DT_FINI_ARRAY: m->fini_array = base + d[1]; break;
        case DT_FINI_ARRAYSZ: m->fini_array_sz = d[1]; break;
        }
    }
    LOG("loaded %-5s at %llx size %llx syms %llu\n", m->name,
        (unsigned long long)base, (unsigned long long)size, (unsigned long long)m->nsyms);
    return true;
}

static Elf64Sym *sym(Module *m, uint64_t i) { return (Elf64Sym *)m->symtab + i; }
static const char *symname(Module *m, Elf64Sym *s) { return (const char *)(m->strtab + s->name); }

uint64_t loader_find_symbol(const char *name) {
    for (int mi = 0; mi < g_nmodules; mi++) {
        Module *m = &g_modules[mi];
        for (uint64_t i = 1; i < m->nsyms; i++) {
            Elf64Sym *s = sym(m, i);
            if (s->shndx && !strcmp(symname(m, s), name)) return m->base + s->value;
        }
    }
    return 0;
}

const char *loader_symbol_at(uint64_t addr, uint64_t *offset) {
    const char *best = NULL;
    uint64_t best_addr = 0;
    for (int mi = 0; mi < g_nmodules; mi++) {
        Module *m = &g_modules[mi];
        if (addr < m->base || addr >= m->base + m->size) continue;
        for (uint64_t i = 1; i < m->nsyms; i++) {
            Elf64Sym *s = sym(m, i);
            uint64_t a = m->base + s->value;
            if (s->shndx && (s->info & 0xF) == 2 && a <= addr && a > best_addr) {
                best = symname(m, s);
                best_addr = a;
            }
        }
    }
    if (offset) *offset = addr - best_addr;
    return best;
}

// A global (or weak) definition of a symbol in a module loaded before `before` (load order: main, then the SDK); 0:
// none.
static uint64_t find_global_before(const Module *before, const char *name) {
    for (Module *m = g_modules; m < before; m++) {
        for (uint64_t i = 1; i < m->nsyms; i++) {
            Elf64Sym *s = sym(m, i);
            if (s->shndx && (s->info >> 4) != 0 && !strcmp(symname(m, s), name)) return m->base + s->value;
        }
    }
    return 0;
}

// As the console's loader (rtld) does, a default-visibility symbol is looked up in load order even when the module
// defines it itself: main's strong definitions win over the SDK's weak ones. Those are operator new / delete (and a
// few identical template copies): the SDK's allocate from its own malloc heap, the game's from its sead heaps, and an
// SDK destructor deleting an object the game allocated (nn::ngc::ProfanityFilter's, from the World Maker / Worldbot's
// map objects) has to free it there; bound to the SDK's own, CentralHeap::Free got a pointer it doesn't own.
static uint64_t resolve(Module *m, uint32_t symidx) {
    Elf64Sym *s = sym(m, symidx);
    const char *name = symname(m, s);
    if (s->shndx) {
        uint64_t a = (s->info >> 4) != 0 && (s->other & 3) == 0 ? find_global_before(m, name) : 0;
        if (a && a != m->base + s->value) LOG("[loader] %s: %s bound to an earlier module's\n", m->name, name);
        return a ? a : m->base + s->value;
    }
    HostFn impl = hle_lookup_impl(name);
    if (impl) return hle_register(name, impl);  // host implementation wins over the guest SDK's
    uint64_t a = loader_find_symbol(name);
    if (a) return a;
    if ((s->info >> 4) == 2) return 0;  // weak undefined
    return hle_register(name, NULL);
}

static bool relocate(Module *m, char *why, size_t why_size) {
    uint64_t rela = 0, relasz = 0, jmprel = 0, pltsz = 0;
    for (uint64_t *d = (uint64_t *)m->dynamic; d[0] != DT_NULL; d += 2) {
        if (d[0] == DT_RELA) rela = m->base + d[1];
        if (d[0] == DT_RELASZ) relasz = d[1];
        if (d[0] == DT_JMPREL) jmprel = m->base + d[1];
        if (d[0] == DT_PLTRELSZ) pltsz = d[1];
    }
    int unresolved = 0;
    for (int pass = 0; pass < 2; pass++) {
        Elf64Rela *r = (Elf64Rela *)(pass ? jmprel : rela);
        uint64_t n = (pass ? pltsz : relasz) / sizeof(Elf64Rela);
        for (uint64_t i = 0; i < n; i++) {
            uint64_t *where = (uint64_t *)(m->base + r[i].off);
            uint32_t type = (uint32_t)r[i].info, si = r[i].info >> 32;
            switch (type) {
            case R_RELATIVE: *where = m->base + r[i].addend; break;
            case R_ABS64:
            case R_GLOB_DAT:
            case R_JUMP_SLOT: {
                uint64_t s = resolve(m, si);
                *where = s ? s + r[i].addend : 0;
                if (s >= HLE_BASE && s < HLE_BASE + HLE_SIZE) {
                    if (!hle_is_implemented(s)) unresolved++;
                    record_unimplemented_import(s);
                }
                break;
            }
            default:
                snprintf(why, why_size, "%s has unsupported relocation type %u at index %llu",
                         m->name, type, (unsigned long long)i);
                return false;
            }
        }
    }
    LOG("relocated %-5s (%d imports bound to host stubs)\n", m->name, unresolved);
    return true;
}

bool loader_try_load(const char *exefs, char *why, size_t why_size) {
    char path[1024];
    static const struct { const char *name; uint64_t base; } mods[] = {{"main", MAIN_BASE}, {"sdk", SDK_BASE}};
    if (!why || !why_size) return false;
    why[0] = 0;
    if (g_nmodules) {
        snprintf(why, why_size, "loader already contains %d modules", g_nmodules);
        return false;
    }
    unimplemented_import_count = 0;
    for (unsigned i = 0; i < 2; i++) {
        Module *m = &g_modules[g_nmodules];
        m->name = mods[i].name;
        snprintf(path, sizeof path, "%s/%s", exefs, m->name);
        if (!load_nso(m, path, mods[i].base, why, why_size)) return false;
        g_nmodules++;
    }
    for (int i = 0; i < g_nmodules; i++)
        if (!relocate(&g_modules[i], why, why_size)) return false;
    return true;
}

void loader_load(const char *exefs) {
    char why[512];
    if (!loader_try_load(exefs, why, sizeof why)) FATAL("module load failed: %s\n", why);
}
