#include "splash.h"

#include <math.h>

SplashConfig splash_config_default(void) {
    return (SplashConfig){
        .enabled = true, .allow_skip = false, .duration = 5.0, .fade_in = 0.6, .fade_out = 0.6, .audio_fade_out = 0.25,
        .logo_max_height = 0.60f, .logo_max_width = 0.80f, .audio_volume = 1.0f, .background = {0xFF, 0xCE, 0x0D},
        .logo_path = "assets/splash/logo.png", .audio_path = "assets/splash/splash.wav"};
}

static float smoothstep(double t) {
    if (!(t > 0)) return 0;
    if (t >= 1) return 1;
    return (float)(t * t * (3 - 2 * t));
}

SplashState splash_state_at(const SplashConfig *c, double elapsed, float *opacity) {
    double left = c->duration - elapsed;
    float in = c->fade_in > 0 ? smoothstep(elapsed / c->fade_in) : 1;
    float out = c->fade_out > 0 ? smoothstep(left / c->fade_out) : left > 0;
    *opacity = in < out ? in : out;
    if (left <= 0) return SPLASH_COMPLETED;
    if (left <= c->fade_out) return SPLASH_FADE_OUT;
    return elapsed < c->fade_in ? SPLASH_FADE_IN : SPLASH_DISPLAYING;
}

bool splash_visible_rect(const uint8_t *rgba, int w, int h, size_t stride, SplashRect *out) {
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; y++) {
        const uint8_t *row = rgba + (size_t)y * stride;
        for (int x = 0; x < w; x++) {
            if (row[x * 4 + 3] < 8) continue;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            y1 = y;
        }
    }
    if (x1 < 0) return false;
    *out = (SplashRect){x0, y0, x1 - x0 + 1, y1 - y0 + 1};
    return true;
}

SplashRect splash_layout(const SplashConfig *c, int screen_w, int screen_h, int logo_w, int logo_h) {
    double by_height = (double)screen_h * c->logo_max_height / logo_h, by_width = (double)screen_w * c->logo_max_width / logo_w;
    double scale = by_height < by_width ? by_height : by_width;
    int w = (int)lround(logo_w * scale), h = (int)lround(logo_h * scale);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    return (SplashRect){(screen_w - w) / 2, (screen_h - h) / 2, w, h};
}

void splash_scale(const uint8_t *rgba, size_t stride, SplashRect src, uint8_t *out, int out_w, int out_h) {
    double sx = (double)src.w / out_w, sy = (double)src.h / out_h;
    for (int y = 0; y < out_h; y++) {
        double top = y * sy, bottom = (y + 1) * sy;
        int y1 = (int)ceil(bottom - 1e-9);
        if (y1 > src.h) y1 = src.h;
        for (int x = 0; x < out_w; x++, out += 4) {
            double left = x * sx, right = (x + 1) * sx, sum[3] = {0}, alpha = 0;
            int x1 = (int)ceil(right - 1e-9);
            if (x1 > src.w) x1 = src.w;
            for (int j = (int)top; j < y1; j++) {
                const uint8_t *row = rgba + (size_t)(src.y + j) * stride + (size_t)src.x * 4;
                double wy = fmin(bottom, j + 1) - fmax(top, j);
                for (int i = (int)left; i < x1; i++) {
                    const uint8_t *p = row + (size_t)i * 4;
                    if (!p[3]) continue;
                    double a = wy * (fmin(right, i + 1) - fmax(left, i)) * p[3];
                    alpha += a;
                    for (int k = 0; k < 3; k++) sum[k] += a * p[k];
                }
            }
            for (int k = 0; k < 3; k++) out[k] = alpha > 0 ? (uint8_t)(sum[k] / alpha + 0.5) : 0;
            out[3] = (uint8_t)fmin(alpha / (sx * sy) + 0.5, 255);
        }
    }
}

size_t splash_trim_audio(const SplashConfig *c, float *samples, size_t frames, int channels, int rate) {
    size_t whole = (size_t)(c->duration * rate + 0.5);
    if (frames < whole) return frames;
    size_t fade = (size_t)(c->audio_fade_out * rate + 0.5);
    if (fade > whole) fade = whole;
    for (size_t i = 0; i < fade; i++) {  // (the last frame is silent)
        float gain = smoothstep((double)(fade - 1 - i) / fade);
        for (int k = 0; k < channels; k++) samples[(whole - fade + i) * channels + k] *= gain;
    }
    return whole;
}
