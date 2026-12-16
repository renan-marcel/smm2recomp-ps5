// runtime/nvn/hdr.c: ranges, keys, the decision, the confirmation, the colour maths against an independent
// long double reference. From recomp/:
//   clang -std=c11 -Wall -Wextra -Iruntime tools/test_hdr.c runtime/nvn/hdr.c -lm -o /tmp/test_hdr && /tmp/test_hdr
#include "nvn/hdr.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { ++checks; if (!(c)) { ++fails; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// SMPTE ST 2084, written again here from the standard's constants
static long double pq_ref(long double nits) {
    const long double m1 = 2610.0L / 16384, m2 = 2523.0L / 4096 * 128, c1 = 3424.0L / 4096, c2 = 2413.0L / 4096 * 32,
                      c3 = 2392.0L / 4096 * 32;
    long double y = nits / 10000.0L, p = powl(y, m1);
    return powl((c1 + c2 * p) / (1 + c3 * p), m2);
}

static void ranges(void) {
    const int want[3][5] = {{400, 4000, 50, 1000}, {80, 300, 5, 200}, {60, 300, 5, 160}};
    const char *keys[3] = {"hdr_peak_nits", "hdr_paper_white_nits", "hdr_ui_white_nits"};
    for (int i = 0; i < HDR_VALUE_COUNT; i++) {
        const HdrRange *r = &hdr_ranges[i];
        CHECK(!strcmp(r->key, keys[i]), "key %d", i);
        CHECK(r->min == want[i][0] && r->max == want[i][1] && r->step == want[i][2] && r->initial == want[i][3], "range %d", i);
        CHECK(hdr_value_valid(i, r->min) && hdr_value_valid(i, r->max) && !hdr_value_valid(i, r->min - 1) &&
              !hdr_value_valid(i, r->max + 1), "limits %d", i);
        CHECK(hdr_value_clamp(i, -5) == r->min && hdr_value_clamp(i, 99999) == r->max, "clamp %d", i);
    }
    CHECK(hdr_value_parse(HDR_PEAK, "1500") == 1500, "peak parsed");
    CHECK(hdr_value_parse(HDR_PEAK, " 600 ") == 600, "spaces");
    CHECK(hdr_value_parse(HDR_PEAK, "") == 1000, "empty -> default");
    CHECK(hdr_value_parse(HDR_PEAK, "abc") == 1000, "text -> default");
    CHECK(hdr_value_parse(HDR_PEAK, "1500x") == 1000, "trailing junk -> default");
    CHECK(hdr_value_parse(HDR_PEAK, "399") == 1000, "below -> default");
    CHECK(hdr_value_parse(HDR_PEAK, "4001") == 1000, "above -> default");
    CHECK(hdr_value_parse(HDR_PAPER, "nan") == 200, "nan -> default");
    CHECK(hdr_value_parse(HDR_PAPER, "99999999999999999999") == 200, "overflow -> default");
    CHECK(hdr_value_parse(HDR_UI, "300") == 300, "ui max");
}

