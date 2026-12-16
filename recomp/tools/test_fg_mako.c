// MAKO FG's package check (runtime/nvn/vulkan/fg_mako.h): made-up packages in build/mako_test, one whole and five
// broken, each broken one named with its file and its problem. Nothing here is MAKO's: the files are filler.
//
//   clang -std=gnu11 -Iruntime/nvn/vulkan -Ithird_party/mbedtls/include -Iruntime/net
//       -DMBEDTLS_USER_CONFIG_FILE='"mbedtls_user_config.h"' tools/test_fg_mako.c runtime/nvn/vulkan/fg_mako.c
//       third_party/mbedtls/library/sha256.c third_party/mbedtls/library/platform_util.c -o build/test_fg_mako.exe
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fg_mako.h"
#include "mbedtls/sha256.h"
#ifdef _WIN32
#include <direct.h>
#define mkdir_one(p) _mkdir(p)
#else
#include <sys/stat.h>
#define mkdir_one(p) mkdir(p, 0755)
#endif

static int fails;
#define CHECK(c, ...) \
    do { \
        if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
    } while (0)

static const char *names[4] = {"model/weights.bin", "model/ops.spv", "model/transport.spv", "model/mixture.spv"};

typedef struct {
    unsigned char *data[4];
    size_t size[4];
} Files;

static void filler(Files *f, int salt) {
    for (int i = 0; i < 4; i++) {
        f->size[i] = 1000 + 64 * i + salt;
        f->data[i] = malloc(f->size[i]);
        for (size_t k = 0; k < f->size[i]; k++) f->data[i][k] = (unsigned char)(k * 31 + i * 7 + salt);
        if (i) f->data[i][0] = 0x03, f->data[i][1] = 0x02, f->data[i][2] = 0x23, f->data[i][3] = 0x07;  // (SPIR-V magic, LE)
    }
}

static void hex_of(const unsigned char *d, size_t n, char out[65]) {
    unsigned char h[32];
    mbedtls_sha256(d, n, h, 0);
    for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", h[i]);
}

static void write_file(const char *path, const void *d, size_t n) {
    FILE *f = fopen(path, "wb");
    if (f) fwrite(d, 1, n, f), fclose(f);
}

// A package at build/mako_test/<name>: the files written as `files`, the manifest describing `listed` (its version
// and sizes / hashes), plus an extra manifest entry when given
static void package(const char *name, const char *version, const Files *files, const Files *listed, const char *extra) {
    char dir[256], path[512];
    mkdir_one("build"), mkdir_one("build/mako_test");
    snprintf(dir, sizeof dir, "build/mako_test/%s", name);
    mkdir_one(dir);
    snprintf(path, sizeof path, "%s/model", dir);
    mkdir_one(path);
    char manifest[4096];
    int at = snprintf(manifest, sizeof manifest, "{\n  \"version\": \"%s\",\n  \"files\": {\n", version);
    for (int i = 0; i < 4; i++) {
        char hex[65];
        hex_of(listed->data[i], listed->size[i], hex);
        at += snprintf(manifest + at, sizeof manifest - at, "    \"%s\": {\"sha256\": \"%s\", \"size\": %zu}%s\n", names[i], hex,
                       listed->size[i], i < 3 || extra ? "," : "");
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        write_file(path, files->data[i], files->size[i]);
    }
    if (extra) at += snprintf(manifest + at, sizeof manifest - at, "    %s\n", extra);
    snprintf(manifest + at, sizeof manifest - at, "  }\n}\n");
    snprintf(path, sizeof path, "%s/MANIFEST.json", dir);
    write_file(path, manifest, strlen(manifest));
}

static MakoPackage check(const char *name) {
    char dir[256];
    snprintf(dir, sizeof dir, "build/mako_test/%s", name);
    MakoPackage p;
    memset(&p, 0x5a, sizeof p);
    mako_validate(dir, &p);
    printf("%-10s ok %d  %s\n", name, (int)p.ok, p.ok ? p.version : p.why);
    return p;
}

int main(void) {
    Files v130, v120;
    filler(&v130, 0), filler(&v120, 5);

    // whole
    package("valid", "1.30", &v130, &v130, NULL);
    MakoPackage p = check("valid");
    CHECK(p.ok && !strcmp(p.version, "1.30"), "a whole package: ok, V1.30");
    CHECK(p.sizes[0] == v130.size[0] && p.sizes[3] == v130.size[3], "its sizes");

    // truncated: weights.bin shorter than the manifest says
    Files cut = v130;
    cut.size[0] -= 100;
    package("truncated", "1.30", &cut, &v130, NULL);
    p = check("truncated");
    CHECK(!p.ok && strstr(p.why, "model/weights.bin") && strstr(p.why, "size"), "truncated: the file and its size");

    // a wrong hash: ops.spv of the right size, other bytes
    Files bad = v130;
    bad.data[1] = malloc(v130.size[1]);
    memcpy(bad.data[1], v130.data[1], v130.size[1]);
    bad.data[1][500] ^= 0xff;
    package("hash", "1.30", &bad, &v130, NULL);
    p = check("hash");
    CHECK(!p.ok && strstr(p.why, "model/ops.spv") && strstr(p.why, "SHA-256"), "a wrong hash: the file and SHA-256");

    // a mixed version: the V1.30 manifest, transport.spv from another version
    Files mixed = v130;
    mixed.data[2] = v120.data[2], mixed.size[2] = v120.size[2];
    package("mixed", "1.30", &mixed, &v130, NULL);
    p = check("mixed");
    CHECK(!p.ok && strstr(p.why, "model/transport.spv"), "a mixed version: the file that is not V1.30's");

    // a path out of the package
    package("dotdot", "1.30", &v130, &v130, "\"../x\": {\"sha256\": \"00\", \"size\": 1}");
    p = check("dotdot");
    CHECK(!p.ok && strstr(p.why, "../x"), "a path out of the package: named");
    package("absolute", "1.30", &v130, &v130, "\"/etc/x\": {\"sha256\": \"00\", \"size\": 1}");
    p = check("absolute");
    CHECK(!p.ok && strstr(p.why, "/etc/x"), "an absolute path: named");

    // a .spv without SPIR-V's magic number (its manifest entry true to it)
    Files nomagic = v130;
    nomagic.data[3] = malloc(v130.size[3]);
    memcpy(nomagic.data[3], v130.data[3], v130.size[3]);
    nomagic.data[3][0] = 0;
    package("nomagic", "1.30", &nomagic, &nomagic, NULL);
    p = check("nomagic");
    CHECK(!p.ok && strstr(p.why, "model/mixture.spv") && strstr(p.why, "SPIR-V"), "no magic: the file and SPIR-V");

    // no package at all; a manifest that is not JSON
    p = check("absent");
    CHECK(!p.ok && strstr(p.why, "not found"), "no package: not found");
    package("notjson", "1.30", &v130, &v130, NULL);
    write_file("build/mako_test/notjson/MANIFEST.json", "{\"version\": ", 12);
    p = check("notjson");
    CHECK(!p.ok && strstr(p.why, "MANIFEST.json"), "a broken manifest: named");

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
