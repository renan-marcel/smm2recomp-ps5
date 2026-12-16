// The external frame generators' facade (runtime/nvn/vulkan/fg_ext.h) on the PC's GPU. Plan
// docs/superpowers/plans/2026-12-16-ps5-framegen.md, task 5 (and the generators' cases, tasks 6-8).
//
//   clang++ -std=c++20 -DFGX_TESTING -Iruntime/nvn/vulkan -Iruntime/nvn -I.local/deps/volk
//       -I.local/ps5-build-20261208/radv-release/include tools/test_fg_ext.cpp runtime/nvn/vulkan/fg_ext.cpp
//       -x c .local/deps/volk/volk.c -o build/test_fg_ext.exe
//
// Without a Vulkan device: "skipped: no Vulkan device", exit 0.
#include "fg_ext.h"
#include "framegen_by.h"
#include "fg_test_vk.h"

static int fails;
#define CHECK(c, ...) \
    do { \
        if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
    } while (0)

static FgxImage fgx_of(const TImg &im, uint64_t seq) {
    FgxImage f = {};
    f.image = im.image, f.view = im.view, f.format = VK_FORMAT_R8G8B8A8_UNORM, f.w = im.w, f.h = im.h;
    f.usage = im.usage, f.layout = im.layout, f.seq = seq;
    return f;
}