static void keys(void) {
    CHECK(hdr_mode_parse("off") == HDR_OFF && hdr_mode_parse("auto") == HDR_AUTO && hdr_mode_parse("hdr10") == HDR_HDR10, "modes");
    CHECK(hdr_mode_parse("") == HDR_OFF && hdr_mode_parse("HDR10") == HDR_OFF && hdr_mode_parse("on") == HDR_OFF, "unknown -> off");
    for (int m = 0; m < HDR_MODE_COUNT; m++) CHECK((int)hdr_mode_parse(hdr_mode_key((HdrMode)m)) == m, "round trip %d", m);
    CHECK(!strcmp(hdr_mode_key((HdrMode)7), "off"), "bad mode key");
    CHECK(hdr_pixel_format_parse("") == 0 && hdr_pixel_format_parse(NULL) == 0, "pixel format: empty");
    CHECK(hdr_pixel_format_parse("0x8000000000000001") == 0x8000000000000001ull, "pixel format: hex");
    CHECK(hdr_pixel_format_parse("0X1F") == 0x1F, "pixel format: upper hex");
    CHECK(hdr_pixel_format_parse("42") == 42, "pixel format: decimal");
    CHECK(hdr_pixel_format_parse("0") == 0, "pixel format: zero is none");
    CHECK(hdr_pixel_format_parse("0x12g") == 0 && hdr_pixel_format_parse("-5") == 0 && hdr_pixel_format_parse("x") == 0,
          "pixel format: junk is none");
    CHECK(hdr_pixel_format_parse("0x10000000000000000") == 0, "pixel format: overflow is none");
    CHECK(hdr_layout_parse("a2r10g10b10") == HDR_LAYOUT_A2R10G10B10 && hdr_layout_parse("a2b10g10r10") == HDR_LAYOUT_A2B10G10R10 &&
          hdr_layout_parse("") == HDR_LAYOUT_A2B10G10R10 && hdr_layout_parse("rgba") == HDR_LAYOUT_A2B10G10R10, "layouts");
    for (int l = 0; l < HDR_LAYOUT_COUNT; l++) CHECK(hdr_layout_parse(hdr_layout_key(l)) == l, "layout round trip");
}

static void decide(void) {
    HdrCaps all = {true, 0x1234, true, false}, c;
    CHECK(hdr_decide(HDR_HDR10, &all) == HDR_R_ACTIVE && hdr_decide(HDR_AUTO, &all) == HDR_R_ACTIVE, "all present");
    CHECK(hdr_decide(HDR_OFF, &all) == HDR_R_OFF, "off");
    c = (HdrCaps){false, 0, false, false};  // (today's console: the key empty, the symbol missing)
    CHECK(hdr_decide(HDR_HDR10, &c) == HDR_R_NO_PIXEL_FORMAT, "today: the pixel format");
    c = all, c.symbol = false;
    CHECK(hdr_decide(HDR_AUTO, &c) == HDR_R_NO_SYMBOL, "no symbol");
    c = all, c.offered = false;
    CHECK(hdr_decide(HDR_HDR10, &c) == HDR_R_NOT_OFFERED, "not offered");
    c = all, c.failed = true;
    CHECK(hdr_decide(HDR_HDR10, &c) == HDR_R_FAILED, "failed");
    CHECK(hdr_decide((HdrMode)9, &all) == HDR_R_OFF && hdr_decide(HDR_HDR10, NULL) == HDR_R_NO_PIXEL_FORMAT, "bad input");
}

