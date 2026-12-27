// Runs the real startup splash (runtime/nvn/vulkan/splash_screen.c) without a window: its frames go to an image that
// is read back and checked, its sound to a file (SDL's "disk" driver). The renderer's helpers (device.c, exec.c) are
// small copies here. Needs a Vulkan 1.3 driver (lavapipe does), SDL 3.4 and VulkanMemoryAllocator:
//   clang -DSDL_MAIN_HANDLED -Iruntime -I<sdl> -I<vma> tools/test_splash_screen.c runtime/splash.c
//      runtime/nvn/vulkan/splash_screen.c vma.o -lvulkan -lSDL3 -lm -lpthread
//   test_splash_screen CASE WIDTHxHEIGHT HZ [FOLDER]
// CASE: normal | noaudio | noimage | badimage | badaudio | quit | noframes | skip. The data root is `data` (assets/splash/...). FOLDER: PNGs of
// some frames. The result: a line per check, exit 1 if one failed.
#include <SDL3/SDL.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "nvn/vulkan/splash_screen.h"
#include "nvn/vulkan/vk.h"
#include "nvn/vulkan/shaders.h"
#include "platform.h"
#include "rt.h"

VkG g_vk;
const char *g_data_dir;
static int failed, invalid, completed, released;
static void check(const char *what, int ok) {
    if (!ok) failed++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}
void rt_log(const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    fputs(line, stdout);
    completed += strstr(line, "Playback completed") != NULL;
    released += strstr(line, "Resources released") != NULL;
}
void vk_device_fault_report(void) {}
uint64_t plat_now_ns(void) { return SDL_GetTicksNS(); }
void plat_sleep_until_ns(uint64_t t) { uint64_t n = SDL_GetTicksNS(); if (t > n) SDL_DelayPrecise(t - n); }

void rt_fatal_trace(void) { exit(2); }
#define X(n) PFN_vk##n vkl_##n;
VK_LATE_FUNCS(X)
#undef X
#define DO(x) do { VkResult r_ = (x); if (r_) { printf("%s: %d\n", #x, r_); exit(2); } } while (0)
static VKAPI_ATTR VkBool32 VKAPI_CALL on_message(VkDebugUtilsMessageSeverityFlagBitsEXT s, VkDebugUtilsMessageTypeFlagsEXT t,
                                                 const VkDebugUtilsMessengerCallbackDataEXT *d, void *u) {
    (void)s, (void)t, (void)u;
    invalid++;
    printf("[validation] %s\n", d->pMessage);
    return VK_FALSE;
}

static VkCommandPool pool;
static VkCommandBuffer up, mainb;
static VkImage target;
static VmaAllocation target_mem;
static VkImageView target_view;
static VkBuffer buf;      // first half: uploads; second: the frame read back
static VmaAllocation buf_mem;
static uint8_t *mapped;
static uint64_t half, seq;
static uint32_t W, H;
static double hz;
static bool begun, no_frames;
static uint64_t next_vblank;

static void device(void) {
    const char *layer = "VK_LAYER_KHRONOS_validation", *ext = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
    VkDebugUtilsMessengerCreateInfoEXT mi = {.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
        .messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, .pfnUserCallback = on_message};
    VkInstanceCreateInfo ii = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pNext = &mi, .pApplicationInfo = &app, .enabledLayerCount = 1,
                               .ppEnabledLayerNames = &layer, .enabledExtensionCount = 1, .ppEnabledExtensionNames = &ext};
    DO(vkCreateInstance(&ii, NULL, &g_vk.inst));
    static VkDebugUtilsMessengerEXT m;
    ((PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(g_vk.inst, "vkCreateDebugUtilsMessengerEXT"))(g_vk.inst, &mi, NULL, &m);
    uint32_t n = 1;
    vkEnumeratePhysicalDevices(g_vk.inst, &n, &g_vk.phys);
    float prio = 1;
    VkDeviceQueueCreateInfo qi = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
    VkPhysicalDeviceVulkan13Features f3 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = 1, .synchronization2 = 1};
    VkPhysicalDeviceVulkan12Features f2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f3, .timelineSemaphore = 1};
    VkDeviceCreateInfo di = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f2, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi};
    DO(vkCreateDevice(g_vk.phys, &di, NULL, &g_vk.dev));
