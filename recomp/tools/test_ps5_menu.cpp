// The PS5 settings preview (runtime/ui/ps5_menu.mm) on the host, without a GPU: real ImGui frames - the tab rule
// with L1 / R1 key events (one step a press, around the ends, held: no repeat, both: none), the fonts' glyphs for
// every text of both languages - then the draw lists rasterized in software over a stand-in scene, written as PPM
// images: every tab at 1080p, Gráficos at 720p / 2160p / ultrawide / a narrow window, the body scrolled, frame
// generation's modes, the slider editor, an eight-row list, en-US, the Amiibo reader's states and an empty catalog.
// Then the pad driver's way (ps5_menu_pad_route, as the PS5's gamepad.c calls it): the shortcut, the touchpad
// pointer over a card, its click opening the choice popup, Confirmar, and the HUD over the game once closed (the
// model's rules in detail: tools/test_ps5_cursor.cpp). From recomp/:
//   clang -O2 -c runtime/ps5_menu_assets.c -o build/ps5_menu_assets.o
//   clang -O2 -c runtime/zstd_lib.c -o build/zstd_lib.o
//   clang -O2 -c runtime/nvn/crt_params.c -o build/crt_params_host.o
//   clang -O2 -c runtime/guide.c -o build/guide.o
//   clang++ -std=c++17 -O2 -Ithird_party/imgui -DSMM2_PS5_GAME_LAYER=1 tools/test_ps5_menu.cpp -x c++ runtime/ui/ps5_menu.mm -x none \
//       third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp third_party/imgui/imgui_tables.cpp \
//       third_party/imgui/imgui_widgets.cpp build/crt_params_host.o build/ps5_menu_assets.o build/zstd_lib.o build/guide.o -o build/test_ps5_menu
//   build/test_ps5_menu [output folder]
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#include "imgui.h"
#include "../runtime/ui/ps5_menu.h"
#include "../runtime/platform/ps5/pad_sample.h"
#include "../runtime/ui/ps5menu/MenuModel.hpp"
#include "../runtime/nvn/crt_params.h"
#include "../runtime/ui/ps5menu/GuideText.hpp"
#include "../runtime/guide.h"

extern "C" const unsigned int g_ps5_menu_figures_bytes;  // (runtime/ps5_menu_assets.c)
static std::vector<unsigned char> g_atlas, g_figures;  // (what the preview gave the "renderer")
static int g_fig_w, g_fig_h;
extern "C" uint64_t vk_imgui_texture_rgba(const void *rgba, int w, int h) {
    const unsigned char *p = (const unsigned char *)rgba;
    if (w == 1024 && h == 1024) {
        g_atlas.assign(p, p + (size_t)w * h * 4);
        return 2;
    }
    g_figures.assign(p, p + (size_t)w * h * 4), g_fig_w = w, g_fig_h = h;
    return 3;
}
menu_ps5::Model &ps5_menu_model(void);  // runtime/ui/ps5_menu.mm (the tests' way in)
// runtime/settings.c's bridge, faked: the settings in memory (never the player's file), the saves counted
namespace data = menu_ps5::data;
static int g_fake[data::B_count], g_fake_saves;
static uint64_t g_fake_mem;
extern "C" int settings_bind_get(int b) { return b >= 0 && b < data::B_count ? g_fake[b] : 0; }
static int g_keep_answer = -1;  // (the last answer to the HDR confirmation: 1 kept, 0 reverted)
extern "C" void settings_bind_set(int b, int v) {
    if (b == data::B_hdr_keep) {  // (as settings.c: an answer ends the wait)
        g_keep_answer = v, g_fake[b] = 0;
    } else if (b == data::B_hdr_calibrate) {  // (1 starts the patterns, 2 / 0 end them)
        g_fake[b] = v == 1 && g_fake[data::B_hdr_status] == 1;
    } else if (b == CRT_BIND_RESTORE && v == 1) {
        for (int bind = CRT_BIND_FIRST; bind < data::B_count; ++bind) {
            const int i = crt_param_index(bind);
            if (i >= 0 && crt_params[i].profile == g_fake[CRT_BIND_PROFILE])
                g_fake[bind] = crt_param_to_menu(&crt_params[i], crt_params[i].initial);
        }
    } else if (b >= 0 && b < data::B_count) {
        g_fake[b] = v;
    }
    g_fake_saves++;
}
// runtime/usermods.c, faked: the player's folders in memory (never the player's mods/)
extern "C" {
#include "../runtime/usermods.h"
}
static UserMod g_um[4];
static int g_um_n, g_um_scans;
extern "C" void usermods_scan(void) { g_um_scans++; }
extern "C" int usermods_count(void) { return g_um_n; }
extern "C" bool usermods_get(int i, UserMod *out) { if (i < 0 || i >= g_um_n) return false; *out = g_um[i]; return true; }
extern "C" void usermods_set_enabled(int i, bool on, char *off, size_t cap) {
    if (i >= 0 && i < g_um_n) g_um[i].enabled = on;
    if (off && cap) off[0] = 0;
}
extern "C" void usermods_move(int i, int d) {
    if (i < 0 || i >= g_um_n || i + d < 0 || i + d >= g_um_n) return;
    UserMod t = g_um[i]; g_um[i] = g_um[i + d], g_um[i + d] = t;
}
extern "C" uint64_t settings_bind_memory(void) { return g_fake_mem; }
// the Internal resolution card's modes and sizes, faked: index i is mode 100 + i, its size the output less the mode
extern "C" int settings_internal_mode(int index) { return 100 + index; }
extern "C" void output_scale_size(double dw, double dh, int mode, int *w, int *h) { *w = (int)dw - mode, *h = (int)dh - mode; }
// runtime/nvn/vulkan/device.c, faked: the generator that made the last in-between frame (-1: none yet)
static int g_fake_active = -1;
extern "C" int framegen_by_active(void) { return g_fake_active; }
// runtime/nvn/framegen.c's counter of in-between frames shown, faked: the test adds one a game frame (120 on screen)
extern "C" uint64_t g_fg_generated = 0;
// runtime/hle/touch.c's way in for the game's touch pointer, faked: the touches the game got
struct FedTouch { int finger, kind; float x, y; };
static FedTouch g_fed[64];
static int g_fed_n;
extern "C" void touch_feed(int finger, float x, float y, int kind) {
    if (g_fed_n < 64) g_fed[g_fed_n++] = {finger, kind, x, y};
}
// a game's host-drawn image over its frame (runtime/game_hooks.c game_overlay_image), faked: 4 x 4, a sequence
static uint8_t g_ov_px[4 * 4 * 4];
static bool g_ov_on;
static uint64_t g_ov_seq = 1;
static int g_ov_asks, g_ov_streams;
extern "C" const uint8_t *game_overlay_image(int *w, int *h, int *full, uint64_t *seq) {
    g_ov_asks++;
    if (!g_ov_on) return nullptr;
    *w = *h = 4, *full = 0, *seq = g_ov_seq;
    return g_ov_px;
}
extern "C" uint64_t vk_imgui_texture_stream(const void *rgba, int w, int h) {
    (void)rgba, (void)w, (void)h;
    g_ov_streams++;
    return 5;
}

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

struct Tex { const unsigned char *px; int w, h; };
static Tex g_font_tex;

static void frame(float w, float h, bool l1 = false, bool r1 = false) {
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2(w, h);
    io.DeltaTime = 1.0f / 60;
    io.AddKeyEvent(ImGuiKey_GamepadL1, l1);
    io.AddKeyEvent(ImGuiKey_GamepadR1, r1);
    ImGui::NewFrame();
    ps5_menu_frame(w, h);
    ImGui::Render();
}

