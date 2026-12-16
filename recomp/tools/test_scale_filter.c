// runtime/nvn/scale_filter.c: the scaling filter's decision (requested -> effective, with its reason) and its kernels,
// against a double-precision reference (plan docs/superpowers/plans/2026-12-16-ps5-scale-filter.md, task 2). No GPU.
//   clang -std=gnu11 -Iruntime tools/test_scale_filter.c runtime/nvn/scale_filter.c -lm -o build/test_scale_filter
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "nvn/scale_filter.h"
#include "settings.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void expect(int mode, uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh, int kernel, bool px, bool py,
                   const char *reason) {
    ScaleDecision d = scale_decide(mode, sw, sh, dw, dh);
    CHECK(d.kernel == kernel && d.pass_x == px && d.pass_y == py && d.reason && !strcmp(d.reason, reason),
          "mode %d %ux%u -> %ux%u: kernel %d x %d y %d (%s); want %d %d %d (%s)", mode, sw, sh, dw, dh, d.kernel,
          d.pass_x, d.pass_y, d.reason ? d.reason : "null", kernel, px, py, reason);
}

int main(void) {
    const int CR = SCALE_KERNEL_CATMULL_ROM, LZ = SCALE_KERNEL_LANCZOS, NO = SCALE_KERNEL_NONE;
    // ---- auto_table (the prompt's table)
    expect(SCALE_FILTER_AUTO, 1280, 720, 1920, 1080, CR, true, true, "auto: upscale");
    expect(SCALE_FILTER_AUTO, 1920, 1080, 3840, 2160, CR, true, true, "auto: upscale");
    expect(SCALE_FILTER_AUTO, 3840, 2160, 2560, 1440, LZ, true, true, "auto: downscale");
    expect(SCALE_FILTER_AUTO, 1920, 1080, 1920, 1080, NO, false, false, "no resampling");
    expect(SCALE_FILTER_AUTO, 1440, 1080, 1440, 1080, NO, false, false, "no resampling");
    expect(SCALE_FILTER_AUTO, 1920, 1080, 2560, 1000, LZ, true, true, "auto: downscale");  // (one axis smaller)
    // ---- single_axis
    expect(SCALE_FILTER_AUTO, 1280, 720, 1920, 720, CR, true, false, "auto: upscale");
    expect(SCALE_FILTER_LANCZOS, 1280, 720, 1280, 1080, LZ, false, true, "lanczos");
    // ---- empty
    for (int m = 0; m < 4; m++) {
        expect(m, 0, 720, 1920, 1080, NO, false, false, m == SCALE_FILTER_OFF ? "off" : "empty size");
        expect(m, 1280, 720, 1920, 0, NO, false, false, m == SCALE_FILTER_OFF ? "off" : "empty size");
    }
    // ---- off and manual
    expect(SCALE_FILTER_OFF, 1280, 720, 1920, 1080, NO, false, false, "off");
    expect(SCALE_FILTER_LANCZOS, 1280, 720, 1920, 1080, LZ, true, true, "lanczos");
    expect(SCALE_FILTER_CATMULL_ROM, 2560, 1440, 1280, 720, CR, true, true, "catmull-rom");
    expect(SCALE_FILTER_CATMULL_ROM, 1280, 720, 1280, 720, NO, false, false, "no resampling");
    expect(7, 1280, 720, 1920, 1080, NO, false, false, "off");  // (an unknown mode: off)
    // ---- reduction_cap
    expect(SCALE_FILTER_AUTO, 3840, 720, 800, 720, NO, false, false, "reduction above 4x");
    expect(SCALE_FILTER_LANCZOS, 3200, 720, 800, 720, LZ, true, false, "lanczos");
    expect(SCALE_FILTER_CATMULL_ROM, 1280, 3000, 1280, 700, NO, false, false, "reduction above 4x");
    // ---- kernel_values
    CHECK(fabs(scale_kernel(CR, 0) - 1) < 1e-12 && fabs(scale_kernel(CR, 1)) < 1e-12 && fabs(scale_kernel(CR, 2)) < 1e-12,
          "Catmull-Rom 0, 1, 2");
    CHECK(fabs(scale_kernel(CR, 0.5) - 0.5625) < 1e-12 && fabs(scale_kernel(CR, 1.5) + 0.0625) < 1e-12,
          "Catmull-Rom 0.5 = %g, 1.5 = %g", scale_kernel(CR, 0.5), scale_kernel(CR, 1.5));
    CHECK(scale_kernel(CR, 2.5) == 0 && scale_kernel(LZ, 3) == 0 && scale_kernel(LZ, -3.2) == 0, "outside the support");
    CHECK(fabs(scale_kernel(LZ, 0) - 1) < 1e-12 && fabs(scale_kernel(LZ, 1)) < 1e-12 && fabs(scale_kernel(LZ, 2)) < 1e-12,
          "Lanczos 0, 1, 2");
    CHECK(fabs(scale_kernel(LZ, 0.5) - 0.6079271) < 1e-6, "Lanczos 0.5 = %.7f", scale_kernel(LZ, 0.5));
    CHECK(fabs(scale_kernel(LZ, 1e-9) - 1) < 1e-12, "Lanczos near 0");
    for (int i = 0; i < 50; i++) {
        double x = i * 0.0731;
        CHECK(scale_kernel(CR, x) == scale_kernel(CR, -x) && scale_kernel(LZ, x) == scale_kernel(LZ, -x), "symmetry at %g", x);
    }
    CHECK(scale_support(CR) == 2 && scale_support(LZ) == 3, "supports");
    CHECK(scale_max_taps(CR, 1280, 1920) == 4 && scale_max_taps(LZ, 1280, 1920) == 6 && scale_max_taps(LZ, 3200, 800) == 24,
          "taps %d %d %d", scale_max_taps(CR, 1280, 1920), scale_max_taps(LZ, 1280, 1920), scale_max_taps(LZ, 3200, 800));
    // ---- uniform_color: a constant row stays that constant (both functions, up and down)
    {
        static double s[3840], d[3840];
        static float sf[3840], df[3840];
        int sizes[2][2] = {{1280, 1920}, {3840, 2560}};
        for (int k = 0; k < 2; k++)
            for (int kern = CR; kern <= LZ; kern++) {
                int n = sizes[k][0], m = sizes[k][1];
                for (int i = 0; i < n; i++) s[i] = 0.37, sf[i] = 0.37f;
                scale_axis_ref(kern, s, n, 0, n, m, d);
                scale_axis_f(kern, sf, n, 0, n, m, df);
                double worst = 0;
                for (int j = 0; j < m; j++) worst = fmax(worst, fmax(fabs(d[j] - 0.37), fabs(df[j] - 0.37)));
                CHECK(worst < 1e-6, "uniform %d -> %d kernel %d: off by %g", n, m, kern, worst);
            }
    }
    // ---- normalization: the weights of one output pixel sum to 1 once normalised (phases and widths)
    for (int kern = CR; kern <= LZ; kern++)
        for (int k = 0; k < 3; k++) {
            double sc = k == 0 ? 1 : k == 1 ? 2 : 3.5, R = scale_support(kern);
            for (int ph = 0; ph < 10; ph++) {
                double p = 100 + ph / 10.0, sum = 0, nsum = 0;
                for (int i = (int)floor(p - R * sc) + 1; i <= (int)floor(p + R * sc); i++) sum += scale_kernel(kern, (p - i) / sc) / sc;
                for (int i = (int)floor(p - R * sc) + 1; i <= (int)floor(p + R * sc); i++) nsum += scale_kernel(kern, (p - i) / sc) / sc / sum;
                CHECK(fabs(nsum - 1) < 1e-9 && sum > 0.5, "kernel %d s %g phase %d: %g (raw %g)", kern, sc, ph, nsum, sum);
            }
        }
    // ---- impulse: 64 -> 128, symmetric about the impulse, twice the area
    for (int kern = CR; kern <= LZ; kern++) {
        double s[64] = {0}, d[128];
        s[32] = 1;
        scale_axis_ref(kern, s, 64, 0, 64, 128, d);
        double sum = 0, asym = 0;
        for (int j = 0; j < 128; j++) sum += d[j];
        for (int k = 0; k < 8; k++) asym = fmax(asym, fabs(d[64 - k] - d[65 + k]));
        CHECK(asym < 1e-9, "impulse kernel %d: asymmetric by %g", kern, asym);
        CHECK(fabs(sum - 2) < 0.02, "impulse kernel %d: area %g, not 2", kern, sum);
    }
    // ---- odd_and_fractional_sizes: the float mirror follows the reference; nothing outside the active part is read
    {
        static double s[641], d[1919];
        static float sf[641], df[1919];
        for (int i = 0; i < 641; i++) s[i] = 0.5 + 0.5 * sin(i * 0.37) * cos(i * 0.011), sf[i] = (float)s[i];
        for (int kern = CR; kern <= LZ; kern++) {
            int pairs[2][2] = {{641, 1919}, {7, 3}};
            for (int k = 0; k < 2; k++) {
                int n = pairs[k][0], m = pairs[k][1];
                scale_axis_ref(kern, s, n, 0, n, m, d);
                scale_axis_f(kern, sf, n, 0, n, m, df);
                double worst = 0;
                for (int j = 0; j < m; j++) worst = fmax(worst, fabs(d[j] - df[j]));
                CHECK(worst <= 2e-5, "kernel %d %d -> %d: float differs by %g", kern, n, m, worst);
            }
            double row[16], out[25];
            float rowf[16], outf[25];
            for (int i = 0; i < 16; i++) row[i] = i < 3 || i > 12 ? 1000.0 : (i % 3) / 2.0, rowf[i] = (float)row[i];
            int ms[2] = {7, 25};
            for (int k = 0; k < 2; k++) {
                scale_axis_ref(kern, row, 16, 3, 10, ms[k], out);
                scale_axis_f(kern, rowf, 16, 3, 10, ms[k], outf);
                double hi = 0;
                for (int j = 0; j < ms[k]; j++) hi = fmax(hi, fmax(out[j], outf[j]));
                CHECK(hi <= 1.5, "kernel %d 10 -> %d inside a 16-wide row: %g (read outside the active part)", kern, ms[k], hi);
            }
        }
    }
    // ---- clamped_output: Lanczos rings past 1 on a hard edge (why the shader clamps before encoding)
    {
        double s[32], d[96], hi = 0;
        for (int i = 0; i < 32; i++) s[i] = i < 16 ? 0 : 1;
        scale_axis_ref(LZ, s, 32, 0, 32, 96, d);
        for (int j = 0; j < 96; j++) hi = fmax(hi, d[j]);
        CHECK(hi > 1.0, "Lanczos overshoots a 0/1 edge: max %g", hi);
    }
    // ---- log_once_per_state
    {
        ScaleDecision a = scale_decide(SCALE_FILTER_AUTO, 1280, 720, 1920, 1080);
        CHECK(scale_state_changed(SCALE_FILTER_AUTO, &a, 1280, 720, 1920, 1080), "the first state is new");
        CHECK(!scale_state_changed(SCALE_FILTER_AUTO, &a, 1280, 720, 1920, 1080), "the same state again: not new");
        ScaleDecision b = scale_decide(SCALE_FILTER_LANCZOS, 1280, 720, 1920, 1080);
        CHECK(scale_state_changed(SCALE_FILTER_LANCZOS, &b, 1280, 720, 1920, 1080), "another mode: new");
        CHECK(scale_state_changed(SCALE_FILTER_LANCZOS, &b, 1280, 720, 2560, 1440), "another size: new");
        CHECK(!scale_state_changed(SCALE_FILTER_LANCZOS, &b, 1280, 720, 2560, 1440), "and then not");
    }
    // ---- percentile
    {
        double v[5] = {5, 1, 3, 2, 4};
        CHECK(scale_percentile(v, 5, 50) == 3 && scale_percentile(v, 5, 95) == 5 && scale_percentile(v, 5, 99) == 5 &&
              scale_percentile(v, 5, 0) == 1, "percentiles");
        CHECK(scale_percentile(v, 0, 50) == 0, "no samples: 0");
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
