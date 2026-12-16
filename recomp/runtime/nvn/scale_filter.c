// The scaling filter's decision and kernels (scale_filter.h).
#include "scale_filter.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../settings.h"

#define SCALE_MAX_REDUCTION 4.0
#define SCALE_PI 3.14159265358979323846

ScaleDecision scale_decide(int mode, uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh) {
    ScaleDecision d = {SCALE_KERNEL_NONE, false, false, "off"};
    if (mode != SCALE_FILTER_CATMULL_ROM && mode != SCALE_FILTER_LANCZOS && mode != SCALE_FILTER_AUTO) return d;
    if (!sw || !sh || !dw || !dh) return d.reason = "empty size", d;
    if (sw == dw && sh == dh) return d.reason = "no resampling", d;
    if ((double)sw / dw > SCALE_MAX_REDUCTION || (double)sh / dh > SCALE_MAX_REDUCTION) return d.reason = "reduction above 4x", d;
    d.pass_x = sw != dw, d.pass_y = sh != dh;
    if (mode == SCALE_FILTER_CATMULL_ROM) d.kernel = SCALE_KERNEL_CATMULL_ROM, d.reason = "catmull-rom";
    else if (mode == SCALE_FILTER_LANCZOS) d.kernel = SCALE_KERNEL_LANCZOS, d.reason = "lanczos";
    else if (dw < sw || dh < sh) d.kernel = SCALE_KERNEL_LANCZOS, d.reason = "auto: downscale";
    else d.kernel = SCALE_KERNEL_CATMULL_ROM, d.reason = "auto: upscale";
    return d;
}

static double sinc(double x) {
    double px = SCALE_PI * x;
    return px * px < 1e-8 ? 1 - px * px / 6 : sin(px) / px;
}

double scale_kernel(int kernel, double x) {
    double t = fabs(x);
    if (kernel == SCALE_KERNEL_CATMULL_ROM) {
        const double a = -0.5;
        if (t < 1) return (a + 2) * t * t * t - (a + 3) * t * t + 1;
        if (t < 2) return a * t * t * t - 5 * a * t * t + 8 * a * t - 4 * a;
        return 0;
    }
    if (kernel == SCALE_KERNEL_LANCZOS) return t < 3 ? sinc(x) * sinc(x / 3) : 0;
    return 0;
}

double scale_support(int kernel) {
    return kernel == SCALE_KERNEL_CATMULL_ROM ? 2 : kernel == SCALE_KERNEL_LANCZOS ? 3 : 0;
}

int scale_max_taps(int kernel, uint32_t n, uint32_t m) {
    double s = m && n > m ? (double)n / m : 1;
    return 2 * (int)ceil(scale_support(kernel) * s - 1e-9);
}

void scale_axis_ref(int kernel, const double *src, int len, int o, int n, int m, double *dst) {
    (void)len;
    double r = (double)n / m, s = r > 1 ? r : 1, R = scale_support(kernel) * s;
    for (int j = 0; j < m; j++) {
        double p = o + (j + 0.5) * r - 0.5, acc = 0, wsum = 0;
        for (int i = (int)floor(p - R) + 1; i <= (int)floor(p + R); i++) {
            double w = scale_kernel(kernel, (p - i) / s) / s;
            int k = i < o ? o : i > o + n - 1 ? o + n - 1 : i;
            acc += src[k] * w, wsum += w;
        }
        int near = (int)lround(p);
        near = near < o ? o : near > o + n - 1 ? o + n - 1 : near;
        dst[j] = fabs(wsum) < 1e-6 ? src[near] : acc / wsum;
    }
}

// (the shader's kernel, in float: scale_glsl.h's k(x))
static float kernel_f(int kernel, float x) {
    float t = fabsf(x);
    if (kernel == SCALE_KERNEL_CATMULL_ROM) {
        if (t < 1.0f) return (1.5f * t - 2.5f) * t * t + 1.0f;
        if (t < 2.0f) return ((-0.5f * t + 2.5f) * t - 4.0f) * t + 2.0f;
        return 0.0f;
    }
    if (t >= 3.0f) return 0.0f;
    float px = 3.14159265358979f * x, px3 = px / 3.0f;
    float a = px * px < 1e-8f ? 1.0f - px * px / 6.0f : sinf(px) / px;
    float b = px3 * px3 < 1e-8f ? 1.0f - px3 * px3 / 6.0f : sinf(px3) / px3;
    return a * b;
}

void scale_axis_f(int kernel, const float *src, int len, int o, int n, int m, float *dst) {
    (void)len;
    float r = (float)n / (float)m, s = r > 1.0f ? r : 1.0f, R = (kernel == SCALE_KERNEL_LANCZOS ? 3.0f : 2.0f) * s;
    for (int j = 0; j < m; j++) {
        float p = (float)o + ((float)j + 0.5f) * r - 0.5f, acc = 0.0f, wsum = 0.0f;
        int first = (int)floorf(p - R) + 1, last = (int)floorf(p + R);
        for (int t = 0; t < 24; t++) {
            int i = first + t;
            if (i > last) break;
            float w = kernel_f(kernel, (p - (float)i) / s) / s;
            int k = i < o ? o : i > o + n - 1 ? o + n - 1 : i;
            acc += src[k] * w, wsum += w;
        }
        int near = (int)floorf(p + 0.5f);
        near = near < o ? o : near > o + n - 1 ? o + n - 1 : near;
        dst[j] = fabsf(wsum) < 1e-6f ? src[near] : acc / wsum;
    }
}

bool scale_state_changed(int mode, const ScaleDecision *d, uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh) {
    static struct { int mode, kernel; bool x, y; const char *reason; uint32_t sw, sh, dw, dh; bool have; } last;
    if (last.have && last.mode == mode && last.kernel == d->kernel && last.x == d->pass_x && last.y == d->pass_y &&
        last.reason == d->reason && last.sw == sw && last.sh == sh && last.dw == dw && last.dh == dh)
        return false;
    last.mode = mode, last.kernel = d->kernel, last.x = d->pass_x, last.y = d->pass_y, last.reason = d->reason;
    last.sw = sw, last.sh = sh, last.dw = dw, last.dh = dh, last.have = true;
    return true;
}

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

double scale_percentile(double *v, int n, double p) {
    if (n <= 0) return 0;
    qsort(v, (size_t)n, sizeof *v, cmp_double);
    int k = (int)ceil(p / 100.0 * n) - 1;
    return v[k < 0 ? 0 : k >= n ? n - 1 : k];
}
