#include "test_post_vk.h"
#include "nvn/crt_params.h"

#include <algorithm>
#include <cmath>

static int fails;
#define CHECK(c, text) do { if (!(c)) { ++fails; printf("FAIL: %s\n", text); } } while (0)

constexpr int sw = 12, sh = 8, period = 6, rw = sw * period, rh = sh * period;
constexpr int left = 4, top = 2, dw = rw + 2 * left, dh = rh + 2 * top;
static const float rect[4] = {left, top, rw, rh};

static std::vector<uint8_t> uniform_image(int w, int h) {
    std::vector<uint8_t> img(w * h * 4);
    for (int i = 0; i < w * h; ++i) {
        img[4 * i] = 94;
        img[4 * i + 1] = 121;
        img[4 * i + 2] = 153;
        img[4 * i + 3] = 0;
    }
    return img;
}

static std::vector<float> draw(TVk &v, TestPost &pass, TImg &in, CrtProfile profile,
                               const float *values, int mode, bool crop = false, int grid_height = sh) {
    TImg out = tvk_image(v, dw, dh, VK_FORMAT_R32G32B32A32_SFLOAT);
    float pc[CRT_PC_FLOATS];
    crt_pack(pc, profile, values, rect, sw, grid_height, mode);
    if (crop) {
        pc[7] = 1;
        pc[16] = 0.125f; pc[17] = 0.25f; pc[18] = 0.75f; pc[19] = 0.5f;
    }
    run_pass(v, pass, in, out, true, pc, sizeof pc);
    auto pixels = tvk_read<float>(v, out);
    tvk_free(v, out);
    CHECK(std::all_of(pixels.begin(), pixels.end(), [](float f) { return std::isfinite(f) && 0 <= f && f <= 1; }),
          "floating-point attachment is finite and in 0..1");
    for (size_t i = 3; i < pixels.size(); i += 4)
        if (pixels[i] != 1) {
            CHECK(false, "output alpha is opaque");
            break;
        }
    CHECK(pixels[0] == 0 && pixels[1] == 0 && pixels[2] == 0, "bars are black");
    return pixels;
}

static float distance(const std::vector<float> &a, const std::vector<float> &b) {
    float max = 0;
    for (size_t i = 0; i < a.size(); ++i) max = fmaxf(max, fabsf(a[i] - b[i]));
    return max;
}

static void scanlines(const std::vector<float> &img) {
    constexpr int x = left + rw / 2;
    float max_error = 0, variation = 0;
    for (int y = top + period; y < top + rh - period; ++y) {
        const int i = (y * dw + x) * 4;
        max_error = fmaxf(max_error, fabsf(img[i] - img[i + period * dw * 4]));
        variation = fmaxf(variation, fabsf(img[i] - img[i + 2 * dw * 4]));
    }
    CHECK(max_error < 0.00005f && variation > 0.01f, "scanlines follow the six-pixel source period");
}

