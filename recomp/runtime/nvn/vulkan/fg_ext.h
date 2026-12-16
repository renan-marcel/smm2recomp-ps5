// The external frame generators behind one face (plan docs/superpowers/plans/2026-12-16-ps5-framegen.md): MihawkGen,
// ZeroFG, FidelityFX Optical Flow + our interpolation and MAKO FG, each chosen by its FG_BY_* number
// (runtime/nvn/framegen_by.h). The built-in generator is not here: device.c keeps its own path, and takes over the
// in-between frame whenever the chosen one says UNAVAILABLE or FAILED.
//
// The caller (device.c backend_present) owns the command buffer, every image and every barrier:
// - before fgx_record, prev and cur are in VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL and out in VK_IMAGE_LAYOUT_GENERAL,
//   with their earlier writes visible to the compute stage;
// - after it, the caller makes out's writes visible to whatever reads it (the window image's fragment shader);
// - slot is the frame-in-flight index (0..2) whose earlier submission the caller already waited for.
// All three images are the composed game picture, RGBA8 at the window's size. Nothing here waits on the GPU or reads
// it back.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "volk.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { FGX_READY, FGX_UNAVAILABLE, FGX_FAILED } FgxStatus;

typedef struct {
    VkInstance inst;
    VkPhysicalDevice phys;
    VkDevice dev;
    uint32_t qfam;
    PFN_vkGetInstanceProcAddr gipa;
    bool storage_ext_formats;  // shaderStorageImageExtendedFormats enabled
} FgxDevice;

typedef struct {
    VkImage image;
    VkImageView view;
    VkFormat format;
    uint32_t w, h;
    VkImageUsageFlags usage;
    VkImageLayout layout;
    uint64_t seq;  // the real frame's number (0: unknown)
} FgxImage;

#define FGX_SLOTS 3  // frames in flight (device.c FRAMES)

// Compiled in (FG_BY_BUILTIN: false, the facade is only for the external ones)
bool fgx_built(int by);
// Makes (or keeps) by's context for w x h: READY, or UNAVAILABLE / FAILED with why (n bytes). Idempotent per size; a new
// size makes a new context.
FgxStatus fgx_prepare(int by, const FgxDevice *d, uint32_t w, uint32_t h, char *why, size_t n);
// Records the in-between frame at t (0 < t < 1) between prev and cur into out
FgxStatus fgx_record(int by, VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur, float t,
                     const FgxImage *out, char *why, size_t n);
void fgx_reset(int by);    // its history is gone (a switch of generator, a cut, a gap)
void fgx_release(int by);  // destroys its context (the caller made sure its work is done)
void fgx_release_all(void);

#ifdef FGX_TESTING
// Tests only: a generator that copies prev into out, and one that fails at record
enum { FGX_TEST_COPY = 100, FGX_TEST_FAIL = 101 };
int fgx_test_creations(void);  // contexts the test generators made
#endif

// The runtime's log (rt_log), stderr in the host tests
void fgx_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Each external generator's operations (fg_<name>.cpp), present when it is built
typedef struct {
    FgxStatus (*prepare)(const FgxDevice *d, uint32_t w, uint32_t h, char *why, size_t n);
    FgxStatus (*record)(VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur, float t,
                        const FgxImage *out, char *why, size_t n);
    void (*reset)(void);
    void (*release)(void);
} FgxOps;

#ifdef __cplusplus
}
#endif
