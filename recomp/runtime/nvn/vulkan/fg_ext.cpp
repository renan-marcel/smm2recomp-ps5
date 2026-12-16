// The external frame generators' facade (fg_ext.h): each FG_BY_* number to the operations of the generator compiled
// for it (fg_mihawkgen.cpp, fg_zerofg.cpp, fg_ffx_of.cpp, fg_mako.cpp), or "not built".
#include "fg_ext.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../framegen_by.h"

#ifdef FGX_TESTING
extern "C" void fgx_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}
#else
extern "C" void rt_log(const char *fmt, ...);
extern "C" void fgx_log(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    rt_log("%s", line);
}
#endif

extern "C" {
#if SMM2_FG_MIHAWKGEN
extern const FgxOps fgx_mihawkgen_ops;
#endif
#if SMM2_FG_ZEROFG
extern const FgxOps fgx_zerofg_ops;
#endif
#if SMM2_FG_FFX_OF
extern const FgxOps fgx_ffx_of_ops;
#endif
#if SMM2_FG_MAKO
extern const FgxOps fgx_mako_ops;
#endif
}

static void say(char *why, size_t n, const char *s) {
    if (why && n) snprintf(why, n, "%s", s);
}

#ifdef FGX_TESTING
// ---- the test generators: COPY copies prev into out (a transfer, its own barriers on prev), FAIL fails at record
static int test_creations;
static uint32_t test_w[2], test_h[2];
static FgxStatus test_prepare(int i, uint32_t w, uint32_t h) {
    if (test_w[i] != w || test_h[i] != h) test_w[i] = w, test_h[i] = h, test_creations++;
    return FGX_READY;
}
static FgxStatus copy_prepare(const FgxDevice *, uint32_t w, uint32_t h, char *, size_t) { return test_prepare(0, w, h); }
static FgxStatus fail_prepare(const FgxDevice *, uint32_t w, uint32_t h, char *, size_t) { return test_prepare(1, w, h); }
static void prev_barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier2 b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = from, b.newLayout = to, b.image = img;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    VkDependencyInfo di = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = 1, di.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &di);
}
static FgxStatus copy_record(VkCommandBuffer cb, uint32_t, const FgxImage *prev, const FgxImage *, float, const FgxImage *out,
                             char *, size_t) {
    prev_barrier(cb, prev->image, prev->layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkImageCopy r = {};
    r.srcSubresource = r.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    r.extent = {out->w, out->h, 1};
    vkCmdCopyImage(cb, prev->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out->image, VK_IMAGE_LAYOUT_GENERAL, 1, &r);
    prev_barrier(cb, prev->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, prev->layout);
    return FGX_READY;
}
static FgxStatus fail_record(VkCommandBuffer, uint32_t, const FgxImage *, const FgxImage *, float, const FgxImage *,
                             char *why, size_t n) {
    say(why, n, "test generator: record failed");
    return FGX_FAILED;
}
static void test_reset(void) {}
static void copy_release(void) { test_w[0] = test_h[0] = 0; }
static void fail_release(void) { test_w[1] = test_h[1] = 0; }
static const FgxOps copy_ops = {copy_prepare, copy_record, test_reset, copy_release};
static const FgxOps fail_ops = {fail_prepare, fail_record, test_reset, fail_release};
extern "C" int fgx_test_creations(void) { return test_creations; }
#endif

static const FgxOps *ops(int by) {
    switch (by) {
#if SMM2_FG_MIHAWKGEN
    case FG_BY_MIHAWKGEN: return &fgx_mihawkgen_ops;
#endif
#if SMM2_FG_ZEROFG
    case FG_BY_ZEROFG: return &fgx_zerofg_ops;
#endif
#if SMM2_FG_FFX_OF
    case FG_BY_FFX_OF: return &fgx_ffx_of_ops;
#endif
#if SMM2_FG_MAKO
    case FG_BY_MAKO: return &fgx_mako_ops;
#endif
#ifdef FGX_TESTING
    case FGX_TEST_COPY: return &copy_ops;
    case FGX_TEST_FAIL: return &fail_ops;
#endif
    default: return nullptr;
    }
}

extern "C" bool fgx_built(int by) { return ops(by) != nullptr; }

extern "C" FgxStatus fgx_prepare(int by, const FgxDevice *d, uint32_t w, uint32_t h, char *why, size_t n) {
    const FgxOps *o = ops(by);
    if (!o) {
        say(why, n, by == FG_BY_BUILTIN ? "the built-in generator is not an external one" : "not built into this build");
        return FGX_UNAVAILABLE;
    }
    if (!d || !d->dev || !w || !h) {
        say(why, n, "no device or no size");
        return FGX_FAILED;
    }
    return o->prepare(d, w, h, why, n);
}

extern "C" FgxStatus fgx_record(int by, VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur,
                                float t, const FgxImage *out, char *why, size_t n) {
    const FgxOps *o = ops(by);
    if (!o) {
        say(why, n, "not built into this build");
        return FGX_UNAVAILABLE;
    }
    if (!cb || !prev || !cur || !out || slot >= FGX_SLOTS || prev->w != out->w || prev->h != out->h || cur->w != out->w ||
        cur->h != out->h) {
        say(why, n, "bad record arguments (slot or sizes)");
        return FGX_FAILED;
    }
    return o->record(cb, slot, prev, cur, t, out, why, n);
}

extern "C" void fgx_reset(int by) {
    if (const FgxOps *o = ops(by)) o->reset();
}
extern "C" void fgx_release(int by) {
    if (const FgxOps *o = ops(by)) o->release();
}
extern "C" void fgx_release_all(void) {
    for (int by = 0; by < FG_BY_COUNT; by++) fgx_release(by);
#ifdef FGX_TESTING
    fgx_release(FGX_TEST_COPY), fgx_release(FGX_TEST_FAIL);
#endif
}
