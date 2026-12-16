// Tests of runtime/settings.c's menu bridge (settings_bind_get / _set): the settings' own binds, mods_order kept in the
// file, the mod binds forwarded to the game (plan docs/superpowers/plans/2026-12-15-ps5-menu-mods.md, task 2).
// Built and run in WSL by the plan's t.sh (runtime/rt.h needs pthreads):
//   clang -std=gnu11 -w -Iruntime tools/test_settings_bind.c runtime/settings.c runtime/nvn/framegen_by.c runtime/nvn/crt_params.c -lm -o /tmp/test_settings_bind
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "input_bind.h"
#include "platform.h"
#include "settings.h"
#include "nvn/framegen_by.h"

// ---- what settings.c needs from the rest of the runtime
const char *const g_tunic_colours[N_TUNIC_COLOURS] = {0};
const char *const g_heart_colours[N_HEART_COLOURS] = {0};
bool bind_settings_load(const char *key, const char *val) { (void)key, (void)val; return false; }
void bind_settings_save(FILE *f) { (void)f; }
uint64_t plat_memory_used(uint64_t *left) { if (left) *left = 0; return 0; }
void rt_log(const char *fmt, ...) { (void)fmt; }
static uint64_t g_now = 1000000000ull;  // (the monotonic clock: the HDR confirmation's)
uint64_t plat_now_ns(void) { return g_now; }

// ---- the game's side of the mod binds (games/smm2/mods/ps5_mods.c in the PS5 title)
static int g_get_bind, g_set_bind = -1, g_set_v = -1, g_sets;
int game_mod_bind_get(int bind) { g_get_bind = bind; return 40 + bind; }
void game_mod_bind_set(int bind, int v) { g_set_bind = bind, g_set_v = v, g_sets++; }

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static long file_size(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fclose(f);
    return n;
}
static int file_has(const char *p, const char *line) {
    FILE *f = fopen(p, "r");
    char l[512];
    int found = 0;
    while (f && fgets(l, sizeof l, f)) found |= !strncmp(l, line, strlen(line));
    if (f) fclose(f);
    return found;
}

int settings_bind_get(int bind);

