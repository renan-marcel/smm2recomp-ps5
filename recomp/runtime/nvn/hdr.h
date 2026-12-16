// HDR10 output (Graphics tab, docs/superpowers/specs/2026-12-16-ps5-scale-crt-hdr-design.md section 3): the pure part -
// the settings' ranges and keys, the requested -> effective decision with its reason, the 15 s confirmation of an
// output change, the colour maths (sRGB -> linear -> BT.2020 -> PQ) and the calibration patterns. No Vulkan here:
// device.c asks, hdr_compose.frag (hdr_glsl.h) does the same maths per pixel, tools/test_hdr.c checks it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { HDR_OFF, HDR_AUTO, HDR_HDR10, HDR_MODE_COUNT } HdrMode;  // (the menu's order, bind 53's value)
// why the output is what it is (bind 59's value; the menu's "Saída atual" text)
typedef enum {
    HDR_R_OFF,              // SDR: the mode is off (0: what a store that knows nothing reads)
    HDR_R_ACTIVE,           // HDR10
    HDR_R_NO_PIXEL_FORMAT,  // SDR: no hdr_videoout_pixel_format (VideoOut's HDR10 pixel format is not in any header)
    HDR_R_NO_SYMBOL,        // SDR: the driver has no wsi_videoout_set_hdr10 (PS5_Mesa before 1c38fdd)
    HDR_R_NOT_OFFERED,      // SDR: the surface does not offer the format in HDR10_ST2084
    HDR_R_FAILED,           // SDR: the HDR10 swapchain was refused
    HDR_R_COUNT
} HdrReason;

enum { HDR_PEAK, HDR_PAPER, HDR_UI, HDR_VALUE_COUNT };
typedef struct { const char *key; int min, max, step, initial; } HdrRange;  // nits
extern const HdrRange hdr_ranges[HDR_VALUE_COUNT];

// the PS5 menu's binds (settings.h settings_bind_get / _set; the generator's BINDS order)
enum { HDR_BIND_MODE = 53, HDR_BIND_PEAK = 54, HDR_BIND_PAPER = 55, HDR_BIND_UI = 56, HDR_BIND_RESTORE = 57,
       HDR_BIND_CALIBRATE = 58, HDR_BIND_STATUS = 59, HDR_BIND_KEEP = 60 };
// the Vulkan formats wsi_videoout_set_hdr10 takes (PS5_Mesa 1c38fdd), by hdr_videoout_layout
enum { HDR_LAYOUT_A2B10G10R10, HDR_LAYOUT_A2R10G10B10, HDR_LAYOUT_COUNT };
#define HDR_CONFIRM_NS 15000000000ull

const char *hdr_mode_key(HdrMode mode);            // "off", "auto", "hdr10"
HdrMode hdr_mode_parse(const char *text);          // unknown or empty: HDR_OFF
bool hdr_value_valid(int which, int nits);         // within its range
int hdr_value_parse(int which, const char *text);  // a whole integer in range, else the initial value
int hdr_value_clamp(int which, int nits);
uint64_t hdr_pixel_format_parse(const char *text);  // "0x..." or decimal, the whole text, non-zero; else 0 (none)
int hdr_layout_parse(const char *text);             // unknown or empty: HDR_LAYOUT_A2B10G10R10
const char *hdr_layout_key(int layout);

// what the platform offers: the weak symbol, the configured pixel format, the surface's formats, the last attempt
typedef struct {
    bool symbol;
    uint64_t pixel_format;
    bool offered;
    bool failed;
} HdrCaps;
HdrReason hdr_decide(HdrMode mode, const HdrCaps *caps);

// The confirmation of an output change ("Manter esta configuração?"): the live mode applies at once, the saved one
// (written to smm2.ini) only once kept; 15 s of the monotonic clock without an answer, or a refused swapchain, go back.
typedef struct {
    HdrMode saved, live;
    bool pending;
    uint64_t deadline_ns;
} HdrConfirm;
void hdr_confirm_init(HdrConfirm *c, HdrMode saved);
// the live mode becomes `mode`; true: saved at once (the output does not change), false: pending (or no change)
bool hdr_confirm_request(HdrConfirm *c, HdrMode mode, bool output_changes, uint64_t now_ns);
bool hdr_confirm_tick(HdrConfirm *c, uint64_t now_ns);  // true: the deadline passed and it went back
void hdr_confirm_resolve(HdrConfirm *c, bool keep);     // keep: saved = live; else live = saved
int hdr_confirm_seconds(const HdrConfirm *c, uint64_t now_ns);  // whole seconds left (rounded up, at least 1), -1 none pending

// ---- colour (double precision: the reference the shader is tested against)
double hdr_pq_encode(double nits);  // SMPTE ST 2084 inverse EOTF of absolute nits (10,000-nit scale), 0..1
double hdr_pq_decode(double code);  // its inverse: nits
double hdr_srgb_to_linear(double v);
void hdr_bt709_to_bt2020(const double in[3], double out[3]);
typedef struct { double paper, ui, peak; } HdrLevels;  // nits
// one output pixel: the game's sRGB-encoded colour at paper white, the menu layer's premultiplied colour and coverage
// over it at UI white; BT.2020, limited to 0..peak, PQ-encoded
void hdr_compose_ref(const double game[3], const double ui[4], const HdrLevels *l, double out[3]);
// the calibration pattern (grey, nits) at u, v in 0..1 of the screen: black, shadows, paper white, peak above, a ramp
// from black to the peak (even steps of PQ) below
double hdr_pattern_nits(double u, double v, const HdrLevels *l);
enum { HDR_PC_FLOATS = 8 };
// hdr_compose.frag's push constants: paper, ui, peak, pattern (0 / 1), has_ui (0 / 1)
void hdr_pack(float pc[HDR_PC_FLOATS], const int values[HDR_VALUE_COUNT], bool pattern, bool has_ui);

#ifdef __cplusplus
}
#endif
