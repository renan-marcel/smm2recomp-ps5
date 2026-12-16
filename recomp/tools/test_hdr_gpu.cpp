// hdr_compose.frag (runtime/nvn/vulkan/hdr_glsl.h) on the PC's GPU against runtime/nvn/hdr.c's double-precision
// reference: the game layer at paper white, the menu layer over it at UI white, BT.2020, PQ; the calibration patterns.
// Built and run by tools/test_hdr_gpu.sh (Git Bash, from recomp/).
#include "test_post_vk.h"
#include "nvn/hdr.h"

#include <algorithm>
#include <cmath>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr int W = 96, H = 40;

static std::vector<float> draw(TVk &v, TestPost &pass, TImg &game, TImg &ui, const int values[3], bool pattern, bool has_ui) {
    TImg out = tvk_image(v, W, H, VK_FORMAT_R32G32B32A32_SFLOAT);
    float pc[HDR_PC_FLOATS];
    hdr_pack(pc, values, pattern, has_ui);
    TImg *srcs[2] = {&game, &ui};
    run_pass_n(v, pass, srcs, 2, out, true, pc, sizeof pc);
    auto px = tvk_read<float>(v, out);
    tvk_free(v, out);
    bool opaque = true, finite = true;
    for (size_t i = 0; i < px.size(); i++) {
        finite &= std::isfinite(px[i]) && px[i] >= 0 && px[i] <= 1;
        if (i % 4 == 3) opaque &= px[i] == 1;
    }
    CHECK(finite && opaque, "output finite in 0..1, opaque");
    return px;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: test_hdr_gpu post.vert.spv hdr_compose.frag.spv\n");
        return 2;
    }
    TVk v;
    if (!tvk_open(v)) {
        fprintf(stderr, "Vulkan 1.3 device unavailable\n");
        return 2;
    }
    printf("gpu: %s\n", v.name);
    const auto vs = read_spv(argv[1]), fs = read_spv(argv[2]);
    TestPost pass;
    if (vs.empty() || fs.empty() || !make_pass(v, pass, vs, fs, HDR_PC_FLOATS * sizeof(float), VK_FORMAT_R32G32B32A32_SFLOAT,
                                               VK_FILTER_NEAREST, 2)) {
        fprintf(stderr, "failed to prepare the pass\n");
        return 2;
    }
    // the game: every 8-bit level on the three channels, in different orders; the menu: none on the left half, then
    // opaque colours, premultiplied partial coverage and full transparency
    std::vector<uint8_t> game(W * H * 4), ui(W * H * 4, 0);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t *g = &game[(y * W + x) * 4], *m = &ui[(y * W + x) * 4];
            const int k = y * W + x;
            g[0] = (uint8_t)(k % 256), g[1] = (uint8_t)((k * 7 + 31) % 256), g[2] = (uint8_t)((k * 13 + 101) % 256), g[3] = 0;
            if (x >= W / 2) {
                const uint8_t a = (uint8_t)((x * 37 + y * 11) % 256);
                const uint8_t c[3] = {(uint8_t)((y * 29) % 256), (uint8_t)((x * 3) % 256), 255};
                for (int i = 0; i < 3; i++) m[i] = (uint8_t)(c[i] * a / 255);  // (premultiplied, as ImGui leaves it)
                m[3] = a;
            }
        }
    TImg gi = tvk_image(v, W, H), mi = tvk_image(v, W, H);
    tvk_upload(v, gi, game.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    tvk_upload(v, mi, ui.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    const int sets[3][3] = {{1000, 200, 160}, {400, 80, 60}, {4000, 300, 300}};
    for (const auto &vals : sets) {
        const HdrLevels l = {(double)vals[HDR_PAPER], (double)vals[HDR_UI], (double)vals[HDR_PEAK]};
        for (int with_ui = 0; with_ui < 2; with_ui++) {
            const auto px = draw(v, pass, gi, mi, vals, false, with_ui);
            double worst = 0;
            for (int i = 0; i < W * H; i++) {
                const double g[3] = {game[i * 4] / 255.0, game[i * 4 + 1] / 255.0, game[i * 4 + 2] / 255.0};
                double m[4] = {0, 0, 0, 0};
                if (with_ui)
                    for (int c = 0; c < 4; c++) m[c] = ui[i * 4 + c] / 255.0;
                double ref[3];
                hdr_compose_ref(g, m, &l, ref);
                for (int c = 0; c < 3; c++) worst = std::max(worst, fabs(px[i * 4 + c] - ref[c]));
            }
            printf("compose peak %d paper %d ui %d, menu layer %s: max |GPU - double| = %.2e (%.3f of a 10-bit step)\n",
                   vals[HDR_PEAK], vals[HDR_PAPER], vals[HDR_UI], with_ui ? "on" : "off", worst, worst * 1023);
            CHECK(worst < 0.25 / 1023, "the GPU within a quarter of a 10-bit step of the reference");
        }
        const auto pat = draw(v, pass, gi, mi, vals, true, false);
        double worst = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                double n = hdr_pattern_nits((x + 0.5) / W, (y + 0.5) / H, &l);
                double ref = hdr_pq_encode(n < l.peak ? n : l.peak);
                for (int c = 0; c < 3; c++) worst = std::max(worst, fabs(pat[(y * W + x) * 4 + c] - ref));
            }
        printf("patterns peak %d: max |GPU - double| = %.2e\n", vals[HDR_PEAK], worst);
        CHECK(worst < 0.25 / 1023, "the patterns within a quarter of a 10-bit step");
        // black is black, the peak box is the peak, paper white the paper white
        CHECK(pat[(4 * W + 2) * 4] < 1e-5, "black box");
        CHECK(fabs(pat[(4 * W + W - 2) * 4] - hdr_pq_encode(l.peak)) < 1e-4, "peak box");
        CHECK(fabs(pat[(4 * W + W * 5 / 8) * 4] - hdr_pq_encode(l.paper)) < 1e-4, "paper white box");
    }
    free_pass(v, pass);
    tvk_free(v, mi);
    tvk_free(v, gi);
    vkDestroyFence(v.dev, v.fence, nullptr);
    vkDestroyCommandPool(v.dev, v.pool, nullptr);
    vkDestroyDevice(v.dev, nullptr);
    vkDestroyInstance(v.inst, nullptr);
    if (!fails) puts("all passed");
    return fails != 0;
}
