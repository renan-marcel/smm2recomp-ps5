// The pipeline preparation's file formats (runtime/nvn/vulkan/pipeline_catalog.c) on synthetic data: no game files,
// no GPU. make test-pipeline-catalog
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <pthread.h>
#endif

#include "../runtime/nvn/vulkan/pipeline_catalog.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char dir[512], cat[600], progs[600], vkc[600];

static PcatRecipe recipe(uint32_t kind, uint32_t frame, uint64_t h0, uint64_t h1, const char *state) {
    PcatRecipe r = {0};
    r.kind = kind, r.first_frame = frame;
    r.code_hash[0] = h0, r.code_len[0] = 64;
    if (h1) r.code_hash[1] = h1, r.code_len[1] = 128;
    r.state = (const uint8_t *)state, r.state_len = (uint32_t)strlen(state);
    return r;
}

typedef struct { int n; uint32_t frames[16]; uint64_t ids[16]; } Seen;
static void seen(const PcatRecipe *r, void *ud) {
    Seen *s = ud;
    if (s->n < 16) s->frames[s->n] = r->first_frame, s->ids[s->n] = r->id;
    s->n++;
}

static long file_size(const char *p) {
    struct stat sb;
    return stat(p, &sb) == 0 ? (long)sb.st_size : -1;
}

static void flip_byte(const char *p, long off) {
    FILE *f = fopen(p, "r+b");
    fseek(f, off, SEEK_SET);
    int c = fgetc(f);
    fseek(f, off, SEEK_SET);
    fputc(c ^ 0x5A, f);
    fclose(f);
}

static void cut(const char *p, long size) {
    FILE *f = fopen(p, "rb");
    char *b = malloc((size_t)size);
    fread(b, 1, (size_t)size, f);
    fclose(f);
    f = fopen(p, "wb");
    fwrite(b, 1, (size_t)size, f);
    fclose(f);
    free(b);
}

static void test_catalog(void) {
    remove(cat);
    PcatWriter *w = pcat_writer_open(cat);
    CHECK(w != NULL);
    PcatRecipe a = recipe(PCAT_GRAPHICS, 3, 0x11, 0x22, "state-a"), b = recipe(PCAT_GRAPHICS, 5, 0x11, 0x33, "state-b"),
               c = recipe(PCAT_COMPUTE, 9, 0x44, 0, "cs-local-8-8-1");
    CHECK(pcat_writer_add(w, &a));
    CHECK(pcat_writer_add(w, &b));
    CHECK(pcat_writer_add(w, &c));
    PcatRecipe a_later = a;
    a_later.first_frame = 400;  // the same recipe seen again later: not a new one
    CHECK(!pcat_writer_add(w, &a_later));
    PcatRecipe bad = recipe(9, 1, 0x55, 0x66, "x");
    CHECK(!pcat_writer_add(w, &bad));  // unknown kind
    PcatRecipe nofs = recipe(PCAT_GRAPHICS, 1, 0x55, 0, "x");
    CHECK(!pcat_writer_add(w, &nofs));  // graphics without a fragment stage
    CHECK(pcat_writer_count(w) == 3);
    pcat_writer_close(w);

    Seen s = {0};
    long skipped = -1;
    CHECK(pcat_read(cat, seen, &s, &skipped) == 3);
    CHECK(skipped == 0);
    CHECK(s.n == 3 && s.frames[0] == 3 && s.frames[1] == 5 && s.frames[2] == 9);
    CHECK(s.ids[0] != s.ids[1] && s.ids[1] != s.ids[2]);

    // reopened: the recipes already written are known
    w = pcat_writer_open(cat);
    CHECK(pcat_writer_count(w) == 3);
    CHECK(!pcat_writer_add(w, &b));
    pcat_writer_close(w);

    // a cut tail (stopped mid-write): the whole records stay, the next append goes where the cut one began
    long whole = file_size(cat);
    w = pcat_writer_open(cat);
    PcatRecipe d = recipe(PCAT_GRAPHICS, 12, 0x77, 0x88, "state-d");
    CHECK(pcat_writer_add(w, &d));
    pcat_writer_close(w);
    cut(cat, file_size(cat) - 5);
    s = (Seen){0};
    CHECK(pcat_read(cat, seen, &s, NULL) == 3);
    w = pcat_writer_open(cat);
    CHECK(file_size(cat) == whole);
    CHECK(pcat_writer_add(w, &d));
    pcat_writer_close(w);
    s = (Seen){0};
    CHECK(pcat_read(cat, seen, &s, NULL) == 4 && s.frames[3] == 12);

    // a damaged record is thrown away alone
    flip_byte(cat, 16 + 16 + 8);  // inside the first record's body
    s = (Seen){0};
    skipped = 0;
    CHECK(pcat_read(cat, seen, &s, &skipped) == 3);
    CHECK(skipped == 1 && s.frames[0] == 5);

    // another format version: not read; the writer sets it aside and starts over
    FILE *f = fopen(cat, "r+b");
    fseek(f, 4, SEEK_SET);
    unsigned char v = 99;
    fwrite(&v, 1, 1, f);
    fclose(f);
    CHECK(pcat_read(cat, NULL, NULL, NULL) == -1);
    w = pcat_writer_open(cat);
    CHECK(w && pcat_writer_count(w) == 0);
    pcat_writer_close(w);
    char old[700];
    snprintf(old, sizeof old, "%s.old", cat);
    CHECK(file_size(old) > 0);
    CHECK(pcat_read(cat, NULL, NULL, NULL) == 0);
    remove(old);
    remove(cat);
    CHECK(pcat_read(cat, NULL, NULL, NULL) == -1);  // missing
}

