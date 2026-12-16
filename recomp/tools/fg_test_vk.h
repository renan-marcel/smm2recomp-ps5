// Host Vulkan for the frame generator tests (tools/test_fg_ext.cpp): a device on the PC's GPU through volk, RGBA8
// images uploaded from and read back to memory, a textured test scene and the shift between two pictures.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "volk.h"

struct TVk {
    VkInstance inst = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    VkQueue q = VK_NULL_HANDLE;
    uint32_t qfam = 0;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    bool storage_ext = false;
    char name[256] = "";
};

struct TImg {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    uint32_t w = 0, h = 0;
    VkImageUsageFlags usage = 0;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
};

static uint32_t tvk_mem_type(TVk &v, uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(v.phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}

// A device with a graphics + compute queue, Vulkan 1.3 (synchronization2, dynamic rendering). False: none here.
static bool tvk_open(TVk &v) {
    if (volkInitialize() != VK_SUCCESS) return false;
    VkApplicationInfo ai = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    ai.apiVersion = VK_API_VERSION_1_3;
    ai.pApplicationName = "test_fg_ext";
    VkInstanceCreateInfo ii = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ii.pApplicationInfo = &ai;
    if (vkCreateInstance(&ii, nullptr, &v.inst) != VK_SUCCESS) return false;
    volkLoadInstance(v.inst);
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(v.inst, &n, nullptr);
    std::vector<VkPhysicalDevice> pd(n);
    vkEnumeratePhysicalDevices(v.inst, &n, pd.data());
    for (VkPhysicalDevice p : pd) {
        VkPhysicalDeviceProperties pp;
        vkGetPhysicalDeviceProperties(p, &pp);
        if (pp.apiVersion < VK_API_VERSION_1_3) continue;
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(p, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> qp(qn);
        vkGetPhysicalDeviceQueueFamilyProperties(p, &qn, qp.data());
        for (uint32_t i = 0; i < qn; i++)
            if ((qp[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) {
                v.phys = p, v.qfam = i;
                snprintf(v.name, sizeof v.name, "%s", pp.deviceName);
                break;
            }
        if (v.phys) break;
    }
    if (!v.phys) return false;
    VkPhysicalDeviceVulkan13Features have13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features have12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    have12.pNext = &have13;
    VkPhysicalDeviceFeatures2 have = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    have.pNext = &have12;
    vkGetPhysicalDeviceFeatures2(v.phys, &have);
    VkPhysicalDeviceVulkan13Features f13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.synchronization2 = VK_TRUE, f13.dynamicRendering = VK_TRUE;
    f13.maintenance4 = have13.maintenance4;
    VkPhysicalDeviceVulkan12Features f12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    f12.pNext = &f13;
    f12.shaderFloat16 = have12.shaderFloat16;
    f12.storageBuffer8BitAccess = have12.storageBuffer8BitAccess;
    f12.timelineSemaphore = have12.timelineSemaphore;
    VkPhysicalDeviceFeatures2 f = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f.pNext = &f12;
    f.features.shaderStorageImageExtendedFormats = have.features.shaderStorageImageExtendedFormats;
    f.features.shaderStorageImageWriteWithoutFormat = have.features.shaderStorageImageWriteWithoutFormat;
    f.features.shaderInt16 = have.features.shaderInt16;
    v.storage_ext = have.features.shaderStorageImageExtendedFormats;
    float prio = 1;
    VkDeviceQueueCreateInfo qi = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = v.qfam, qi.queueCount = 1, qi.pQueuePriorities = &prio;
    VkDeviceCreateInfo di = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.pNext = &f, di.queueCreateInfoCount = 1, di.pQueueCreateInfos = &qi;
    if (vkCreateDevice(v.phys, &di, nullptr, &v.dev) != VK_SUCCESS) return false;
    volkLoadDevice(v.dev);
    vkGetDeviceQueue(v.dev, v.qfam, 0, &v.q);
    VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, pi.queueFamilyIndex = v.qfam;
    vkCreateCommandPool(v.dev, &pi, nullptr, &v.pool);
    VkCommandBufferAllocateInfo ca = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool = v.pool, ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, ca.commandBufferCount = 1;
    vkAllocateCommandBuffers(v.dev, &ca, &v.cb);
    VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    vkCreateFence(v.dev, &fi, nullptr, &v.fence);
    return true;
}

static VkCommandBuffer tvk_begin(TVk &v) {
    vkResetCommandBuffer(v.cb, 0);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(v.cb, &bi);
    return v.cb;
}

// Submits and waits (the tests only: the title never waits per frame)
static bool tvk_submit(TVk &v) {
    vkEndCommandBuffer(v.cb);
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1, si.pCommandBuffers = &v.cb;
    vkResetFences(v.dev, 1, &v.fence);
    if (vkQueueSubmit(v.q, 1, &si, v.fence) != VK_SUCCESS) return false;
    return vkWaitForFences(v.dev, 1, &v.fence, VK_TRUE, 10000000000ull) == VK_SUCCESS;
}

static void tvk_barrier(VkCommandBuffer cb, TImg &im, VkImageLayout to) {
    VkImageMemoryBarrier2 b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = im.layout, b.newLayout = to, b.image = im.image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    VkDependencyInfo di = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = 1, di.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &di);
    im.layout = to;
}

static TImg tvk_image(TVk &v, uint32_t w, uint32_t h, VkFormat format = VK_FORMAT_R8G8B8A8_UNORM) {
    TImg im;
    im.w = w, im.h = h;
    im.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
               VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = format, ci.extent = {w, h, 1};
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
    vi.image = im.image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCreateImageView(v.dev, &vi, nullptr, &im.view);
    return im;
}

static void tvk_free(TVk &v, TImg &im) {
    vkDestroyImageView(v.dev, im.view, nullptr);
    vkDestroyImage(v.dev, im.image, nullptr);
    vkFreeMemory(v.dev, im.mem, nullptr);
    im = TImg();
}

struct TBuf {
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    void *map = nullptr;
};
static TBuf tvk_buffer(TVk &v, VkDeviceSize size) {
    TBuf b;
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size, bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    vkCreateBuffer(v.dev, &bi, nullptr, &b.buf);
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(v.dev, b.buf, &mr);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = tvk_mem_type(v, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    vkAllocateMemory(v.dev, &ai, nullptr, &b.mem);
    vkBindBufferMemory(v.dev, b.buf, b.mem, 0);
    vkMapMemory(v.dev, b.mem, 0, size, 0, &b.map);
    return b;
}
static void tvk_free(TVk &v, TBuf &b) {
    vkDestroyBuffer(v.dev, b.buf, nullptr);
    vkFreeMemory(v.dev, b.mem, nullptr);
    b = TBuf();
}

// RGBA8 pixels into the image; it ends in `to`
static void tvk_upload(TVk &v, TImg &im, const uint8_t *px, VkImageLayout to) {
    TBuf b = tvk_buffer(v, (VkDeviceSize)im.w * im.h * 4);
    memcpy(b.map, px, (size_t)im.w * im.h * 4);
    VkCommandBuffer cb = tvk_begin(v);
    tvk_barrier(cb, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy r = {};
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, r.imageExtent = {im.w, im.h, 1};
    vkCmdCopyBufferToImage(cb, b.buf, im.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    tvk_barrier(cb, im, to);
    tvk_submit(v);
    tvk_free(v, b);
}

// The image's RGBA pixels in its attachment format; it ends back in its layout.
template<typename Channel = uint8_t>
static std::vector<Channel> tvk_read(TVk &v, TImg &im) {
    const size_t channels = (size_t)im.w * im.h * 4;
    TBuf b = tvk_buffer(v, channels * sizeof(Channel));
    VkImageLayout was = im.layout;
    VkCommandBuffer cb = tvk_begin(v);
    tvk_barrier(cb, im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy r = {};
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, r.imageExtent = {im.w, im.h, 1};
    vkCmdCopyImageToBuffer(cb, im.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b.buf, 1, &r);
    tvk_barrier(cb, im, was);
    tvk_submit(v);
    std::vector<Channel> px(channels);
    memcpy(px.data(), b.map, channels * sizeof(Channel));
    tvk_free(v, b);
    return px;
}

// ---- the scene: smooth value noise (features of about 8 px) over a 32 px checker, not periodic, so a shift has one
// best match. scene(dx, dy) is the picture moved dx px right and dy px down.
static float tscene_hash(int x, int y) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xffff) / 65535.0f;
}
static float tscene_noise(float x, float y) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    float a = tscene_hash(xi, yi), b = tscene_hash(xi + 1, yi), c = tscene_hash(xi, yi + 1), d = tscene_hash(xi + 1, yi + 1);
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
}
static std::vector<uint8_t> tscene(uint32_t w, uint32_t h, int dx, int dy) {
    std::vector<uint8_t> px((size_t)w * h * 4);
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            int sx = (int)x - dx + 1000, sy = (int)y - dy + 1000;  // (+1000: the noise and the checker away from 0)
            float n = tscene_noise(sx / 8.0f, sy / 8.0f), m = tscene_noise(sx / 8.0f + 50, sy / 8.0f + 50);
            float chk = ((sx / 32 + sy / 32) & 1) ? 0.25f : 0.0f;
            uint8_t *p = &px[((size_t)y * w + x) * 4];
            p[0] = (uint8_t)(255 * fminf(1, 0.65f * n + chk));
            p[1] = (uint8_t)(255 * fminf(1, 0.65f * m + chk));
            p[2] = (uint8_t)(255 * fminf(1, 0.4f * n + 0.3f * m + chk));
            p[3] = 255;
        }
    return px;
}

static float tluma(const uint8_t *p) { return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]; }

// The shift of img against ref (img = ref moved right by the result), best match within +-24 px over the middle band
static int measure_shift_x(const uint8_t *img, const uint8_t *ref, int w, int h) {
    int best = 0;
    double best_e = 1e300;
    for (int d = -24; d <= 24; d++) {
        double e = 0;
        for (int y = h / 4; y < 3 * h / 4; y++)
            for (int x = 32; x < w - 32; x++) e += fabsf(tluma(&img[((size_t)y * w + x) * 4]) - tluma(&ref[((size_t)y * w + x - d) * 4]));
        if (e < best_e) best_e = e, best = d;
    }
    return best;
}
// The same, down
static int measure_shift_y(const uint8_t *img, const uint8_t *ref, int w, int h) {
    int best = 0;
    double best_e = 1e300;
    for (int d = -24; d <= 24; d++) {
        double e = 0;
        for (int y = 32; y < h - 32; y++)
            for (int x = w / 4; x < 3 * w / 4; x++) e += fabsf(tluma(&img[((size_t)y * w + x) * 4]) - tluma(&ref[((size_t)(y - d) * w + x) * 4]));
        if (e < best_e) best_e = e, best = d;
    }
    return best;
}

// Mean absolute difference of two RGBA8 pictures (RGB, 0..255)
static double tmad(const uint8_t *a, const uint8_t *b, size_t n_px) {
    double e = 0;
    for (size_t i = 0; i < n_px; i++)
        for (int c = 0; c < 3; c++) e += abs((int)a[i * 4 + c] - (int)b[i * 4 + c]);
    return e / (n_px * 3.0);
}
