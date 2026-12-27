// The startup splash screen (splash_screen.h). Everything is made before the first frame: the logo is scaled on the
// CPU to the exact pixels it covers, so the GPU copies it 1:1 (no mipmaps, no filtering at its edges).
#include "splash_screen.h"

#include <SDL3/SDL.h>
#include <stdatomic.h>
#include <stdlib.h>

#include "../../rt.h"
#include "../../platform.h"
#include "shaders.h"
#include "vk.h"
#include "shaders/splash_frag_spv.h"
#include "shaders/splash_vert_spv.h"

#define TAG "[SplashScreen] "

typedef struct { float rect[4]; float opacity; } Push;

typedef struct {
    const SplashConfig *c;
    SplashState state;
    // the logo
    int logo_w, logo_h;        // its visible part in the file: the shape the layout keeps
    VkImage image;
    VmaAllocation mem;
    VkImageView view;
    VkDescriptorSetLayout set_layout;
    VkDescriptorPool pool;
    VkDescriptorSet set;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    uint64_t last_seq;         // the last submission that uses them
    // the sound
    bool audio_init;
    SDL_AudioStream *stream;
    _Atomic uint64_t audio_ns; // when the device first asked for samples
} Splash;

static double ms_since(uint64_t t0) { return (double)(SDL_GetTicksNS() - t0) / 1e6; }

// A Vulkan step failed: the game goes on without the splash, unless the device is gone (fatal, as everywhere else).
static bool vk_ok(VkResult r, const char *what) {
    if (r == VK_SUCCESS) return true;
    if (r == VK_ERROR_DEVICE_LOST) VK_CHECK(r);
    LOG(TAG "%s failed: %d\n", what, (int)r);
    return false;
}

// ---- the logo
static bool create_texture(Splash *s, const uint8_t *rgba, uint32_t w, uint32_t h) {
    VkImageCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
                            .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {w, h, 1}, .mipLevels = 1, .arrayLayers = 1,
                            .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
                            .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    VmaAllocationCreateInfo ai = {.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
    if (!vk_ok(vmaCreateImage(g_vk.vma, &ci, &ai, &s->image, &s->mem, NULL), "the logo's texture")) return false;
    VkImageViewCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = s->image,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = ci.format,
                                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    if (!vk_ok(vkCreateImageView(g_vk.dev, &vi, NULL, &s->view), "the logo's view")) return false;
    // (recorded now, submitted with the first frame, before what it draws)
    s->last_seq = vk_pending_seq();
    VkCommandBuffer cb = vk_upload_cmd();
    vk_image_init_layout(cb, s->image, VK_IMAGE_ASPECT_COLOR_BIT);
    VkSpan span = vk_transient_copy(rgba, (uint64_t)w * h * 4, 16);
    VkBufferImageCopy rg = {.bufferOffset = span.off, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                            .imageExtent = {w, h, 1}};
    vkCmdCopyBufferToImage(cb, span.buf, s->image, VK_IMAGE_LAYOUT_GENERAL, 1, &rg);
    return true;
}

static bool create_pipeline(Splash *s) {
    VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo li = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b};
    if (!vk_ok(vkCreateDescriptorSetLayout(g_vk.dev, &li, NULL, &s->set_layout), "the set layout")) return false;
    VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo dpi = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &size};
    if (!vk_ok(vkCreateDescriptorPool(g_vk.dev, &dpi, NULL, &s->pool), "the descriptor pool")) return false;
    VkDescriptorSetAllocateInfo dai = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = s->pool,
                                       .descriptorSetCount = 1, .pSetLayouts = &s->set_layout};
    if (!vk_ok(vkAllocateDescriptorSets(g_vk.dev, &dai, &s->set), "the descriptor set")) return false;
    VkDescriptorImageInfo ii = {vk_default_sampler(true), s->view, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet wr = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s->set, .descriptorCount = 1,
                               .descriptorType = b.descriptorType, .pImageInfo = &ii};
    vkUpdateDescriptorSets(g_vk.dev, 1, &wr, 0, NULL);
    VkPushConstantRange range = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo pli = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                      .pSetLayouts = &s->set_layout, .pushConstantRangeCount = 1, .pPushConstantRanges = &range};
    if (!vk_ok(vkCreatePipelineLayout(g_vk.dev, &pli, NULL, &s->layout), "the pipeline layout")) return false;

    VkPipelineShaderStageCreateInfo stages[2] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
         .module = vk_module(SPLASH_VERT_SPV, sizeof SPLASH_VERT_SPV / 4), .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
         .module = vk_module(SPLASH_FRAG_SPV, sizeof SPLASH_FRAG_SPV / 4), .pName = "main"}};
    VkPipelineVertexInputStateCreateInfo in = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                 .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP};
    VkPipelineViewportStateCreateInfo vs = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
    VkPipelineRasterizationStateCreateInfo rs = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                 .polygonMode = VK_POLYGON_MODE_FILL, .lineWidth = 1};
    VkPipelineMultisampleStateCreateInfo ms = {.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                               .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineDepthStencilStateCreateInfo ds = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState cba = {
        .blendEnable = VK_TRUE, .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaBlendOp = VK_BLEND_OP_ADD, .colorWriteMask = 0xF};
    VkPipelineColorBlendStateCreateInfo cb = {.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &cba};
    VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn};
    VkPipelineRenderingCreateInfo ri = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1,
                                        .pColorAttachmentFormats = &g_vk.sdr_format};  // (with HDR10: the frame's SDR layer)
    VkGraphicsPipelineCreateInfo pi = {.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri, .stageCount = 2,
                                       .pStages = stages, .pVertexInputState = &in, .pInputAssemblyState = &ia, .pViewportState = &vs,
                                       .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &ds,
                                       .pColorBlendState = &cb, .pDynamicState = &dy, .layout = s->layout};
    bool ok = stages[0].module && stages[1].module;
    if (!ok) LOG(TAG "the shader modules failed\n");
    ok = ok && vk_ok(vkCreateGraphicsPipelines(g_vk.dev, g_vk.pcache, 1, &pi, NULL, &s->pipeline), "the pipeline");
    for (int i = 0; i < 2; i++) if (stages[i].module) vkDestroyShaderModule(g_vk.dev, stages[i].module, NULL);
    return ok;
}

