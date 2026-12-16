// FidelityFX Optical Flow + our interpolation behind the facade (fg_ext.h; plan
// docs/superpowers/plans/2026-12-16-ps5-framegen.md, task 8). AMD's seven optical-flow passes (SDK v1.1.4,
// third_party/fidelityfx-opticalflow, MIT) measure the motion between the last real frame and this one, a vector an
// 8 x 8 block; shaders/fg_of_interp.comp then makes the in-between frame from the two pictures and those vectors. The
// optical flow alone makes no picture: this is not FSR 3 frame generation.
//
// The pass order, binding numbers, constant blocks and dispatch sizes are AMD's (ffx_opticalflow.cpp), written out as
// PS5 Longshot Plus's gpu/vk/vk_fsr3fi.cpp (c359be1e, GPL-3.0) writes them, not derived again. Differences from it: no
// push descriptors (the title's device is Vulkan 1.3 without VK_KHR_push_descriptor): a descriptor pool a slot, reset
// at each record; and a warm-up of one frame instead of AMD's six (see record_flow).
//
// The vectors (measured in tools/test_fg_ext.cpp): R16G16_SINT, for a block of this frame, the offset in pixels to
// where its picture was in the last frame - the motion from the last frame to this one, negated (a move of +8 px
// across reads -8, x first). kVecScale turns that into the motion fg_of_interp.comp follows.
#if SMM2_FG_FFX_OF  // (Makefile: always, third_party has it)
#include "fg_ext.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include "fsr3_of_compute_optical_flow_v5_comp_spv.h"
#include "fsr3_of_compute_scd_divergence_comp_spv.h"
#include "fsr3_of_filter_optical_flow_v5_comp_spv.h"
#include "fsr3_of_generate_scd_histogram_comp_spv.h"
#include "fsr3_of_luminance_pyramid_comp_spv.h"
#include "fsr3_of_prepare_luma_comp_spv.h"
#include "fsr3_of_scale_optical_flow_v5_comp_spv.h"
#include "shaders/fg_of_interp_comp_spv.h"

