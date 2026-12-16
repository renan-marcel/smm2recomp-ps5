// Tests of runtime/nvn/output_scale.c's sizes for the PS5 menu's Internal resolution card: output_scale_size gives the
// render size each mode really gets (the same rounding as output_scale: scales go down to a multiple of 0.2, Match
// display to the nearest), plan docs/superpowers/plans/2026-12-16-ps5-menu-resolution.md.
// Built and run in WSL by the plan's t.sh:
//   clang -std=gnu11 -w -Iruntime tools/test_output_scale.c runtime/nvn/output_scale.c -lm -o /tmp/test_output_scale
#include <stdio.h>

#include "settings.h"
#include "nvn/output_scale.h"

Settings g_settings;
void rt_log(const char *fmt, ...) { (void)fmt; }

static int fails;
static void expect(double dw, double dh, int mode, int w, int h) {
    int gw = -1, gh = -1;
    output_scale_size(dw, dh, mode, &gw, &gh);
    if (gw != w || gh != h) {
        fails++;
        printf("FAIL %.0fx%.0f mode %d: %dx%d, expected %dx%d\n", dw, dh, mode, gw, gh, w, h);
    }
}

int main(void) {
    // 3840x2160 (the 2x of the Switch's image)
    expect(3840, 2160, RES_MATCH, 3840, 2160);
    expect(3840, 2160, RES_P92, 3456, 1944);
    expect(3840, 2160, RES_P83, 3072, 1728);
    expect(3840, 2160, RES_Q75, 2688, 1512);
    expect(3840, 2160, RES_P67, 2304, 1296);
    expect(3840, 2160, RES_P58, 1920, 1080);
    expect(3840, 2160, RES_Q50, 1920, 1080);
    expect(3840, 2160, RES_P33, 1152, 648);
    // 2560x1440
    expect(2560, 1440, RES_MATCH, 2688, 1512);
    expect(2560, 1440, RES_Q50, 1152, 648);
    expect(2560, 1440, RES_P92, 2304, 1296);
    // 1920x1080
    expect(1920, 1080, RES_MATCH, 1920, 1080);
    expect(1920, 1080, RES_P92, 1536, 864);
    expect(1920, 1080, RES_P83, 1536, 864);
    expect(1920, 1080, RES_P33, 384, 216);
    // the size asked never moves the game's own: what output_scale chose stays
    OutScale o;
    g_settings.res_mode = RES_MATCH;
    output_scale(3840, 2160, false, 1.0, -1, &o);
    int w, h;
    output_scale_size(1920, 1080, RES_P33, &w, &h);
    OutScale o2;
    output_scale(3840, 2160, false, 1.02, -1, &o2);
    if (o2.sx != o.sx || o2.sy != o.sy) { fails++; printf("FAIL output_scale_size changed the game's scale\n"); }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