// ---- a software rasterizer for ImGui's draw data (textured, vertex-coloured triangles, clip rects, alpha over)
static void sample(const Tex &t, float u, float v, float out[4]) {
    float x = u * t.w - 0.5f, y = v * t.h - 0.5f;
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - x0, fy = y - y0;
    for (int c = 0; c < 4; c++) out[c] = 0;
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++) {
            int xx = x0 + i < 0 ? 0 : x0 + i >= t.w ? t.w - 1 : x0 + i, yy = y0 + j < 0 ? 0 : y0 + j >= t.h ? t.h - 1 : y0 + j;
            float k = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
            const unsigned char *p = t.px + ((size_t)yy * t.w + xx) * 4;
            for (int c = 0; c < 4; c++) out[c] += k * p[c] / 255.0f;
        }
}

static void raster(std::vector<float> &img, int W, int H, const ImDrawData *dd) {
    for (const ImDrawList *dl : dd->CmdLists) {
        for (const ImDrawCmd &cmd : dl->CmdBuffer) {
            if (cmd.UserCallback) continue;
            Tex t = cmd.GetTexID() == 2 ? Tex{g_atlas.data(), 1024, 1024}
                  : cmd.GetTexID() == 3 ? Tex{g_figures.data(), g_fig_w, g_fig_h} : g_font_tex;
            int cx0 = (int)fmaxf(0, cmd.ClipRect.x), cy0 = (int)fmaxf(0, cmd.ClipRect.y);
            int cx1 = (int)fminf((float)W, cmd.ClipRect.z), cy1 = (int)fminf((float)H, cmd.ClipRect.w);
            for (unsigned e = 0; e < cmd.ElemCount; e += 3) {
                const ImDrawVert *v[3];
                for (int k = 0; k < 3; k++) v[k] = &dl->VtxBuffer[cmd.VtxOffset + dl->IdxBuffer[cmd.IdxOffset + e + k]];
                float area = (v[1]->pos.x - v[0]->pos.x) * (v[2]->pos.y - v[0]->pos.y) -
                             (v[2]->pos.x - v[0]->pos.x) * (v[1]->pos.y - v[0]->pos.y);
                if (fabsf(area) < 1e-6f) continue;
                int x0 = (int)fmaxf((float)cx0, floorf(fminf(v[0]->pos.x, fminf(v[1]->pos.x, v[2]->pos.x))));
                int x1 = (int)fminf((float)cx1, ceilf(fmaxf(v[0]->pos.x, fmaxf(v[1]->pos.x, v[2]->pos.x))));
                int y0 = (int)fmaxf((float)cy0, floorf(fminf(v[0]->pos.y, fminf(v[1]->pos.y, v[2]->pos.y))));
                int y1 = (int)fminf((float)cy1, ceilf(fmaxf(v[0]->pos.y, fmaxf(v[1]->pos.y, v[2]->pos.y))));
                for (int y = y0; y < y1; y++)
                    for (int x = x0; x < x1; x++) {
                        float px = x + 0.5f, py = y + 0.5f, b[3];
                        for (int k = 0; k < 3; k++) {
                            const ImDrawVert *a = v[(k + 1) % 3], *c = v[(k + 2) % 3];
                            b[k] = ((c->pos.x - a->pos.x) * (py - a->pos.y) - (px - a->pos.x) * (c->pos.y - a->pos.y)) / area;
                        }
                        if (b[0] < 0 || b[1] < 0 || b[2] < 0) continue;
                        float u = 0, vv = 0, col[4] = {0, 0, 0, 0}, tx[4];
                        for (int k = 0; k < 3; k++) {
                            u += b[k] * v[k]->uv.x, vv += b[k] * v[k]->uv.y;
                            for (int c = 0; c < 4; c++) col[c] += b[k] * ((v[k]->col >> (8 * c)) & 255) / 255.0f;
                        }
                        sample(t, u, vv, tx);
                        float a = col[3] * tx[3];
                        float *d = &img[((size_t)y * W + x) * 3];
                        for (int c = 0; c < 3; c++) d[c] = d[c] * (1 - a) + col[c] * tx[c] * a;
                    }
            }
        }
    }
}

// a stand-in for the game behind the menu: sky, hills, ground
static std::vector<float> scene(int W, int H) {
    std::vector<float> img((size_t)W * H * 3);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float fy = (float)y / H, *d = &img[((size_t)y * W + x) * 3];
            bool ground = fy > 0.8f, hill = fy > 0.68f + 0.06f * sinf(x * 6.0f / W);
            d[0] = ground ? 0.82f : hill ? 0.29f : 0.46f + 0.05f * fy;
            d[1] = ground ? 0.45f : hill ? 0.75f : 0.57f + 0.2f * fy;
            d[2] = ground ? 0.22f : hill ? 0.60f : 0.99f - 0.03f * fy;
        }
    return img;
}

static void save_ppm(const char *path, const std::vector<float> &img, int W, int H) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); failures++; return; }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    std::vector<unsigned char> row((size_t)W * 3);
    for (int y = 0; y < H; y++) {
        for (int i = 0; i < W * 3; i++) {
            float c = img[(size_t)y * W * 3 + i];
            row[i] = (unsigned char)(c <= 0 ? 0 : c >= 1 ? 255 : c * 255 + 0.5f);
        }
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
}

static void shot(const char *dir, const char *name, int W, int H) {
    frame((float)W, (float)H, false, false);
    std::vector<float> img = scene(W, H);
    raster(img, W, H, ImGui::GetDrawData());
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    save_ppm(path, img, W, H);
    printf("wrote %s\n", path);
}

