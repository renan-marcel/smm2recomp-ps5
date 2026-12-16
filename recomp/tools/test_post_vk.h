#pragma once
#include "fg_test_vk.h"

static std::vector<uint32_t> read_spv(const char *path) {
    std::vector<uint32_t> w;
    FILE *f = fopen(path, "rb");
    if (!f) return w;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    w.resize((size_t)n / 4);
    if (fread(w.data(), 4, w.size(), f) != w.size()) w.clear();
    fclose(f);
    return w;
}

struct TestPost {
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipe[2] = {};  // RGBA8, RGBA16F targets
    VkDescriptorPool dp = VK_NULL_HANDLE;
    VkSampler smp = VK_NULL_HANDLE;
};

static bool make_pass(TVk &v, TestPost &p, const std::vector<uint32_t> &vs, const std::vector<uint32_t> &fs,
                      uint32_t push_bytes = 32, VkFormat second = VK_FORMAT_R16G16B16A16_SFLOAT,
                      VkFilter filter = VK_FILTER_NEAREST, uint32_t inputs = 1) {
    VkDescriptorSetLayoutBinding b[4];
    for (uint32_t i = 0; i < inputs && i < 4; i++)
        b[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = inputs, li.pBindings = b;
    vkCreateDescriptorSetLayout(v.dev, &li, nullptr, &p.dsl);
    VkPushConstantRange r = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, push_bytes};
    VkPipelineLayoutCreateInfo pl = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1, pl.pSetLayouts = &p.dsl, pl.pushConstantRangeCount = 1, pl.pPushConstantRanges = &r;
    vkCreatePipelineLayout(v.dev, &pl, nullptr, &p.layout);
    VkShaderModule m[2];
    const std::vector<uint32_t> *code[2] = {&vs, &fs};
    for (int i = 0; i < 2; i++) {
        VkShaderModuleCreateInfo si = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        si.codeSize = code[i]->size() * 4, si.pCode = code[i]->data();
        if (vkCreateShaderModule(v.dev, &si, nullptr, &m[i]) != VK_SUCCESS) return false;
    }
    VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                             {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT, st[0].module = m[0], st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, st[1].module = m[1], st[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1, vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL, rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState cba = {};
    cba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1, cb.pAttachments = &cba;
    VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 2, dy.pDynamicStates = dyn;
    VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkFormat fmts[2] = {VK_FORMAT_R8G8B8A8_UNORM, second};
    for (int i = 0; i < 2; i++) {
        VkPipelineRenderingCreateInfo ri = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        ri.colorAttachmentCount = 1, ri.pColorAttachmentFormats = &fmts[i];
        VkGraphicsPipelineCreateInfo pi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pi.pNext = &ri, pi.stageCount = 2, pi.pStages = st, pi.pVertexInputState = &vi, pi.pInputAssemblyState = &ia;
        pi.pViewportState = &vp, pi.pRasterizationState = &rs, pi.pMultisampleState = &ms, pi.pDepthStencilState = &ds;
        pi.pColorBlendState = &cb, pi.pDynamicState = &dy, pi.layout = p.layout;
        if (vkCreateGraphicsPipelines(v.dev, VK_NULL_HANDLE, 1, &pi, nullptr, &p.pipe[i]) != VK_SUCCESS) return false;
    }
    for (auto module : m) vkDestroyShaderModule(v.dev, module, nullptr);
    VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64};
    VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = 64, dpi.poolSizeCount = 1, dpi.pPoolSizes = &ps;
    vkCreateDescriptorPool(v.dev, &dpi, nullptr, &p.dp);
    VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = sci.minFilter = filter;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCreateSampler(v.dev, &sci, nullptr, &p.smp);
    return true;
}

// Draw into the selected attachment format using the shared fullscreen vertex shader; srcs at bindings 0..n-1.
static void run_pass_n(TVk &v, TestPost &p, TImg *const *srcs, uint32_t n, TImg &dst, bool second, const float *pc,
                       uint32_t push_bytes = 32) {
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = p.dp, ai.descriptorSetCount = 1, ai.pSetLayouts = &p.dsl;
    VkDescriptorSet set;
    vkAllocateDescriptorSets(v.dev, &ai, &set);
    VkDescriptorImageInfo ii[4];
    VkWriteDescriptorSet w[4];
    for (uint32_t i = 0; i < n; i++) {
        ii[i] = {p.smp, srcs[i]->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w[i].dstSet = set, w[i].dstBinding = i, w[i].descriptorCount = 1;
        w[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, w[i].pImageInfo = &ii[i];
    }
    vkUpdateDescriptorSets(v.dev, n, w, 0, nullptr);
    VkCommandBuffer cb = tvk_begin(v);
    for (uint32_t i = 0; i < n; i++) tvk_barrier(cb, *srcs[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    tvk_barrier(cb, dst, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo ca = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    ca.imageView = dst.view, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri = {VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {dst.w, dst.h}}, ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca;
    vkCmdBeginRendering(cb, &ri);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p.pipe[second]);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p.layout, 0, 1, &set, 0, nullptr);
    VkViewport vp = {0, 0, (float)dst.w, (float)dst.h, 0, 1};
    VkRect2D sc = {{0, 0}, {dst.w, dst.h}};
    vkCmdSetViewport(cb, 0, 1, &vp);
    vkCmdSetScissor(cb, 0, 1, &sc);
    vkCmdPushConstants(cb, p.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, push_bytes, pc);
    vkCmdDraw(cb, 3, 1, 0, 0);
    vkCmdEndRendering(cb);
    tvk_submit(v);
}
static void run_pass(TVk &v, TestPost &p, TImg &src, TImg &dst, bool second, const float *pc, uint32_t push_bytes = 32) {
    TImg *one[1] = {&src};
    run_pass_n(v, p, one, 1, dst, second, pc, push_bytes);
}

static void free_pass(TVk &v, TestPost &p) {
    vkDestroyDescriptorPool(v.dev, p.dp, nullptr);
    vkDestroySampler(v.dev, p.smp, nullptr);
    for (auto pipe : p.pipe) vkDestroyPipeline(v.dev, pipe, nullptr);
    vkDestroyPipelineLayout(v.dev, p.layout, nullptr);
    vkDestroyDescriptorSetLayout(v.dev, p.dsl, nullptr);
}