static void test_programs(void) {
    pcat_mkdirs(progs);
    uint8_t code[256];
    for (int i = 0; i < 256; i++) code[i] = (uint8_t)(i * 7 + 3);
    uint64_t h = pcat_hash(code, sizeof code);
    CHECK(!pcat_program_put(progs, h ^ 1, code, sizeof code));  // the name must be the content's hash
    CHECK(pcat_program_put(progs, h, code, sizeof code));
    CHECK(pcat_program_has(progs, h));
    CHECK(pcat_program_put(progs, h, code, sizeof code));  // written once, fine again
    size_t n = 0;
    uint8_t *back = pcat_program_get(progs, h, &n);
    CHECK(back && n == sizeof code && !memcmp(back, code, n));
    free(back);
    char p[700];
    snprintf(p, sizeof p, "%s/%016llx.bin", progs, (unsigned long long)h);
    flip_byte(p, 10);
    CHECK(pcat_program_get(progs, h, &n) == NULL);  // damaged: not used
    remove(p);
    CHECK(!pcat_program_has(progs, h));
}

// a blob that looks like a driver's: VkPipelineCacheHeaderVersionOne, then data
static uint8_t *fake_blob(const PcatDevice *d, size_t *n) {
    *n = 32 + 200;
    uint8_t *b = calloc(1, *n);
    uint32_t hs = 32, ver = 1;
    memcpy(b, &hs, 4), memcpy(b + 4, &ver, 4), memcpy(b + 8, &d->vendor_id, 4), memcpy(b + 12, &d->device_id, 4);
    memcpy(b + 16, d->uuid, 16);
    for (size_t i = 32; i < *n; i++) b[i] = (uint8_t)i;
    return b;
}

static void test_vkcache(void) {
    PcatDevice a = {0x1002, 0x13fe, 0x6802000, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}};
    PcatDevice b = a;
    b.uuid[0] ^= 0xFF;  // another driver build
    PcatDevice c = a;
    c.driver_version++;
    char name[128];
    pcat_device_dir(&a, name, sizeof name);
    CHECK(!strcmp(name, "1002-13fe-06802000-0102030405060708090a0b0c0d0e0f10"));

    size_t n;
    uint8_t *blob = fake_blob(&a, &n);
    remove(vkc);
    size_t got = 0;
    CHECK(pcat_vkcache_read(vkc, &a, &got) == NULL);  // missing: start empty
    CHECK(pcat_vkcache_write(vkc, &a, blob, n));
    uint8_t *back = pcat_vkcache_read(vkc, &a, &got);
    CHECK(back && got == n && !memcmp(back, blob, n));
    free(back);
    CHECK(pcat_vkcache_read(vkc, &b, &got) == NULL);  // other UUID
    CHECK(pcat_vkcache_read(vkc, &c, &got) == NULL);  // other driver version

    long whole = file_size(vkc);
    CHECK(!pcat_vkcache_write(vkc, &a, blob, 0));  // a failed save keeps the old file
    CHECK(file_size(vkc) == whole);

    // a blob whose Vulkan header names another device, behind a header that matches: refused
    uint8_t *other = fake_blob(&b, &n);
    CHECK(pcat_vkcache_write(vkc, &a, other, n));
    CHECK(pcat_vkcache_read(vkc, &a, &got) == NULL);
    free(other);

    CHECK(pcat_vkcache_write(vkc, &a, blob, n));
    cut(vkc, whole - 7);
    CHECK(pcat_vkcache_read(vkc, &a, &got) == NULL);  // cut
    CHECK(pcat_vkcache_write(vkc, &a, blob, n));
    flip_byte(vkc, whole - 3);
    CHECK(pcat_vkcache_read(vkc, &a, &got) == NULL);  // damaged
    uint64_t generation = 0;
    CHECK(pcat_vkcache_write_generation(vkc, &a, blob, n, 12345));
    back = pcat_vkcache_read_generation(vkc, &a, &got, &generation);
    CHECK(back && generation == 12345 && got == n && !memcmp(back, blob, n));
    free(back);
    CHECK(pcat_vkcache_read_generation(vkc, &b, &got, &generation) == NULL && !generation);
    remove(vkc);
    free(blob);
}

