// The Graphics tab's Scaling filter (settings scaling_filter, SCALE_FILTER_*): which resampling the game image's last
// scale to the screen gets, and its kernels. Pure (tools/test_scale_filter.c); the GPU pass is
// runtime/nvn/vulkan/scale_glsl.h, run by exec.c post_process. Spec:
// docs/superpowers/specs/2026-12-16-ps5-scale-crt-hdr-design.md ("1. Filtro de Escala").
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { SCALE_KERNEL_NONE = 0, SCALE_KERNEL_CATMULL_ROM = 1, SCALE_KERNEL_LANCZOS = 2 };
// The effective choice: a kernel and the axes it runs on (none: the path of before), and why, as a fixed string.
typedef struct {
    int kernel;
    bool pass_x, pass_y;
    const char *reason;
} ScaleDecision;

// mode: SCALE_FILTER_* (an unknown one is off). sw x sh: the whole source image; dw x dh: its size in the window.
// Off: none. An empty size: none. No resampling (1:1 on both axes): none. A reduction above 4x on an axis: none (the
// window is never cut; the path of before draws it). Otherwise the chosen kernel - Auto: Lanczos when an axis shrinks,
// else Catmull-Rom - on each axis whose size changes.
ScaleDecision scale_decide(int mode, uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh);
double scale_kernel(int kernel, double x);  // K(x): Keys' cubic (a = -0.5) or Lanczos-3; 0 outside its support
double scale_support(int kernel);           // 2 (Catmull-Rom), 3 (Lanczos), 0 (none)
// samples per output pixel on an axis of n source pixels scaled to m: 2 * ceil(R * max(1, n / m))
int scale_max_taps(int kernel, uint32_t n, uint32_t m);
// One axis: src[o .. o+n-1] is the active part of a row of len values, scaled to m outputs. Pixel centres:
// p = o + (j + 0.5) n / m - 0.5, s = max(1, n / m), w(i) = K((p - i) / s) / s, normalised; the index is clamped to the
// active part after its weight is taken. _ref in double; _f in float, in the shader's order of operations.
void scale_axis_ref(int kernel, const double *src, int len, int o, int n, int m, double *dst);
void scale_axis_f(int kernel, const float *src, int len, int o, int n, int m, float *dst);
// true when (mode, the decision, the sizes) differ from the last call's: the log's one line per state
bool scale_state_changed(int mode, const ScaleDecision *d, uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh);
// the p-th percentile (0..100, nearest rank) of v[0..n-1], sorting v; 0 for none
double scale_percentile(double *v, int n, double p);
