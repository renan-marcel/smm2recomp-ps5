// HDR10 output's pure part: hdr.h.
#include "hdr.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

const HdrRange hdr_ranges[HDR_VALUE_COUNT] = {
    {"hdr_peak_nits", 400, 4000, 50, 1000},
    {"hdr_paper_white_nits", 80, 300, 5, 200},
    {"hdr_ui_white_nits", 60, 300, 5, 160},
};

static const char *const k_modes[HDR_MODE_COUNT] = {"off", "auto", "hdr10"};
static const char *const k_layouts[HDR_LAYOUT_COUNT] = {"a2b10g10r10", "a2r10g10b10"};

const char *hdr_mode_key(HdrMode mode) { return (unsigned)mode < HDR_MODE_COUNT ? k_modes[mode] : k_modes[HDR_OFF]; }
HdrMode hdr_mode_parse(const char *text) {
    for (int i = 0; text && i < HDR_MODE_COUNT; i++)
        if (!strcmp(text, k_modes[i])) return (HdrMode)i;
    return HDR_OFF;
}

bool hdr_value_valid(int which, int nits) {
    return which >= 0 && which < HDR_VALUE_COUNT && nits >= hdr_ranges[which].min && nits <= hdr_ranges[which].max;
}
int hdr_value_clamp(int which, int nits) {
    const HdrRange *r = &hdr_ranges[which];
    return nits < r->min ? r->min : nits > r->max ? r->max : nits;
}
int hdr_value_parse(int which, const char *text) {
    const int initial = hdr_ranges[which].initial;
    if (!text) return initial;
    while (isspace((unsigned char)*text)) text++;
    if (!*text) return initial;
    char *end;
    errno = 0;
    long v = strtol(text, &end, 10);
    if (end == text || errno) return initial;
    while (isspace((unsigned char)*end)) end++;
    if (*end || v < hdr_ranges[which].min || v > hdr_ranges[which].max) return initial;
    return (int)v;
}

uint64_t hdr_pixel_format_parse(const char *text) {
    if (!text) return 0;
    while (isspace((unsigned char)*text)) text++;
    if (!isdigit((unsigned char)*text)) return 0;  // (no sign, no empty value)
    char *end;
    errno = 0;
    unsigned long long v = strtoull(text, &end, 0);
    if (end == text || errno) return 0;
    while (isspace((unsigned char)*end)) end++;
    return *end ? 0 : (uint64_t)v;
}
int hdr_layout_parse(const char *text) {
    for (int i = 0; text && i < HDR_LAYOUT_COUNT; i++)
        if (!strcmp(text, k_layouts[i])) return i;
    return HDR_LAYOUT_A2B10G10R10;
}
const char *hdr_layout_key(int layout) {
    return layout >= 0 && layout < HDR_LAYOUT_COUNT ? k_layouts[layout] : k_layouts[HDR_LAYOUT_A2B10G10R10];
}

HdrReason hdr_decide(HdrMode mode, const HdrCaps *caps) {
    if (mode != HDR_AUTO && mode != HDR_HDR10) return HDR_R_OFF;
    if (!caps || !caps->pixel_format) return HDR_R_NO_PIXEL_FORMAT;
    if (!caps->symbol) return HDR_R_NO_SYMBOL;
    if (!caps->offered) return HDR_R_NOT_OFFERED;
    if (caps->failed) return HDR_R_FAILED;
    return HDR_R_ACTIVE;
}

void hdr_confirm_init(HdrConfirm *c, HdrMode saved) {
    if ((unsigned)saved >= HDR_MODE_COUNT) saved = HDR_OFF;
    *c = (HdrConfirm){.saved = saved, .live = saved};
}
bool hdr_confirm_request(HdrConfirm *c, HdrMode mode, bool output_changes, uint64_t now_ns) {
    if ((unsigned)mode >= HDR_MODE_COUNT) mode = HDR_OFF;
    if (mode == c->saved) {  // (back where it was kept: nothing to confirm)
        c->live = mode, c->pending = false;
        return false;
    }
    if (mode == c->live && !c->pending) return false;
    c->live = mode;
    if (!output_changes && !c->pending) {
        c->saved = mode;
        return true;
    }
    c->pending = true;
    c->deadline_ns = now_ns + HDR_CONFIRM_NS;
    return false;
}
bool hdr_confirm_tick(HdrConfirm *c, uint64_t now_ns) {
    if (!c->pending || now_ns < c->deadline_ns) return false;
    hdr_confirm_resolve(c, false);
    return true;
}
void hdr_confirm_resolve(HdrConfirm *c, bool keep) {
    if (!c->pending) return;
    if (keep) c->saved = c->live;
    else c->live = c->saved;
    c->pending = false;
}
int hdr_confirm_seconds(const HdrConfirm *c, uint64_t now_ns) {
    if (!c->pending) return -1;
    uint64_t left = now_ns >= c->deadline_ns ? 0 : c->deadline_ns - now_ns;
    if (left > HDR_CONFIRM_NS) left = HDR_CONFIRM_NS;
    const int s = (int)((left + 999999999ull) / 1000000000ull);
    return s < 1 ? 1 : s;  // (pending until the tick takes it back)
}

