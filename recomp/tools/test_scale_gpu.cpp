// The scaling filter's shader on the PC's GPU against the CPU reference (plan
// docs/superpowers/plans/2026-12-16-ps5-scale-filter.md, task 5): runtime/nvn/vulkan/scale_glsl.h as exec.c post_process
// runs it - RGBA8 sRGB in, one or two passes (RGBA16F between them), RGBA8 sRGB out - and scale_filter.c's double
// reference in linear light, the same clamp and encoding. Mean and largest difference in 8-bit levels.
//   build/test_scale_gpu.exe <post.vert.spv> <scale.frag.spv>   (tools/test_scale_gpu.sh compiles both and runs it)
#include "test_post_vk.h"

extern "C" {
#include "scale_filter.h"
#include "settings.h"
}

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static TImg image_f16(TVk &v, uint32_t w, uint32_t h) {
    TImg im;
    im.w = w, im.h = h;
    im.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = VK_FORMAT_R16G16B16A16_SFLOAT, ci.extent = {w, h, 1};
    ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = im.usage;
    vkCreateImage(v.dev, &ci, nullptr, &im.image);
    VkMemoryRequirements mr;
    vkGetImageMemoryRequirements(v.dev, im.image, &mr);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size, ai.memoryTypeIndex = tvk_mem_type(v, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    vkAllocateMemory(v.dev, &ai, nullptr, &im.mem);
    vkBindImageMemory(v.dev, im.image, im.mem, 0);
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = im.image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = ci.format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCreateImageView(v.dev, &vi, nullptr, &im.view);
    return im;
}

static double lin(uint8_t v8) {
    double c = v8 / 255.0;
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}
static double srgb(double c) {
    c = c < 0 ? 0 : c > 1 ? 1 : c;
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1 / 2.4) - 0.055;
}

