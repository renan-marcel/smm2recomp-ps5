// Tests of runtime/splash.c: when the splash shows, where the logo goes, and the pixels and samples made for it.
//   cc -Wall -Iruntime tools/test_splash.c runtime/splash.c -lm -o /tmp/t && /tmp/t
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "splash.h"

static int failed;
static void check(const char *what, int ok) {
    if (!ok) failed++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}
static int near(double a, double b) { return fabs(a - b) < 1e-3; }

static void timeline(const SplashConfig *c) {
    static const struct { double t; SplashState state; float opacity; } at[] = {
        {0, SPLASH_FADE_IN, 0}, {0.15, SPLASH_FADE_IN, 0.15625f}, {0.3, SPLASH_FADE_IN, 0.5f}, {0.6, SPLASH_DISPLAYING, 1},
        {2.5, SPLASH_DISPLAYING, 1}, {4.39, SPLASH_DISPLAYING, 1}, {4.41, SPLASH_FADE_OUT, 0.999f}, {4.7, SPLASH_FADE_OUT, 0.5f},
        {4.999, SPLASH_FADE_OUT, 0}, {5.0, SPLASH_COMPLETED, 0}, {60, SPLASH_COMPLETED, 0}};
    for (size_t i = 0; i < sizeof at / sizeof *at; i++) {
        float o;
        SplashState s = splash_state_at(c, at[i].t, &o);
        char what[64];
        snprintf(what, sizeof what, "at %.3f s: state %d, opacity %.3f", at[i].t, s, o);
        check(what, s == at[i].state && near(o, at[i].opacity));
    }
    // whatever the frame rate, the splash ends at the first frame past 5 s, and the fades never go back
    static const int rates[] = {24, 30, 50, 60, 120, 144};
    for (size_t r = 0; r < sizeof rates / sizeof *rates; r++) {
        float o, before = 0;
        int n = 0, steady = 1;
        for (;; n++, before = o) {
            double t = (double)n / rates[r];
            if (splash_state_at(c, t, &o) == SPLASH_COMPLETED) break;
            if (t < 0.6 ? o < before : t > 4.4 && o > before) steady = 0;
        }
        char what[64];
        snprintf(what, sizeof what, "%d Hz: %d frames, 5 s, steady fades", rates[r], n);
        check(what, n >= 5 * rates[r] && n <= 5 * rates[r] + 1 && steady);
    }
}

static void layout(const SplashConfig *c) {
    static const int screens[][2] = {{1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160}, {1024, 768}, {720, 1280}, {3440, 1440}, {1, 1}};
    static const int logos[][2] = {{1194, 1322}, {4000, 300}, {1, 1}};
    for (size_t i = 0; i < sizeof screens / sizeof *screens; i++)
        for (size_t j = 0; j < sizeof logos / sizeof *logos; j++) {
            int w = screens[i][0], h = screens[i][1], lw = logos[j][0], lh = logos[j][1];
            SplashRect r = splash_layout(c, w, h, lw, lh);
            char what[96];
            snprintf(what, sizeof what, "%dx%d logo on %dx%d: %dx%d at %d,%d", lw, lh, w, h, r.w, r.h, r.x, r.y);
            int fits = r.w <= w * 0.8 + 1 && r.h <= h * 0.6 + 1, fills = r.w >= w * 0.8 - 1 || r.h >= h * 0.6 - 1;
            int centred = abs(2 * r.x + r.w - w) <= 1 && abs(2 * r.y + r.h - h) <= 1;
            int shape = fabs((double)r.w * lh - (double)r.h * lw) <= (lw > lh ? lw : lh);  // (to a pixel)
            check(what, fits && fills && centred && shape);
        }
}

static void pixels(void) {
    enum { W = 40, H = 30 };
    uint8_t *img = malloc(W * H * 4), out[64 * 64 * 4];
    SplashRect r;
    for (int i = 0; i < W * H; i++) memcpy(img + i * 4, (uint8_t[]){131, 128, 122, 0}, 4);  // (grey where invisible, as the logo)
    check("nothing visible", !splash_visible_rect(img, W, H, W * 4, &r));
    for (int y = 5; y < 25; y++) for (int x = 10; x < 31; x++) memcpy(img + (y * W + x) * 4, (uint8_t[]){0, 0, 0, 255}, 4);
    img[(2 * W + 3) * 4 + 3] = 5;
    check("visible part, stray alpha left out", splash_visible_rect(img, W, H, W * 4, &r) && r.x == 10 && r.y == 5 && r.w == 21 && r.h == 20);
    img[(2 * W + 3) * 4 + 3] = 0;

    SplashRect all = {0, 0, W, H};
    splash_scale(img, W * 4, all, out, W, H);
    int same = 1;
    for (int i = 0; i < W * H; i++) same &= out[i * 4 + 3] == img[i * 4 + 3] && (!out[i * 4 + 3] || !memcmp(out + i * 4, img + i * 4, 3));
    check("same size: the same pixels", same);

    static const int sizes[][2] = {{13, 10}, {17, 13}, {39, 29}, {1, 1}, {64, 48}};
    for (size_t k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        int w = sizes[k][0], h = sizes[k][1], black = 1;
        double alpha = 0;
        splash_scale(img, W * 4, all, out, w, h);
        for (int i = 0; i < w * h; i++) {
            alpha += out[i * 4 + 3] / 255.0;
            if (out[i * 4 + 3] && (out[i * 4] | out[i * 4 + 1] | out[i * 4 + 2])) black = 0;
        }
        char what[80];
        snprintf(what, sizeof what, "%dx%d: edges stay black, covers %.4f of it", w, h, alpha / (w * h));
        check(what, black && fabs(alpha / (w * h) - 21 * 20 / (double)(W * H)) < 0.004);
    }
    free(img);
}

static void audio(const SplashConfig *c) {
    enum { RATE = 44100 };
    static float s[RATE * 7 * 2];
    size_t n = sizeof s / sizeof *s;
    for (size_t i = 0; i < n; i++) s[i] = 0.5f;
    check("short: whole and untouched", splash_trim_audio(c, s, RATE * 3, 2, RATE) == RATE * 3 && s[RATE * 6 - 1] == 0.5f);
    check("7 s: 5 s played", splash_trim_audio(c, s, RATE * 7, 2, RATE) == RATE * 5);
    size_t fade = (size_t)(4.75 * RATE);
    check("full up to 4.75 s", s[(fade - 1) * 2] == 0.5f && s[(fade - 1) * 2 + 1] == 0.5f);
    int down = 1;
    for (size_t i = fade; i < RATE * 5; i++) down &= s[i * 2] <= s[(i - 1) * 2] && s[i * 2] == s[i * 2 + 1];
    check("then down to silence, both channels alike", down && s[(RATE * 5 - 1) * 2] == 0);
    for (size_t i = 0; i < n; i++) s[i] = 0.5f;
    check("exactly 5 s: faded too", splash_trim_audio(c, s, RATE * 5, 2, RATE) == RATE * 5 && s[RATE * 10 - 1] == 0);
}

int main(void) {
    SplashConfig c = splash_config_default();
    check("the settings", c.enabled && !c.allow_skip && c.duration == 5 && c.fade_in == 0.6 && c.fade_out == 0.6 && c.audio_fade_out == 0.25 &&
                              c.audio_volume == 1 && c.background[0] == 255 && c.background[1] == 206 && c.background[2] == 13);
    timeline(&c);
    layout(&c);
    pixels();
    audio(&c);
    printf("%s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