// one sample of pad 1 through the driver's route (a finger at x, y on a 1920 x 1080 touchpad)
static bool send(uint32_t b, int fingers = 0, float x = 0, float y = 0) {
    Smm2PS5PadSample s = {};
    s.buttons = b, s.rx = s.ry = 128, s.connected = 1, s.fingers = (uint8_t)fingers;
    s.touch[0].x = (uint16_t)x, s.touch[0].y = (uint16_t)y, s.touch[0].id = 1;
    s.touch_w = 1920, s.touch_h = 1080;
    bool toggled;
    ps5_menu_pad_route(0, &s, &toggled);
    return toggled;
}
// a gamepad key pressed and let go (the PC's way in, ImGui's keys)
static void key(ImGuiKey k) {
    ImGui::GetIO().AddKeyEvent(k, true);
    frame(1920, 1080);
    ImGui::GetIO().AddKeyEvent(k, false);
    frame(1920, 1080);
}
// the pointer's tip to (x, y), reference units, by a touch stroke
static void point(float x, float y) {
    float px, py;
    ps5_menu_pointer(&px, &py);
    float dx = x - px, dy = y - py, sx = 960 - dx * 0.5f, sy = 540 - dy * 0.5f;
    for (int i = 0; i <= 8; i++) {
        send(0, 1, sx + dx * i / 8, sy + dy * i / 8);
        frame(1920, 1080, false, false);
    }
    send(0);
    frame(1920, 1080, false, false);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "build";
#ifdef _WIN32
    _putenv("LARECOMP_PS5_MENU=1");  // (off by default off the PS5: on here, as LARECOMP_PS5_MENU=1 on a PC)
#else
    setenv("LARECOMP_PS5_MENU", "1", 1);
#endif
    CHECK(ps5_menu_preview(), "LARECOMP_PS5_MENU=1 turns the preview on off the PS5");
    g_fake[data::B_volume] = 120, g_fake[data::B_reverb] = 1, g_fake[data::B_movie_audio] = 1;
    g_fake[data::B_internal_res] = 7;  // (100%: the default)
    g_fake[CRT_BIND_PROFILE] = CRT_OFF;
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = NULL;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;  // (as menu.mm's init: without it ImGui drops the gamepad keys)
    io.Fonts->AddFontDefault();
    ps5_menu_fonts(io.Fonts, 2.0f);  // (2160p's atlas scale: the 720p / 1080p shots draw it smaller)
    unsigned char *fpx;
    int fw, fh;
    io.Fonts->GetTexDataAsRGBA32(&fpx, &fw, &fh);
    io.Fonts->SetTexID((ImTextureID)1);
    g_font_tex = Tex{fpx, fw, fh};
    CHECK(ps5_menu_missing_glyphs() == 0, "%d characters have no glyph", ps5_menu_missing_glyphs());

    {
        struct CrtStore : menu_ps5::Store {
            int load(data::Bind bind) override { return settings_bind_get(bind); }
            void save(data::Bind bind, int v) override { settings_bind_set(bind, v); }
        } store;
        menu_ps5::Model crt;
        crt.store = &store;
        crt.set_tab(data::T_graphics);
        crt.open();
        CHECK(!crt.visible(data::F_crt_restore), "CRT off hides Restore");
        int seen = 0;
        for (int f = 0; f < data::F_count; ++f) {
            const auto &d = data::kFields[f];
            const int i = crt_param_index(d.bind);
            if (i < 0) continue;
            const auto &p = crt_params[i];
            CHECK(!strcmp(d.id, p.key) && d.initial == crt_param_to_menu(&p, p.initial),
                  "CRT key and default: %s", p.key);
            if (d.type == data::Type::Slider) {
                // Percentage sliders display a ratio multiplied by 100.
                const int decimals = p.decimals - (!strcmp(d.unit, "%") ? 2 : 0);
                CHECK(d.min == p.min && d.max == p.max && d.step == p.step && d.decimals == decimals,
                      "CRT range, step and decimals: %s", p.key);
            } else {
                CHECK(d.type == data::Type::Toggle && d.count == 2 && p.max == 1, "CRT toggle: %s", p.key);
            }
            for (int mode = CRT_LOTTES; mode <= CRT_OFF; ++mode) {
                crt.val[data::F_crt] = (int16_t)mode;
                CHECK(crt.visible(f) == (mode == p.profile), "CRT visibility: %s; profile %d", p.key, mode);
            }
            ++seen;
        }
        CHECK(seen == CRT_PARAM_COUNT, "all CRT adjustments are bound");
        crt.commit(data::F_crt, CRT_LOTTES);
        crt.activate(data::F_crt_lottes_warpX);
        const auto track = menu_ps5::slider_geo(crt.g).track();
        crt.slider_at(track.x + track.w);
        CHECK(crt.slider == 125, "pointer can select the upper limit between steps");
        crt.slider_step(-1);
        CHECK(crt.slider == 120, "stepping from the upper limit returns to the grid");
        crt.cancel_edit();
        crt.commit(data::F_crt_lottes_warpX, 71);
        int before = g_fake_saves;
        crt.activate(data::F_crt_restore);
        CHECK(g_fake_saves == before + 1 && crt.val[data::F_crt_lottes_warpX] == 31,
              "Restore writes once and syncs the menu");
        char buf[32];
        const auto &warp = data::kFields[data::F_crt_lottes_warpX];
        CHECK(!strcmp(menu_ps5::slider_text(warp, 31, ',', buf, sizeof buf), "0,031"), "pt-BR slider decimals");
        CHECK(!strcmp(menu_ps5::slider_text(warp, 31, '.', buf, sizeof buf), "0.031"), "en-US slider decimals");
        CHECK(!strcmp(menu_ps5::slider_text(data::kFields[data::F_volume], 120, '.', buf, sizeof buf), "120%"),
              "existing percent sliders");
        crt.commit(data::F_crt, CRT_SCANLINES);
        crt.commit(data::F_crt_scanlines_intensity, 75);
        crt.activate(data::F_crt_restore);
        CHECK(crt.val[data::F_crt_scanlines_intensity] == 35 &&
              crt.val[data::F_crt_lottes_warpX] == 31, "restoring Scanlines only resets its intensity");
        crt.commit(data::F_crt, CRT_OFF);
    }

    {   // ---- the HDR section (plan docs/superpowers/plans/2026-12-16-ps5-hdr.md, task 3)
        struct HdrStore : menu_ps5::Store {
            int load(data::Bind bind) override { return settings_bind_get(bind); }
            void save(data::Bind bind, int v) override { settings_bind_set(bind, v); }
        } store;
        menu_ps5::Model hm;
        hm.store = &store;
        hm.set_tab(data::T_graphics);
        hm.open();
        const int controls[] = {data::F_hdr_peak_nits, data::F_hdr_paper_white_nits, data::F_hdr_ui_white_nits,
                                data::F_hdr_calibrate, data::F_hdr_restore};
        CHECK(hm.visible(data::F_hdrMode) && hm.visible(data::F_hdrOutput) && !hm.locked(data::F_hdrMode), "mode and output shown");
        for (int f : controls) CHECK(!hm.visible(f), "HDR off hides %s", data::kFields[f].id);
        CHECK(hm.hdr_status == 0 && hm.hdr_keep_s == 0 && hm.edit == menu_ps5::Model::Edit::None, "an empty store: SDR, nothing pending");
        // HDR10 asked on a console without the pixel format: SDR, its reason, the adjustments shown but locked
        g_fake[data::B_hdr_status] = 2;
        hm.commit(data::F_hdrMode, 2);
        hm.advance(0.016f);
        CHECK(g_fake[data::B_hdr_mode] == 2 && hm.hdr_status == 2, "HDR10 asked, status %d", hm.hdr_status);
        for (int f : controls) CHECK(hm.visible(f), "HDR10 shows %s", data::kFields[f].id);
        for (int f : {data::F_hdr_peak_nits, data::F_hdr_paper_white_nits, data::F_hdr_ui_white_nits, data::F_hdr_calibrate})
            CHECK(hm.locked(f), "SDR locks %s", data::kFields[f].id);
        CHECK(!hm.locked(data::F_hdr_restore) && !hm.locked(data::F_hdrMode), "the mode and Restore stay usable");
        hm.activate(data::F_hdr_calibrate);
        CHECK(hm.edit == menu_ps5::Model::Edit::None && g_fake[data::B_hdr_calibrate] == 0, "no calibration in SDR");
        // the output changed: the confirmation opens by itself, counts down, and Manter answers 1
        g_fake[data::B_hdr_status] = 1, g_fake[data::B_hdr_keep] = 15;
        hm.advance(0.016f);
        CHECK(hm.edit == menu_ps5::Model::Edit::Keep && hm.hdr_keep_s == 15, "the confirmation opens");
        for (int f : {data::F_hdr_peak_nits, data::F_hdr_calibrate}) CHECK(!hm.locked(f), "HDR10 unlocks %s", data::kFields[f].id);
        g_fake[data::B_hdr_keep] = 3;
        hm.advance(0.016f);
        CHECK(hm.hdr_keep_s == 3, "the count follows the store: %d", hm.hdr_keep_s);
        hm.confirm_edit();
        CHECK(g_keep_answer == 1 && hm.edit == menu_ps5::Model::Edit::None, "Manter: kept");
        // a second change: the circle reverts, and so does closing the menu
        g_fake[data::B_hdr_keep] = 15;
        hm.advance(0.016f);
        hm.cancel_edit();
        CHECK(g_keep_answer == 0 && hm.edit == menu_ps5::Model::Edit::None, "Reverter: back");
        g_fake[data::B_hdr_keep] = 15, g_keep_answer = -1;
        hm.advance(0.016f);
        hm.close();
        CHECK(g_keep_answer == 0, "closing the menu reverts");
        hm.open();
        // the wait ends by itself (the 15 s): the dialog goes, the mode reads again
        g_fake[data::B_hdr_keep] = 15;
        hm.advance(0.016f);
        g_fake[data::B_hdr_keep] = 0, g_fake[data::B_hdr_mode] = 0;
        hm.advance(0.016f);
        CHECK(hm.edit == menu_ps5::Model::Edit::None && hm.val[data::F_hdrMode] == 0, "timed out: closed, mode read again");
        g_fake[data::B_hdr_mode] = 2;
        hm.sync();
        // the calibration: with HDR10 on; up / down choose, left / right step (50 nits for the peak), circle cancels
        g_fake[data::B_hdr_peak_nits] = 1000, g_fake[data::B_hdr_paper_white_nits] = 200, g_fake[data::B_hdr_ui_white_nits] = 160;
        hm.sync();
        hm.activate(data::F_hdr_calibrate);
        CHECK(hm.edit == menu_ps5::Model::Edit::Calibrate && hm.cal_sel == 0, "calibration opens");
        hm.dpad(menu_ps5::pad::Right);
        CHECK(g_fake[data::B_hdr_peak_nits] == 1050 && hm.val[data::F_hdr_peak_nits] == 1050, "peak +50: %d", g_fake[data::B_hdr_peak_nits]);
        hm.dpad(menu_ps5::pad::Down);
        hm.dpad(menu_ps5::pad::Left);
        CHECK(hm.cal_sel == 1 && g_fake[data::B_hdr_paper_white_nits] == 195, "paper white -5");
        hm.dpad(menu_ps5::pad::Up), hm.dpad(menu_ps5::pad::Up);
        CHECK(hm.cal_sel == 2, "up wraps to the UI white");
        for (int i = 0; i < 100; i++) hm.dpad(menu_ps5::pad::Right);
        CHECK(g_fake[data::B_hdr_ui_white_nits] == 300, "the UI white stops at 300");
        hm.cancel_edit();
        CHECK(hm.edit == menu_ps5::Model::Edit::None && g_fake[data::B_hdr_calibrate] == 0, "circle: cancelled");
        hm.activate(data::F_hdr_calibrate);
        hm.confirm_edit();
        CHECK(hm.edit == menu_ps5::Model::Edit::None && g_fake[data::B_hdr_calibrate] == 0, "cross: saved");
        hm.close();
        for (int b : {data::B_hdr_mode, data::B_hdr_status, data::B_hdr_keep, data::B_hdr_calibrate}) g_fake[b] = 0;
        g_fake[data::B_hdr_peak_nits] = 1000, g_fake[data::B_hdr_paper_white_nits] = 200, g_fake[data::B_hdr_ui_white_nits] = 160;
    }

    // the rule alone
    const int n = ps5_menu_section_count();
    CHECK(n == 8, "eight sections, not %d", n);
    CHECK(ps5_menu_step(0, true, false, true, false) == 7, "L1 from Gráficos: Depuração");
    CHECK(ps5_menu_step(7, false, true, false, true) == 0, "R1 from Depuração: Gráficos");
    CHECK(ps5_menu_step(3, true, true, true, false) == 3, "L1 with R1 held: no step");
    CHECK(ps5_menu_step(3, true, true, true, true) == 3, "both pressed together: no step");
    CHECK(ps5_menu_step(3, false, false, false, false) == 3, "nothing pressed: no step");

    // through ImGui's key events, as the menu feeds them
    const int saves_before_browsing = g_fake_saves;
    CHECK(ps5_menu_section() == 0, "starts on Gráficos");
    // the bound fields: the settings' values; the preview's stamped "Prévia", a restart's "Reinicia"; no footer note
    CHECK(ps5_menu_choice(data::F_volume) == 120 && ps5_menu_choice(data::F_reverb) == 1,
          "the settings read: volume %d reverb %d", ps5_menu_choice(data::F_volume), ps5_menu_choice(data::F_reverb));
    frame(1920, 1080);
    CHECK(!ps5_menu_drew("Prévia") && !ps5_menu_drew("Valores simulados"), "Gráficos: no preview stamps, no footer note");
    frame(1920, 1080, false, true), frame(1920, 1080);
    CHECK(ps5_menu_section() == 1 && ps5_menu_drew("120%") && !ps5_menu_drew("Prévia"), "Áudio: 120%%, preview-only fields hidden");
    frame(1920, 1080, false, true), frame(1920, 1080);
    CHECK(ps5_menu_section() == 2 && ps5_menu_drew("Reinicia"), "Jogo: the language restarts");
    CHECK(!ps5_menu_drew("Prévia"), "Jogo: Idioma do menu is real (the menu's own language), no Prévia stamp");
    frame(1920, 1080, true, false), frame(1920, 1080), frame(1920, 1080, true, false), frame(1920, 1080);
    CHECK(g_fake_saves == saves_before_browsing, "looking saves nothing: %d", g_fake_saves - saves_before_browsing);
    frame(1920, 1080, false, true);
    frame(1920, 1080, false, false);
    CHECK(ps5_menu_section() == 1, "one R1 press: Áudio, at %d", ps5_menu_section());
    frame(1920, 1080, true, false);
    frame(1920, 1080, false, false);
    CHECK(ps5_menu_section() == 0, "one L1 press: Gráficos, at %d", ps5_menu_section());
    for (int i = 0; i < 8; i++) { frame(1920, 1080, false, true); frame(1920, 1080, false, false); }
    CHECK(ps5_menu_section() == 0, "eight R1 presses come back to Gráficos, at %d", ps5_menu_section());
    for (int i = 0; i < 8; i++) { frame(1920, 1080, true, false); frame(1920, 1080, false, false); }
    CHECK(ps5_menu_section() == 0, "eight L1 presses come back to Gráficos, at %d", ps5_menu_section());
    for (int i = 0; i < 120; i++) frame(1920, 1080, false, true);  // (two seconds held)
    frame(1920, 1080, false, false);
    CHECK(ps5_menu_section() == 1, "R1 held: one step, at %d", ps5_menu_section());
    frame(1920, 1080, true, true);
    frame(1920, 1080, false, false);
    CHECK(ps5_menu_section() == 1, "L1 and R1 together: no step, at %d", ps5_menu_section());
    frame(1920, 1080, true, false);
    frame(1920, 1080, false, false);
    CHECK(ps5_menu_section() == 0, "back to Gráficos");
    CHECK(!g_atlas.empty(), "the atlas went to the renderer");
    {   // (runtime/ps5_menu_assets.c may be written without them: the PS5 title's size limit, gen_ps5_menu_assets.c)
        if (g_ps5_menu_figures_bytes)
            CHECK(g_fig_w == 896 && g_fig_h == 448, "the figures went to the renderer, %d x %d", g_fig_w, g_fig_h);
        else CHECK(g_fig_w == 0 && g_fig_h == 0, "no figures, yet %d x %d went to the renderer", g_fig_w, g_fig_h);
    }

    // the pictures: every tab at 1080p, Gráficos at 720p, 2160p, ultrawide and a narrow window
    using namespace menu_ps5;
    Model &m = ps5_menu_model();
    {
        int selected = m.focus[data::T_graphics];
        m.commit(data::F_crt, CRT_LOTTES);
        m.focus[data::T_graphics] = data::F_crt_lottes_warpX;
        m.reveal();
        frame(1920, 1080);
        CHECK(ps5_menu_drew("0,031"), "CRT card draws the decimal setting");
        m.activate(data::F_crt_lottes_warpX);
        frame(1920, 1080);
        CHECK(ps5_menu_drew("0,031"), "CRT editor draws the decimal setting");
        m.cancel_edit();
        m.focus[data::T_graphics] = data::F_crt_restore;
        m.reveal();
        frame(1920, 1080);
        CHECK(ps5_menu_drew("Restaurar este perfil") && ps5_menu_drew("Restaurar"), "CRT restore has the correct action label");
        m.commit(data::F_crt, CRT_SCANLINES);
        m.focus[data::T_graphics] = data::F_crt_scanlines_intensity;
        m.reveal();
        frame(1920, 1080);
        CHECK(ps5_menu_drew("35%"), "Scanlines displays the default intensity as a percentage");
        m.commit(data::F_crt, CRT_OFF);
        // the HDR section: the output's reason, the confirmation, the calibration bar
        g_fake[data::B_hdr_mode] = 2, g_fake[data::B_hdr_status] = 2;
        m.sync();
        m.focus[data::T_graphics] = data::F_hdrOutput;
        m.reveal();
        frame(1920, 1080);
        CHECK(ps5_menu_drew("Saída atual") && ps5_menu_drew("SDR: formato de pixel HDR10 do VideoOut indisponível"),
              "Saída atual says why the output is SDR");
        CHECK(ps5_menu_drew("1000 nits") && ps5_menu_drew("Calibrar") && ps5_menu_drew("Restaurar ajustes de HDR"),
              "the HDR adjustments in nits, Calibrar, Restaurar");
        g_fake[data::B_hdr_status] = 1, g_fake[data::B_hdr_keep] = 12;
        frame(1920, 1080);
        CHECK(m.edit == Model::Edit::Keep && ps5_menu_drew("Manter esta configuração?") && ps5_menu_drew("Volta à anterior em 12 s") &&
              ps5_menu_drew("Manter") && ps5_menu_drew("Reverter") && ps5_menu_drew("HDR10 ativo"), "the confirmation dialog");
        shot(dir, "ps5_menu_hdr_keep", 1920, 1080);
        m.confirm_edit();
        m.activate(data::F_hdr_calibrate);
        frame(1920, 1080);
        CHECK(m.edit == Model::Edit::Calibrate && ps5_menu_drew("Calibração de HDR") && ps5_menu_drew("Brilho de pico") &&
              !ps5_menu_drew("Saída atual"), "the calibration bar, the panel hidden");
        shot(dir, "ps5_menu_hdr_calibration", 1920, 1080);
        m.cancel_edit();
        for (int b : {data::B_hdr_mode, data::B_hdr_status, data::B_hdr_keep, data::B_hdr_calibrate}) g_fake[b] = 0;
        m.sync();
        m.focus[data::T_graphics] = selected;
        m.reveal();
    }
    const char *names[] = {"graficos", "audio", "jogo", "controles", "amiibo", "mods", "online", "depuracao"};
    for (int i = 0; i < n; i++) {
        char name[64];
        snprintf(name, sizeof name, "ps5_menu_1080p_%d_%s", i + 1, names[i]);
        shot(dir, name, 1920, 1080);
        frame(1920, 1080, false, true);
        frame(1920, 1080, false, false);
    }
    CHECK(ps5_menu_section() == 0, "the shots went around to Gráficos");
    shot(dir, "ps5_menu_720p_1_graficos", 1280, 720);
    shot(dir, "ps5_menu_2160p_1_graficos", 3840, 2160);
    shot(dir, "ps5_menu_ultrawide_1_graficos", 2560, 1080);  // (pillarboxed: the panel centred, the veil everywhere)
    shot(dir, "ps5_menu_narrow_1_graficos", 900, 1200);      // (below 5:4: one column)
    CHECK(m.g.thin && m.g.columns == 1, "900 x 1200: the narrow layout");
    m.set_tab(data::T_amiibo);
    shot(dir, "ps5_menu_narrow_5_amiibo", 900, 1200);
    m.set_tab(data::T_graphics);
    shot(dir, "ps5_menu_1080p_1_graficos_wide_again", 1920, 1080);
    CHECK(!m.g.thin, "1920 x 1080: wide again");

    // the body scrolled by the D-pad (the focus revealed), frame generation's modes
    for (int i = 0; i < 6; i++) key(ImGuiKey_GamepadDpadDown);
    CHECK(m.scroll[0] > 0, "the D-pad scrolled the body: %.0f", m.scroll[0]);
    shot(dir, "ps5_menu_1080p_1_graficos_scrolled", 1920, 1080);
    auto mode = [&](const char *id) {
        for (int i = 0; i < data::kFields[data::F_generation].count; i++)
            if (!strcmp(data::kFields[data::F_generation].options[i].id, id)) m.commit(data::F_generation, i);
    };
    mode("to120");
    m.focus[0] = data::F_generation, m.reveal();
    shot(dir, "ps5_menu_1080p_1_generation_to120", 1920, 1080);
    mode("off");
    // the slider editor (Volume, on Áudio), an eight-row list (Resolução interna)
    m.set_tab(data::T_audio);
    m.focus[data::T_audio] = data::F_volume, m.reveal();
    key(ImGuiKey_GamepadFaceDown);
    CHECK(ps5_menu_choosing() == data::F_volume, "cross: Volume's editor");
    key(ImGuiKey_GamepadDpadLeft);
    shot(dir, "ps5_menu_1080p_slider", 1920, 1080);
    key(ImGuiKey_GamepadFaceRight);
    CHECK(ps5_menu_choosing() < 0 && ps5_menu_choice(data::F_volume) == 120, "circle: 120%% kept");
    m.set_tab(data::T_graphics);
    m.focus[0] = data::F_internal, m.reveal();
    key(ImGuiKey_GamepadFaceDown);
    CHECK(ps5_menu_choosing() == data::F_internal, "Resolução interna's list");
    for (int i = 0; i < 3; i++) key(ImGuiKey_GamepadDpadUp);
    shot(dir, "ps5_menu_1080p_list8", 1920, 1080);
    shot(dir, "ps5_menu_narrow_list8", 900, 1200);
    key(ImGuiKey_GamepadFaceRight);
    // Áudio with the microphone on (the meter), Jogo in en-US
    m.set_tab(data::T_audio);
    m.commit(data::F_mic, 1);
    for (int i = 0; i < 10; i++) frame(1920, 1080);
    shot(dir, "ps5_menu_1080p_2_audio_mic", 1920, 1080);
    m.set_tab(data::T_game);
    m.commit(data::F_locale, 1);
    shot(dir, "ps5_menu_1080p_3_jogo_en", 1920, 1080);
    shot(dir, "ps5_menu_720p_3_jogo_en", 1280, 720);
    m.commit(data::F_locale, 0);
    // the Amiibo reader: seeking, mounted (another figure selected), emulation off, an empty catalog
    m.set_tab(data::T_amiibo);
    m.action(data::F_simulate);
    m.focus[data::T_amiibo] = data::F_touch_remove;
    shot(dir, "ps5_menu_1080p_5_amiibo_seeking", 1920, 1080);
    m.action(data::F_touch_remove);
    m.set_figure(2);
    shot(dir, "ps5_menu_1080p_5_amiibo_mounted", 1920, 1080);
    shot(dir, "ps5_menu_2160p_5_amiibo_mounted", 3840, 2160);
    m.commit(data::F_amiibo_emulation, 0);
    shot(dir, "ps5_menu_1080p_5_amiibo_off", 1920, 1080);
    m.commit(data::F_amiibo_emulation, 1);
    m.set_catalog(nullptr, 0, "0000000000000001");
    shot(dir, "ps5_menu_1080p_5_amiibo_empty", 1920, 1080);
    m.set_catalog(data::kFigures, 3, "0000000000000001");
    m.set_tab(data::T_graphics);
    m.focus[0] = data::F_output, m.scroll[0] = 0;

    // ---- the Mods tab (plan docs/superpowers/plans/2026-12-15-ps5-menu-mods.md, task 5): the game mods' switches, the
    // installed folders' card and list, the real count
    {
        snprintf(g_um[0].id, sizeof g_um[0].id, "skin"), snprintf(g_um[0].name, sizeof g_um[0].name, "Skin do Mario");
        snprintf(g_um[1].id, sizeof g_um[1].id, "music"), snprintf(g_um[1].name, sizeof g_um[1].name, "Músicas novas");
        g_um[0].enabled = true, g_um[1].enabled = false, g_um_n = 2;
        g_fake[data::B_mod_smw_goal] = 1, g_fake[data::B_mod_shell_jumps] = 1;
        m.close(), m.open();  // (read again: the values and the folders)
        CHECK(g_um_scans >= 1, "the folders scanned at the open");
        m.val[data::F_locale] = 0;
        m.set_tab(data::T_mods);
        frame(1920, 1080);
        shot(dir, "ps5_mods_1080p", 1920, 1080);
        m.focus[data::T_mods] = data::F_installed, m.reveal();  // (the end of the tab: the list's card and the count)
        frame(1920, 1080);
        CHECK(ps5_menu_drew("1 de 2 ligados"), "installed: 1 of 2");
        m.focus[data::T_mods] = data::F_order, m.reveal();  // (the count is below the list: the tab's end, 3 SMM1 cards more)
        frame(1920, 1080);
        CHECK(ps5_menu_drew("3 de 14 ligados"), "Mods ativos: 2 game mods + 1 folder of 14 (12 game mods, 2 folders)");
        CHECK(!ps5_menu_drew("Prévia") && ps5_menu_drew("Reinicia"), "Mods: no preview; the installed card restarts");
        shot(dir, "ps5_mods_end_1080p", 1920, 1080);
        m.activate(data::F_installed);
        frame(1920, 1080);
        CHECK(m.edit == menu_ps5::Model::Edit::Mods && ps5_menu_drew("Skin do Mario") && ps5_menu_drew("Músicas novas"),
              "the list: both folders drawn");
        CHECK(ps5_menu_drew("Quadrado e Triângulo: mover"), "the list says how to move");
        shot(dir, "ps5_mods_list_1080p", 1920, 1080);
        shot(dir, "ps5_mods_list_720p", 1280, 720);
        m.cancel_edit();
        g_um_n = 0;
        m.close(), m.open();
        m.set_tab(data::T_mods);
        m.focus[data::T_mods] = data::F_installed, m.reveal();
        frame(1920, 1080);
        CHECK(ps5_menu_drew("Nenhum mod em /app0/mods"), "no folders: the note");
        g_fake[data::B_mod_smw_goal] = 0, g_fake[data::B_mod_shell_jumps] = 0;
        m.close(), m.open();
        m.set_tab(data::T_graphics);
    }

    // ---- the resolutions (plan docs/superpowers/plans/2026-12-16-ps5-menu-resolution.md): the output's size
    // restarts, the internal one's badge is the render size on the output the menu is drawn on
    {
        g_fake[data::B_output_res] = 1, g_fake[data::B_internal_res] = 3;
        m.close(), m.open();
        m.set_tab(data::T_graphics);
        m.focus[0] = data::F_output, m.reveal();
        frame(1920, 1080);
        CHECK(ps5_menu_choice(data::F_output) == 1 && ps5_menu_drew("2560 × 1440"), "output: 1440p read");
        CHECK(ps5_menu_choice(data::F_internal) == 3 && ps5_menu_drew("Qualidade · 67%"), "internal: 67%% read");
        CHECK(ps5_menu_drew("1817 × 977"), "internal's badge: the size on 1920x1080 (mode 103)");
        CHECK(!ps5_menu_drew("854 × 480"), "not the prototype's badge");
        CHECK(ps5_menu_drew("Reinicia"), "output: restarts");
        shot(dir, "ps5_resolution_1080p", 1920, 1080);
        frame(1280, 720);
        CHECK(ps5_menu_drew("1177 × 617"), "on 1280x720: the badge follows the output");
        m.activate(data::F_internal);
        frame(1920, 1080);
        CHECK(ps5_menu_drew("Qualidade · 67%") && ps5_menu_drew("1817 × 977"), "the popup: 67%%, its size (mode 103)");
        CHECK(!ps5_menu_drew("Ultra desempenho · 33%") || ps5_menu_drew("1820 × 980"), "the popup: 33%%'s size (mode 100)");
        shot(dir, "ps5_resolution_popup_1080p", 1920, 1080);
        shot(dir, "ps5_resolution_popup_720p", 1280, 720);
        m.cancel_edit();
        m.activate(data::F_output);
        frame(1920, 1080);
        CHECK(ps5_menu_drew("3840 × 2160") && ps5_menu_drew("1920 × 1080") && !ps5_menu_drew("1280 × 720"),
              "output popup: 2160p, 1440p, 1080p, no 720p");
        m.cancel_edit();
        g_fake[data::B_output_res] = 0, g_fake[data::B_internal_res] = 7;
        m.close(), m.open();
        m.set_tab(data::T_graphics);
        m.focus[0] = data::F_output, m.scroll[0] = 0;
    }

    // ---- frame generation (plan docs/superpowers/plans/2026-12-16-ps5-framegen.md, task 3): the generator chosen,
    // and the one that made the frames stamped on its card when they differ
    {
        g_fake[data::B_frame_gen] = 1, g_fake[data::B_frame_gen_by] = 1, g_fake_active = 0;
        m.close(), m.open();
        m.set_tab(data::T_graphics);
        m.focus[0] = data::F_fgMethod, m.reveal();
        frame(1920, 1080);
        CHECK(ps5_menu_choice(data::F_generation) == 1 && ps5_menu_drew("Completar até 120 FPS"), "generation: to 120 read");
        CHECK(ps5_menu_choice(data::F_fgMethod) == 1 && ps5_menu_drew("MihawkGen"), "generator: MihawkGen read");
        CHECK(ps5_menu_drew("Integrado"), "MihawkGen chosen, built-in made the frames: stamped");
        shot(dir, "ps5_framegen_fallback_1080p", 1920, 1080);
        g_fake_active = 1;
        frame(1920, 1080);
        CHECK(!ps5_menu_drew("Integrado"), "the chosen one made them: no stamp");
        g_fake_active = -1;
        frame(1920, 1080);
        CHECK(!ps5_menu_drew("Integrado"), "none made yet: no stamp");
        m.activate(data::F_fgMethod);
        frame(1920, 1080);
        shot(dir, "ps5_framegen_popup_1080p", 1920, 1080);
        CHECK(ps5_menu_drew("Integrado") && ps5_menu_drew("ZeroFG") && ps5_menu_drew("FidelityFX Optical Flow") &&
                  !ps5_menu_drew("FSR 3.1 Frame Generation"), "the generators' list (four rows in view), no FSR 3.1 FG");
        for (int i = 0; i < 4; i++) key(ImGuiKey_GamepadDpadDown);
        frame(1920, 1080);
        CHECK(ps5_menu_drew("MAKO FG"), "MAKO FG, the fifth, scrolled into view");
        m.cancel_edit();
        g_fake[data::B_frame_gen] = 0, g_fake[data::B_frame_gen_by] = 0;
        m.close(), m.open();
        m.set_tab(data::T_graphics);
        m.focus[0] = data::F_output, m.scroll[0] = 0;
    }

    // ---- the pad driver's way: touchpad + Options, the pointer, a click on a card, the popup, Confirmar
    send(0);  // (the shortcut arms on a sample without either: held since the start, it does nothing)
    CHECK(send(pad::Touch | pad::Options), "touchpad + Options: the menu toggles");
    CHECK(!send(pad::Touch | pad::Options), "held: once");
    send(0);
    frame(1920, 1080, false, false);
    CHECK(!ps5_menu_pointer(NULL, NULL) && ps5_menu_focus() == data::F_output, "opened: the pointer hidden, the focus on the first card");
    frame(1920, 1080, true, false), frame(1920, 1080, false, false);
    CHECK(ps5_menu_section() == 0, "the ImGui keys no longer drive it once the pad driver does");
    m.focus[0] = data::F_scaleFilter, m.reveal();  // (Filtro de escala, a four-row list, brought into view)
    frame(1920, 1080, false, false);
    const Rect c2 = m.shown(m.slot_of(data::F_scaleFilter)->card);
    point(c2.x + 140, c2.y + 30);
    float px, py;
    CHECK(ps5_menu_pointer(&px, &py) && fabsf(px - (c2.x + 140)) < 1 && ps5_menu_focus() == data::F_scaleFilter,
          "the touch moved the pointer onto Filtro de escala (%.1f, %.1f), outlined", px, py);
    shot(dir, "ps5_cursor_1080p_1_card", 1920, 1080);
    send(pad::Touch);
    shot(dir, "ps5_cursor_1080p_2_pressed", 1920, 1080);
    CHECK(ps5_menu_choosing() < 0, "pressed: nothing yet");
    send(0);
    frame(1920, 1080, false, false);
    CHECK(ps5_menu_choosing() == data::F_scaleFilter, "released: the choices of Filtro de escala, not %d", ps5_menu_choosing());
    const Rect row = popup_geo(m.g, 4).row(1);
    point(row.x + 200, row.cy());
    shot(dir, "ps5_cursor_1080p_3_popup", 1920, 1080);
    shot(dir, "ps5_cursor_720p_3_popup", 1280, 720);
    shot(dir, "ps5_cursor_2160p_3_popup", 3840, 2160);
    send(pad::R3), frame(1920, 1080, false, false), send(0), frame(1920, 1080, false, false);
    CHECK(ps5_menu_choosing() == data::F_scaleFilter && ps5_menu_choice(data::F_scaleFilter) == 0, "a row's click picks, confirms nothing");
    const Rect ok = popup_geo(m.g, 4).confirm();
    point(ok.cx(), ok.cy());
    shot(dir, "ps5_cursor_1080p_4_confirm", 1920, 1080);
    send(pad::Touch), frame(1920, 1080, false, false), send(0), frame(1920, 1080, false, false);
    CHECK(ps5_menu_choosing() < 0 && ps5_menu_choice(data::F_scaleFilter) == 1, "Confirmar: Lanczos, %d", ps5_menu_choice(data::F_scaleFilter));
    shot(dir, "ps5_cursor_1080p_5_after", 1920, 1080);
    // closed with the memory graph and the FPS counter on: the HUD alone over the game
    m.commit(data::F_graph, 1), m.commit(data::F_fpsCounter, 1);
    CHECK(send(pad::Options | pad::Touch), "Options + touchpad: the menu toggles (closes)");
    send(0);
    CHECK(ps5_menu_hud_active(), "the HUD wants frames while closed");
    CHECK(g_fake[data::B_show_memory] == 1 && g_fake[data::B_show_fps] == 1, "graph and FPS saved on");
    frame(1920, 1080);
    CHECK(ps5_menu_drew("-- FPS") && ps5_menu_drew("-- GiB"), "the HUD's first frame: no reading yet");
    g_fake_mem = 3758096384ull;  // (3.5 GiB)
    for (int i = 0; i < 70; i++) frame(1920, 1080);
    CHECK(ps5_menu_drew("60 FPS") && ps5_menu_drew("3,50 GiB") && !ps5_menu_drew("Valores simulados"),
          "the HUD: real readings, no simulated note");
    CHECK(!m.open_ && m.hud_memory() && m.hud_fps() && m.hud_time > 1, "closed: the HUD, its clock %.2f", m.hud_time);
    shot(dir, "ps5_hud_1080p", 1920, 1080);
    m.commit(data::F_locale, 1);
    shot(dir, "ps5_hud_720p_en", 1280, 720);
    // frame generation's counter: only with the option on; the frames on screen, the game's and the in-between ones
    CHECK(!ps5_menu_drew("FG -- FPS") && !ps5_menu_drew("FG 120 FPS"), "generation off: no FG counter");
    g_fake[data::B_frame_gen] = 1;
    frame(1920, 1080);
    CHECK(ps5_menu_drew("60 FPS") && ps5_menu_drew("FG 60 FPS"), "generation on: the FG counter, no in-between frame yet");
    for (int i = 0; i < 70; i++) g_fg_generated++, frame(1920, 1080);
    CHECK(ps5_menu_drew("60 FPS") && ps5_menu_drew("FG 120 FPS"), "generation on: 60 the game's, 120 on screen");
    shot(dir, "ps5_hud_fg_720p_en", 1280, 720);
    g_fake[data::B_frame_gen] = 0;
    frame(1920, 1080);
    CHECK(ps5_menu_drew("60 FPS") && !ps5_menu_drew("FG 120 FPS"), "generation off again: no FG counter");
    // the HUD's corner (Debug > the counter's corner): the blocks (FPS, FG, memory) stacked against that corner
    g_fake[data::B_frame_gen] = 1;
    const char *corners[] = {"top left", "top right", "bottom left", "bottom right"};
    for (int c = 0; c < 4; c++) {
        g_fake[data::B_hud_corner] = c;
        frame(1920, 1080);
        float x[4], y[4], w[4], h[4];
        int n = 0;
        while (n < 4 && ps5_menu_hud_box(n, &x[n], &y[n], &w[n], &h[n])) n++;
        CHECK(n == 3, "%s: three blocks, %d", corners[c], n);
        if (n != 3) continue;
        const bool right = c & 1, bottom = c & 2;
        for (int i = 0; i < 3; i++) {
            CHECK(right ? fabsf(x[i] + w[i] - (1920 - 64)) < 0.5f : fabsf(x[i] - 64) < 0.5f, "%s: block %d at x %.1f (w %.1f)",
                  corners[c], i, x[i], w[i]);
            if (i) CHECK(fabsf(y[i] - (y[i - 1] + h[i - 1] + 12)) < 0.5f, "%s: block %d under the one before", corners[c], i);
        }
        CHECK(bottom ? fabsf(y[2] + h[2] - (1080 - 56)) < 0.5f : fabsf(y[0] - 56) < 0.5f, "%s: the stack's %s edge at %.1f",
              corners[c], bottom ? "bottom" : "top", bottom ? y[2] + h[2] : y[0]);
        char name[64];
        snprintf(name, sizeof name, "ps5_hud_corner_%d", c);
        shot(dir, name, 1920, 1080);
    }
    g_fake[data::B_hud_corner] = 0, g_fake[data::B_frame_gen] = 0;

    // ---- the game's touch pointer and host-drawn image, over the game while the menu is closed (plan
    // docs/superpowers/plans/2026-12-16-ps5-smm1-mods.md, task 4)
    {
        g_fake[data::B_show_memory] = g_fake[data::B_show_fps] = 0;
        m.commit(data::F_graph, 0), m.commit(data::F_fpsCounter, 0);
        g_fake[data::B_touch_pointer] = 1;
        CHECK(ps5_menu_hud_active(), "the game's layer wants frames, the HUD off");
        Smm2PS5PadSample s = {};
        s.connected = 1, s.rx = s.ry = 128, s.touch_w = 1920, s.touch_h = 1080;
        ps5_menu_game_input(0, &s, 0);
        frame(1920, 1080);
        CHECK(!ps5_menu_game_pointer(nullptr, nullptr), "hidden until it moves");
        s.rx = 255;
        ps5_menu_game_input(0, &s, 0);
        for (int i = 0; i < 20; i++) frame(1920, 1080);
        float x = 0, y = 0;
        CHECK(ps5_menu_game_pointer(&x, &y) && x > 1100 && y == 540, "the right stick moved it: %.0f, %.0f", x, y);
        CHECK(ps5_menu_takes_right_stick(0) && !ps5_menu_takes_right_stick(1), "player 1's right stick is the pointer's");
        shot(dir, "ps5_game_pointer", 1920, 1080);
        s.rx = 128;
        ps5_menu_game_input(0, &s, 0);
        frame(1920, 1080);
        ps5_menu_game_pointer(&x, &y);  // (where it stopped: the shot's frame moved it on)
        s.buttons = pad::R3 | pad::Cross;
        CHECK(ps5_menu_game_input(0, &s, s.buttons) == pad::Cross, "R3 is the pointer's, Cross the game's");
        frame(1920, 1080);
        s.buttons = 0;
        ps5_menu_game_input(0, &s, 0);
        frame(1920, 1080);
        CHECK(g_fed_n == 2 && g_fed[0].kind == 0 && g_fed[1].kind == 2 && fabsf(g_fed[0].x - x / 1920) < 0.001f &&
              fabsf(g_fed[0].y - 0.5f) < 0.001f, "R3: a tap where the pointer is (%d: %d %.4f %.4f / %.4f)", g_fed_n, g_fed[0].kind, g_fed[0].x, g_fed[0].y, x / 1920);
        CHECK(ps5_menu_game_input(1, &s, pad::R3) == pad::R3, "player 2's R3 is the game's");
        s.buttons = pad::R3;  // (a touch held when the menu opens: it lifts then, not at the close)
        ps5_menu_game_input(0, &s, s.buttons);
        frame(1920, 1080);
        CHECK(send(pad::Options | pad::Touch), "the menu opens");
        s.buttons = pad::Options | pad::Touch;
        ps5_menu_game_input(0, &s, 0);
        frame(1920, 1080);
        CHECK(g_fed_n == 4 && g_fed[3].kind == 2, "the menu opened mid-touch: the game's finger lifts now (%d)", g_fed_n);
        CHECK(!ps5_menu_game_pointer(nullptr, nullptr), "no pointer over the menu");
        send(0);
        CHECK(send(pad::Options | pad::Touch), "the menu closes");
        send(0);
        s.buttons = 0;
        ps5_menu_game_input(0, &s, 0);
        frame(1920, 1080);
        g_fed_n = 2;
        g_ov_on = true;
        int asks = g_ov_asks;
        frame(1920, 1080), frame(1920, 1080);
        CHECK(g_ov_asks == asks + 2 && g_ov_streams == 1, "the image: asked each frame, sent once (%d, %d)", g_ov_asks - asks, g_ov_streams);
        g_ov_seq++;
        frame(1920, 1080);
        CHECK(g_ov_streams == 2, "a new image: sent again (%d)", g_ov_streams);
        g_ov_on = false;
        g_fake[data::B_touch_pointer] = 0;
        s.buttons = pad::R3;
        CHECK(ps5_menu_game_input(0, &s, s.buttons) == pad::R3, "off: R3 is the game's");
        frame(1920, 1080);
        s.buttons = 0;
        ps5_menu_game_input(0, &s, 0);
        frame(1920, 1080);
        CHECK(g_fed_n == 2 && !ps5_menu_game_pointer(nullptr, nullptr) && !ps5_menu_takes_right_stick(0),
              "off: no touch, no pointer, the stick the game's");
    }
    {  // the guide, over the game: every topic in both languages, at the output sizes; then its buttons to the end
        namespace guide = menu_ps5::guide;
        static int closed;
        uint64_t now = 1000000000;
        uint32_t out = 0;
        auto pad_at = [&](int slot, uint32_t b, uint8_t ry = 128) {
            Smm2PS5PadSample s = {};
            s.buttons = b, s.rx = s.lx = s.ly = 128, s.ry = ry, s.connected = 1;
            return ps5_menu_guide_pad(slot, &s, now += 16000000, &out);
        };
        auto tap = [&](uint32_t b) { pad_at(0, b), pad_at(0, 0); };
        auto leave = [](void *arg) { ++*(int *)arg; };
        menu_ps5::Model &gm = ps5_menu_model();
        CHECK(!guide_open(leave, &closed), "nothing draws it: not opened");
        guide_set_viewer(true);
        CHECK(!pad_at(0, 0), "closed: the pad is the game's");
        static const char *const sec[] = {"create", "world", "controls", "mods", "help"};
        const int size0 = gm.val[data::F_size], lang0 = gm.val[data::F_locale];
        for (int lang = 0; lang < 2; lang++) {
            gm.val[data::F_locale] = lang, gm.val[data::F_size] = 2;
            CHECK(guide_open(leave, &closed), "it opens");
            pad_at(0, 0);
            for (int s = 0; s < guide::kSectionCount; s++) {
                for (int t = 0; t < guide::kSections[s].count; t++) {
                    if (t) tap(pad::Down);
                    frame(1920, 1080);
                    const guide::Topic &tp = guide::kSections[s].topics[t];
                    for (int r = 0; r < tp.count; r++)
                        CHECK(ps5_menu_drew(lang ? tp.rows[r].text.en : tp.rows[r].text.pt), "drawn: %s", tp.rows[r].text.en);
                    char name[80];
                    snprintf(name, sizeof name, "guide_%s_%s%d", lang ? "en" : "pt", sec[s], t);
                    shot(dir, name, 1920, 1080);
                }
                for (int t = 1; t < guide::kSections[s].count; t++) tap(pad::Up);
                tap(pad::R1);
            }
            gm.val[data::F_size] = size0;
            frame(1280, 720);
            shot(dir, lang ? "guide_en_720" : "guide_pt_720", 1280, 720);
            shot(dir, lang ? "guide_en_narrow" : "guide_pt_narrow", 1040, 1350);
            closed = 0;
            tap(pad::Circle);
            frame(1920, 1080);
            CHECK(guide_is_open() && !closed && ps5_menu_drew(lang ? "Again to leave" : "De novo para sair"), "Circle once: asks again");
            if (!lang) shot(dir, "guide_pt_leave", 1920, 1080);
            CHECK(pad_at(0, pad::Circle) && !out && !guide_is_open() && closed == 1, "twice: left, told once (%d)", closed);
            CHECK(pad_at(0, pad::Circle) && !out, "the Circle still held is not the game's");
            CHECK(!pad_at(0, 0) && !pad_at(0, pad::Circle) && closed == 1, "let go and pressed again: the game's");
            pad_at(0, 0);
        }
        gm.val[data::F_size] = size0, gm.val[data::F_locale] = lang0;
        // a second pad: it takes over when it presses; at rest it lets go of nothing the first holds
        CHECK(guide_open(leave, &closed), "it opens again");
        pad_at(1, pad::Circle), pad_at(0, 0);  // (the Circle that chose Play Guide, on player 2's pad)
        pad_at(1, pad::Circle), pad_at(1, 0), pad_at(0, 0);
        frame(1920, 1080);
        CHECK(!ps5_menu_drew("De novo para sair") && !ps5_menu_drew("Again to leave"), "the button that opened it does nothing");
        pad_at(1, pad::Circle), pad_at(0, 0), pad_at(1, pad::Circle), pad_at(0, 0), pad_at(1, 0);
        CHECK(guide_is_open(), "held across the other pad's samples: one press");
        pad_at(1, pad::Circle);
        CHECK(!guide_is_open() && closed == 2, "player 2 leaves it (%d)", closed);
        pad_at(1, 0);
        frame(1920, 1080);
        CHECK(!ps5_menu_drew("Course World"), "closed: not drawn");
    }
    ImGui::DestroyContext();
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