struct Scene {
    TImg a, b, out;  // a: the last real frame, b: this one, out: the in-between frame
    std::vector<uint8_t> pa, pb;
};
static Scene scene(TVk &v, uint32_t w, uint32_t h, int dx, int dy) {
    Scene s;
    s.pa = tscene(w, h, 0, 0), s.pb = tscene(w, h, dx, dy);
    s.a = tvk_image(v, w, h), s.b = tvk_image(v, w, h), s.out = tvk_image(v, w, h);
    tvk_upload(v, s.a, s.pa.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    tvk_upload(v, s.b, s.pb.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    std::vector<uint8_t> black((size_t)w * h * 4, 0);
    tvk_upload(v, s.out, black.data(), VK_IMAGE_LAYOUT_GENERAL);
    return s;
}
static void scene_free(TVk &v, Scene &s) { tvk_free(v, s.a), tvk_free(v, s.b), tvk_free(v, s.out); }

// One in-between frame of `by` at t, recorded and waited for; out's pixels (empty when not READY)
static FgxStatus generate(TVk &v, int by, Scene &s, float t, uint32_t slot, std::vector<uint8_t> *px, char *why, size_t n) {
    FgxImage p = fgx_of(s.a, 1), c = fgx_of(s.b, 2), o = fgx_of(s.out, 0);
    VkCommandBuffer cb = tvk_begin(v);
    FgxStatus st = fgx_record(by, cb, slot, &p, &c, t, &o, why, n);
    tvk_submit(v);
    if (st == FGX_READY && px) *px = tvk_read(v, s.out);
    return st;
}

static void set_env(const char *k, const char *val) {
#ifdef _WIN32
    _putenv_s(k, val ? val : "");
#else
    if (val) setenv(k, val, 1); else unsetenv(k);
#endif
}

// A generator's in-between frame lies halfway: 16 px right gives 6..10, down the same, 16 px left -10..-6, a still
// picture 0 +- 1 (task 6-8's rule)
static void check_motion(TVk &v, FgxDevice &d, int by) {
    static const struct { int dx, dy; } cases[] = {{16, 0}, {0, 16}, {-16, 0}, {0, 0}};
    const char *name = fg_by_name(by);
    char why[256];
    uint32_t slot = 0;
    for (auto c : cases) {
        Scene s = scene(v, 256, 256, c.dx, c.dy);
        why[0] = 0;
        FgxStatus st = fgx_prepare(by, &d, 256, 256, why, sizeof why);
        CHECK(st == FGX_READY, "%s: ready (%s)", name, why);
        if (st != FGX_READY) { scene_free(v, s); return; }
        fgx_reset(by);
        std::vector<uint8_t> o;
        st = generate(v, by, s, 0.5f, slot++ % FGX_SLOTS, &o, why, sizeof why);
        CHECK(st == FGX_READY, "%s: recorded (%s)", name, why);
        if (st == FGX_READY) {
            int sx = measure_shift_x(o.data(), s.pa.data(), 256, 256), sy = measure_shift_y(o.data(), s.pa.data(), 256, 256);
            if (c.dx > 0) CHECK(sx >= 6 && sx <= 10, "%s: 16 px right, halfway %d", name, sx);
            if (c.dx < 0) CHECK(sx >= -10 && sx <= -6, "%s: 16 px left, halfway %d", name, sx);
            if (c.dy > 0) CHECK(sy >= 6 && sy <= 10, "%s: 16 px down, halfway %d", name, sy);
            if (!c.dx && !c.dy) CHECK(abs(sx) <= 1 && abs(sy) <= 1, "%s: still, %d %d", name, sx, sy);
            printf("%s: (%d, %d) -> (%d, %d), %.1f from the middle picture\n", name, c.dx, c.dy, sx, sy,
                   tmad(o.data(), tscene(256, 256, c.dx / 2, c.dy / 2).data(), 256 * 256));
        }
        scene_free(v, s);
    }
}

static FgxDevice fgx_dev(TVk &v) {
    FgxDevice d = {};
    d.inst = v.inst, d.phys = v.phys, d.dev = v.dev, d.qfam = v.qfam, d.gipa = vkGetInstanceProcAddr;
    d.storage_ext_formats = v.storage_ext;
    return d;
}

int main() {
    // ---- the shift measure itself (the generators' cases rely on it)
    {
        const int W = 256, H = 256;
        std::vector<uint8_t> a = tscene(W, H, 0, 0), r = tscene(W, H, 16, 0), d = tscene(W, H, 0, 16), l = tscene(W, H, -8, 0);
        CHECK(measure_shift_x(a.data(), a.data(), W, H) == 0, "a against itself: 0");
        CHECK(measure_shift_x(r.data(), a.data(), W, H) == 16, "16 px right: %d", measure_shift_x(r.data(), a.data(), W, H));
        CHECK(measure_shift_x(l.data(), a.data(), W, H) == -8, "8 px left: %d", measure_shift_x(l.data(), a.data(), W, H));
        CHECK(measure_shift_y(d.data(), a.data(), W, H) == 16, "16 px down: %d", measure_shift_y(d.data(), a.data(), W, H));
        CHECK(measure_shift_y(a.data(), a.data(), W, H) == 0, "a against itself, down: 0");
    }

    TVk v;
    if (!tvk_open(v)) {
        printf(fails ? "%d FAILED\n" : "skipped: no Vulkan device\n", fails);
        return fails != 0;
    }
    printf("device: %s\n", v.name);
    FgxDevice d = fgx_dev(v);
    char why[256];

    // ---- what is compiled in: never the built-in one; an external one not built says so
    CHECK(!fgx_built(FG_BY_BUILTIN), "the built-in one is not behind the facade");
    CHECK(fgx_built(FGX_TEST_COPY) && fgx_built(FGX_TEST_FAIL), "the test generators");
    for (int by = FG_BY_MIHAWKGEN; by < FG_BY_COUNT; by++)
        if (!fgx_built(by)) {
            why[0] = 0;
            CHECK(fgx_prepare(by, &d, 256, 256, why, sizeof why) == FGX_UNAVAILABLE && strstr(why, "not built"),
                  "%s not built: unavailable, \"%s\"", fg_by_name(by), why);
        }
    CHECK(fgx_prepare(FG_BY_BUILTIN, &d, 256, 256, why, sizeof why) == FGX_UNAVAILABLE, "the built-in one: unavailable here");

    // ---- the copying generator: out is prev
    {
        Scene s = scene(v, 256, 256, 16, 0);
        CHECK(fgx_prepare(FGX_TEST_COPY, &d, 256, 256, why, sizeof why) == FGX_READY, "copy: ready (%s)", why);
        std::vector<uint8_t> o;
        CHECK(generate(v, FGX_TEST_COPY, s, 0.5f, 0, &o, why, sizeof why) == FGX_READY, "copy: recorded (%s)", why);
        CHECK(o.size() == s.pa.size() && !memcmp(o.data(), s.pa.data(), o.size()), "copy: out == prev");
        // the same size again: the same context; another size: a new one
        int made = fgx_test_creations();
        CHECK(fgx_prepare(FGX_TEST_COPY, &d, 256, 256, why, sizeof why) == FGX_READY && fgx_test_creations() == made,
              "the same size: kept (%d -> %d)", made, fgx_test_creations());
        CHECK(fgx_prepare(FGX_TEST_COPY, &d, 128, 128, why, sizeof why) == FGX_READY && fgx_test_creations() == made + 1,
              "128 x 128: a new context (%d -> %d)", made, fgx_test_creations());
        fgx_release(FGX_TEST_COPY);
        CHECK(fgx_prepare(FGX_TEST_COPY, &d, 128, 128, why, sizeof why) == FGX_READY && fgx_test_creations() == made + 2,
              "released: made again");
        fgx_release_all();
        scene_free(v, s);
    }

    // ---- the failing generator: FAILED with its reason, nothing presented from it (the caller's part)
    {
        Scene s = scene(v, 256, 256, 16, 0);
        CHECK(fgx_prepare(FGX_TEST_FAIL, &d, 256, 256, why, sizeof why) == FGX_READY, "fail: prepared");
        why[0] = 0;
        CHECK(generate(v, FGX_TEST_FAIL, s, 0.5f, 1, nullptr, why, sizeof why) == FGX_FAILED && why[0], "fail: failed, \"%s\"", why);
        fgx_release_all();
        scene_free(v, s);
    }

#if SMM2_FG_MIHAWKGEN
    // ---- MihawkGen (task 6): its network, halfway motion; no network: unavailable, the path in the reason
    {
        CHECK(fgx_built(FG_BY_MIHAWKGEN), "MihawkGen built");
        check_motion(v, d, FG_BY_MIHAWKGEN);
        fgx_release(FG_BY_MIHAWKGEN);
        set_env("SMM2_FG_MIHAWKGEN_NET", "build/no-such-network.fgw");
        why[0] = 0;
        CHECK(fgx_prepare(FG_BY_MIHAWKGEN, &d, 256, 256, why, sizeof why) == FGX_UNAVAILABLE &&
                  strstr(why, "build/no-such-network.fgw"), "no network: unavailable, \"%s\"", why);
        set_env("SMM2_FG_MIHAWKGEN_NET", nullptr);
        fgx_release(FG_BY_MIHAWKGEN);
    }
#endif

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
