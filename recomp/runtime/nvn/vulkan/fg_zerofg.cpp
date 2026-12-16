// ZeroFG behind the facade (fg_ext.h; plan docs/superpowers/plans/2026-12-16-ps5-framegen.md, task 7): the RC7 engine
// (Mode::kZero) on the two composed pictures. The library: .local/deps/framegen/ZeroFG 1.3.0 (used under Apache-2.0;
// LICENSE and LICENSE-GPL-2.0 there), fetched by ps5/fetch_framegen.sh.
//
// Its history is the run of real frames: each picture carries its real frame's number (FgxImage::seq), and the engine
// forgets its flow's starts when the previous picture is not the one it last saw. The rest of what it carries (its
// surfaces, the search under way) takes 12 to 30 frames to follow a new motion after a cut (tools/test_fg_ext.cpp), so
// reset starts a new engine: the old one is kept until FGX_SLOTS records later, when its last work is done.
#if SMM2_FG_ZEROFG  // (built when ps5/fetch_framegen.sh fetched it: Makefile SMM2_FG_ZEROFG)
#include "fg_ext.h"
#include <stdio.h>
#include <memory>
#include <vector>
#include "zerofg/zerofg.h"

static std::unique_ptr<zerofg::Interpolator> g_zfg;
static uint32_t g_w, g_h;
static bool g_said;
static bool g_stale;      // reset asked: a new engine at the next prepare
static uint32_t g_made;   // records since this engine was made (none: nothing to forget)
struct Retired {
    std::unique_ptr<zerofg::Interpolator> z;
    int left;  // records until its work is surely done
};
static std::vector<Retired> g_retired;

static const char *status_name(zerofg::Status s) {
    switch (s) {
    case zerofg::Status::kSuccess: return "success";
    case zerofg::Status::kInvalidArgument: return "invalid argument";
    case zerofg::Status::kUnsupported: return "unsupported on this device";
    case zerofg::Status::kOutOfMemory: return "out of memory";
    case zerofg::Status::kVulkanError: return "Vulkan error";
    }
    return "?";
}

static FgxStatus mapped(zerofg::Status s, const char *what, char *why, size_t n) {
    snprintf(why, n, "ZeroFG %s: %s", what, status_name(s));
    return s == zerofg::Status::kUnsupported ? FGX_UNAVAILABLE : FGX_FAILED;
}

static void release(void) {  // (the caller made sure no work of theirs is left)
    g_zfg.reset();
    g_retired.clear();
    g_w = g_h = 0, g_stale = false, g_made = 0;
}

static FgxStatus prepare(const FgxDevice *d, uint32_t w, uint32_t h, char *why, size_t n) {
    if (g_zfg && g_w == w && g_h == h && !g_stale) return FGX_READY;
    if (g_zfg && g_w == w && g_h == h) g_retired.push_back({std::move(g_zfg), FGX_SLOTS + 1});  // (stale: in flight still)
    else if (g_zfg) release();  // (a new size: device.c released everything after the GPU went idle)
    g_zfg.reset();
    g_w = g_h = 0, g_stale = false, g_made = 0;
    VkPhysicalDeviceProperties pp;
    vkGetPhysicalDeviceProperties(d->phys, &pp);
    zerofg::CreateInfo ci;
    ci.vulkan = {d->inst, d->phys, d->dev, d->gipa, nullptr};
    ci.mode = zerofg::Mode::kZero;
    ci.backend = zerofg::Backend::kAuto;
    // (what the device was really made with: device.c asks for 1.3, synchronization2 and, where the device has them,
    // the extended storage formats; nothing else is claimed)
    ci.capabilities.effective_api_version = pp.apiVersion < VK_API_VERSION_1_3 ? pp.apiVersion : VK_API_VERSION_1_3;
    ci.capabilities.synchronization2_enabled = true;
    ci.capabilities.shader_storage_image_extended_formats_enabled = d->storage_ext_formats;
    ci.frame_context_count = FGX_SLOTS;
    zerofg::Status st = zerofg::Status::kSuccess;
    std::unique_ptr<zerofg::Interpolator> z = zerofg::Interpolator::Create(ci, &st);
    if (!z) return mapped(st, "create", why, n);
    st = z->Resize(w, h, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM);
    if (st != zerofg::Status::kSuccess) return mapped(st, "resize", why, n);
    g_zfg = std::move(z), g_w = w, g_h = h;
    if (!g_said) g_said = true, fgx_log("[framegen] ZeroFG: %ux%u, RC7, backend auto (Modern unless the device lacks it)\n", w, h);
    return FGX_READY;
}

static zerofg::Image image_of(const FgxImage *f) {
    zerofg::Image i;
    i.image = f->image, i.view = f->view, i.layout = f->layout, i.format = f->format;
    i.width = f->w, i.height = f->h, i.usage = f->usage;
    i.tiling = VK_IMAGE_TILING_OPTIMAL, i.create_flags = 0, i.view_type = VK_IMAGE_VIEW_TYPE_2D;
    i.creation_facts_known = true;  // (exec.c post_image: optimal tiling, no create flags, 2D, these usages)
    i.active_rect = {0, 0, f->w, f->h};
    i.sequence = f->seq;
    return i;
}

static FgxStatus record(VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur, float t,
                        const FgxImage *out, char *why, size_t n) {
    if (!g_zfg || g_w != out->w || g_h != out->h) {
        snprintf(why, n, "ZeroFG: no context at %ux%u", out->w, out->h);
        return FGX_FAILED;
    }
    for (size_t i = 0; i < g_retired.size();)
        if (--g_retired[i].left <= 0) g_retired.erase(g_retired.begin() + i);
        else i++;
    zerofg::Status st = g_zfg->Interpolate(cb, slot, image_of(prev), image_of(cur), t, image_of(out));
    g_made++;
    return st == zerofg::Status::kSuccess ? FGX_READY : mapped(st, "interpolate", why, n);
}

static void reset(void) {
    if (g_zfg && g_made) g_stale = true;
}

extern "C" const FgxOps fgx_zerofg_ops = {prepare, record, reset, release};
#endif