static SDL_Surface *load_png(const char *path) {
#if SDL_VERSION_ATLEAST(3, 4, 0)
    SDL_Surface *file = SDL_LoadPNG(path);
    if (!file) return NULL;
    SDL_Surface *rgba = SDL_ConvertSurface(file, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(file);
    return rgba;
#else
    (void)path;
    SDL_SetError("SDL %d.%d has no PNG loader", SDL_MAJOR_VERSION, SDL_MINOR_VERSION);
    return NULL;
#endif
}

static bool load_logo(Splash *s) {
    char buf[1024];
    const char *path = rt_data_file(buf, sizeof buf, s->c->logo_path);
    uint64_t t0 = SDL_GetTicksNS();
    SDL_Surface *img = load_png(path);
    if (!img) { LOG(TAG "no logo (%s): %s\n", path, SDL_GetError()); return false; }
    SplashRect seen;
    bool ok = splash_visible_rect(img->pixels, img->w, img->h, (size_t)img->pitch, &seen);
    if (!ok) LOG(TAG "nothing visible in the logo (%s)\n", path);
    uint8_t *pixels = NULL;
    int w = 0, h = 0;
    if (ok) {
        s->logo_w = seen.w, s->logo_h = seen.h;
        SplashRect place = splash_layout(s->c, (int)g_vk.sc_extent.width, (int)g_vk.sc_extent.height, seen.w, seen.h);
        w = place.w < seen.w ? place.w : seen.w, h = place.h < seen.h ? place.h : seen.h;  // (never enlarged here)
        pixels = malloc((size_t)w * h * 4);
        ok = pixels != NULL;
        if (ok) splash_scale(img->pixels, (size_t)img->pitch, seen, pixels, w, h);
        LOG(TAG "Logo loaded: %dx%d, visible %dx%d at %d,%d, texture %dx%d (%.0f KiB) for %dx%d at %d,%d on %ux%u, %.1f ms\n",
            img->w, img->h, seen.w, seen.h, seen.x, seen.y, w, h, w * h * 4 / 1024.0, place.w, place.h, place.x, place.y,
            g_vk.sc_extent.width, g_vk.sc_extent.height, ms_since(t0));
    }
    SDL_DestroySurface(img);
    t0 = SDL_GetTicksNS();
    ok = ok && create_texture(s, pixels, (uint32_t)w, (uint32_t)h) && create_pipeline(s);
    free(pixels);
    if (ok) LOG(TAG "Vulkan ready: %.1f ms\n", ms_since(t0));
    return ok;
}

static void draw(Splash *s, float opacity) {
    VkCommandBuffer cb = vk_frame_cmd();
    int w = (int)g_vk.sc_extent.width, h = (int)g_vk.sc_extent.height;
    SplashRect r = splash_layout(s->c, w, h, s->logo_w, s->logo_h);
    Push push = {{2.0f * r.x / w - 1, 2.0f * r.y / h - 1, 2.0f * (r.x + r.w) / w - 1, 2.0f * (r.y + r.h) / h - 1}, opacity};
    VkViewport vp = {0, 0, (float)w, (float)h, 0, 1};
    VkRect2D sc = {{0, 0}, g_vk.sc_extent};
    vkCmdSetViewport(cb, 0, 1, &vp);
    vkCmdSetScissor(cb, 0, 1, &sc);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s->pipeline);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s->layout, 0, 1, &s->set, 0, NULL);
    vkCmdPushConstants(cb, s->layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, &push);
    vkCmdDraw(cb, 4, 1, 0, 0);
}