namespace {

constexpr float kVecScale = -1.0f;  // (see above)

// ---- the passes and what each binds (AMD's numbers, from Longshot's vk_fsr3fi.cpp)
enum Kind : uint8_t { T, I, U, C, SB };  // sampled image, storage image, uniform buffer, combined sampler, storage buffer
struct Bind {
    uint16_t binding;
    Kind kind;
};
constexpr Bind OF_PREPARE_LUMA[]{{0, T}, {1, I}, {2, U}};
constexpr Bind OF_LUMINANCE_PYRAMID[]{{0, I}, {1, I}, {2, I}, {3, I}, {4, I}, {5, I}, {6, I}, {7, U}, {8, U}};
constexpr Bind OF_SCD_HISTOGRAM[]{{0, T}, {1, I}, {2, U}};
constexpr Bind OF_SCD_DIVERGENCE[]{{0, I}, {1, I}, {2, I}, {3, I}, {4, U}};
constexpr Bind OF_SEARCH[]{{0, T}, {1, T}, {2, I}, {3, I}, {4, U}};
constexpr Bind OF_FILTER[]{{0, T}, {1, I}, {2, U}};
constexpr Bind OF_SCALE[]{{0, T}, {1, T}, {2, T}, {3, I}, {4, I}, {5, U}};
constexpr Bind INTERP[]{{0, C}, {1, C}, {2, C}, {3, C}, {4, I}, {5, SB}};

struct PassInfo {
    const char *name;
    const uint32_t *spv;
    size_t bytes;
    const Bind *binds;
    uint32_t n;
};
#define PASS(nm, spv, b) PassInfo{nm, spv, sizeof spv, b, (uint32_t)(sizeof b / sizeof b[0])}
const PassInfo PASSES[]{
    PASS("prepare_luma", FSR3_OF_PREPARE_LUMA_COMP_SPV, OF_PREPARE_LUMA),
    PASS("luminance_pyramid", FSR3_OF_LUMINANCE_PYRAMID_COMP_SPV, OF_LUMINANCE_PYRAMID),
    PASS("scd_histogram", FSR3_OF_GENERATE_SCD_HISTOGRAM_COMP_SPV, OF_SCD_HISTOGRAM),
    PASS("scd_divergence", FSR3_OF_COMPUTE_SCD_DIVERGENCE_COMP_SPV, OF_SCD_DIVERGENCE),
    PASS("search", FSR3_OF_COMPUTE_OPTICAL_FLOW_V5_COMP_SPV, OF_SEARCH),
    PASS("filter", FSR3_OF_FILTER_OPTICAL_FLOW_V5_COMP_SPV, OF_FILTER),
    PASS("scale", FSR3_OF_SCALE_OPTICAL_FLOW_V5_COMP_SPV, OF_SCALE),
    PASS("interpolate", FG_OF_INTERP_COMP_SPV, INTERP),
};
#undef PASS
enum { P_PREPARE_LUMA, P_PYRAMID, P_HISTOGRAM, P_DIVERGENCE, P_SEARCH, P_FILTER, P_SCALE, P_INTERP, P_COUNT };
static_assert(sizeof PASSES / sizeof PASSES[0] == P_COUNT, "a PassInfo a pass");

// cbOF (ffx_opticalflow_private.h OpticalflowConstants) and cbOF_SPD, as Longshot lays them out
struct OfConstants {
    int32_t input_luma_resolution[2];
    uint32_t pyramid_level;
    uint32_t pyramid_level_count;
    int32_t frame_index;
    uint32_t back_buffer_transfer_function;
    float min_max_luminance[2];
};
static_assert(sizeof(OfConstants) == 32, "cbOF must match the SDK's layout");
struct OfSpdConstants {
    uint32_t mips;
    uint32_t num_work_groups;
    uint32_t work_group_offset[2];
    uint32_t num_work_groups_pyramid;
    uint32_t pad0, pad1, pad2;
};
static_assert(sizeof(OfSpdConstants) == 32, "cbOF_SPD must match the SDK's layout");
struct InterpPush {
    float t;
    uint32_t w, h;
    float vec_scale;
};

constexpr uint32_t kLevels = 7;              // advancedAlgorithmIterations
constexpr uint32_t kBlock = 8;               // opticalFlowBlockSize
constexpr uint32_t kScdWidth = 256 * 3 * 3;  // HistogramBins * HistogramsPerDim^2
constexpr int32_t kWarmFrameIndex = 6;       // the SDK's passes treat frames 0..5 as a cut (FrameIndex() <= 5)
constexpr uint32_t kSetsPerSlot = 48;        // (a record: 25 dispatches, 29 on a warm-up)

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;  // every level
    std::vector<VkImageView> levels;    // one a level, for the mipped one
    uint32_t w = 0, h = 0;
};
struct Pipe {
    VkDescriptorSetLayout set = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipe = VK_NULL_HANDLE;
};
struct Slot {
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkBuffer ubo = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    uint8_t *map = nullptr;
};
// One resource of a dispatch
struct Res {
    VkImageView view = VK_NULL_HANDLE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_GENERAL;
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceSize off = 0, size = 0;
    VkSampler sampler = VK_NULL_HANDLE;
};

struct State {
    VkDevice dev = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties mp{};
    VkDeviceSize stride = 0;  // a constant block's place in a slot's buffer
    bool base = false;        // pipelines, samplers, slots, the cuts counter
    Pipe pipes[P_COUNT];
    VkSampler linear = VK_NULL_HANDLE, nearest = VK_NULL_HANDLE;
    Slot slots[FGX_SLOTS];
    VkBuffer cuts = VK_NULL_HANDLE;
    VkDeviceMemory cuts_mem = VK_NULL_HANDLE;
    volatile uint32_t *cuts_map = nullptr;
    // the size's images: the luma pyramids ping-pong on frame parity (this frame's, the last one's)
    Image luma[2], flow[2][kLevels], vec, hist, prev_hist, temp, scd;
    uint32_t w = 0, h = 0, fw[kLevels] = {}, fh[kLevels] = {}, luma_levels = 0;
    bool sized = false, in_general = false, reset = true;
    uint32_t parity = 0;
    int32_t frame_index = 0;
    uint64_t last_seq = 0, records = 0;
    uint32_t cuts_logged = 0;
    bool said = false;
} g;

