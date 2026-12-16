// Tests of runtime/platform/ps5/display_mode.h's Smm2PS5_PickMode: the VideoOut mode for the menu's Output resolution,
// over the list RADV's VideoOut WSI gives (PS5_Mesa src/vulkan/wsi/wsi_common_videoout.c: 3840x2160, 2560x1440 and
// 1920x1080, each its 119.88 Hz mode first when the title declares it, then 59.94 Hz), plan
// docs/superpowers/plans/2026-12-16-ps5-menu-resolution.md.
//   clang -std=c11 -w tools/test_ps5_display_mode.c -o build/test_ps5_display_mode.exe
#include <stdio.h>

#include "../runtime/platform/ps5/display_mode.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    // the driver's list with the 120 Hz modes (the title declares high frame rate)
    const uint32_t w[] = {3840, 3840, 2560, 2560, 1920, 1920};
    const uint32_t h[] = {2160, 2160, 1440, 1440, 1080, 1080};
    const uint32_t hz[] = {119880, 59940, 119880, 59940, 119880, 59940};
    CHECK(Smm2PS5_PickMode(w, h, hz, 6, 3840, 2160, 60000) == 1, "2160p at 59.94 Hz: %u", Smm2PS5_PickMode(w, h, hz, 6, 3840, 2160, 60000));
    CHECK(Smm2PS5_PickMode(w, h, hz, 6, 2560, 1440, 60000) == 3, "1440p at 59.94 Hz");
    CHECK(Smm2PS5_PickMode(w, h, hz, 6, 1920, 1080, 60000) == 5, "1080p at 59.94 Hz");
    CHECK(Smm2PS5_PickMode(w, h, hz, 6, 1920, 1080, 120000) == 4, "1080p at 119.88 Hz when asked");
    // a size the driver lacks: the largest, at the rate asked
    CHECK(Smm2PS5_PickMode(w, h, hz, 6, 1280, 720, 60000) == 1, "720p (none): the largest at 59.94 Hz: %u",
          Smm2PS5_PickMode(w, h, hz, 6, 1280, 720, 60000));
    // 59.94 Hz only (no declaration), and an older driver's one mode
    const uint32_t w2[] = {3840, 2560, 1920}, h2[] = {2160, 1440, 1080}, hz2[] = {59940, 59940, 59940};
    CHECK(Smm2PS5_PickMode(w2, h2, hz2, 3, 2560, 1440, 60000) == 1, "1440p of the 59.94 Hz list");
    CHECK(Smm2PS5_PickMode(w2, h2, hz2, 1, 1920, 1080, 60000) == 0, "the one 4K mode of an older driver");
    CHECK(Smm2PS5_PickMode(w2, h2, hz2, 0, 1920, 1080, 60000) == SMM2_PS_NO_MODE, "no mode");
    // the largest is by area, not by place in the list
    const uint32_t w3[] = {1920, 3840}, h3[] = {1080, 2160}, hz3[] = {59940, 59940};
    CHECK(Smm2PS5_PickMode(w3, h3, hz3, 2, 1280, 720, 60000) == 1, "the largest by area");
    // the output setting's sizes
    uint32_t ow, oh;
    Smm2PS5_OutputSize(0, &ow, &oh);
    CHECK(ow == 3840 && oh == 2160, "output 0: 2160p");
    Smm2PS5_OutputSize(1, &ow, &oh);
    CHECK(ow == 2560 && oh == 1440, "output 1: 1440p");
    Smm2PS5_OutputSize(2, &ow, &oh);
    CHECK(ow == 1920 && oh == 1080, "output 2: 1080p");
    Smm2PS5_OutputSize(7, &ow, &oh);
    CHECK(ow == 3840 && oh == 2160, "output out of range: 2160p");
    // frame generation (plan 2026-12-16-ps5-framegen, task 2): 119.88 Hz asked while it is on
    CHECK(Smm2PS5_TargetRefresh(true) == 119880, "frame generation on: 119.88 Hz (%u)", Smm2PS5_TargetRefresh(true));
    CHECK(Smm2PS5_TargetRefresh(false) == 60000, "off: 60 Hz (%u)", Smm2PS5_TargetRefresh(false));
    CHECK(Smm2PS5_PickMode(w, h, hz, 6, 1920, 1080, Smm2PS5_TargetRefresh(true)) == 4, "1080p at 119.88 Hz");
    CHECK(Smm2PS5_PickMode(w, h, hz, 6, 3840, 2160, Smm2PS5_TargetRefresh(true)) == 0, "2160p at 119.88 Hz");
    CHECK(Smm2PS5_PickMode(w2, h2, hz2, 3, 1920, 1080, Smm2PS5_TargetRefresh(true)) == 2,
          "no 119.88 Hz offered (the TV's output): 1080p at 59.94 Hz");
    int num = 0, den = 0;
    Smm2PS5_RefreshRational(119880, &num, &den);
    CHECK(num == 120000 && den == 1001, "119.88 Hz for SDL: %d/%d", num, den);
    Smm2PS5_RefreshRational(59940, &num, &den);
    CHECK(num == 60000 && den == 1001, "59.94 Hz for SDL: %d/%d", num, den);
    Smm2PS5_RefreshRational(50000, &num, &den);
    CHECK(num == 50000 && den == 1000, "50 Hz for SDL: %d/%d", num, den);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
