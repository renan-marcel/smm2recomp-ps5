// Anisotropic filtering: the level a sampler gets (runtime/nvn/vulkan/textures.c vk_sampler). The game's own level, raised
// to the player's choice (the PS5 menu's Graphics > Anisotropic filtering: settings anisotropy, bind 30) on samplers whose
// look it cannot change: a linear minification filter over mipmaps (NVN min filter 3 linear + nearest mip, 5 linear +
// linear mip). Nearest filters (pixel art), samplers without mips and depth-compare (shadow) samplers keep the game's.
// Kept within the device's maximum and 16; none at all without the samplerAnisotropy feature. A result of 1 or less is
// off. Pure: tools/test_vk_aniso.c.
#pragma once
#include <stdbool.h>
#include <stdint.h>

static inline float vk_aniso_level(float game, uint32_t min_filter, bool compare, int forced, bool supported,
                                   float device_max) {
    if (!supported) return 1;
    float level = game > 1 ? game : 1;
    if (forced > 1 && (min_filter == 3 || min_filter == 5) && !compare && level < (float)forced) level = (float)forced;
    if (level > device_max) level = device_max;
    if (level > 16) level = 16;
    return level > 1 ? level : 1;
}