uint32_t groups(uint32_t size, uint32_t tile) { return (std::max(1u, size) + tile - 1) / tile; }

uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < g.mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (g.mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}

bool alloc(VkMemoryRequirements mr, VkMemoryPropertyFlags want, VkDeviceMemory *mem) {
    uint32_t type = mem_type(mr.memoryTypeBits, want);
    if (type == UINT32_MAX) return false;
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size, ai.memoryTypeIndex = type;
    return vkAllocateMemory(g.dev, &ai, nullptr, mem) == VK_SUCCESS;
}

bool make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *buf, VkDeviceMemory *mem, void **map) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size, bi.usage = usage;
    if (vkCreateBuffer(g.dev, &bi, nullptr, buf) != VK_SUCCESS) return false;
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(g.dev, *buf, &mr);
    if (!alloc(mr, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, mem)) return false;
    vkBindBufferMemory(g.dev, *buf, *mem, 0);
    if (vkMapMemory(g.dev, *mem, 0, size, 0, map) != VK_SUCCESS) return false;
    memset(*map, 0, (size_t)size);
    return true;
}

void drop(Image &t) {
    for (VkImageView v : t.levels) vkDestroyImageView(g.dev, v, nullptr);
    if (t.view) vkDestroyImageView(g.dev, t.view, nullptr);
    if (t.image) vkDestroyImage(g.dev, t.image, nullptr);
    if (t.mem) vkFreeMemory(g.dev, t.mem, nullptr);
    t = Image();
}

bool make_image(Image &t, VkFormat f, uint32_t w, uint32_t h, uint32_t levels = 1) {
    drop(t);
    t.w = std::max(1u, w), t.h = std::max(1u, h);
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = f, ci.extent = {t.w, t.h, 1}, ci.mipLevels = levels;
    ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
               VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateImage(g.dev, &ci, nullptr, &t.image) != VK_SUCCESS) return false;
    VkMemoryRequirements mr;
    vkGetImageMemoryRequirements(g.dev, t.image, &mr);
    if (!alloc(mr, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &t.mem)) return false;
    vkBindImageMemory(g.dev, t.image, t.mem, 0);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = t.image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = f;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
    if (vkCreateImageView(g.dev, &vi, nullptr, &t.view) != VK_SUCCESS) return false;
    for (uint32_t l = 0; levels > 1 && l < levels; l++) {
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, l, 1, 0, 1};
        VkImageView v = VK_NULL_HANDLE;
        if (vkCreateImageView(g.dev, &vi, nullptr, &v) != VK_SUCCESS) return false;
        t.levels.push_back(v);
    }
    return true;
}

std::vector<Image *> all_images() {
    std::vector<Image *> all{&g.luma[0], &g.luma[1], &g.vec, &g.hist, &g.prev_hist, &g.temp, &g.scd};
    for (auto &f : g.flow)
        for (Image &t : f) all.push_back(&t);
    return all;
}

void drop_images() {
    for (Image *t : all_images()) drop(*t);
    g.sized = false, g.w = g.h = 0;
}

