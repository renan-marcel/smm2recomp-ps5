// MihawkGen behind the facade (fg_ext.h; plan docs/superpowers/plans/2026-12-16-ps5-framegen.md, task 6): its trained
// network (FG_METHOD_NEURAL) makes the in-between frame from the two composed pictures alone. The library:
// .local/deps/framegen/PS5_MihawkGen (GPL-3.0-or-later, ps5/fetch_framegen.sh); its weights, network.fgw, are read
// once per context from SMM2_FG_MIHAWKGEN_NET, else /app0/framegen/network.fgw on the console, else the clone's.
#if SMM2_FG_MIHAWKGEN  // (built when ps5/fetch_framegen.sh fetched it: Makefile SMM2_FG_MIHAWKGEN)
#include "fg_ext.h"
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include "framegen.h"  // MihawkGen's (-iquote <MihawkGen>/framegen/include: before runtime/nvn/framegen.h)

static fg_context *g_ctx;
static uint32_t g_w, g_h;

static const char *net_path(void) {
    if (const char *e = getenv("SMM2_FG_MIHAWKGEN_NET"); e && *e) return e;
#ifdef __PROSPERO__
    return "/app0/framegen/network.fgw";
#else
    return ".local/deps/framegen/PS5_MihawkGen/framegen/models/network.fgw";
#endif
}

static bool read_all(const char *path, std::vector<unsigned char> &out) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.insert(out.end(), buf, buf + n);
    bool ok = !ferror(f);
    fclose(f);
    return ok && !out.empty();
}

static void release(void) {
    if (g_ctx) fg_context_destroy(g_ctx);
    g_ctx = nullptr, g_w = g_h = 0;
}

static FgxStatus prepare(const FgxDevice *d, uint32_t w, uint32_t h, char *why, size_t n) {
    if (g_ctx && g_w == w && g_h == h) return FGX_READY;
    release();
    const char *path = net_path();
    std::vector<unsigned char> net;
    if (!read_all(path, net)) {
        snprintf(why, n, "network.fgw not found at %s", path);
        return FGX_UNAVAILABLE;
    }
    fg_create_info ci = {};
    ci.device = d->dev, ci.physical_device = d->phys, ci.width = w, ci.height = h, ci.slots = FGX_SLOTS;
    ci.output_format = VK_FORMAT_R8G8B8A8_UNORM;
    if (const char *bad = fg_check_create_info(&ci)) {
        snprintf(why, n, "MihawkGen: %s", bad);
        return FGX_FAILED;
    }
    char err[256] = "";
    fg_context *ctx = nullptr;
    VkResult r = fg_context_create(&ci, &ctx, err, sizeof err);
    if (r != VK_SUCCESS) {
        snprintf(why, n, "MihawkGen context: %s (%d)", err, (int)r);
        return FGX_FAILED;
    }
    r = fg_context_load_network(ctx, net.data(), net.size(), err, sizeof err);
    if (r != VK_SUCCESS || !fg_method_available(ctx, FG_METHOD_NEURAL)) {
        snprintf(why, n, "MihawkGen network %s: %s (%d)", path, err, (int)r);
        fg_context_destroy(ctx);
        return FGX_FAILED;
    }
    g_ctx = ctx, g_w = w, g_h = h;
    fgx_log("[framegen] MihawkGen: %ux%u, %zu bytes of weights\n", w, h, net.size());
    return FGX_READY;
}

static FgxStatus record(VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur, float t,
                        const FgxImage *out, char *why, size_t n) {
    if (!g_ctx || g_w != out->w || g_h != out->h) {
        snprintf(why, n, "MihawkGen: no context at %ux%u", out->w, out->h);
        return FGX_FAILED;
    }
    // (depth and motion: the colour views, which the neural method does not read)
    fg_frame_pair pair = {};
    pair.prev_color = prev->view, pair.next_color = cur->view;
    pair.prev_depth = prev->view, pair.next_depth = cur->view, pair.next_motion = cur->view;
    pair.t = t;
    fg_record_generate(g_ctx, cb, slot, FG_METHOD_NEURAL, &pair, out->view);
    return FGX_READY;
}

static void reset(void) {}  // (the network reads two frames: no history of its own)

extern "C" const FgxOps fgx_mihawkgen_ops = {prepare, record, reset, release};
#endif