// ---- colour
static const double M1 = 2610.0 / 16384, M2 = 2523.0 / 4096 * 128, C1 = 3424.0 / 4096, C2 = 2413.0 / 4096 * 32,
                    C3 = 2392.0 / 4096 * 32;
double hdr_pq_encode(double nits) {
    if (!(nits > 0)) nits = 0;  // (NaN too; 0 nits is c1^m2, about 7.3e-7, not 0)
    if (nits >= 10000) return 1;
    double p = pow(nits / 10000, M1);
    return pow((C1 + C2 * p) / (1 + C3 * p), M2);
}
double hdr_pq_decode(double code) {
    if (!(code > 0)) return 0;
    if (code >= 1) return 10000;
    double p = pow(code, 1 / M2), n = p - C1;
    if (n < 0) n = 0;
    return 10000 * pow(n / (C2 - C3 * p), 1 / M1);
}
double hdr_srgb_to_linear(double v) {
    if (!(v > 0)) return 0;
    if (v >= 1) return 1;
    return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}
// linear BT.709 -> BT.2020 (ITU-R BT.2087), from the two sets of primaries and D65 in exact arithmetic: rows sum to 1
void hdr_bt709_to_bt2020(const double in[3], double out[3]) {
    static const double m[3][3] = {{0.62740389593469903, 0.3292830383778837, 0.043313065687417225},
                                   {0.069097289358232075, 0.91954039507545871, 0.011362315566309178},
                                   {0.01639143887515028, 0.088013307877225749, 0.89559525324762401}};
    double r[3];
    for (int i = 0; i < 3; i++) r[i] = m[i][0] * in[0] + m[i][1] * in[1] + m[i][2] * in[2];
    memcpy(out, r, sizeof r);
}
void hdr_compose_ref(const double game[3], const double ui[4], const HdrLevels *l, double out[3]) {
    const double a = ui[3] < 0 ? 0 : ui[3] > 1 ? 1 : ui[3];
    double lin[3];
    for (int i = 0; i < 3; i++) {
        const double straight = a > 0 ? ui[i] / a : 0;
        lin[i] = hdr_srgb_to_linear(game[i]) * l->paper * (1 - a) + hdr_srgb_to_linear(straight) * l->ui * a;
    }
    double w[3];
    hdr_bt709_to_bt2020(lin, w);
    for (int i = 0; i < 3; i++) {
        double n = w[i] < 0 ? 0 : w[i] > l->peak ? l->peak : w[i];
        out[i] = hdr_pq_encode(n);
    }
}

double hdr_pattern_nits(double u, double v, const HdrLevels *l) {
    static const double shadows[6] = {0.05, 0.1, 0.25, 0.5, 1, 2};
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    if (v >= 0.6) return hdr_pq_decode(u * hdr_pq_encode(l->peak));  // (the ramp: even PQ steps)
    if (u < 0.25) return 0;
    if (u < 0.5) {
        int i = (int)((u - 0.25) * 24);
        return shadows[i < 0 ? 0 : i > 5 ? 5 : i];
    }
    return u < 0.75 ? l->paper : l->peak;
}

void hdr_pack(float pc[HDR_PC_FLOATS], const int values[HDR_VALUE_COUNT], bool pattern, bool has_ui) {
    memset(pc, 0, HDR_PC_FLOATS * sizeof *pc);
    pc[0] = (float)values[HDR_PAPER];
    pc[1] = (float)values[HDR_UI];
    pc[2] = (float)values[HDR_PEAK];
    pc[3] = pattern ? 1.f : 0.f;
    pc[4] = has_ui ? 1.f : 0.f;
}
