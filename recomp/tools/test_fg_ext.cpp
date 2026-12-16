// The external frame generators' facade (runtime/nvn/vulkan/fg_ext.h) on the PC's GPU. Plan
// docs/superpowers/plans/2026-12-16-ps5-framegen.md, task 5 (and the generators' cases, tasks 6-8).
//
//   clang++ -std=c++20 -DFGX_TESTING -Iruntime/nvn/vulkan -Iruntime/nvn -I.local/deps/volk
//       -I.local/ps5-build-20261208/radv-release/include tools/test_fg_ext.cpp runtime/nvn/vulkan/fg_ext.cpp
//       -x c .local/deps/volk/volk.c -o build/test_fg_ext.exe
//
// Without a Vulkan device: "skipped: no Vulkan device", exit 0.
#include <algorithm>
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
    static uint64_t seq = 1;  // (each pair its own real frames, apart from the last pair's: no history carried over)
    seq += 3;
    FgxImage p = fgx_of(s.a, seq), c = fgx_of(s.b, seq + 1), o = fgx_of(s.out, 0);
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
// picture 0 +- 1 (task 6-8's rule). As in a game, the motion runs over `frames` real frames (frame k: the scene moved
// k steps), each pair after the last with consecutive frame numbers, and the last pair's in-between frame is measured
// against its first picture.
static void check_motion(TVk &v, FgxDevice &d, int by, int frames = 6) {
    static const struct { int dx, dy; } cases[] = {{16, 0}, {0, 16}, {-16, 0}, {0, 0}};
    static uint64_t seq = 1000;
    const char *name = fg_by_name(by);
    char why[256];
    uint32_t slot = 0;
    for (auto c : cases) {
        std::vector<TImg> im(frames);
        std::vector<std::vector<uint8_t>> px(frames);
        for (int k = 0; k < frames; k++) {
            px[k] = tscene(256, 256, c.dx * k, c.dy * k);
            im[k] = tvk_image(v, 256, 256);
            tvk_upload(v, im[k], px[k].data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        TImg out = tvk_image(v, 256, 256);
        std::vector<uint8_t> black((size_t)256 * 256 * 4, 0), o;
        tvk_upload(v, out, black.data(), VK_IMAGE_LAYOUT_GENERAL);
        why[0] = 0;
        fgx_reset(by);  // (a new scene: as device.c on a switch of generator, before prepare)
        FgxStatus st = fgx_prepare(by, &d, 256, 256, why, sizeof why);
        CHECK(st == FGX_READY, "%s: ready (%s)", name, why);
        seq += 100;
        for (int k = 1; k < frames && st == FGX_READY; k++) {
            FgxImage p = fgx_of(im[k - 1], seq + k - 1), cu = fgx_of(im[k], seq + k), ou = fgx_of(out, 0);
            VkCommandBuffer cb = tvk_begin(v);
            st = fgx_record(by, cb, slot++ % FGX_SLOTS, &p, &cu, 0.5f, &ou, why, sizeof why);
            tvk_submit(v);
            CHECK(st == FGX_READY, "%s: recorded (%s)", name, why);
        }
        if (st == FGX_READY) {
            o = tvk_read(v, out);
            const uint8_t *ref = px[frames - 2].data();
            int sx = measure_shift_x(o.data(), ref, 256, 256), sy = measure_shift_y(o.data(), ref, 256, 256);
            if (c.dx > 0) CHECK(sx >= 6 && sx <= 10, "%s: 16 px right, halfway %d", name, sx);
            if (c.dx < 0) CHECK(sx >= -10 && sx <= -6, "%s: 16 px left, halfway %d", name, sx);
            if (c.dy > 0) CHECK(sy >= 6 && sy <= 10, "%s: 16 px down, halfway %d", name, sy);
            if (!c.dx && !c.dy) CHECK(abs(sx) <= 1 && abs(sy) <= 1, "%s: still, %d %d", name, sx, sy);
            std::vector<uint8_t> mid = tscene(256, 256, c.dx * (frames - 2) + c.dx / 2, c.dy * (frames - 2) + c.dy / 2);
            printf("%s: (%d, %d) -> (%d, %d), %.1f from the middle picture\n", name, c.dx, c.dy, sx, sy,
                   tmad(o.data(), mid.data(), 256 * 256));
        }
        for (TImg &i : im) tvk_free(v, i);
        tvk_free(v, out);
    }
}

#if SMM2_FG_FFX_OF
// fg_ffx_of.cpp's test hooks: only the optical flow of a pair (reset first: one warm-up frame of its own), and its
// images - 0: the vectors (R16G16_SINT, one per 8 x 8 block), 1: the scene change output (R32_UINT, 3 x 1)
extern "C" FgxStatus fgx_ffx_of_test_flow(VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur,
                                         char *why, size_t n);
extern "C" VkImage fgx_ffx_of_test_image(int which, uint32_t *w, uint32_t *h);

// An image of 4-byte texels in GENERAL, read back
static std::vector<uint8_t> read_raw(TVk &v, VkImage img, uint32_t w, uint32_t h) {
    TBuf b = tvk_buffer(v, (VkDeviceSize)w * h * 4);
    VkCommandBuffer cb = tvk_begin(v);
    VkMemoryBarrier2 mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT, mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT;
    VkDependencyInfo di = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cb, &di);
    VkBufferImageCopy r = {};
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, r.imageExtent = {w, h, 1};
    vkCmdCopyImageToBuffer(cb, img, VK_IMAGE_LAYOUT_GENERAL, b.buf, 1, &r);
    tvk_submit(v);
    std::vector<uint8_t> px((size_t)w * h * 4);
    memcpy(px.data(), b.map, px.size());
    tvk_free(v, b);
    return px;
}

// The flow of the pair (scene, scene moved dx, dy): the median vector of the blocks away from the edges
struct Flow { int x, y; bool cut; };
static Flow flow_of(TVk &v, const std::vector<uint8_t> &pa, const std::vector<uint8_t> &pb) {
    Flow f = {0, 0, false};
    TImg a = tvk_image(v, 256, 256), b = tvk_image(v, 256, 256);
    tvk_upload(v, a, pa.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    tvk_upload(v, b, pb.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    static uint64_t seq = 50000;
    seq += 10;
    FgxImage p = fgx_of(a, seq), c = fgx_of(b, seq + 1);
    char why[256] = "";
    fgx_reset(FG_BY_FFX_OF);
    VkCommandBuffer cb = tvk_begin(v);
    FgxStatus st = fgx_ffx_of_test_flow(cb, 0, &p, &c, why, sizeof why);
    tvk_submit(v);
    CHECK(st == FGX_READY, "ffx_of flow (%s)", why);
    uint32_t w = 0, h = 0;
    VkImage vi = fgx_ffx_of_test_image(0, &w, &h);
    if (st == FGX_READY && vi) {
        std::vector<uint8_t> raw = read_raw(v, vi, w, h);
        std::vector<int> xs, ys;
        for (uint32_t y = 4; y + 4 < h; y++)
            for (uint32_t x = 4; x + 4 < w; x++) {
                int16_t e[2];
                memcpy(e, &raw[((size_t)y * w + x) * 4], 4);
                xs.push_back(e[0]), ys.push_back(e[1]);
            }
        std::sort(xs.begin(), xs.end()), std::sort(ys.begin(), ys.end());
        f.x = xs[xs.size() / 2], f.y = ys[ys.size() / 2];
        VkImage si = fgx_ffx_of_test_image(1, &w, &h);
        std::vector<uint8_t> scd = read_raw(v, si, w, h);
        uint32_t history;
        memcpy(&history, &scd[4], 4);  // (SCD_OUTPUT_HISTORY_BITS_SLOT: 1)
        f.cut = (history & 1) != 0;
    }
    tvk_free(v, a), tvk_free(v, b);
    return f;
}
#endif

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

#if SMM2_FG_ZEROFG
    // ---- ZeroFG (task 7): halfway motion
    CHECK(fgx_built(FG_BY_ZEROFG), "ZeroFG built");
    check_motion(v, d, FG_BY_ZEROFG);
    fgx_release(FG_BY_ZEROFG);
#endif

#if SMM2_FG_FFX_OF
    // ---- FidelityFX Optical Flow + our interpolation (task 8): its vectors first, then the in-between frame
    {
        CHECK(fgx_built(FG_BY_FFX_OF), "FFX OF built");
        CHECK(fgx_prepare(FG_BY_FFX_OF, &d, 256, 256, why, sizeof why) == FGX_READY, "ffx_of: ready (%s)", why);
        const std::vector<uint8_t> a = tscene(256, 256, 0, 0);
        Flow r8 = flow_of(v, a, tscene(256, 256, 8, 0)), l8 = flow_of(v, a, tscene(256, 256, -8, 0));
        Flow r16 = flow_of(v, a, tscene(256, 256, 16, 0)), d8 = flow_of(v, a, tscene(256, 256, 0, 8));
        Flow u8 = flow_of(v, a, tscene(256, 256, 0, -8)), d16 = flow_of(v, a, tscene(256, 256, 0, 16));
        Flow still = flow_of(v, a, a);
        printf("ffx_of vectors: +8x (%d, %d), -8x (%d, %d), +16x (%d, %d), +8y (%d, %d), -8y (%d, %d), +16y (%d, %d), still (%d, %d)\n",
               r8.x, r8.y, l8.x, l8.y, r16.x, r16.y, d8.x, d8.y, u8.x, u8.y, d16.x, d16.y, still.x, still.y);
        CHECK(r8.x != 0 && l8.x == -r8.x && r16.x == 2 * r8.x && r8.y == 0 && r16.y == 0, "x: proportional to the move");
        CHECK(d8.y != 0 && u8.y == -d8.y && d16.y == 2 * d8.y && d8.x == 0 && d16.x == 0, "y: proportional to the move");
        CHECK(d8.y == r8.x, "the same unit and sign across and down");
        CHECK(still.x == 0 && still.y == 0 && !still.cut, "still: no motion, no cut");
        std::vector<uint8_t> other = a;
        for (size_t i = 0; i < other.size(); i += 4)
            for (int c = 0; c < 3; c++) other[i + c] = (uint8_t)(255 - other[i + c]) / 3;
        CHECK(flow_of(v, a, other).cut, "a picture of another scene: a cut");

        check_motion(v, d, FG_BY_FFX_OF);

        // a cut: the in-between frame is this frame's
        Scene s = scene(v, 256, 256, 0, 0);
        tvk_upload(v, s.b, other.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s.pb = other;
        std::vector<uint8_t> o;
        fgx_reset(FG_BY_FFX_OF);
        CHECK(generate(v, FG_BY_FFX_OF, s, 0.5f, 2, &o, why, sizeof why) == FGX_READY, "ffx_of cut: recorded (%s)", why);
        CHECK(o.size() == other.size() && tmad(o.data(), other.data(), 256 * 256) < 0.5, "a cut: out == cur (%.2f)",
              o.empty() ? -1.0 : tmad(o.data(), other.data(), 256 * 256));
        scene_free(v, s);
        fgx_release(FG_BY_FFX_OF);
    }
#endif

    // ---- MAKO FG (task 9): never a pass; no package: not found; a whole one (tools/test_fg_mako.c's, when it ran
    // first): validated, and still unavailable
    {
        CHECK(fgx_built(FG_BY_MAKO), "MAKO FG's check built");
        set_env("SMM2_FG_MAKO_DIR", "build/no-such-mako");
        fgx_release(FG_BY_MAKO);
        why[0] = 0;
        CHECK(fgx_prepare(FG_BY_MAKO, &d, 256, 256, why, sizeof why) == FGX_UNAVAILABLE &&
                  strstr(why, "MAKO FG package not found in build/no-such-mako"), "MAKO, no package: \"%s\"", why);
        FILE *valid = fopen("build/mako_test/valid/MANIFEST.json", "rb");
        if (valid) {
            fclose(valid);
            set_env("SMM2_FG_MAKO_DIR", "build/mako_test/valid");
            fgx_release(FG_BY_MAKO);
            why[0] = 0;
            CHECK(fgx_prepare(FG_BY_MAKO, &d, 256, 256, why, sizeof why) == FGX_UNAVAILABLE &&
                      strstr(why, "MAKO FG V1.30 validated") && strstr(why, "no pass runs"), "MAKO, whole: \"%s\"", why);
            Scene s = scene(v, 256, 256, 16, 0);
            CHECK(generate(v, FG_BY_MAKO, s, 0.5f, 0, nullptr, why, sizeof why) == FGX_UNAVAILABLE, "MAKO: never records");
            scene_free(v, s);
        } else {
            printf("MAKO: no build/mako_test/valid (test_fg_mako first): the whole package's case skipped\n");
        }
        set_env("SMM2_FG_MAKO_DIR", nullptr);
        fgx_release(FG_BY_MAKO);
    }

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