bool make_pipe(Pipe &p, const PassInfo &info) {
    std::vector<VkDescriptorSetLayoutBinding> b;
    for (uint32_t i = 0; i < info.n; i++) {
        static const VkDescriptorType type[] = {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                                                VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                                                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                                VK_DESCRIPTOR_TYPE_STORAGE_BUFFER};
        b.push_back({info.binds[i].binding, type[info.binds[i].kind], 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    }
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = (uint32_t)b.size(), li.pBindings = b.data();
    if (vkCreateDescriptorSetLayout(g.dev, &li, nullptr, &p.set) != VK_SUCCESS) return false;
    VkPushConstantRange pr{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(InterpPush)};
    VkPipelineLayoutCreateInfo pi{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pi.setLayoutCount = 1, pi.pSetLayouts = &p.set;
    if (info.spv == FG_OF_INTERP_COMP_SPV) pi.pushConstantRangeCount = 1, pi.pPushConstantRanges = &pr;
    if (vkCreatePipelineLayout(g.dev, &pi, nullptr, &p.layout) != VK_SUCCESS) return false;
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = info.bytes, mi.pCode = info.spv;
    VkShaderModule m = VK_NULL_HANDLE;
    if (vkCreateShaderModule(g.dev, &mi, nullptr, &m) != VK_SUCCESS) return false;
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", nullptr};
    ci.layout = p.layout;
    VkResult r = vkCreateComputePipelines(g.dev, VK_NULL_HANDLE, 1, &ci, nullptr, &p.pipe);
    vkDestroyShaderModule(g.dev, m, nullptr);
    return r == VK_SUCCESS;
}

void drop_base() {
    for (Pipe &p : g.pipes) {
        if (p.pipe) vkDestroyPipeline(g.dev, p.pipe, nullptr);
        if (p.layout) vkDestroyPipelineLayout(g.dev, p.layout, nullptr);
        if (p.set) vkDestroyDescriptorSetLayout(g.dev, p.set, nullptr);
        p = Pipe();
    }
    for (Slot &s : g.slots) {
        if (s.pool) vkDestroyDescriptorPool(g.dev, s.pool, nullptr);
        if (s.ubo) vkDestroyBuffer(g.dev, s.ubo, nullptr);
        if (s.mem) vkFreeMemory(g.dev, s.mem, nullptr);
        s = Slot();
    }
    if (g.linear) vkDestroySampler(g.dev, g.linear, nullptr);
    if (g.nearest) vkDestroySampler(g.dev, g.nearest, nullptr);
    if (g.cuts) vkDestroyBuffer(g.dev, g.cuts, nullptr);
    if (g.cuts_mem) vkFreeMemory(g.dev, g.cuts_mem, nullptr);
    g.linear = g.nearest = VK_NULL_HANDLE, g.cuts = VK_NULL_HANDLE, g.cuts_mem = VK_NULL_HANDLE, g.cuts_map = nullptr;
    g.base = false;
}

const char *make_base(void) {
    for (uint32_t i = 0; i < P_COUNT; i++)
        if (!make_pipe(g.pipes[i], PASSES[i])) return PASSES[i].name;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    if (vkCreateSampler(g.dev, &si, nullptr, &g.linear) != VK_SUCCESS) return "sampler";
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    if (vkCreateSampler(g.dev, &si, nullptr, &g.nearest) != VK_SUCCESS) return "sampler";
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 4 * kSetsPerSlot},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 8 * kSetsPerSlot},
                                          {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 * kSetsPerSlot},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4}};
    for (Slot &s : g.slots) {
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.maxSets = kSetsPerSlot, pi.poolSizeCount = 5, pi.pPoolSizes = sizes;
        if (vkCreateDescriptorPool(g.dev, &pi, nullptr, &s.pool) != VK_SUCCESS) return "descriptor pool";
        if (!make_buffer((kLevels + 2) * g.stride, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &s.ubo, &s.mem, (void **)&s.map))
            return "constant buffer";
    }
    void *cm = nullptr;
    if (!make_buffer(16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &g.cuts, &g.cuts_mem, &cm)) return "cuts counter";
    g.cuts_map = (volatile uint32_t *)cm;
    g.base = true;
    return nullptr;
}