int main(int argc, char **argv) {
    if (argc != CRT_OFF + 2) {
        fprintf(stderr, "usage: test_crt_gpu post.vert.spv lottes.spv hyllian.spv zfast.spv scanlines.spv\n");
        return 2;
    }
    TVk v;
    if (!tvk_open(v)) {
        fprintf(stderr, "Vulkan 1.3 device unavailable\n");
        return 2;
    }
    printf("gpu: %s\n", v.name);
    const auto vertex = read_spv(argv[1]);
    if (vertex.empty()) return 2;
    TImg src = tvk_image(v, sw, sh), pre = tvk_image(v, rw, rh), placed = tvk_image(v, dw, dh);
    const auto uniform = uniform_image(sw, sh);
    const auto scaled = uniform_image(rw, rh);
    const auto window = uniform_image(dw, dh);
    tvk_upload(v, src, uniform.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    tvk_upload(v, pre, scaled.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    tvk_upload(v, placed, window.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    TImg edges = tvk_image(v, sw, sh);
    auto bars = uniform;
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x)
            for (int c = 0; c < 3; ++c)
                bars[(y * sw + x) * 4 + c] = x % 3 == 0 ? 225 : 27;
    tvk_upload(v, edges, bars.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    for (int i = 0; i < CRT_OFF; ++i) {
        const auto profile = (CrtProfile)i;
        printf("profile: %s\n", crt_profile_key(profile));
        const auto fragment = read_spv(argv[i + 2]);
        TestPost pass;
        if (fragment.empty() || !make_pass(v, pass, vertex, fragment, CRT_PC_FLOATS * sizeof(float),
                                           VK_FORMAT_R32G32B32A32_SFLOAT, VK_FILTER_LINEAR)) {
            fprintf(stderr, "failed to prepare %s\n", crt_profile_key(profile));
            return 2;
        }
        float values[CRT_PARAM_COUNT] = {};
        crt_reset(values, profile);
        const auto defaults = draw(v, pass, src, profile, values, CRT_SRC);
        CHECK(defaults == draw(v, pass, src, profile, values, CRT_SRC), "identical successive draws");
        if (profile == CRT_LOTTES) {
            size_t corner = (top * dw + left) * 4;
            size_t center = ((top + rh / 2) * dw + left + rw / 2) * 4;
            CHECK(defaults[corner] == 0 && defaults[corner + 1] == 0 && defaults[corner + 2] == 0 &&
                  defaults[center] > 0, "Lottes curved corner is black and center is lit");
            values[2] = values[3] = 0;
        }
        const auto a = draw(v, pass, src, profile, values, CRT_SRC);
        const auto b = draw(v, pass, pre, profile, values, CRT_PRE);
        scanlines(a);
        scanlines(b);
        CHECK(distance(a, b) < 0.00005f, "uniform color matches across SRC and PRE");
        const auto crop_src = draw(v, pass, src, profile, values, CRT_SRC, true);
        const auto crop_placed = draw(v, pass, placed, profile, values, CRT_PLACED, true);
        CHECK(distance(crop_src, crop_placed) < 0.00005f, "placed PRE keeps crop and flipped source phase");
        if (profile == CRT_HYLLIAN) {
            const auto cubic = draw(v, pass, edges, profile, values, CRT_SRC);
            values[11] = 1;
            const auto hermite = draw(v, pass, edges, profile, values, CRT_SRC);
            CHECK(distance(cubic, hermite) > 0.01f, "SHARPER changes reconstruction");
        }
        if (profile == CRT_SCANLINES) {
            const auto one_to_one = draw(v, pass, pre, profile, values, CRT_PRE, false, rh);
            values[CRT_PARAM_SCANLINES_INTENSITY] = 1;
            const auto two_to_one = draw(v, pass, pre, profile, values, CRT_PRE, false, rh / 2);
            values[CRT_PARAM_SCANLINES_INTENSITY] = 0;
            const auto neutral = draw(v, pass, pre, profile, values, CRT_PRE);
            CHECK(distance(one_to_one, neutral) < 0.00005f, "Scanlines fades out at 1:1");
            const int pixel = ((top + 4) * dw + left + rw / 2) * 4;
            CHECK(fabsf(two_to_one[pixel] - two_to_one[pixel + dw * 4]) > 0.1f &&
                  fabsf(two_to_one[pixel] - two_to_one[pixel + 2 * dw * 4]) < 0.00005f,
                  "Scanlines distinguishes alternating rows at 2x");
            CHECK(neutral[pixel] > b[pixel] || neutral[pixel + dw * 4] > b[pixel + dw * 4],
                  "zero intensity removes the default scanline darkening");
            const auto neutral_edges = draw(v, pass, edges, profile, values, CRT_SRC);
            CHECK(fabsf(neutral_edges[pixel] - neutral_edges[pixel + dw * 4]) < 0.00005f,
                  "neutral Scanlines preserves the input across rows");
        }
        free_pass(v, pass);
    }
    tvk_free(v, edges);
    tvk_free(v, placed);
    tvk_free(v, pre);
    tvk_free(v, src);
    vkDestroyFence(v.dev, v.fence, nullptr);
    vkDestroyCommandPool(v.dev, v.pool, nullptr);
    vkDestroyDevice(v.dev, nullptr);
    vkDestroyInstance(v.inst, nullptr);
    if (!fails) puts("all passed");
    return fails != 0;
}