// ---- the sound
static void SDLCALL audio_asked(void *user, SDL_AudioStream *stream, int more, int total) {  // (SDL's audio thread)
    (void)stream, (void)more, (void)total;
    uint64_t never = 0;
    atomic_compare_exchange_strong(&((Splash *)user)->audio_ns, &never, SDL_GetTicksNS());
}

// The whole sound waits in a paused stream: the device is open and running (silent) before the first frame.
static void load_audio(Splash *s) {
    char buf[1024];
    const char *path = rt_data_file(buf, sizeof buf, s->c->audio_path);
    uint64_t t0 = SDL_GetTicksNS();
    SDL_AudioSpec spec;
    Uint8 *raw = NULL, *pcm = NULL;
    Uint32 raw_n = 0;
    int pcm_n = 0;
    if (!SDL_LoadWAV(path, &spec, &raw, &raw_n)) { LOG(TAG "no sound (%s): %s\n", path, SDL_GetError()); return; }
    SDL_AudioSpec f32 = {SDL_AUDIO_F32, spec.channels, spec.freq};
    if (!SDL_ConvertAudioSamples(&spec, raw, (int)raw_n, &f32, &pcm, &pcm_n) || !pcm_n) {
        LOG(TAG "no sound (%s): %s\n", path, pcm_n ? SDL_GetError() : "empty");
        goto done;
    }
    size_t frame = sizeof(float) * (size_t)f32.channels, frames = (size_t)pcm_n / frame;
    size_t played = splash_trim_audio(s->c, (float *)(void *)pcm, frames, f32.channels, f32.freq);
    s->audio_init = SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (s->audio_init) s->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &f32, NULL, NULL);
    if (!s->stream || !SDL_SetAudioStreamGain(s->stream, s->c->audio_volume) ||
        !SDL_PutAudioStreamData(s->stream, pcm, (int)(played * frame)) || !SDL_FlushAudioStream(s->stream) ||
        !SDL_SetAudioStreamGetCallback(s->stream, audio_asked, s)) {
        LOG(TAG "no sound: %s\n", SDL_GetError());
        if (s->stream) SDL_DestroyAudioStream(s->stream);
        s->stream = NULL;
        goto done;
    }
    LOG(TAG "Audio loaded: %d Hz, %d channels, %s, %.3f s (%.3f s played, %.0f KiB), %.1f ms\n", spec.freq, spec.channels,
        SDL_GetAudioFormatName(spec.format), (double)frames / spec.freq, (double)played / spec.freq, played * frame / 1024.0,
        ms_since(t0));
done:
    SDL_free(pcm);
    SDL_free(raw);
}

