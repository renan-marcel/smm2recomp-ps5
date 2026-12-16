// MAKO FG's package check (fg_mako.h): the manifest read by a small JSON reader of its own, each file's size,
// SHA-256 (mbedTLS) and, for the shaders, SPIR-V's magic number. Nothing is loaded onto the GPU.
#include "fg_mako.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mbedtls/sha256.h"

static const char *const kFiles[4] = {"model/weights.bin", "model/ops.spv", "model/transport.spv", "model/mixture.spv"};

// ---- a small JSON reader: the whole document as nodes in one array
typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct {
    JType type;
    const char *s;     // J_STR: its text in the document (unescaped in place), J_NUM: its digits
    int len;
    int first, next;   // first child (arrays, objects), next sibling; -1 none
    int key;           // in an object: the node of its key (a J_STR)
} JNode;
typedef struct {
    char *p, *end;
    JNode n[512];
    int count;
    bool bad;
} Json;

static void ws(Json *j) {
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) j->p++;
}
static int node(Json *j, JType t) {
    if (j->count >= (int)(sizeof j->n / sizeof j->n[0])) return j->bad = true, -1;
    JNode *n = &j->n[j->count];
    memset(n, 0, sizeof *n);
    n->type = t, n->first = n->next = n->key = -1;
    return j->count++;
}
static int value(Json *j, int depth);
static int string(Json *j) {
    if (j->p >= j->end || *j->p != '"') return j->bad = true, -1;
    int at = node(j, J_STR);
    if (at < 0) return -1;
    char *out = ++j->p, *start = out;
    while (j->p < j->end && *j->p != '"') {
        char c = *j->p++;
        if (c == '\\' && j->p < j->end) {
            c = *j->p++;
            c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
            if (c == 'u') return j->bad = true, -1;  // (no \u in a manifest of paths and hex)
        }
        *out++ = c;
    }
    if (j->p >= j->end) return j->bad = true, -1;
    j->p++;
    j->n[at].s = start, j->n[at].len = (int)(out - start);
    return at;
}
static int value(Json *j, int depth) {
    ws(j);
    if (j->p >= j->end || depth > 16) return j->bad = true, -1;
    char c = *j->p;
    if (c == '"') return string(j);
    if (c == '{' || c == '[') {
        int at = node(j, c == '{' ? J_OBJ : J_ARR), last = -1;
        if (at < 0) return -1;
        j->p++;
        ws(j);
        if (j->p < j->end && *j->p == (c == '{' ? '}' : ']')) return j->p++, at;
        for (;;) {
            int key = -1;
            if (c == '{') {
                ws(j);
                key = string(j);
                ws(j);
                if (key < 0 || j->p >= j->end || *j->p++ != ':') return j->bad = true, -1;
            }
            int v = value(j, depth + 1);
            if (v < 0) return -1;
            j->n[v].key = key;
            if (last < 0) j->n[at].first = v;
            else j->n[last].next = v;
            last = v;
            ws(j);
            if (j->p >= j->end) return j->bad = true, -1;
            if (*j->p == ',') { j->p++; continue; }
            if (*j->p == (c == '{' ? '}' : ']')) return j->p++, at;
            return j->bad = true, -1;
        }
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        int at = node(j, J_NUM);
        if (at < 0) return -1;
        j->n[at].s = j->p;
        while (j->p < j->end && strchr("+-0123456789.eE", *j->p)) j->p++;
        j->n[at].len = (int)(j->p - j->n[at].s);
        return at;
    }
    static const struct { const char *w; JType t; } words[] = {{"true", J_BOOL}, {"false", J_BOOL}, {"null", J_NULL}};
    for (int i = 0; i < 3; i++) {
        size_t n = strlen(words[i].w);
        if ((size_t)(j->end - j->p) >= n && !memcmp(j->p, words[i].w, n)) return j->p += n, node(j, words[i].t);
    }
    return j->bad = true, -1;
}
static bool is(const Json *j, int n, const char *s) {
    return n >= 0 && j->n[n].type == J_STR && j->n[n].len == (int)strlen(s) && !memcmp(j->n[n].s, s, j->n[n].len);
}
static int member(const Json *j, int obj, const char *key) {
    if (obj < 0 || j->n[obj].type != J_OBJ) return -1;
    for (int c = j->n[obj].first; c >= 0; c = j->n[c].next)
        if (is(j, j->n[c].key, key)) return c;
    return -1;
}
static void text(const Json *j, int n, char *out, size_t size) {
    int len = n >= 0 && (j->n[n].type == J_STR || j->n[n].type == J_NUM) ? j->n[n].len : 0;
    if ((size_t)len >= size) len = (int)size - 1;
    if (len) memcpy(out, j->n[n].s, len);
    out[len] = 0;
}

// ---- the package
static bool fail(MakoPackage *out, const char *fmt, const char *a, const char *b) {
    snprintf(out->why, sizeof out->why, fmt, a, b);
    out->ok = false;
    return false;
}

static char *read_small(const char *path, size_t max, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *d = malloc(max + 1);
    *n = d ? fread(d, 1, max + 1, f) : 0;
    fclose(f);
    if (d && *n > max) free(d), d = NULL;
    return d;
}