void barrier(VkCommandBuffer cb, VkPipelineStageFlags2 src, VkAccessFlags2 sa, VkPipelineStageFlags2 dst, VkAccessFlags2 da) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = src, b.srcAccessMask = sa, b.dstStageMask = dst, b.dstAccessMask = da;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &di);
}
void compute_to_compute(VkCommandBuffer cb) {
    barrier(cb, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
            VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
}

void clear(VkCommandBuffer cb, std::initializer_list<const Image *> images) {
    static const VkClearColorValue zero{};
    static const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
    barrier(cb, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    for (const Image *t : images) vkCmdClearColorImage(cb, t->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &all);
    barrier(cb, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
            VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
}

// One dispatch: its set from the slot's pool, written at its GLSL's binding numbers; then the barrier the next pass
// needs (each reads what the one before wrote)
bool pass(VkCommandBuffer cb, uint32_t slot, int p, const Res *res, uint32_t gx, uint32_t gy, uint32_t gz = 1,
          const InterpPush *push = nullptr) {
    const PassInfo &info = PASSES[p];
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = g.slots[slot].pool, ai.descriptorSetCount = 1, ai.pSetLayouts = &g.pipes[p].set;
    VkDescriptorSet set;
    if (vkAllocateDescriptorSets(g.dev, &ai, &set) != VK_SUCCESS) return false;
    VkDescriptorImageInfo ii[16];
    VkDescriptorBufferInfo bi[16];
    VkWriteDescriptorSet w[16];
    for (uint32_t i = 0; i < info.n; i++) {
        w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w[i].dstSet = set, w[i].dstBinding = info.binds[i].binding, w[i].descriptorCount = 1;
        switch (info.binds[i].kind) {
        case U: case SB:
            bi[i] = {res[i].buf, res[i].off, res[i].size};
            w[i].descriptorType = info.binds[i].kind == U ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            w[i].pBufferInfo = &bi[i];
            break;
        default:
            ii[i] = {res[i].sampler, res[i].view, res[i].layout};
            w[i].descriptorType = info.binds[i].kind == T ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                  : info.binds[i].kind == I ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                                            : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            w[i].pImageInfo = &ii[i];
        }
    }
    vkUpdateDescriptorSets(g.dev, info.n, w, 0, nullptr);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipes[p].pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipes[p].layout, 0, 1, &set, 0, nullptr);
    if (push) vkCmdPushConstants(cb, g.pipes[p].layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof *push, push);
    vkCmdDispatch(cb, std::max(1u, gx), std::max(1u, gy), std::max(1u, gz));
    compute_to_compute(cb);
    return true;
}

Res img(const Image &t) { return Res{t.view}; }
Res lvl(const Image &t, uint32_t l) {
    size_t n = t.levels.size();
    return Res{n ? t.levels[std::min<size_t>(l, n - 1)] : t.view};
}
Res ubo(uint32_t slot, uint32_t block) {  // block 0: the passes before the flow's pyramid; 1 + l: level l; kLevels + 1: SPD
    Res r;
    r.buf = g.slots[slot].ubo, r.off = block * g.stride, r.size = sizeof(OfConstants);
    return r;
}

// The luma, its pyramid and the scene change histograms of `color` into luma[x]
bool luma_and_scd(VkCommandBuffer cb, uint32_t slot, const FgxImage *color, uint32_t x, uint32_t spd_groups[2]) {
    Res c{color->view, color->layout};
    const Res r0[]{c, lvl(g.luma[x], 0), ubo(slot, 0)};
    // (two pixels across and two down a thread)
    if (!pass(cb, slot, P_PREPARE_LUMA, r0, groups(groups(g.w, 2), 16), groups(groups(g.h, 2), 16))) return false;
    const Res r1[]{lvl(g.luma[x], 0), lvl(g.luma[x], 1), lvl(g.luma[x], 2), lvl(g.luma[x], 3), lvl(g.luma[x], 4),
                   lvl(g.luma[x], 5), lvl(g.luma[x], 6), ubo(slot, 0), ubo(slot, kLevels + 1)};
    if (!pass(cb, slot, P_PYRAMID, r1, spd_groups[0], spd_groups[1])) return false;
    // (a 3 x 3 grid of strata, each with its own 256-bin histogram, then one dispatch against the last frame's)
    const Res r2[]{img(g.luma[x]), img(g.hist), ubo(slot, 0)};
    if (!pass(cb, slot, P_HISTOGRAM, r2, groups(g.w / 4 / 3, 32), 16, 3 * 3)) return false;
    const Res r3[]{img(g.hist), img(g.prev_hist), img(g.temp), img(g.scd), ubo(slot, 0)};
    return pass(cb, slot, P_DIVERGENCE, r3, 3 * 3, 3);
}

// The optical flow of cur against prev into g.vec (and the scene change output into g.scd). A pair that does not
// follow the last one (a reset, a gap, the first) warms up within the same record: prev's luma, pyramid and
// histograms first, the scene change history cleared after, and the frame index past AMD's six frames of "cut" - so
// the first pair already has its motion.
bool record_flow(VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur) {
    if (vkResetDescriptorPool(g.dev, g.slots[slot].pool, 0) != VK_SUCCESS) return false;
    if (!g.in_general) {  // (our images: UNDEFINED, once, to GENERAL and zero)
        std::vector<VkImageMemoryBarrier2> bs;
        for (Image *t : all_images()) {
            VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            b.srcStageMask = VK_PIPELINE_STAGE_2_NONE, b.dstStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT;
            b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b.newLayout = VK_IMAGE_LAYOUT_GENERAL, b.image = t->image;
            b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            bs.push_back(b);
        }
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = (uint32_t)bs.size(), di.pImageMemoryBarriers = bs.data();
        vkCmdPipelineBarrier2(cb, &di);
        g.in_general = true;
        g.reset = true;
    }
    const bool warm = g.reset || !prev->seq || !cur->seq || prev->seq != g.last_seq;
    g.reset = false, g.last_seq = cur->seq;
    g.frame_index = warm ? kWarmFrameIndex : g.frame_index + 1;

    // the constant blocks of this record (the slot's buffer: its last record is done, the caller waited for it)
    OfConstants of{};
    of.input_luma_resolution[0] = (int32_t)g.w, of.input_luma_resolution[1] = (int32_t)g.h;
    of.pyramid_level_count = kLevels, of.frame_index = g.frame_index;
    of.min_max_luminance[0] = 0.0f, of.min_max_luminance[1] = 1.0f;
    uint8_t *m = g.slots[slot].map;
    memcpy(m, &of, sizeof of);
    for (uint32_t l = 0; l < kLevels; l++) {
        OfConstants lv = of;
        lv.pyramid_level = l;
        memcpy(m + (l + 1) * g.stride, &lv, sizeof lv);
    }
    // ffxSpdSetup over the frame in 64 x 64 tiles; the pyramid's shader fixes its own mips (4 asked, as the SDK)
    uint32_t spd[2] = {(std::max(1u, g.w) - 1) / 64 + 1, (std::max(1u, g.h) - 1) / 64 + 1};
    OfSpdConstants sc{};
    sc.mips = 4, sc.num_work_groups = spd[0] * spd[1], sc.num_work_groups_pyramid = sc.num_work_groups;
    memcpy(m + (kLevels + 1) * g.stride, &sc, sizeof sc);

    // (what the game's drawing and the caller's barriers made visible, to our first reads)
    barrier(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
            VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
    const uint32_t p = g.parity, q = p ^ 1u;
    if (warm) {
        clear(cb, {&g.temp, &g.scd, &g.hist, &g.prev_hist, &g.luma[0], &g.luma[1]});  // (as the SDK on a reset)
        if (!luma_and_scd(cb, slot, prev, q, spd)) return false;
        clear(cb, {&g.scd});  // (prev against nothing is no cut)
    }
    if (!luma_and_scd(cb, slot, cur, p, spd)) return false;
    // The search walks the pyramid from the coarsest level down; the two flow images swap roles at every level and
    // every frame (the SDK's isOddFrame != isOddLevel): the search writes a, the filter reads a and writes b, the
    // scale reads b and seeds the next level down
    for (int32_t l = (int32_t)kLevels - 1; l >= 0; l--) {
        const uint32_t a = (p ^ (uint32_t)l) & 1u, b = a ^ 1u;
        const uint32_t lw = std::max(1u, g.w >> l), lh = std::max(1u, g.h >> l);
        const Res rs[]{lvl(g.luma[p], (uint32_t)l), lvl(g.luma[q], (uint32_t)l), img(g.flow[a][l]), img(g.scd),
                       ubo(slot, (uint32_t)l + 1)};
        // (64 threads a group, each four luma pixels across and sixteen rows down)
        if (!pass(cb, slot, P_SEARCH, rs, (groups(lw, 4) * 16 + 63) / 64, groups(lh, 16))) return false;
        const Res rf[]{img(g.flow[a][l]), l == 0 ? img(g.vec) : img(g.flow[b][l]), ubo(slot, (uint32_t)l + 1)};
        if (!pass(cb, slot, P_FILTER, rf, groups(g.fw[l], 16), groups(g.fh[l], 4))) return false;
        if (l > 0) {
            const Res rc[]{lvl(g.luma[p], (uint32_t)l), lvl(g.luma[q], (uint32_t)l), img(g.flow[b][l]),
                           img(g.flow[b][l - 1]), img(g.scd), ubo(slot, (uint32_t)l + 1)};
            if (!pass(cb, slot, P_SCALE, rc, groups(g.fw[l - 1], 4), groups(g.fh[l - 1], 4))) return false;
        }
    }
    g.parity = q;
    return true;
}

void release_all(void) {
    if (!g.dev) return;
    drop_images();
    drop_base();
    g = State();
}

FgxStatus prepare(const FgxDevice *d, uint32_t w, uint32_t h, char *why, size_t n) {
    if (g.base && g.sized && g.dev == d->dev && g.w == w && g.h == h) return FGX_READY;
    if (g.dev && g.dev != d->dev) release_all();
    if (!d->storage_ext_formats) {
        snprintf(why, n, "needs shaderStorageImageExtendedFormats");
        return FGX_UNAVAILABLE;
    }
    VkPhysicalDeviceSubgroupProperties sg{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &sg;
    vkGetPhysicalDeviceProperties2(d->phys, &p2);
    const VkSubgroupFeatureFlags want = VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_ARITHMETIC_BIT | VK_SUBGROUP_FEATURE_QUAD_BIT;
    if ((sg.supportedOperations & want) != want || !(sg.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT)) {
        snprintf(why, n, "the compute stage lacks subgroup arithmetic or quad operations (%#x)", (unsigned)sg.supportedOperations);
        return FGX_UNAVAILABLE;
    }
    for (VkFormat f : {VK_FORMAT_R8_UINT, VK_FORMAT_R16G16_SINT, VK_FORMAT_R32_UINT, VK_FORMAT_R32_SFLOAT}) {
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(d->phys, f, &fp);
        const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        if ((fp.optimalTilingFeatures & need) != need) {
            snprintf(why, n, "format %d cannot be a storage and sampled image", (int)f);
            return FGX_UNAVAILABLE;
        }
    }
    if (!g.base) {
        g.dev = d->dev;
        vkGetPhysicalDeviceMemoryProperties(d->phys, &g.mp);
        const VkDeviceSize align = std::max<VkDeviceSize>(p2.properties.limits.minUniformBufferOffsetAlignment, 16);
        g.stride = (sizeof(OfConstants) + align - 1) / align * align;
        if (const char *bad = make_base()) {
            snprintf(why, n, "FidelityFX Optical Flow: the %s was not made", bad);
            release_all();
            return FGX_FAILED;
        }
    }
    drop_images();
    g.fw[0] = groups(w, kBlock), g.fh[0] = groups(h, kBlock);
    for (uint32_t l = 1; l < kLevels; l++) g.fw[l] = (g.fw[l - 1] + 1) / 2, g.fh[l] = (g.fh[l - 1] + 1) / 2;
    g.luma_levels = std::min(kLevels, (uint32_t)floor(log2((double)std::max(w, h))) + 1u);
    bool ok = true;
    for (uint32_t i = 0; i < 2 && ok; i++) {
        ok = make_image(g.luma[i], VK_FORMAT_R8_UINT, w, h, g.luma_levels);
        for (uint32_t l = 0; l < kLevels && ok; l++) ok = make_image(g.flow[i][l], VK_FORMAT_R16G16_SINT, g.fw[l], g.fh[l]);
    }
    ok = ok && make_image(g.vec, VK_FORMAT_R16G16_SINT, g.fw[0], g.fh[0]);
    ok = ok && make_image(g.hist, VK_FORMAT_R32_UINT, kScdWidth, 1);
    ok = ok && make_image(g.prev_hist, VK_FORMAT_R32_SFLOAT, kScdWidth, 1);
    ok = ok && make_image(g.temp, VK_FORMAT_R32_UINT, 3, 1);
    ok = ok && make_image(g.scd, VK_FORMAT_R32_UINT, 3, 1);
    if (!ok) {
        drop_images();
        snprintf(why, n, "FidelityFX Optical Flow: its %ux%u images were not made", w, h);
        return FGX_FAILED;
    }
    g.w = w, g.h = h, g.sized = true, g.in_general = false, g.reset = true, g.parity = 0;
    if (!g.said) g.said = true, fgx_log("[framegen] FidelityFX Optical Flow: %ux%u, flow %ux%u (8 x 8 blocks), 7 levels\n", w, h, g.fw[0], g.fh[0]);
    return FGX_READY;
}

FgxStatus record(VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur, float t,
                 const FgxImage *out, char *why, size_t n) {
    if (!g.sized || g.w != out->w || g.h != out->h) {
        snprintf(why, n, "FidelityFX Optical Flow: no context at %ux%u", out->w, out->h);
        return FGX_FAILED;
    }
    if (!record_flow(cb, slot, prev, cur)) {
        snprintf(why, n, "FidelityFX Optical Flow: a pass could not be recorded");
        return FGX_FAILED;
    }
    Res cuts;
    cuts.buf = g.cuts, cuts.size = 16;
    const Res r[]{{prev->view, prev->layout, VK_NULL_HANDLE, 0, 0, g.linear}, {cur->view, cur->layout, VK_NULL_HANDLE, 0, 0, g.linear},
                  {g.vec.view, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE, 0, 0, g.nearest},
                  {g.scd.view, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE, 0, 0, g.nearest}, {out->view, out->layout}, cuts};
    const InterpPush push{t, g.w, g.h, kVecScale};
    if (!pass(cb, slot, P_INTERP, r, groups(g.w, 8), groups(g.h, 8), 1, &push)) {
        snprintf(why, n, "FidelityFX Optical Flow: the interpolation could not be recorded");
        return FGX_FAILED;
    }
    if (++g.records % 600 == 0 && g.cuts_map) {  // (the counter the GPU keeps, looked at every 600 frames: no wait)
        uint32_t c = *g.cuts_map;
        if (c != g.cuts_logged) fgx_log("[framegen] ffx_of: %u cuts repeated\n", c - g.cuts_logged);
        g.cuts_logged = c;
    }
    return FGX_READY;
}

void reset(void) { g.reset = true; }

}  // namespace

extern "C" const FgxOps fgx_ffx_of_ops = {prepare, record, reset, release_all};

#ifdef FGX_TESTING
extern "C" FgxStatus fgx_ffx_of_test_flow(VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur,
                                         char *why, size_t n) {
    if (!g.sized || g.w != cur->w || g.h != cur->h) {
        snprintf(why, n, "not prepared at %ux%u", cur->w, cur->h);
        return FGX_FAILED;
    }
    return record_flow(cb, slot, prev, cur) ? FGX_READY : FGX_FAILED;
}
extern "C" VkImage fgx_ffx_of_test_image(int which, uint32_t *w, uint32_t *h) {
    const Image &t = which ? g.scd : g.vec;
    *w = t.w, *h = t.h;
    return t.image;
}
#endif
#endif