#ifndef _WIN32
static void *read_spirv_concurrently(void *arg) {
    PcatSpv *spv = arg;
    for (unsigned i = 0; i < 1000; i++) {
        size_t words = 0;
        uint32_t *code = pcat_spv_load(spv, 7 + i % 2, &words);
        bool ok = code && words == 6 && code[3] == 1 + i % 2;
        free(code);
        if (!ok) return arg;
    }
    return NULL;
}

static void test_spirv_archive(void) {
    char path[700];
    snprintf(path, sizeof path, "%s/cache_smm2.bin", dir);
    remove(path);
    const uint32_t a[] = {0x07230203, 0x10300, 0, 1, 0, 0x00010038};
    const uint32_t b[] = {0x07230203, 0x10300, 0, 2, 0, 0x00010038};
    const size_t n = sizeof a / sizeof a[0];
    PcatSpv *spv = pcat_spv_open(path);
    CHECK(spv && !pcat_spv_has(spv, 7));
    CHECK(pcat_spv_store(spv, 7, a, n));
    long first = file_size(path);
    CHECK(pcat_spv_store(spv, 7, a, n) && file_size(path) == first);
    CHECK(pcat_spv_store(spv, 8, b, n) && pcat_spv_sync(spv));
    long whole = file_size(path);
    pcat_spv_close(spv);

    cut(path, whole - 2);
    spv = pcat_spv_open(path);
    CHECK(spv && pcat_spv_has(spv, 7) && !pcat_spv_has(spv, 8));
    CHECK(file_size(path) == first && pcat_spv_store(spv, 8, b, n));
    size_t words = 0;
    uint32_t *code = pcat_spv_load(spv, 8, &words);
    CHECK(code && words == n && !memcmp(code, b, sizeof b));
    free(code);
    pcat_spv_close(spv);

    flip_byte(path, first - 1);
    spv = pcat_spv_open(path);
    CHECK(pcat_spv_load(spv, 7, &words) == NULL && !pcat_spv_has(spv, 7));
    CHECK(pcat_spv_has(spv, 8) && pcat_spv_store(spv, 7, a, n));
    pcat_spv_close(spv);
    spv = pcat_spv_open(path);
    code = pcat_spv_load(spv, 7, &words);
    CHECK(code && words == n && !memcmp(code, a, sizeof a));
    free(code);
    size_t large_words = 128 * 1024;
    uint32_t *large = calloc(large_words, sizeof *large);
    CHECK(large != NULL);
    if (large) {
        large[0] = a[0];
        CHECK(pcat_spv_store(spv, 9, large, large_words));
        free(large);
    }
    pthread_t readers[4];
    unsigned started = 0;
    while (started < 4 && pthread_create(&readers[started], NULL, read_spirv_concurrently, spv) == 0) started++;
    CHECK(started == 4);
    for (uint64_t key = 10; key < 300; key++) CHECK(pcat_spv_store(spv, key, a, n));
    for (unsigned i = 0; i < started; i++) {
        void *failed = NULL;
        CHECK(pthread_join(readers[i], &failed) == 0 && failed == NULL);
    }
    pcat_spv_close(spv);
    spv = pcat_spv_open(path);
    CHECK(pcat_spv_has(spv, 9) && pcat_spv_has(spv, 299));
    pcat_spv_close(spv);
    remove(path);
}
#endif

int main(void) {
    const char *t = getenv("TMPDIR");
    snprintf(dir, sizeof dir, "%s/pcat-test", t && *t ? t : "build");
    pcat_mkdirs(dir);
    snprintf(cat, sizeof cat, "%s/observed.bin", dir);
    snprintf(progs, sizeof progs, "%s/programs", dir);
    snprintf(vkc, sizeof vkc, "%s/pipelines.vkcache", dir);
    test_catalog();
    test_programs();
    test_vkcache();
#ifndef _WIN32
    test_spirv_archive();
#endif
    if (fails) { printf("%d failed\n", fails); return 1; }
    printf("pipeline catalog: all checks passed\n");
    return 0;
}