// A manifest path: relative, inside the package
static bool path_ok(const char *p) {
    if (!*p || p[0] == '/' || p[0] == '\\' || strchr(p, ':')) return false;
    for (const char *s = p; *s;) {
        const char *e = s + strcspn(s, "/\\");
        if (e - s == 2 && s[0] == '.' && s[1] == '.') return false;
        s = *e ? e + 1 : e;
    }
    return true;
}

// The file's size and SHA-256 (hex), reading at most MAKO_MAX_FILE + 1 bytes; its first word in magic
static bool digest(const char *path, uint64_t *size, char hex[65], uint32_t *magic) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    static unsigned char buf[1 << 16];
    size_t n;
    *size = 0, *magic = 0;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0 && *size <= MAKO_MAX_FILE) {
        if (!*size && n >= 4) *magic = (uint32_t)buf[0] | (uint32_t)buf[1] << 8 | (uint32_t)buf[2] << 16 | (uint32_t)buf[3] << 24;
        mbedtls_sha256_update(&c, buf, n);
        *size += n;
    }
    fclose(f);
    unsigned char h[32];
    mbedtls_sha256_finish(&c, h);
    mbedtls_sha256_free(&c);
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", h[i]);
    return true;
}

bool mako_validate(const char *root, MakoPackage *out) {
    memset(out, 0, sizeof *out);
    char path[512];
    snprintf(path, sizeof path, "%s/MANIFEST.json", root);
    size_t n = 0;
    char *doc = read_small(path, 1 << 20, &n);
    if (!doc) return fail(out, "MAKO FG package not found in %s%s", root, "");
    Json *j = calloc(1, sizeof *j);
    j->p = doc, j->end = doc + n;
    int top = value(j, 0);
    bool ok = false;
    if (j->bad || top < 0 || j->n[top].type != J_OBJ) {
        fail(out, "MANIFEST.json: not JSON%s%s", "", "");
        goto done;
    }
    int ver = member(j, top, "version"), files = member(j, top, "files");
    if (ver < 0 || (j->n[ver].type != J_STR && j->n[ver].type != J_NUM)) {
        fail(out, "MANIFEST.json: no version%s%s", "", "");
        goto done;
    }
    if (files < 0 || (j->n[files].type != J_OBJ && j->n[files].type != J_ARR)) {
        fail(out, "MANIFEST.json: no files%s%s", "", "");
        goto done;
    }
    text(j, ver, out->version, sizeof out->version);
    // every entry: its path inside the package; the four ours, with their sha256 and size
    int entry[4] = {-1, -1, -1, -1};
    for (int e = j->n[files].first; e >= 0; e = j->n[e].next) {
        char name[256];
        text(j, j->n[files].type == J_OBJ ? j->n[e].key : member(j, e, "path"), name, sizeof name);
        if (!path_ok(name)) {
            fail(out, "%s: a path outside the package%s", name, "");
            goto done;
        }
        for (int i = 0; i < 4; i++)
            if (!strcmp(name, kFiles[i])) entry[i] = e;
    }
    for (int i = 0; i < 4; i++) {
        if (entry[i] < 0) {
            fail(out, "%s: not in the manifest%s", kFiles[i], "");
            goto done;
        }
        char want_hex[80], want_size[32], hex[65];
        text(j, member(j, entry[i], "sha256"), want_hex, sizeof want_hex);
        text(j, member(j, entry[i], "size"), want_size, sizeof want_size);
        if (strlen(want_hex) != 64 || !want_size[0]) {
            fail(out, "%s: no sha256 or size in the manifest%s", kFiles[i], "");
            goto done;
        }
        uint64_t want = strtoull(want_size, NULL, 10), size;
        uint32_t magic;
        snprintf(path, sizeof path, "%s/%s", root, kFiles[i]);
        if (!digest(path, &size, hex, &magic)) {
            fail(out, "%s: missing%s", kFiles[i], "");
            goto done;
        }
        if (size > MAKO_MAX_FILE) {
            fail(out, "%s: over 64 MiB%s", kFiles[i], "");
            goto done;
        }
        if (size != want) {
            char sz[96];
            snprintf(sz, sizeof sz, " (%llu bytes, the manifest says %llu)", (unsigned long long)size, (unsigned long long)want);
            fail(out, "%s: wrong size%s", kFiles[i], sz);
            goto done;
        }
        for (char *h = want_hex; *h; h++) *h = (char)(*h >= 'A' && *h <= 'F' ? *h - 'A' + 'a' : *h);
        if (strcmp(hex, want_hex)) {
            fail(out, "%s: SHA-256 differs from the manifest's (another version, or damaged)%s", kFiles[i], "");
            goto done;
        }
        if (i > 0 && magic != 0x07230203u) {
            fail(out, "%s: not SPIR-V (no 0x07230203 at its start)%s", kFiles[i], "");
            goto done;
        }
        out->sizes[i] = size;
    }
    out->ok = ok = true;
done:
    free(j);
    free(doc);
    return ok;
}
