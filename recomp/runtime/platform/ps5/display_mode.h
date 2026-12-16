// VideoOut mode selection, shared by sdl_video.c and the host tests.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SMM2_PS_NO_MODE UINT32_MAX

// Index of the refresh rate closest to target_millihertz (the first on a
// tie), or SMM2_PS_NO_MODE when there is none. RADV lists 119.88 Hz first
// when the title enables high frame rate; the game is paced for 60 Hz.
static inline uint32_t Smm2PS5_PickRefresh(const uint32_t *refresh_millihertz, uint32_t count,
                                             uint32_t target_millihertz)
{
    uint32_t best = SMM2_PS_NO_MODE;
    uint32_t best_distance = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t refresh = refresh_millihertz[i];
        const uint32_t distance = refresh > target_millihertz
            ? refresh - target_millihertz : target_millihertz - refresh;
        if (best == SMM2_PS_NO_MODE || distance < best_distance) {
            best = i;
            best_distance = distance;
        }
    }
    return best;
}

// The refresh to ask VideoOut for: 119.88 Hz while frame generation is on (an in-between frame per real one: the
// game stays at 60), else 60 Hz. VideoOut offers 119.88 Hz only when the console's present output takes it (the TV,
// the console's 120 Hz setting); otherwise PickMode settles on 59.94 Hz and frame generation stays off (framegen.c).
static inline uint32_t Smm2PS5_TargetRefresh(bool frame_gen_on)
{
    return frame_gen_on ? 119880u : 60000u;
}

// A mode's refresh as SDL's display mode takes it: the NTSC rates as n/1001 (119.88 Hz = 120000/1001), others /1000
static inline void Smm2PS5_RefreshRational(uint32_t millihertz, int *num, int *den)
{
    if (millihertz == 119880u || millihertz == 59940u) {
        *num = millihertz == 119880u ? 120000 : 60000;
        *den = 1001;
    } else {
        *num = (int)millihertz;
        *den = 1000;
    }
}

// The VideoOut buffer size of the Output resolution setting (g_settings.output_res: 0 3840x2160, 1 2560x1440,
// 2 1920x1080; anything else 3840x2160). VideoOut scales each to what the TV takes.
static inline void Smm2PS5_OutputSize(int output_res, uint32_t *w, uint32_t *h)
{
    static const uint32_t sizes[3][2] = {{3840, 2160}, {2560, 1440}, {1920, 1080}};
    const int i = output_res >= 0 && output_res <= 2 ? output_res : 0;
    *w = sizes[i][0];
    *h = sizes[i][1];
}

// Index of the mode of want_w x want_h whose refresh is closest to target_millihertz (the first on a tie); when no
// mode has that size, the same choice among the largest modes (by area). SMM2_PS_NO_MODE when there is none.
static inline uint32_t Smm2PS5_PickMode(const uint32_t *w, const uint32_t *h, const uint32_t *refresh_millihertz,
                                        uint32_t count, uint32_t want_w, uint32_t want_h, uint32_t target_millihertz)
{
    uint64_t largest = 0;
    bool found = false;
    for (uint32_t i = 0; i < count; ++i) {
        found |= w[i] == want_w && h[i] == want_h;
        if ((uint64_t)w[i] * h[i] > largest) largest = (uint64_t)w[i] * h[i];
    }
    uint32_t best = SMM2_PS_NO_MODE;
    uint32_t best_distance = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (found ? (w[i] != want_w || h[i] != want_h) : (uint64_t)w[i] * h[i] != largest) continue;
        const uint32_t refresh = refresh_millihertz[i];
        const uint32_t distance = refresh > target_millihertz
            ? refresh - target_millihertz : target_millihertz - refresh;
        if (best == SMM2_PS_NO_MODE || distance < best_distance) {
            best = i;
            best_distance = distance;
        }
    }
    return best;
}