static void release(Splash *s) {
    uint64_t t0 = SDL_GetTicksNS();
    if (s->stream) SDL_DestroyAudioStream(s->stream);  // (and closes its device)
    if (s->audio_init) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    // An upload recorded for a frame that never came is submitted here; then only the splash's own work is waited for.
    if (s->last_seq && s->last_seq == vk_pending_seq()) vk_submit_extra(VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
    vk_wait_seq(s->last_seq);
    vkDestroyPipeline(g_vk.dev, s->pipeline, NULL);
    vkDestroyPipelineLayout(g_vk.dev, s->layout, NULL);
    vkDestroyDescriptorPool(g_vk.dev, s->pool, NULL);
    vkDestroyDescriptorSetLayout(g_vk.dev, s->set_layout, NULL);
    vkDestroyImageView(g_vk.dev, s->view, NULL);
    if (s->image) vmaDestroyImage(g_vk.vma, s->image, s->mem);
    LOG(TAG "Resources released: %.1f ms\n", ms_since(t0));
}

static uint64_t frame_period(void) {
    const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
    return (uint64_t)(1e9 / (m && m->refresh_rate >= 24 ? m->refresh_rate : 60));
}

bool splash_screen_run(const SplashConfig *c) {
    static bool shown;
    if (!c->enabled || shown) return true;
    shown = true;
    Splash s = {.c = c, .state = SPLASH_LOADING};
    LOG(TAG "Initializing\n");
    if (!load_logo(&s)) {
        s.state = SPLASH_FAILED;
        release(&s);
        LOG(TAG "Transitioning to game (without the splash)\n");
        return true;
    }
    load_audio(&s);
    s.state = SPLASH_READY;
    LOG(TAG "Resources ready\n");

    const float bg[4] = {c->background[0] / 255.0f, c->background[1] / 255.0f, c->background[2] / 255.0f, 1};
    const uint64_t period = frame_period(), ready = SDL_GetTicksNS();
    uint64_t start = 0, last = 0, longest = 0, skipped = 0;
    double elapsed = 0;
    unsigned frames = 0;
    bool quit = false;
    while (!quit) {
        uint64_t began = SDL_GetTicksNS();
        bool skip = false;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) quit = true;
            skip |= e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_KEY_DOWN;
        }
        if (quit) break;
        // The clock starts when the first frame is out; that frame has no logo yet (opacity 0).
        float opacity = 0;
        if (start) {
            elapsed = (double)(began - start + skipped) / 1e9;
            double fade_at = c->duration - c->fade_out;
            if (skip && c->allow_skip && elapsed < fade_at) skipped += (uint64_t)((fade_at - elapsed) * 1e9), elapsed = fade_at;
            SplashState state = splash_state_at(c, elapsed, &opacity);
            if (state != s.state) {
                if (s.state == SPLASH_FADE_IN) LOG(TAG "Fade-in completed: %.3f s\n", elapsed);
                if (state == SPLASH_FADE_OUT) LOG(TAG "Fade-out started: %.3f s\n", elapsed);
                s.state = state;
            }
            if (state == SPLASH_COMPLETED) break;
            if (skipped && s.stream) SDL_SetAudioStreamGain(s.stream, c->audio_volume * opacity);
        }
        if (vk_frame_begin(bg)) {
            draw(&s, opacity);
            s.last_seq = vk_pending_seq();
            vk_frame_end(NULL);
            uint64_t now = SDL_GetTicksNS();
            if (!start) {
                if (s.stream && !SDL_ResumeAudioStreamDevice(s.stream)) LOG(TAG "no sound: %s\n", SDL_GetError());
                start = now;
                s.state = SPLASH_FADE_IN;
                LOG(TAG "First frame submitted\n");
                if (s.stream) LOG(TAG "Audio playback started\n");
            } else if (now - last > longest) longest = now - last;
            last = now;
            frames++;
        } else if (!start && began - ready > 2000000000ull) {
            LOG(TAG "no frame could be shown in 2 s\n");
            break;
        }
        // (a V-Sync swapchain already took this long: this only paces the mailbox mode, and a window with no image)
        uint64_t took = SDL_GetTicksNS() - began;
        if (took < period * 9 / 10) plat_sleep_until_ns(plat_now_ns() + period * 9 / 10 - took);
    }
    uint64_t asked = atomic_load(&s.audio_ns);
    LOG(TAG "Playback completed: %.3f s, %u frames, longest %.1f ms, sound %+.1f ms after the first frame%s\n", elapsed, frames,
        longest / 1e6, asked ? ((double)asked - (double)start) / 1e6 : 0.0, asked ? "" : " (none played)");
    release(&s);
    LOG(TAG "%s\n", quit ? "Quit asked" : "Transitioning to game");
    return !quit;
}