// GPU result of scaling `in` (sw x sh RGBA8) to dw x dh with exec.c's passes, and the CPU reference
static std::vector<uint8_t> compare(TVk &v, TestPost &p, const char *name, int mode, const std::vector<uint8_t> &in, uint32_t sw,
                                    uint32_t sh, uint32_t dw, uint32_t dh) {
    ScaleDecision d = scale_decide(mode, sw, sh, dw, dh);
    if (!d.kernel) { CHECK(false, "%s: no kernel (%s)", name, d.reason); return {}; }
    TImg src = tvk_image(v, sw, sh), out = tvk_image(v, dw, dh), mid = image_f16(v, dw, sh);
    tvk_upload(v, src, in.data(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    float k = (float)d.kernel;
    TImg *cur = &src;
    if (d.pass_x) {
        float r = (float)sw / dw, pc[8] = {r, 0, r > 1 ? r : 1, (float)sw, 0, k, 1, d.pass_y ? 0.0f : 1.0f};
        TImg &dst = d.pass_y ? mid : out;
        run_pass(v, p, *cur, dst, d.pass_y, pc);
        cur = &dst;
    }
    if (d.pass_y) {
        float r = (float)sh / dh, pc[8] = {r, 0, r > 1 ? r : 1, (float)sh, 1, k, d.pass_x ? 0.0f : 1.0f, 1};
        run_pass(v, p, *cur, out, false, pc);
    }
    std::vector<uint8_t> gpu = tvk_read(v, out);
    // the reference: linear light (alpha 1 here), x then y in double, clamped, sRGB-encoded
    std::vector<double> rows((size_t)dw * sh * 3), col_in(sh), col_out(dh), row_in(sw), row_out(dw);
    for (uint32_t y = 0; y < sh; y++)
        for (int c = 0; c < 3; c++) {
            for (uint32_t x = 0; x < sw; x++) row_in[x] = lin(in[((size_t)y * sw + x) * 4 + c]);
            if (d.pass_x) scale_axis_ref(d.kernel, row_in.data(), (int)sw, 0, (int)sw, (int)dw, row_out.data());
            else row_out = row_in;
            for (uint32_t x = 0; x < dw; x++) rows[((size_t)y * dw + x) * 3 + c] = row_out[x];
        }
    double sum = 0, worst = 0;
    for (uint32_t x = 0; x < dw; x++)
        for (int c = 0; c < 3; c++) {
            for (uint32_t y = 0; y < sh; y++) col_in[y] = rows[((size_t)y * dw + x) * 3 + c];
            if (d.pass_y) scale_axis_ref(d.kernel, col_in.data(), (int)sh, 0, (int)sh, (int)dh, col_out.data());
            else col_out = col_in;
            for (uint32_t y = 0; y < dh; y++) {
                double ref = srgb(col_out[y]) * 255.0, got = gpu[((size_t)y * dw + x) * 4 + c];
                double e = fabs(ref - got);
                sum += e, worst = e > worst ? e : worst;
            }
        }
    double mean = sum / ((double)dw * dh * 3);
    printf("%-34s %ux%u -> %ux%u %s: mean %.3f max %.2f levels\n", name, sw, sh, dw, dh, d.reason, mean, worst);
    CHECK(mean <= 1.0 && worst <= 3.0, "%s: GPU and CPU differ, mean %.3f max %.2f levels", name, mean, worst);
    tvk_free(v, src), tvk_free(v, out), tvk_free(v, mid);
    return gpu;
}

int main(int argc, char **argv) {
    if (argc < 3) { printf("usage: test_scale_gpu <post.vert.spv> <scale.frag.spv>\n"); return 2; }
    std::vector<uint32_t> vs = read_spv(argv[1]), fs = read_spv(argv[2]);
    if (vs.empty() || fs.empty()) { printf("FAIL: the SPIR-V files\n"); return 1; }
    TVk v;
    if (!tvk_open(v)) { printf("skipped: no Vulkan device\n"); return 0; }
    printf("gpu: %s\n", v.name);
    TestPost p;
    if (!make_pass(v, p, vs, fs)) { printf("FAIL: the pipeline\n"); return 1; }
    // test pictures: the textured scene, a hard black/white edge with one-pixel lines, a gradient
    std::vector<uint8_t> scene = tscene(160, 90, 0, 0), edge(96 * 64 * 4), grad(7 * 5 * 4);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 96; x++) {
            uint8_t c = x < 48 ? 0 : 255;
            if (x % 13 == 0 || y % 17 == 0) c = 255 - c;  // (one-pixel lines)
            uint8_t *q = &edge[((size_t)y * 96 + x) * 4];
            q[0] = q[1] = q[2] = c, q[3] = 255;
        }
    for (int y = 0; y < 5; y++)
        for (int x = 0; x < 7; x++) {
            uint8_t *q = &grad[((size_t)y * 7 + x) * 4];
            q[0] = (uint8_t)(x * 40), q[1] = (uint8_t)(y * 60), q[2] = (uint8_t)(255 - x * 30), q[3] = 255;
        }
    std::vector<uint8_t> cr = compare(v, p, "scene catmull-rom 1.5x", SCALE_FILTER_CATMULL_ROM, scene, 160, 90, 240, 135);
    std::vector<uint8_t> lz = compare(v, p, "scene lanczos 1.5x", SCALE_FILTER_LANCZOS, scene, 160, 90, 240, 135);
    double apart = cr.size() == lz.size() && !cr.empty() ? tmad(cr.data(), lz.data(), cr.size() / 4) : 0;
    printf("catmull-rom vs lanczos at 1.5x: %.3f levels apart\n", apart);
    CHECK(apart > 0.05, "the two manual modes run distinct kernels: %.3f levels apart", apart);
    {   // the presented image is opaque (present.frag writes rgb, 1): whatever alpha the game left must not darken it
        std::vector<uint8_t> clear = scene;
        for (size_t i = 3; i < clear.size(); i += 4) clear[i] = (uint8_t)(i % 7 ? 0 : 128);
        compare(v, p, "scene, the game's alpha 0/128 ignored", SCALE_FILTER_LANCZOS, clear, 160, 90, 240, 135);
    }
    compare(v, p, "scene auto 3x (720p->2160p ratio)", SCALE_FILTER_AUTO, scene, 160, 90, 480, 270);
    compare(v, p, "edge lanczos 2x (halos clamped)", SCALE_FILTER_LANCZOS, edge, 96, 64, 192, 128);
    compare(v, p, "edge auto downscale 0.67x", SCALE_FILTER_AUTO, edge, 96, 64, 64, 43);
    compare(v, p, "edge catmull-rom x only", SCALE_FILTER_CATMULL_ROM, edge, 96, 64, 150, 64);
    compare(v, p, "gradient lanczos odd 7x5->19x11", SCALE_FILTER_LANCZOS, grad, 7, 5, 19, 11);
    compare(v, p, "gradient catmull-rom y only", SCALE_FILTER_CATMULL_ROM, grad, 7, 5, 7, 12);
    free_pass(v, p);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