static void confirm(void) {
    const uint64_t t0 = 5000000000ull, s = 1000000000ull;
    HdrConfirm c;
    hdr_confirm_init(&c, HDR_OFF);
    CHECK(c.saved == HDR_OFF && c.live == HDR_OFF && !c.pending && hdr_confirm_seconds(&c, t0) == -1, "init");
    CHECK(hdr_confirm_request(&c, HDR_AUTO, false, t0) && c.saved == HDR_AUTO && !c.pending, "no output change: saved at once");
    CHECK(!hdr_confirm_request(&c, HDR_HDR10, true, t0) && c.pending && c.live == HDR_HDR10 && c.saved == HDR_AUTO, "pending");
    CHECK(hdr_confirm_seconds(&c, t0) == 15 && hdr_confirm_seconds(&c, t0 + 1) == 15 && hdr_confirm_seconds(&c, t0 + 14 * s + 1) == 1,
          "countdown rounds up");
    CHECK(!hdr_confirm_tick(&c, t0 + 15 * s - 1) && c.pending, "not yet at 15 s - 1 ns");
    CHECK(hdr_confirm_tick(&c, t0 + 15 * s) && !c.pending && c.live == HDR_AUTO && c.saved == HDR_AUTO, "15 s: back");
    CHECK(!hdr_confirm_tick(&c, t0 + 60 * s), "nothing more");
    hdr_confirm_request(&c, HDR_HDR10, true, t0);
    hdr_confirm_resolve(&c, true);
    CHECK(!c.pending && c.saved == HDR_HDR10 && c.live == HDR_HDR10 && !hdr_confirm_tick(&c, t0 + 99 * s), "kept");
    hdr_confirm_request(&c, HDR_OFF, true, t0);
    hdr_confirm_resolve(&c, false);
    CHECK(!c.pending && c.saved == HDR_HDR10 && c.live == HDR_HDR10, "reverted");
    CHECK(!hdr_confirm_request(&c, HDR_HDR10, true, t0) && !c.pending, "the same mode: nothing");
    // a second change while one is pending: the saved one stays, the clock starts again
    hdr_confirm_request(&c, HDR_OFF, true, t0);
    hdr_confirm_request(&c, HDR_AUTO, true, t0 + 10 * s);
    CHECK(c.pending && c.saved == HDR_HDR10 && c.live == HDR_AUTO && hdr_confirm_seconds(&c, t0 + 10 * s) == 15, "restarted");
    // back to the saved mode while pending: nothing pending any more
    CHECK(!hdr_confirm_request(&c, HDR_HDR10, true, t0 + 11 * s) && !c.pending && c.live == HDR_HDR10, "back to saved");
    // a clock that goes back (it should not): still pending, never negative
    hdr_confirm_request(&c, HDR_OFF, true, t0);
    CHECK(hdr_confirm_seconds(&c, t0 - s) == 15 && !hdr_confirm_tick(&c, t0 - s), "clock before the request");
    CHECK(hdr_confirm_seconds(&c, t0 + 20 * s) == 1, "past the deadline, not yet ticked: still 1 s");
    CHECK(HDR_R_OFF == 0, "a store that knows nothing reads SDR, off");
}