#define X(n) vkl_##n = (PFN_vk##n)vkGetDeviceProcAddr(g_vk.dev, "vk" #n);
    VK_LATE_FUNCS(X)
#undef X
    vkGetDeviceQueue(g_vk.dev, 0, 0, &g_vk.queue);
    VmaVulkanFunctions fns = {.vkGetInstanceProcAddr = vkGetInstanceProcAddr, .vkGetDeviceProcAddr = vkGetDeviceProcAddr};
    VmaAllocatorCreateInfo vi = {.pVulkanFunctions = &fns, .physicalDevice = g_vk.phys, .device = g_vk.dev, .instance = g_vk.inst, .vulkanApiVersion = VK_API_VERSION_1_3};
    DO(vmaCreateAllocator(&vi, &g_vk.vma));
    VkSemaphoreTypeCreateInfo ti = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE};
    VkSemaphoreCreateInfo si = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &ti};
    DO(vkCreateSemaphore(g_vk.dev, &si, NULL, &g_vk.timeline));
    VkCommandPoolCreateInfo pi = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    DO(vkCreateCommandPool(g_vk.dev, &pi, NULL, &pool));
    VkCommandBufferAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1};
    DO(vkAllocateCommandBuffers(g_vk.dev, &ai, &up));
    DO(vkAllocateCommandBuffers(g_vk.dev, &ai, &mainb));
    g_vk.sdr_format = g_vk.sc_format = VK_FORMAT_B8G8R8A8_UNORM;
    g_vk.sc_extent = (VkExtent2D){W, H};
    VkImageCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = g_vk.sdr_format,
                            .extent = {W, H, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = 1,
                            .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    VmaAllocationCreateInfo gpu = {.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
    DO(vmaCreateImage(g_vk.vma, &ci, &gpu, &target, &target_mem, NULL));
    VkImageViewCreateInfo wi = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = target, .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                .format = ci.format, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    DO(vkCreateImageView(g_vk.dev, &wi, NULL, &target_view));
    half = (uint64_t)W * H * 4;
    VkBufferCreateInfo bi = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = half * 2,
                             .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VmaAllocationCreateInfo host = {.usage = VMA_MEMORY_USAGE_AUTO, .flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT};
    VmaAllocationInfo info;
    DO(vmaCreateBuffer(g_vk.vma, &bi, &host, &buf, &buf_mem, &info));
    mapped = info.pMappedData;
}

// ---- the renderer's helpers
static void barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier2 b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, .oldLayout = from, .newLayout = to, .image = img,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkDependencyInfo d = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &b};
    vkCmdPipelineBarrier2(cb, &d);
}
static void begin(void) {
    if (begun) return;
    VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    DO(vkBeginCommandBuffer(up, &bi));
    DO(vkBeginCommandBuffer(mainb, &bi));
    begun = true;
}
uint64_t vk_pending_seq(void) { return seq + 1; }
void vk_wait_seq(uint64_t s) {
    if (!s) return;
    VkSemaphoreWaitInfo wi = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1, .pSemaphores = &g_vk.timeline, .pValues = &s};
    VkResult r = vkWaitSemaphores(g_vk.dev, &wi, 5000000000ull);
    if (r) check("a wait for work that was submitted", 0);
}
VkCommandBuffer vk_upload_cmd(void) { begin(); return up; }
void *vk_frame_cmd(void) { return mainb; }
void vk_image_init_layout(VkCommandBuffer cb, VkImage img, VkImageAspectFlags a) { (void)a; barrier(cb, img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL); }
VkSpan vk_transient_copy(const void *d, uint64_t n, uint64_t align) { (void)align; if (n > half) abort(); memcpy(mapped, d, n); return (VkSpan){buf, 0, mapped}; }
VkShaderModule vk_module(const uint32_t *spv, size_t n) {
    VkShaderModuleCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = n * 4, .pCode = spv};
    VkShaderModule m;
    return vkCreateShaderModule(g_vk.dev, &ci, NULL, &m) ? VK_NULL_HANDLE : m;
}
static VkSampler sampler;
VkSampler vk_default_sampler(bool linear) {
    VkFilter f = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    VkSamplerCreateInfo si = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = f, .minFilter = f, .addressModeU = 2, .addressModeV = 2, .addressModeW = 2};
    if (!sampler) DO(vkCreateSampler(g_vk.dev, &si, NULL, &sampler));
    return sampler;
}
void vk_submit_extra(VkSemaphore wait, VkSemaphore signal, VkCommandBuffer extra) {
    (void)wait, (void)signal, (void)extra;
    begin();
    VkMemoryBarrier2 mb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT,
                           .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT};
    VkDependencyInfo d = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &mb};
    vkCmdPipelineBarrier2(up, &d);
    DO(vkEndCommandBuffer(up));
    DO(vkEndCommandBuffer(mainb));
    VkCommandBufferSubmitInfo cbs[2] = {{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = up},
                                        {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = mainb}};
    VkSemaphoreSubmitInfo sig = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = g_vk.timeline, .value = ++seq, .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT};
    VkSubmitInfo2 si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .commandBufferInfoCount = 2, .pCommandBufferInfos = cbs, .signalSemaphoreInfoCount = 1, .pSignalSemaphoreInfos = &sig};
    DO(vkQueueSubmit2(g_vk.queue, 1, &si, VK_NULL_HANDLE));
    begun = false;
}
bool vk_frame_begin(const float clear[4]) {
    if (no_frames) return false;
    begin();
    barrier(mainb, target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo at = {.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = target_view, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                    .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
    memcpy(at.clearValue.color.float32, clear, 16);
    VkRenderingInfo ri = {.sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0, 0}, {W, H}}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &at};
    vkCmdBeginRendering(mainb, &ri);
    return true;
}

