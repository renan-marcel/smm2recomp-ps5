// The startup splash screen's rules: when each part shows, where the logo goes, and the pixels and samples made from
// the original files. No SDL, no Vulkan and no clock of its own, so a PC tests it (tools/test_splash.c); the screen
// itself is runtime/nvn/vulkan/splash_screen.c. Design: docs/superpowers/specs/2026-12-27-startup-splash-design.md.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool enabled;
    bool allow_skip;                // a button or key goes to the fade-out
    double duration;                // seconds, from the first frame shown
    double fade_in, fade_out;       // the logo's; the background stays solid throughout
    double audio_fade_out;          // the end of a sound as long as the splash, or longer
    float logo_max_height, logo_max_width;  // of the screen, for the logo's visible part
    float audio_volume;
    uint8_t background[3];          // the sRGB bytes the screen shows
    const char *logo_path, *audio_path;     // under the data root (rt_data_file)
} SplashConfig;
SplashConfig splash_config_default(void);

typedef enum {
    SPLASH_UNINITIALIZED, SPLASH_LOADING, SPLASH_READY, SPLASH_FADE_IN, SPLASH_DISPLAYING, SPLASH_FADE_OUT,
    SPLASH_COMPLETED, SPLASH_FAILED
} SplashState;

// The state and opacity (0..1, SmoothStep) of the logo, `elapsed` seconds after the first frame was shown.
SplashState splash_state_at(const SplashConfig *c, double elapsed, float *opacity);

typedef struct { int x, y, w, h; } SplashRect;

// The part of an RGBA8 image that shows (alpha of 8 or more). False: nothing does.
bool splash_visible_rect(const uint8_t *rgba, int w, int h, size_t stride, SplashRect *out);

// Where a logo of logo_w x logo_h goes on the screen: centred, its shape kept, within the two limits.
SplashRect splash_layout(const SplashConfig *c, int screen_w, int screen_h, int logo_w, int logo_h);

// `src`'s part of the image at out_w x out_h (tightly packed RGBA8, straight alpha), each pixel the average of the
// area it covers. The colours are weighted by their alpha: the invisible pixels' own colour (grey in the original
// logo) never reaches an edge. `src` must lie inside the image.
void splash_scale(const uint8_t *rgba, size_t stride, SplashRect src, uint8_t *out, int out_w, int out_h);

// The frames of a sound the splash plays (at most c->duration), its last c->audio_fade_out seconds faded to silence
// when it fills the splash. A shorter sound is left as it is: silence follows it.
size_t splash_trim_audio(const SplashConfig *c, float *samples, size_t frames, int channels, int rate);