static void colour(void) {
    const double nits[] = {0, 100, 1000, 10000};
    for (int i = 0; i < 4; i++) {
        double e = hdr_pq_encode(nits[i]);
        CHECK(fabsl((long double)e - pq_ref(nits[i])) < 1e-12L, "pq %g: %.15f", nits[i], e);
        CHECK(fabs(hdr_pq_decode(e) - nits[i]) < 1e-9 * (1 + nits[i]), "pq round trip %g", nits[i]);
    }
    CHECK(hdr_pq_encode(0) < 1e-6 && fabs(hdr_pq_encode(10000) - 1) < 1e-12, "pq ends");
    CHECK(fabs(hdr_pq_encode(100) - 0.508078) < 1e-6 && fabs(hdr_pq_encode(1000) - 0.751827) < 1e-6, "pq published values");
    CHECK(hdr_pq_encode(-5) == hdr_pq_encode(0) && hdr_pq_encode(20000) == 1 && hdr_pq_encode(NAN) == hdr_pq_encode(0), "pq limits");
    for (int k = 1; k < 100; k++) CHECK(hdr_pq_encode(k * 100.0) > hdr_pq_encode((k - 1) * 100.0), "pq monotonic");
    CHECK(hdr_srgb_to_linear(0) == 0 && fabs(hdr_srgb_to_linear(1) - 1) < 1e-15, "srgb ends");
    CHECK(fabs(hdr_srgb_to_linear(0.04045) - 0.04045 / 12.92) < 1e-15, "srgb linear segment");
    CHECK(fabs(hdr_srgb_to_linear(0.5) - pow((0.5 + 0.055) / 1.055, 2.4)) < 1e-15, "srgb curve");
    const double white[3] = {1, 1, 1}, red[3] = {1, 0, 0}, green[3] = {0, 1, 0}, blue[3] = {0, 0, 1};
    double o[3];
    hdr_bt709_to_bt2020(white, o);
    CHECK(fabs(o[0] - 1) < 1e-12 && fabs(o[1] - 1) < 1e-12 && fabs(o[2] - 1) < 1e-12, "white preserved");
    const double *prim[3] = {red, green, blue};
    for (int p = 0; p < 3; p++) {
        hdr_bt709_to_bt2020(prim[p], o);
        CHECK(o[0] > 0 && o[1] > 0 && o[2] > 0 && o[p] > 0.5, "primary %d inside BT.2020", p);
    }
    HdrLevels l = {200, 160, 1000};
    const double gw[3] = {1, 1, 1}, gk[3] = {0, 0, 0}, none[4] = {0, 0, 0, 0}, full_ui[4] = {1, 1, 1, 1};
    hdr_compose_ref(gw, none, &l, o);
    CHECK(fabs(o[0] - hdr_pq_encode(200)) < 1e-6 && fabs(o[1] - o[0]) < 1e-6, "game white at paper white");
    hdr_compose_ref(gk, none, &l, o);
    CHECK(o[0] < 1e-6 && o[1] < 1e-6 && o[2] < 1e-6 && hdr_pq_decode(o[0]) == 0, "black stays black");
    hdr_compose_ref(gw, full_ui, &l, o);
    CHECK(fabs(o[0] - hdr_pq_encode(160)) < 1e-6, "menu white at UI white, over the game");
    const double half[4] = {0.5, 0.5, 0.5, 0.5};  // (premultiplied white at half coverage)
    hdr_compose_ref(gk, half, &l, o);
    CHECK(fabs(o[0] - hdr_pq_encode(80)) < 1e-6, "half coverage: half of UI white in light");
    HdrLevels low = {300, 300, 400};
    hdr_compose_ref(gw, none, &low, o);
    CHECK(fabs(o[0] - hdr_pq_encode(300)) < 1e-6, "no highlight expansion: white stays at paper white");
    const double sat[3] = {0, 1, 0};
    hdr_compose_ref(sat, none, &l, o);
    CHECK(o[0] >= 0 && o[2] >= 0 && hdr_pq_decode(o[1]) <= 1000 + 1e-6, "inside 0..peak");
}

static void patterns(void) {
    HdrLevels l = {200, 160, 1000};
    CHECK(hdr_pattern_nits(0.1, 0.3, &l) == 0, "black");
    CHECK(fabs(hdr_pattern_nits(0.6, 0.3, &l) - 200) < 1e-9, "paper white");
    CHECK(fabs(hdr_pattern_nits(0.9, 0.3, &l) - 1000) < 1e-9, "peak");
    const double shadows[6] = {0.05, 0.1, 0.25, 0.5, 1, 2};
    for (int i = 0; i < 6; i++)
        CHECK(fabs(hdr_pattern_nits(0.25 + (i + 0.5) / 24.0, 0.3, &l) - shadows[i]) < 1e-12, "shadow %d", i);
    CHECK(hdr_pattern_nits(0.0, 0.8, &l) == 0 && fabs(hdr_pattern_nits(1.0, 0.8, &l) - 1000) < 1e-6, "ramp ends");
    CHECK(fabs(hdr_pq_encode(hdr_pattern_nits(0.5, 0.8, &l)) - 0.5 * hdr_pq_encode(1000)) < 1e-9, "ramp in even PQ steps");
    int vals[3] = {1000, 200, 160};
    float pc[HDR_PC_FLOATS];
    hdr_pack(pc, vals, true, false);
    CHECK(pc[0] == 200 && pc[1] == 160 && pc[2] == 1000 && pc[3] == 1 && pc[4] == 0, "pack");
}

int main(void) {
    ranges();
    keys();
    decide();
    confirm();
    colour();
    patterns();
    if (fails) printf("%d of %d checks failed\n", fails, checks);
    else printf("all passed (%d checks)\n", checks);
    return fails != 0;
}