// ---- what the frames show
static struct { unsigned n; uint64_t first, last; double best_dark; int bad_colour, bad_place, off_range; } seen;
static const char *folder, *what;
static void save(const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s_%ux%u.png", folder, name, W, H);
    SDL_Surface *s = SDL_CreateSurfaceFrom((int)W, (int)H, SDL_PIXELFORMAT_BGRX32, mapped + half, (int)W * 4);
    SDL_SavePNG(s, path);
    SDL_DestroySurface(s);
}
void vk_frame_end(const char *shot) {
    (void)shot;
    vkCmdEndRendering(mainb);
    barrier(mainb, target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy rg = {.bufferOffset = half, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {W, H, 1}};
    vkCmdCopyImageToBuffer(mainb, target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &rg);
    vk_submit_extra(VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
    vk_wait_seq(seq);
    uint64_t now = SDL_GetTicksNS();  // "V-Sync"
    if (next_vblank > now) SDL_DelayPrecise(next_vblank - now);
    next_vblank = (next_vblank > now ? next_vblank : now) + (uint64_t)(1e9 / hz);

    // every pixel: the background, or the logo's black over it - never lighter or another hue (a halo)
    const uint8_t *p = mapped + half;
    uint32_t x0 = W, y0 = H, x1 = 0, y1 = 0;
    double dark = 0;
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t x = 0; x < W; x++, p += 4) {
            if (p[0] == 13 && p[1] == 206 && p[2] == 255) continue;
            if (p[2] > 255 || p[1] > 206 || p[0] > 70) seen.bad_colour++;  // (the drawing's few brownish pixels reach 118 of 255, mostly covered)
            dark += 255 - p[2];
            if (p[2] < 250) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
        }
    p = mapped + half;
    if (p[0] != 13 || p[1] != 206 || p[2] != 255) seen.bad_colour += 1000000;
    if (dark > seen.best_dark) {
        seen.best_dark = dark;
        SplashConfig c = splash_config_default();
        SplashRect r = splash_layout(&c, (int)W, (int)H, 1194, 1322);
        seen.bad_place = abs((int)x0 - r.x) > 2 || abs((int)y0 - r.y) > 2 || abs((int)x1 + 1 - r.x - r.w) > 2 || abs((int)y1 + 1 - r.y - r.h) > 2;
    }
    seen.n++;
    seen.last = SDL_GetTicksNS();
    if (seen.n == 1) { seen.first = seen.last; seen.off_range += dark != 0; }  // (the first frame: the background alone)
    double t = (double)(seen.last - seen.first) / 1e9;
    static int saved;
    static const struct { double t; const char *name; } shots[] = {{0, "a_first"}, {0.3, "b_fade_in"}, {2, "c_full"}, {4.7, "d_fade_out"}};
    if (folder && saved < 4 && t >= shots[saved].t) save(shots[saved++].name);
    if (!strcmp(what, "quit") && t > 1) { SDL_Event e = {.type = SDL_EVENT_QUIT}; SDL_PushEvent(&e); }
    if (!strcmp(what, "skip") && t > 1 && t < 1.2) { SDL_Event e = {.type = SDL_EVENT_KEY_DOWN}; SDL_PushEvent(&e); }
}

int main(int argc, char **argv) {
    if (argc < 4 || sscanf(argv[2], "%ux%u", &W, &H) != 2) return 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    what = argv[1], hz = atof(argv[3]), folder = argc > 4 ? argv[4] : NULL;
    g_data_dir = "data";
    no_frames = !strcmp(what, "noframes");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    if (!SDL_Init(SDL_INIT_VIDEO)) return 2;
    device();
    SplashConfig c = splash_config_default();
    bool image = strcmp(what, "noimage") && strcmp(what, "badimage"), sound = strcmp(what, "noaudio") && strcmp(what, "badaudio");
    if (!strcmp(what, "noimage")) c.logo_path = "assets/none.png";
    if (!strcmp(what, "badimage")) c.logo_path = "assets/bad.png";
    if (!strcmp(what, "noaudio")) c.audio_path = "assets/none.wav";
    if (!strcmp(what, "badaudio")) c.audio_path = "assets/bad.wav";
    c.allow_skip = !strcmp(what, "skip");
    bool quit = !strcmp(what, "quit");
    VmaTotalStatistics before, after;
    vk_default_sampler(true);
    vmaCalculateStatistics(g_vk.vma, &before);
    uint64_t t0 = SDL_GetTicksNS();
    check("the answer (false only to quit)", splash_screen_run(&c) == !quit);
    double took = (double)(SDL_GetTicksNS() - t0) / 1e9;
    vmaCalculateStatistics(g_vk.vma, &after);
    double shown = (double)(seen.last - seen.first) / 1e9, frame = 1 / hz;
    char line[200];
    snprintf(line, sizeof line, "%u frames in %.3f s", seen.n, shown);
    if (!image || no_frames) {
        check("nothing drawn", seen.n == 0);
        snprintf(line, sizeof line, "the game goes on after %.2f s", took);
        check(line, took < (no_frames ? 2.6 : 1.5));
    } else {
        double want = quit ? 1 : !strcmp(what, "skip") ? 1.6 : 5;
        check(line, fabs(shown - want) <= 2 * frame + 0.02);
        check("the background is #FFCE0D, no halo", !seen.bad_colour);
        check("the first frame has no logo", !seen.off_range);
        check("the logo's place and size", !seen.bad_place);
        check("the logo shows", seen.best_dark > 0);
    }
    check("one run, one release", completed == (image ? 1 : 0) && released == 1);
    check("the audio device is closed", !SDL_WasInit(SDL_INIT_AUDIO));
    check("no GPU memory left", after.total.statistics.allocationCount == before.total.statistics.allocationCount);
    int n = seen.n;
    check("shown once", splash_screen_run(&c) && (int)seen.n == n);
    (void)sound;
    vkDestroySampler(g_vk.dev, sampler, NULL);
    vkDestroyCommandPool(g_vk.dev, pool, NULL);
    vkDestroySemaphore(g_vk.dev, g_vk.timeline, NULL);
    vkDestroyImageView(g_vk.dev, target_view, NULL);
    vmaDestroyImage(g_vk.vma, target, target_mem);
    vmaDestroyBuffer(g_vk.vma, buf, buf_mem);
    vmaDestroyAllocator(g_vk.vma);
    vkDestroyDevice(g_vk.dev, NULL);  // (the validation layer names what was left behind)
    SDL_Quit();
    snprintf(line, sizeof line, "%d validation messages", invalid);
    check(line, !invalid);
    printf("%s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
