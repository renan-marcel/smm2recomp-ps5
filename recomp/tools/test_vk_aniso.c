// runtime/nvn/vulkan/aniso.h: which samplers get anisotropic filtering, and how much (no GPU needed)
//   clang -std=gnu11 -Iruntime tools/test_vk_aniso.c -o build/test_vk_aniso && build/test_vk_aniso
#include <stdio.h>

#include "nvn/vulkan/aniso.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    // NVN min filters: 0 nearest, 1 linear, 2 nearest+nearest mip, 3 linear+nearest mip, 4 nearest+linear mip,
    // 5 linear+linear mip
    CHECK(vk_aniso_level(1, 5, false, 0, true, 16) == 1, "off: the game's 1x stays off");
    CHECK(vk_aniso_level(4, 5, false, 0, true, 16) == 4, "off: the game's own 4x stays");
    CHECK(vk_aniso_level(1, 5, false, 16, true, 16) == 16, "16x on a linear mipmapped sampler");
    CHECK(vk_aniso_level(1, 3, false, 8, true, 16) == 8, "8x on linear + nearest mip");
    CHECK(vk_aniso_level(1, 2, false, 16, true, 16) == 1, "nearest + mip (pixel art): untouched");
    CHECK(vk_aniso_level(1, 4, false, 16, true, 16) == 1, "nearest min + linear mip: untouched");
    CHECK(vk_aniso_level(1, 1, false, 16, true, 16) == 1, "linear without mips: untouched");
    CHECK(vk_aniso_level(1, 0, false, 16, true, 16) == 1, "nearest without mips: untouched");
    CHECK(vk_aniso_level(1, 5, true, 16, true, 16) == 1, "a shadow (compare) sampler: untouched");
    CHECK(vk_aniso_level(16, 5, false, 2, true, 16) == 16, "the option never lowers the game's level");
    CHECK(vk_aniso_level(1, 5, false, 16, true, 8) == 8, "kept within the device's maximum");
    CHECK(vk_aniso_level(32, 5, false, 0, true, 64) == 16, "never above 16x");
    CHECK(vk_aniso_level(8, 5, false, 16, false, 16) == 1, "no samplerAnisotropy feature: none at all");
    CHECK(vk_aniso_level(1, 5, false, 16, true, 1) == 1, "a device maximum of 1: none");
    CHECK(vk_aniso_level(1.5f, 2, false, 0, true, 16) == 1.5f, "the game's own level on any filter, as before");
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