// settings_load reads the file once a process: each load is checked in a child made before the parent's first load
// (its exit status: res_mode * 4 + output_res)
#include <sys/wait.h>
#include <unistd.h>
static int load_in_child(const char *path, const char *ini) {
    pid_t pid = fork();
    if (pid == 0) {
        FILE *f = fopen(path, "w");
        fputs(ini, f);
        fclose(f);
        g_settings.res_mode = 99, g_settings.output_res = 3;
        settings_load();
        _exit(g_settings.res_mode * 4 + g_settings.output_res);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
void settings_bind_set(int bind, int v);
// (hud_corner after a load in a child)
static int load_corner_in_child(const char *path, const char *ini) {
    pid_t pid = fork();
    if (pid == 0) {
        FILE *f = fopen(path, "w");
        fputs(ini, f);
        fclose(f);
        settings_load();
        _exit(g_settings.hud_corner);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
// (touch_pointer after a load in a child)
static int load_pointer_in_child(const char *path, const char *ini) {
    pid_t pid = fork();
    if (pid == 0) {
        FILE *f = fopen(path, "w");
        fputs(ini, f);
        fclose(f);
        settings_load();
        _exit(g_settings.touch_pointer ? 1 : 0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
// (anisotropy after a load in a child)
static int load_aniso_in_child(const char *path, const char *ini) {
    pid_t pid = fork();
    if (pid == 0) {
        FILE *f = fopen(path, "w");
        fputs(ini, f);
        fclose(f);
        settings_load();
        _exit(g_settings.anisotropy);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
// (scaling_filter after a load in a child)
static int load_scale_in_child(const char *path, const char *ini) {
    pid_t pid = fork();
    if (pid == 0) {
        FILE *f = fopen(path, "w");
        fputs(ini, f);
        fclose(f);
        settings_load();
        _exit(g_settings.scaling_filter);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
// (frame_gen_by after a load in a child, as load_in_child)
static int load_fgby_in_child(const char *path, const char *ini) {
    pid_t pid = fork();
    if (pid == 0) {
        FILE *f = fopen(path, "w");
        fputs(ini, f);
        fclose(f);
        // (the child starts from the defaults: frame_gen_by built-in)
        settings_load();
        _exit(g_settings.frame_gen_by);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int crt_in_child(const char *path, const char *ini, bool validate) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (ini) {
            FILE *f = fopen(path, "w");
            if (!f) _exit(1);
            fputs(ini, f);
            fclose(f);
        }
        settings_load();
        const float *v = g_settings.crt_values;
        bool ok = validate
            ? g_settings.crt == CRT_HYLLIAN && v[0] == -20 && v[2] == 0.031f && v[3] == 0.041f &&
              v[8] == 0.72f && v[11] == 1 && v[15] == 1.25f
            : g_settings.crt == CRT_OFF && v[2] == 0.031f && v[15] == 1.25f &&
              v[CRT_PARAM_SCANLINES_INTENSITY] == 0.35f;
        _exit(!ok);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// (the HDR settings after a load in a child: 0 when they match the expectation below)
static int hdr_in_child(const char *path, const char *ini, int mode, int peak, int paper, int ui, uint64_t fmt, int layout) {
    pid_t pid = fork();
    if (pid == 0) {
        FILE *f = fopen(path, "w");
        fputs(ini, f);
        fclose(f);
        settings_load();
        const Settings *s = &g_settings;
        _exit(!(s->hdr_mode == mode && s->hdr_values[0] == peak && s->hdr_values[1] == paper && s->hdr_values[2] == ui &&
                s->hdr_pixel_format == fmt && s->hdr_layout == layout && settings_bind_get(HDR_BIND_MODE) == mode));
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void hdr(const char *path) {
    const uint64_t s = 1000000000ull;
    // ---- loading: the defaults, each corrupt value on its own, the explicit pixel format
    CHECK(hdr_in_child(path, "volume = 50\n", HDR_OFF, 1000, 200, 160, 0, HDR_LAYOUT_A2B10G10R10) == 0, "no HDR keys: defaults");
    CHECK(hdr_in_child(path, "hdr_mode = hdr10\nhdr_peak_nits = 1500\nhdr_paper_white_nits = 250\nhdr_ui_white_nits = 100\n"
                             "hdr_videoout_pixel_format = 0x1234\nhdr_videoout_layout = a2r10g10b10\n",
                       HDR_HDR10, 1500, 250, 100, 0x1234, HDR_LAYOUT_A2R10G10B10) == 0, "all HDR keys");
    CHECK(hdr_in_child(path, "hdr_mode = auto \nhdr_peak_nits = 9000\nhdr_paper_white_nits = abc\nhdr_ui_white_nits = 120\n"
                             "hdr_videoout_pixel_format = lixo\n",
                       HDR_AUTO, 1000, 200, 120, 0, HDR_LAYOUT_A2B10G10R10) == 0, "corrupt values: only theirs default");
    CHECK(hdr_in_child(path, "hdr_mode = on\nhdr_videoout_pixel_format = \n", HDR_OFF, 1000, 200, 160, 0,
                       HDR_LAYOUT_A2B10G10R10) == 0, "unknown mode: off; empty pixel format: none");

    // ---- today's console: no pixel format, no symbol - the effective output is SDR, saved at once (no change)
    HdrCaps none = {false, 0, false, false};
    settings_hdr_caps(&none);
    CHECK(settings_bind_get(HDR_BIND_STATUS) == HDR_R_OFF, "off: %d", settings_bind_get(HDR_BIND_STATUS));
    settings_bind_set(HDR_BIND_MODE, HDR_HDR10);
    CHECK(settings_bind_get(HDR_BIND_STATUS) == HDR_R_NO_PIXEL_FORMAT, "the pixel format's reason: %d",
          settings_bind_get(HDR_BIND_STATUS));
    CHECK(settings_bind_get(HDR_BIND_KEEP) == 0 && file_has(path, "hdr_mode = hdr10"), "no output change: saved at once");
    CHECK(file_has(path, "hdr_videoout_pixel_format = ") && file_has(path, "hdr_peak_nits = 1000"), "written keys");
    settings_bind_set(HDR_BIND_CALIBRATE, 1);
    CHECK(settings_bind_get(HDR_BIND_CALIBRATE) == 0 && !settings_hdr_calibrating(), "no calibration without HDR10");
    settings_bind_set(HDR_BIND_MODE, HDR_OFF);
    CHECK(file_has(path, "hdr_mode = off"), "back off, saved");

    // ---- the output available (a pixel format, the symbol, the surface's offer): a change waits for confirmation
    g_settings.hdr_pixel_format = 0x99;
    HdrCaps all = {true, 0x99, true, false};
    settings_hdr_caps(&all);
    settings_bind_set(HDR_BIND_MODE, HDR_HDR10);
    CHECK(settings_hdr_live() == HDR_HDR10 && settings_bind_get(HDR_BIND_STATUS) == HDR_R_ACTIVE, "live HDR10");
    CHECK(settings_bind_get(HDR_BIND_KEEP) == 15 && file_has(path, "hdr_mode = off"), "pending, not written");
    g_now += 14 * s;
    settings_hdr_tick(g_now);
    CHECK(settings_bind_get(HDR_BIND_KEEP) == 1 && settings_hdr_live() == HDR_HDR10, "14 s: still pending");
    g_now += s;
    settings_hdr_tick(g_now);  // (no frame needed: the clock alone)
    CHECK(settings_hdr_live() == HDR_OFF && settings_bind_get(HDR_BIND_KEEP) == 0 && file_has(path, "hdr_mode = off"),
          "15 s: back to off, nothing written");
    settings_bind_set(HDR_BIND_MODE, HDR_AUTO);
    settings_bind_set(HDR_BIND_KEEP, 1);
    CHECK(settings_hdr_live() == HDR_AUTO && g_settings.hdr_mode == HDR_AUTO && file_has(path, "hdr_mode = auto"), "kept: written");
    settings_bind_set(HDR_BIND_MODE, HDR_HDR10);  // (auto -> hdr10: the same output, saved at once)
    CHECK(settings_bind_get(HDR_BIND_KEEP) == 0 && file_has(path, "hdr_mode = hdr10"), "same output: no confirmation");
    settings_bind_set(HDR_BIND_MODE, HDR_OFF);
    settings_bind_set(HDR_BIND_KEEP, 0);
    CHECK(settings_hdr_live() == HDR_HDR10 && file_has(path, "hdr_mode = hdr10"), "reverted: HDR10 again, file untouched");
    // a refused HDR10 swapchain while a change waits: back at once
    settings_bind_set(HDR_BIND_MODE, HDR_OFF);
    settings_bind_set(HDR_BIND_KEEP, 1);
    settings_bind_set(HDR_BIND_MODE, HDR_HDR10);
    HdrCaps failed = all;
    failed.failed = true;
    settings_hdr_caps(&failed);
    CHECK(settings_hdr_live() == HDR_OFF && settings_bind_get(HDR_BIND_KEEP) == 0 && file_has(path, "hdr_mode = off"),
          "refused: back to off");
    settings_hdr_caps(&all);

    // ---- the nits and their restore
    settings_bind_set(HDR_BIND_PEAK, 1500);
    settings_bind_set(HDR_BIND_PAPER, 999);
    settings_bind_set(HDR_BIND_UI, 10);
    CHECK(settings_bind_get(HDR_BIND_PEAK) == 1500 && settings_bind_get(HDR_BIND_PAPER) == 300 &&
          settings_bind_get(HDR_BIND_UI) == 60 && file_has(path, "hdr_peak_nits = 1500"), "nits clamped and written");
    settings_bind_set(HDR_BIND_RESTORE, 1);
    CHECK(settings_bind_get(HDR_BIND_PEAK) == 1000 && settings_bind_get(HDR_BIND_PAPER) == 200 &&
          settings_bind_get(HDR_BIND_UI) == 160 && file_has(path, "hdr_ui_white_nits = 160"), "restored");

    // ---- calibration: only with HDR10 effective; cancel restores, finish keeps
    settings_bind_set(HDR_BIND_MODE, HDR_HDR10);
    settings_bind_set(HDR_BIND_KEEP, 1);
    settings_bind_set(HDR_BIND_CALIBRATE, 1);
    CHECK(settings_hdr_calibrating() && settings_bind_get(HDR_BIND_CALIBRATE) == 1, "calibrating");
    settings_bind_set(HDR_BIND_PEAK, 600);
    settings_bind_set(HDR_BIND_CALIBRATE, 0);
    CHECK(!settings_hdr_calibrating() && settings_bind_get(HDR_BIND_PEAK) == 1000 && file_has(path, "hdr_peak_nits = 1000"),
          "cancel restores");
    settings_bind_set(HDR_BIND_CALIBRATE, 1);
    settings_bind_set(HDR_BIND_PEAK, 650);
    settings_bind_set(HDR_BIND_CALIBRATE, 2);
    CHECK(!settings_hdr_calibrating() && settings_bind_get(HDR_BIND_PEAK) == 650 && file_has(path, "hdr_peak_nits = 650"),
          "finish keeps");
    settings_bind_set(HDR_BIND_CALIBRATE, 1);
    settings_bind_set(HDR_BIND_PEAK, 2000);
    settings_hdr_caps(&failed);  // (the output lost under the patterns: the calibration ends, cancelled)
    CHECK(!settings_hdr_calibrating() && settings_bind_get(HDR_BIND_PEAK) == 650, "the output lost: calibration cancelled");
    settings_hdr_caps(&all);
    settings_bind_set(HDR_BIND_MODE, HDR_OFF);
    settings_bind_set(HDR_BIND_KEEP, 1);
    g_settings.hdr_pixel_format = 0;
    settings_hdr_caps(&none);
}

int main(void) {
    static char path[] = "/tmp/test_settings_bind_XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return 2;
    setenv("LARECOMP_SETTINGS", path, 1);  // (never the player's file)
    hdr(path);

    // ---- the output and internal resolutions (plan 2026-12-16-ps5-menu-resolution)
    settings_bind_set(21, 1);
    CHECK(settings_bind_get(21) == 1 && g_settings.output_res == 1, "output 1440p: %d", settings_bind_get(21));
    CHECK(file_has(path, "output = 1440p"), "output = 1440p written");
    settings_bind_set(21, 9);
    CHECK(settings_bind_get(21) == 2, "output clamped to 1080p: %d", settings_bind_get(21));
    CHECK(file_has(path, "output = 1080p"), "output = 1080p written");
    settings_bind_set(21, -3);
    CHECK(settings_bind_get(21) == 0 && file_has(path, "output = 2160p"), "output clamped to 2160p");
    static const int modes[8] = {RES_P33, RES_Q50, RES_P58, RES_P67, RES_Q75, RES_P83, RES_P92, RES_MATCH};
    static const char *const strs[8] = {"33%", "50%", "58%", "67%", "75%", "83%", "92%", "match"};
    for (int i = 0; i < 8; i++) {
        settings_bind_set(22, i);
        CHECK(settings_bind_get(22) == i && g_settings.res_mode == modes[i], "internal %d: %d (mode %d)", i,
              settings_bind_get(22), g_settings.res_mode);
        char line[64];
        snprintf(line, sizeof line, "resolution = %s", strs[i]);
        CHECK(file_has(path, line), "%s written", line);
        char ini[80];
        snprintf(ini, sizeof ini, "output = 1440p\nresolution = %s\n", strs[i]);
        int got = load_in_child(path, ini);
        CHECK(got == modes[i] * 4 + 1, "%s read back: mode %d output %d", strs[i], got / 4, got % 4);
    }
    settings_bind_set(22, 42);
    CHECK(settings_bind_get(22) == 7, "internal clamped to 100%%: %d", settings_bind_get(22));
    int outside[] = {RES_DYNAMIC, RES_Q25, 1, 4};
    for (int i = 0; i < 4; i++) {
        g_settings.res_mode = outside[i];
        CHECK(settings_bind_get(22) == 7 && g_settings.res_mode == outside[i], "mode %d outside the menu reads 100%%, kept",
              outside[i]);
    }
    int got = load_in_child(path, "output = 720p\nresolution = 67%\n");
    CHECK(got == RES_P67 * 4 + 0, "output = 720p (not offered) loads as 2160p, 67%% as 67%%: mode %d output %d", got / 4,
          got % 4);

    // ---- the HUD's corner (bind 25): 0 top left, 1 top right, 2 bottom left, 3 bottom right; by name in the file
    CHECK(settings_bind_get(25) == 0, "the HUD starts at the top left: %d", settings_bind_get(25));
    settings_bind_set(25, 2);
    CHECK(settings_bind_get(25) == 2 && g_settings.hud_corner == 2, "bottom left: %d", settings_bind_get(25));
    CHECK(file_has(path, "hud_corner = bottom_left"), "hud_corner = bottom_left written");
    settings_bind_set(25, 9);
    CHECK(settings_bind_get(25) == 3 && file_has(path, "hud_corner = bottom_right"), "clamped to bottom right");
    settings_bind_set(25, -1);
    CHECK(settings_bind_get(25) == 0 && file_has(path, "hud_corner = top_left"), "clamped to top left");
    CHECK(load_corner_in_child(path, "hud_corner = top_right\n") == 1, "hud_corner = top_right loads");
    CHECK(load_corner_in_child(path, "hud_corner = lixo\n") == 0, "an unknown corner loads as top left");
    // ---- the touch pointer (bind 26, on by default) and the SMM1 mods (27..29, the mods' own keys)
    CHECK(settings_bind_get(26) == 1 && g_settings.touch_pointer, "the touch pointer starts on: %d", settings_bind_get(26));
    CHECK(load_pointer_in_child(path, "volume = 50\n") == 1, "no touch_pointer: on");  // (the child has the defaults)
    settings_bind_set(26, 0);
    CHECK(settings_bind_get(26) == 0 && !g_settings.touch_pointer, "touch pointer off: %d", settings_bind_get(26));
    CHECK(file_has(path, "touch_pointer = 0"), "touch_pointer = 0 written");
    CHECK(load_pointer_in_child(path, "touch_pointer = 0\n") == 0, "touch_pointer = 0 loads");
    settings_bind_set(26, 1);
    CHECK(settings_bind_get(26) == 1 && file_has(path, "touch_pointer = 1"), "touch pointer on again");
    for (int b = 27; b <= 29; b++) {
        g_sets = 0;
        settings_bind_set(b, 1);
        CHECK(g_sets == 1 && g_set_bind == b && g_set_v == 1, "bind %d goes to the mod: %d %d", b, g_set_bind, g_set_v);
        CHECK(settings_bind_get(b) == 40 + b && g_get_bind == b, "bind %d read from the mod", b);
    }
    g_sets = 0;  // (the count below is of the 12..20 loop)
    // ---- anisotropic filtering (bind 30: the menu's option index 0 off, 1 2x, 2 4x, 3 8x, 4 16x; off by default)
    CHECK(settings_bind_get(30) == 0 && g_settings.anisotropy == 0, "anisotropy starts off: %d", settings_bind_get(30));
    CHECK(load_aniso_in_child(path, "volume = 50\n") == 0, "no anisotropy key: off");
    settings_bind_set(30, 4);
    CHECK(settings_bind_get(30) == 4 && g_settings.anisotropy == 16, "16x: %d %d", settings_bind_get(30), g_settings.anisotropy);
    CHECK(file_has(path, "anisotropy = 16"), "anisotropy = 16 written");
    settings_bind_set(30, 2);
    CHECK(settings_bind_get(30) == 2 && g_settings.anisotropy == 4 && file_has(path, "anisotropy = 4"), "4x");
    settings_bind_set(30, 9);
    CHECK(settings_bind_get(30) == 4 && g_settings.anisotropy == 16, "clamped to 16x");
    settings_bind_set(30, -1);
    CHECK(settings_bind_get(30) == 0 && g_settings.anisotropy == 0 && file_has(path, "anisotropy = off"), "clamped to off");
    CHECK(load_aniso_in_child(path, "anisotropy = 8\n") == 8, "anisotropy = 8 loads");
    CHECK(load_aniso_in_child(path, "anisotropy = off\n") == 0, "anisotropy = off loads");
    CHECK(load_aniso_in_child(path, "anisotropy = 3\n") == 0, "a level that isn't 2, 4, 8 or 16 loads as off");
    CHECK(load_aniso_in_child(path, "anisotropy = 32\n") == 0, "32 loads as off");
    // ---- the scaling filter (bind 31: the menu's index 0 Catmull-Rom, 1 Lanczos, 2 Auto, 3 Off; off by default)
    CHECK(settings_bind_get(31) == 3 && g_settings.scaling_filter == SCALE_FILTER_OFF, "scaling filter starts off: %d",
          settings_bind_get(31));
    CHECK(load_scale_in_child(path, "volume = 50\n") == SCALE_FILTER_OFF, "no scaling_filter key: off");
    settings_bind_set(31, 0);
    CHECK(settings_bind_get(31) == 0 && g_settings.scaling_filter == SCALE_FILTER_CATMULL_ROM, "Catmull-Rom");
    CHECK(file_has(path, "scaling_filter = catmull_rom"), "scaling_filter = catmull_rom written");
    settings_bind_set(31, 2);
    CHECK(settings_bind_get(31) == 2 && g_settings.scaling_filter == SCALE_FILTER_AUTO &&
          file_has(path, "scaling_filter = auto"), "Auto kept as auto");
    settings_bind_set(31, 9);
    CHECK(settings_bind_get(31) == 3 && g_settings.scaling_filter == SCALE_FILTER_OFF &&
          file_has(path, "scaling_filter = off"), "clamped to Off");
    settings_bind_set(31, -1);
    CHECK(settings_bind_get(31) == 0 && g_settings.scaling_filter == SCALE_FILTER_CATMULL_ROM, "clamped to Catmull-Rom");
    settings_bind_set(31, 3);
    CHECK(load_scale_in_child(path, "scaling_filter = lanczos\n") == SCALE_FILTER_LANCZOS, "lanczos loads");
    CHECK(load_scale_in_child(path, "scaling_filter = bicubic\n") == SCALE_FILTER_OFF, "an unknown name loads as off");
    CHECK(load_scale_in_child(path, "scaling_filter = \n") == SCALE_FILTER_OFF, "an empty value loads as off");
    CHECK(crt_in_child(path, "volume = 50\n", false) == 0, "old INI keeps CRT off and loads defaults");
    CHECK(crt_in_child(path, "crt = unknown\ncrt_lottes_warpX = \n", false) == 0, "invalid CRT entries");
    CHECK(crt_in_child(path, "crt = hyllian_fast \ncrt_lottes_hardScan = -30\ncrt_lottes_warpX = NaN\n"
                            "crt_lottes_warpY = bad\ncrt_hyllian_SCANLINES = Inf\ncrt_hyllian_SHARPER = 7\n",
                       true) == 0, "CRT profile parse, non-finite fallback and range clamp");
    for (int i = 0; i < CRT_OFF; ++i) crt_reset(g_settings.crt_values, (CrtProfile)i);
    CHECK(settings_bind_get(CRT_BIND_PROFILE) == CRT_OFF, "default CRT choice");
    settings_bind_set(33, -30);
    settings_bind_set(44, 1);
    settings_bind_set(CRT_BIND_PROFILE, CRT_HYLLIAN);
    CHECK(crt_in_child(path, NULL, true) == 0, "CRT values round-trip through the INI");
    settings_bind_set(CRT_BIND_RESTORE, 1);
    CHECK(settings_bind_get(44) == 0 && settings_bind_get(33) == -20, "restore affects only the chosen profile");
    settings_bind_set(CRT_BIND_PROFILE, CRT_OFF);
    settings_bind_set(CRT_BIND_RESTORE, 1);
    CHECK(settings_bind_get(33) == -20, "restore with CRT off does nothing");
    settings_bind_set(CRT_BIND_PROFILE, CRT_LOTTES);
    settings_bind_set(CRT_BIND_RESTORE, 1);
    CHECK(settings_bind_get(33) == -8 && file_has(path, "crt_lottes_warpX = 0.031"), "restore preserves exact defaults");
    settings_bind_set(CRT_BIND_PROFILE, CRT_OFF);
    settings_bind_set(CRT_BIND_PROFILE, CRT_SCANLINES);
    settings_bind_set(CRT_BIND_SCANLINES_INTENSITY, 75);
    CHECK(settings_bind_get(CRT_BIND_SCANLINES_INTENSITY) == 75 && file_has(path, "crt = scanlines") &&
          file_has(path, "crt_scanlines_intensity = 0.75"), "Scanlines choice and intensity are saved");
    settings_bind_set(CRT_BIND_SCANLINES_INTENSITY, 120);
    CHECK(settings_bind_get(CRT_BIND_SCANLINES_INTENSITY) == 100, "Scanlines intensity is clamped");
    settings_bind_set(CRT_BIND_RESTORE, 1);
    CHECK(settings_bind_get(CRT_BIND_SCANLINES_INTENSITY) == 35 && settings_bind_get(33) == -8,
          "Scanlines restore changes only its own intensity");
    settings_bind_set(CRT_BIND_PROFILE, CRT_OFF);

    // ---- frame generation (plan 2026-12-16-ps5-framegen, task 1): frame_gen (bind 23) and frame_gen_by (bind 24)
    CHECK(load_fgby_in_child(path, "frame_gen_by = mako\n") == FG_BY_MAKO, "frame_gen_by = mako loads");
    CHECK(load_fgby_in_child(path, "frame_gen_by = lixo\n") == FG_BY_BUILTIN, "an unknown generator loads as built-in");
    CHECK(load_fgby_in_child(path, "volume = 50\n") == FG_BY_BUILTIN, "no frame_gen_by: built-in");
    settings_bind_set(24, 3);
    CHECK(settings_bind_get(24) == 3 && g_settings.frame_gen_by == FG_BY_FFX_OF, "generator 3: %d", settings_bind_get(24));
    CHECK(file_has(path, "frame_gen_by = ffx_of"), "frame_gen_by = ffx_of written");
    settings_bind_set(24, 9);
    CHECK(settings_bind_get(24) == 4, "generator clamped to 4: %d", settings_bind_get(24));
    settings_bind_set(24, -1);
    CHECK(settings_bind_get(24) == 0, "generator clamped to 0: %d", settings_bind_get(24));
    settings_bind_set(23, 1);
    CHECK(g_settings.frame_gen == FRAMEGEN_120 && settings_bind_get(23) == 1, "frame generation on: %d", g_settings.frame_gen);
    CHECK(file_has(path, "frame_gen = 120"), "frame_gen = 120 written");
    settings_bind_set(23, 0);
    CHECK(g_settings.frame_gen == FRAMEGEN_OFF && settings_bind_get(23) == 0, "frame generation off: %d", g_settings.frame_gen);
    g_settings.frame_gen = FRAMEGEN_REPLAY;
    CHECK(settings_bind_get(23) == 0, "replay (Metal's) reads as off in the menu: %d", settings_bind_get(23));
    g_settings.frame_gen = FRAMEGEN_OFF;

    settings_bind_set(11, 1);
    CHECK(settings_bind_get(11) == 1, "mods_order: %d", settings_bind_get(11));
    CHECK(file_has(path, "mods_order = 1"), "mods_order = 1 written");
    settings_bind_set(11, 7);
    CHECK(settings_bind_get(11) == 1, "mods_order clamped to 1: %d", settings_bind_get(11));
    settings_bind_set(11, 0);
    g_settings.mods_order = 1;
    settings_load();
    CHECK(g_settings.mods_order == 0, "mods_order read back: %d", g_settings.mods_order);

    long before = file_size(path);
    for (int b = 12; b <= 20; b++) {
        CHECK(settings_bind_get(b) == 40 + b && g_get_bind == b, "bind %d read from the game: %d", b, settings_bind_get(b));
        settings_bind_set(b, b & 1);
        CHECK(g_set_bind == b && g_set_v == (b & 1), "bind %d written to the game (%d = %d)", b, g_set_bind, g_set_v);
    }
    CHECK(g_sets == 9, "nine forwarded writes: %d", g_sets);
    CHECK(file_size(path) == before, "the mod binds leave smm2.ini alone (%ld -> %ld)", before, file_size(path));

    settings_bind_set(1, 105);
    CHECK(settings_bind_get(1) == 105, "volume 105 round trip: %d", settings_bind_get(1));
    before = file_size(path);
    remove(path);
    settings_bind_set(99, 1);
    CHECK(settings_bind_get(99) == 0, "an unknown bind reads 0");
    CHECK(file_size(path) == -1 && g_sets == 9, "an unknown bind writes nothing");

    remove(path);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
