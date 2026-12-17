#include "settings.h"
#include "game.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>

#include "hle.h"
#include "input_bind.h"
#include "platform.h"
#include "nvn/framegen_by.h"

#define SETTINGS_FILE settings_file()

// LARECOMP_SETTINGS=<path>: another settings file (test runs never touch the player's larecomp.ini)
static const char *settings_file(void) {
    const char *e = getenv("LARECOMP_SETTINGS");
#ifdef __PROSPERO__
    // (the PS5 title's working directory isn't its folder: the file beside the runtime's log, in /app0)
    return e && *e ? e : "/app0/" GAME_SETTINGS;
#else
    return e && *e ? e : GAME_SETTINGS;
#endif
}

Settings g_settings = {
    .aspect = ASPECT_UNLOCKED,
    .present = PRESENT_DEFAULT,
    .fullscreen = false,
    .volume = 1.0f,
    .reverb = true,
    .movie_audio = true,
    .skip_intro = false,
    .show_fps = false,
    .touch_pointer = true,
    .show_memory = false,
    .show_frametime = false,
    .menu_size = 0,
    .inv_keys = true,
    .tracker = true,
    .chaos_letters = CHAOS_LETTERS_MAP,
    .diff_damage = 1.0f,
#ifdef __PROSPERO__
    .upscaler = UPSCALE_BILINEAR,  // (the PS5: FSR 1 isn't validated there - its shader crashed glslang, plan 5B)
#else
    .upscaler = UPSCALE_SHARP,  // (MetalFX on macOS, AMD FSR 1 on Windows)
#endif
    .crt = CRT_OFF,
    .hdr_mode = HDR_OFF,
    .hdr_values = {1000, 200, 160},  // (hdr_ranges' initial values)
    .frame_gen = FRAMEGEN_OFF,
    .frame_gen_by = FG_BY_BUILTIN,
    .vibration = 70,
    .controls_map = 0,
    .amiibo_emulation = true,
    .amiibo_random_uid = true,
    .amiibo_auto_touch = true,
    .amiibo_series = "all",
    .amiibo_figure_id = "",
};

const char *const g_theme_names[N_THEMES] = {"Default", "NES"};
// the PS5 HUD's corner (hud_corner), as smm2.ini writes it
static const char *const k_corners[4] = {"top_left", "top_right", "bottom_left", "bottom_right"};
// the anisotropic filtering levels (anisotropy), in the PS5 menu's order (bind 30's index)
static const int k_aniso[5] = {0, 2, 4, 8, 16};
// the scaling filter (scaling_filter): its smm2.ini names by SCALE_FILTER_*, and the PS5 menu's order (bind 31's index)
static const char *const k_scale_keys[4] = {"off", "catmull_rom", "lanczos", "auto"};
static const int k_scale_menu[4] = {SCALE_FILTER_CATMULL_ROM, SCALE_FILTER_LANCZOS, SCALE_FILTER_AUTO, SCALE_FILTER_OFF};

// The game's own text languages: its RomFS carries these per region (regionUS/USen|USes|USfr, regionEU/EUen|EUes|...,
// regionJP/JPja, regionKR/KRkr, regionTW/TWch, regionCN/CNch), and the game picks one from the system language it
// reads back (runtime/services/am.c), exactly as it does on the console. Codes as the Switch reports them.
const char *const g_language_codes[N_LANGUAGES] = {"auto", "ja", "en-US", "es", "fr", "de", "it", "nl", "ru", "ko",
                                                   "zh-CN", "zh-TW"};
const char *const g_language_names[N_LANGUAGES] = {"Auto", "Japanese", "English", "Spanish", "French", "German",
                                                   "Italian", "Dutch", "Russian", "Korean", "Chinese (Simplified)",
                                                   "Chinese (Traditional)"};

// LANG_AUTO: the host's own language (LANG=es_ES.UTF-8 -> es), en-US when it is none of the game's. Linux only:
// macOS / Windows apps get no locale variables from the system, so Auto is English there (pick one in settings).
static const char *host_language(void) {
#ifndef __linux__
    return "en-US";
#endif
    const char *e = getenv("LC_ALL");
    if (!e || !*e) e = getenv("LC_MESSAGES");
    if (!e || !*e) e = getenv("LANG");
    if (!e || !*e || !strcmp(e, "C") || !strcmp(e, "POSIX")) return "en-US";
    char l[8] = {0};
    size_t n = 0;
    for (const char *p = e; *p && *p != '.' && *p != '@' && *p != '_' && n < sizeof l - 1; p++) l[n++] = *p;
    static const struct { const char *loc, *code; } map[] = {{"ja", "ja"}, {"ko", "ko"}, {"ru", "ru"}, {"nl", "nl"},
                                                             {"de", "de"}, {"it", "it"}, {"fr", "fr"}, {"es", "es"}};
    for (size_t i = 0; i < sizeof map / sizeof *map; i++)
        if (!strcmp(l, map[i].loc)) return map[i].code;
    if (!strcmp(l, "zh")) return e[n] == '_' && e[n + 1] == 'T' ? "zh-TW" : "zh-CN";  // (TW / HK: traditional)
    return "en-US";
}

const char *settings_language(void) {
    int i = g_settings.language;
    return i > LANG_AUTO && i < N_LANGUAGES ? g_language_codes[i] : host_language();
}

const char *settings_language_name(void) {
    const char *c = settings_language();
    for (int i = 0; i < N_LANGUAGES; i++)
        if (!strcmp(c, g_language_codes[i])) return g_language_names[i];
    return "English";
}

void settings_load(void) {
    static bool loaded;
    if (loaded) return;
    loaded = true;
    for (int i = 0; i < CRT_OFF; ++i) crt_reset(g_settings.crt_values, (CrtProfile)i);
    FILE *f = fopen(SETTINGS_FILE, "r");
    if (!f) return;
    char line[256];
    bool tip_key = false, aspect_key = false;
    while (fgets(line, sizeof line, f)) {
        char key[64];
        char val[128];
        int fields = sscanf(line, " %63[^= ] = %127[^\n]", key, val);
        if (fields < 1) continue;
        if (fields < 2) val[0] = 0;
        if (!strcmp(key, "rando_seed")) {
            if (sscanf(line, " %63[^= ] = %127[^\n]", key, val) != 2) val[0] = 0;
            strlcpy(g_settings.rando_seed, val, sizeof g_settings.rando_seed);
            continue;
        }
        if (!strcmp(key, "hdr_mode")) {
            size_t n = strlen(val);
            while (n && isspace((unsigned char)val[n - 1])) val[--n] = 0;
            g_settings.hdr_mode = hdr_mode_parse(val);
            continue;
        }
        if (!strcmp(key, "hdr_videoout_pixel_format")) { g_settings.hdr_pixel_format = hdr_pixel_format_parse(val); continue; }
        if (!strcmp(key, "hdr_videoout_layout")) { g_settings.hdr_layout = hdr_layout_parse(val); continue; }
        {
            int h = -1;
            for (int i = 0; i < HDR_VALUE_COUNT; i++) if (!strcmp(key, hdr_ranges[i].key)) h = i;
            if (h >= 0) { g_settings.hdr_values[h] = hdr_value_parse(h, val); continue; }  // (one bad value: its default only)
        }
        if (!strcmp(key, "crt")) {
            size_t n = strlen(val);
            while (n && isspace((unsigned char)val[n - 1])) val[--n] = 0;
            g_settings.crt = crt_profile_parse(val);
        } else if (!strncmp(key, "crt_", 4)) {
            for (int i = 0; i < CRT_PARAM_COUNT; ++i) {
                const CrtParam *param = &crt_params[i];
                if (strcmp(key, param->key)) continue;
                char *end;
                float value = strtof(val, &end);
                bool parsed = end != val;
                while (isspace((unsigned char)*end)) ++end;
                g_settings.crt_values[i] = crt_param_clamp(param, parsed && !*end ? value : param->initial);
                break;
            }
        }
        else if (!strcmp(key, "aspect")) g_settings.aspect = !strcmp(val, "original") ? ASPECT_ORIGINAL : ASPECT_UNLOCKED;
        else if (!strcmp(key, "fullscreen")) g_settings.fullscreen = atoi(val) != 0;
        else if (!strcmp(key, "volume")) g_settings.volume = (float)atof(val);
        else if (!strcmp(key, "reverb")) g_settings.reverb = atoi(val) != 0;
        else if (!strcmp(key, "movie_audio")) g_settings.movie_audio = atoi(val) != 0;
        else if (!strcmp(key, "mute_in_background")) g_settings.mute_in_background = atoi(val) != 0;
        else if (!strcmp(key, "skip_intro")) g_settings.skip_intro = atoi(val) != 0;
        else if (!strcmp(key, "show_fps")) g_settings.show_fps = atoi(val) != 0;
        else if (!strcmp(key, "hud_corner")) {
            g_settings.hud_corner = 0;  // (an unknown name: the top left)
            for (int i = 0; i < 4; i++)
                if (!strcmp(val, k_corners[i])) g_settings.hud_corner = i;
        }
        else if (!strcmp(key, "scaling_filter")) {
            g_settings.scaling_filter = SCALE_FILTER_OFF;  // (an unknown or empty name: off)
            for (int i = 0; i < 4; i++)
                if (!strcmp(val, k_scale_keys[i])) g_settings.scaling_filter = i;
        }
        else if (!strcmp(key, "anisotropy")) {
            g_settings.anisotropy = 0;  // (off, or a level that isn't one of the menu's: off)
            for (int i = 1; i < 5; i++)
                if (atoi(val) == k_aniso[i]) g_settings.anisotropy = k_aniso[i];
        }
        else if (!strcmp(key, "show_memory")) g_settings.show_memory = atoi(val) != 0;
        else if (!strcmp(key, "show_frametime")) g_settings.show_frametime = atoi(val) != 0;
        else if (!strcmp(key, "menu_size")) {
            int p = atoi(val);
            g_settings.menu_size = p <= 80 ? 0 : p <= 90 ? 1 : p <= 100 ? 2 : p <= 110 ? 3 : 4;
        }
        else if (!strcmp(key, "ahead_fast")) g_settings.ahead_fast = atoi(val) != 0;
        else if (!strcmp(key, "theme")) {  // (a name from g_theme_names; anything else: the default)
            g_settings.theme = THEME_DEFAULT;
            for (int i = 0; i < N_THEMES; i++)
                if (!strcmp(val, g_theme_names[i])) g_settings.theme = i;
        }
        else if (!strcmp(key, "resolution")) {
            int n = atoi(val);
            g_settings.res_mode = !strcmp(val, "dynamic") ? RES_DYNAMIC : !strcmp(val, "75%") ? RES_Q75 :
                                  !strcmp(val, "50%") ? RES_Q50 : !strcmp(val, "25%") ? RES_Q25 :
                                  !strcmp(val, "33%") ? RES_P33 : !strcmp(val, "58%") ? RES_P58 :
                                  !strcmp(val, "67%") ? RES_P67 : !strcmp(val, "83%") ? RES_P83 :
                                  !strcmp(val, "92%") ? RES_P92 :
                                  (n >= 1 && n <= 4) ? n : n > 4 ? 4 : RES_MATCH;  // (5x-8x were removed)
        }
        else if (!strcmp(key, "output"))
            g_settings.output_res = !strcmp(val, "1440p") ? 1 : !strcmp(val, "1080p") ? 2 : 0;  // (anything else: 2160p)
        else if (!strcmp(key, "upscaler")) g_settings.upscaler = !strcmp(val, "bilinear") ? UPSCALE_BILINEAR : UPSCALE_SHARP;  // (metalfx / fsr1: this OS's)
#ifdef __PROSPERO__
        if (g_settings.upscaler != UPSCALE_BILINEAR) g_settings.upscaler = UPSCALE_BILINEAR;  // (PS5: bilinear only, as above)
#endif
        else if (!strcmp(key, "present")) g_settings.present = !strcmp(val, "vsync") ? PRESENT_VSYNC : PRESENT_LOW_LATENCY;
        else if (!strcmp(key, "frame_gen"))
            g_settings.frame_gen = !strcmp(val, "120") ? FRAMEGEN_120 : !strcmp(val, "replay") ? FRAMEGEN_REPLAY : FRAMEGEN_OFF;
        else if (!strcmp(key, "frame_gen_by")) g_settings.frame_gen_by = fg_by_parse(val);
        else if (!strcmp(key, "antialias")) g_settings.antialias = !strcmp(val, "off") ? AA_OFF : AA_SMAA;  // ("fxaa": SMAA now)
        else if (!strcmp(key, "inv_keys")) g_settings.inv_keys = atoi(val) != 0;
        else if (!strcmp(key, "dpad_move")) g_settings.dpad_move = atoi(val) != 0;
        else if (!strcmp(key, "menu_ab_swap")) g_settings.menu_ab_swap = atoi(val) != 0;
        else if (!strcmp(key, "vibration")) g_settings.vibration = atoi(val) < 0 ? 0 : atoi(val) > 100 ? 100 : atoi(val);
        else if (!strcmp(key, "controls_map")) g_settings.controls_map = atoi(val) != 0 ? 1 : 0;
        else if (!strcmp(key, "touch_pointer")) g_settings.touch_pointer = atoi(val) != 0;
        else if (!strcmp(key, "mods_order")) g_settings.mods_order = atoi(val) != 0;
        else if (!strcmp(key, "amiibo_emulation")) g_settings.amiibo_emulation = atoi(val) != 0;
        else if (!strcmp(key, "random_tag_id")) g_settings.amiibo_random_uid = atoi(val) != 0;
        else if (!strcmp(key, "touch_when_the_game_asks")) g_settings.amiibo_auto_touch = atoi(val) != 0;
        else if (!strcmp(key, "amiibo_series")) snprintf(g_settings.amiibo_series, sizeof g_settings.amiibo_series, "%s", val);
        else if (!strcmp(key, "amiibo_figure_id")) snprintf(g_settings.amiibo_figure_id, sizeof g_settings.amiibo_figure_id, "%s", val);
        else if (!strcmp(key, "pads_from_p2")) g_settings.pads_from_p2 = atoi(val) != 0;
        else if (!strcmp(key, "move_360")) g_settings.move_360 = atoi(val) != 0;
        else if (!strcmp(key, "blur_removal")) g_settings.blur_removal = atoi(val) != 0;
        else if (!strcmp(key, "hide_hero_icon")) g_settings.hide_hero_icon = atoi(val) != 0;
        else if (!strcmp(key, "mirror_mode")) g_settings.mirror_mode = atoi(val) != 0;
        else if (!strcmp(key, "prompts")) g_settings.prompts = !strcmp(val, "nintendo") ? PROMPTS_NINTENDO : !strcmp(val, "xbox") ?
                                                              PROMPTS_XBOX : !strcmp(val, "playstation") ? PROMPTS_PLAYSTATION : PROMPTS_AUTO;
        else if (!strcmp(key, "language")) {  // ("auto" or one of the game's codes; anything else: auto)
            g_settings.language = LANG_AUTO;
            for (int i = 1; i < N_LANGUAGES; i++)
                if (!strcmp(val, g_language_codes[i])) g_settings.language = i;
        }
        else if (!strcmp(key, "tracker")) g_settings.tracker = atoi(val) != 0;
        else if (!strcmp(key, "menu_tip_seen")) g_settings.menu_tip_seen = atoi(val) != 0, tip_key = true;
        else if (!strcmp(key, "aspect_asked")) g_settings.aspect_asked = atoi(val) != 0, aspect_key = true;
        else if (!strcmp(key, "chaos_letters"))
            g_settings.chaos_letters = !strcmp(val, "off") ? CHAOS_LETTERS_OFF : !strcmp(val, "explored") ? CHAOS_LETTERS_EXPLORED : CHAOS_LETTERS_MAP;
        else if (!strcmp(key, "cheat_hearts")) g_settings.cheat_hearts = atoi(val) != 0;
        else if (!strcmp(key, "cheat_ammo")) g_settings.cheat_ammo = atoi(val) != 0;
        else if (!strcmp(key, "cheat_rupees")) g_settings.cheat_rupees = atoi(val) != 0;
        else if (!strcmp(key, "cheat_hookshot")) g_settings.cheat_hookshot = atoi(val) != 0;
        else if (!strcmp(key, "no_buff_drops")) g_settings.no_buff_drops = atoi(val) != 0;
        else if (!strcmp(key, "diff_damage")) g_settings.diff_damage = (float)atof(val);
        else if (!strcmp(key, "diff_ohko")) g_settings.diff_ohko = atoi(val) != 0;
        else if (!strcmp(key, "diff_hero")) g_settings.diff_hero = atoi(val) != 0;
        else if (!strcmp(key, "tunic")) { for (int i = 0; i < N_TUNIC_COLOURS; i++) if (g_tunic_colours[i] && !strcmp(val, g_tunic_colours[i])) g_settings.tunic = i; }  // (a game may name fewer)
        else if (!strcmp(key, "hearts")) { for (int i = 0; i < N_HEART_COLOURS; i++) if (g_heart_colours[i] && !strcmp(val, g_heart_colours[i])) g_settings.hearts = i; }
        else if (!strcmp(key, "stick_deadzone_l")) {
            int n = atoi(val);
            g_settings.stick_deadzone_l = n < 0 ? 0 : n > 30 ? 30 : n;
        }
        else if (!strcmp(key, "stick_deadzone_r")) {
            int n = atoi(val);
            g_settings.stick_deadzone_r = n < 0 ? 0 : n > 30 ? 30 : n;
        }
        else bind_settings_load(key, val);  // bind_pad_* / bind_key_*: runtime/hle/bindings.c
    }
    fclose(f);
    if (!tip_key) g_settings.menu_tip_seen = true;  // (a settings file from before the note: not a first launch)
    if (!aspect_key) g_settings.aspect_asked = true;  // (likewise: the aspect ratio was chosen already)
    if (g_settings.volume < 0) g_settings.volume = 0;
    if (g_settings.volume > 2) g_settings.volume = 2;
    const char *si = getenv("RECOMP_SKIP_INTRO");
    if (si) g_settings.skip_intro = atoi(si) != 0;
    LOG("[settings] loaded %s\n", SETTINGS_FILE);
}

void settings_save(void) {
    FILE *f = fopen(SETTINGS_FILE, "w");
    if (!f) { LOG("[settings] cannot write %s\n", SETTINGS_FILE); return; }
    fprintf(f, "# " GAME_TITLE " settings (edited from the in-game menu: F1, Esc, or Minus+Plus on a controller)\n");
    fprintf(f, "aspect = %s\n", g_settings.aspect == ASPECT_ORIGINAL ? "original" : "unlocked");
    fprintf(f, "fullscreen = %d\n", g_settings.fullscreen);
    fprintf(f, "volume = %.2f\n", g_settings.volume);
    fprintf(f, "reverb = %d\n", g_settings.reverb);
    fprintf(f, "movie_audio = %d\n", g_settings.movie_audio);
    fprintf(f, "mute_in_background = %d\n", g_settings.mute_in_background);
    fprintf(f, "skip_intro = %d\n", g_settings.skip_intro);
    fprintf(f, "show_fps = %d\n", g_settings.show_fps);
    fprintf(f, "hud_corner = %s\n", k_corners[g_settings.hud_corner >= 0 && g_settings.hud_corner < 4 ? g_settings.hud_corner : 0]);
    fprintf(f, "scaling_filter = %s\n",
            k_scale_keys[g_settings.scaling_filter >= 0 && g_settings.scaling_filter < 4 ? g_settings.scaling_filter : 0]);
    if (g_settings.anisotropy) fprintf(f, "anisotropy = %d\n", g_settings.anisotropy);
    else fprintf(f, "anisotropy = off\n");
    fprintf(f, "show_memory = %d\n", g_settings.show_memory);
    fprintf(f, "show_frametime = %d\n", g_settings.show_frametime);
    static const int k_menu_pct[5] = {80, 90, 100, 110, 120};
    fprintf(f, "menu_size = %d\n", k_menu_pct[g_settings.menu_size >= 0 && g_settings.menu_size < 5 ? g_settings.menu_size : 0]);
    fprintf(f, "ahead_fast = %d\n", g_settings.ahead_fast);
    fprintf(f, "theme = %s\n", g_theme_names[g_settings.theme >= 0 && g_settings.theme < N_THEMES ? g_settings.theme : THEME_DEFAULT]);
    fprintf(f, "hdr_mode = %s\n", hdr_mode_key((HdrMode)g_settings.hdr_mode));
    for (int i = 0; i < HDR_VALUE_COUNT; i++) fprintf(f, "%s = %d\n", hdr_ranges[i].key, g_settings.hdr_values[i]);
    if (g_settings.hdr_pixel_format) fprintf(f, "hdr_videoout_pixel_format = 0x%llx\n", (unsigned long long)g_settings.hdr_pixel_format);
    else fprintf(f, "hdr_videoout_pixel_format = \n");
    fprintf(f, "hdr_videoout_layout = %s\n", hdr_layout_key(g_settings.hdr_layout));
    fprintf(f, "crt = %s\n", crt_profile_key(g_settings.crt));
    for (int i = 0; i < CRT_PARAM_COUNT; ++i)
        fprintf(f, "%s = %g\n", crt_params[i].key, g_settings.crt_values[i]);
    fprintf(f, "upscaler = %s\n", g_settings.upscaler == UPSCALE_METALFX ? "metalfx" : g_settings.upscaler == UPSCALE_FSR1 ? "fsr1" : "bilinear");
    fprintf(f, "frame_gen = %s\n", g_settings.frame_gen == FRAMEGEN_120 ? "120" : g_settings.frame_gen == FRAMEGEN_REPLAY ? "replay" : "off");
    fprintf(f, "frame_gen_by = %s\n", fg_by_key(g_settings.frame_gen_by));
    fprintf(f, "present = %s\n", g_settings.present == PRESENT_VSYNC ? "vsync" : "mailbox");
    fprintf(f, "antialias = %s\n", g_settings.antialias == AA_SMAA ? "smaa" : "off");
    if (g_settings.res_mode == RES_DYNAMIC) fprintf(f, "resolution = dynamic\n");
    else if (g_settings.res_mode == RES_Q75) fprintf(f, "resolution = 75%%\n");
    else if (g_settings.res_mode == RES_Q25) fprintf(f, "resolution = 25%%\n");
    else if (g_settings.res_mode == RES_Q50) fprintf(f, "resolution = 50%%\n");
    else if (g_settings.res_mode == RES_P33) fprintf(f, "resolution = 33%%\n");
    else if (g_settings.res_mode == RES_P58) fprintf(f, "resolution = 58%%\n");
    else if (g_settings.res_mode == RES_P67) fprintf(f, "resolution = 67%%\n");
    else if (g_settings.res_mode == RES_P83) fprintf(f, "resolution = 83%%\n");
    else if (g_settings.res_mode == RES_P92) fprintf(f, "resolution = 92%%\n");
    else if (g_settings.res_mode >= 1 && g_settings.res_mode <= 8) fprintf(f, "resolution = %dx\n", g_settings.res_mode);
    else fprintf(f, "resolution = match\n");
    static const char *const outputs[] = {"2160p", "1440p", "1080p"};
    fprintf(f, "output = %s\n", outputs[g_settings.output_res >= 0 && g_settings.output_res <= 2 ? g_settings.output_res : 0]);
    fprintf(f, "inv_keys = %d\n", g_settings.inv_keys);
    fprintf(f, "dpad_move = %d\n", g_settings.dpad_move);
    fprintf(f, "menu_ab_swap = %d\n", g_settings.menu_ab_swap);
    fprintf(f, "vibration = %d\n", g_settings.vibration);
    fprintf(f, "controls_map = %d\n", g_settings.controls_map);
    fprintf(f, "touch_pointer = %d\n", g_settings.touch_pointer);
    fprintf(f, "mods_order = %d\n", g_settings.mods_order);
    fprintf(f, "amiibo_emulation = %d\n", g_settings.amiibo_emulation);
    fprintf(f, "random_tag_id = %d\n", g_settings.amiibo_random_uid);
    fprintf(f, "touch_when_the_game_asks = %d\n", g_settings.amiibo_auto_touch);
    fprintf(f, "amiibo_series = %s\n", g_settings.amiibo_series[0] ? g_settings.amiibo_series : "all");
    fprintf(f, "amiibo_figure_id = %s\n", g_settings.amiibo_figure_id);
    fprintf(f, "pads_from_p2 = %d\n", g_settings.pads_from_p2);
    fprintf(f, "stick_deadzone_l = %d\n", g_settings.stick_deadzone_l);
    fprintf(f, "stick_deadzone_r = %d\n", g_settings.stick_deadzone_r);
    fprintf(f, "move_360 = %d\nblur_removal = %d\nhide_hero_icon = %d\n", g_settings.move_360, g_settings.blur_removal,
            g_settings.hide_hero_icon);
    static const char *const prompts[] = {"auto", "nintendo", "xbox", "playstation"};
    fprintf(f, "prompts = %s\n", prompts[g_settings.prompts & 3]);
    fprintf(f, "mirror_mode = %d\n", g_settings.mirror_mode);
    fprintf(f, "language = %s\n", g_language_codes[g_settings.language > LANG_AUTO && g_settings.language < N_LANGUAGES
                                                     ? g_settings.language : LANG_AUTO]);
    fprintf(f, "tracker = %d\n", g_settings.tracker);
    fprintf(f, "aspect_asked = %d\n", g_settings.aspect_asked);
    fprintf(f, "menu_tip_seen = %d\n", g_settings.menu_tip_seen);
    static const char *const letters[] = {"off", "explored", "map"};
    fprintf(f, "chaos_letters = %s\n", letters[g_settings.chaos_letters]);
    fprintf(f, "cheat_hearts = %d\ncheat_ammo = %d\ncheat_rupees = %d\n", g_settings.cheat_hearts, g_settings.cheat_ammo,
            g_settings.cheat_rupees);
    fprintf(f, "cheat_hookshot = %d\n", g_settings.cheat_hookshot);
    fprintf(f, "no_buff_drops = %d\n", g_settings.no_buff_drops);
    fprintf(f, "diff_damage = %.2f\ndiff_ohko = %d\ndiff_hero = %d\n", g_settings.diff_damage, g_settings.diff_ohko,
            g_settings.diff_hero);
    fprintf(f, "tunic = %s\nhearts = %s\n", g_tunic_colours[g_settings.tunic], g_heart_colours[g_settings.hearts]);
    bind_settings_save(f);
    fprintf(f, "rando_seed = %s\n", g_settings.rando_seed);
    fclose(f);
}

bool settings_ahead_fast(void) { return g_settings.ahead_fast; }  // (nvn/shader_ahead.c: C callers without the struct)

// ---- the PS5 menu's settings cards (settings.h: the numbers)
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
// the Internal resolution card's options, in order (a mode not among them, from another platform's menu, reads 100%)
static const int k_internal[] = {RES_P33, RES_Q50, RES_P58, RES_P67, RES_Q75, RES_P83, RES_P92, RES_MATCH};
enum { N_INTERNAL = sizeof k_internal / sizeof k_internal[0] };
int settings_internal_mode(int index) { return k_internal[clampi(index, 0, N_INTERNAL - 1)]; }
// ---- HDR10 (settings.h settings_hdr_*): the confirmation, the platform's offer, the calibration
static HdrConfirm g_hdr;
static bool g_hdr_ready;
static HdrCaps g_hdr_caps;
static bool g_hdr_calibrating;
static int g_hdr_backup[HDR_VALUE_COUNT];
static HdrConfirm *hdr_state(void) {
    if (!g_hdr_ready) g_hdr_ready = true, hdr_confirm_init(&g_hdr, (HdrMode)g_settings.hdr_mode);
    return &g_hdr;
}
HdrMode settings_hdr_live(void) { return hdr_state()->live; }
HdrReason settings_hdr_reason(void) {
    HdrCaps c = g_hdr_caps;
    c.pixel_format = g_settings.hdr_pixel_format;  // (the key, whatever the last swapchain saw)
    return hdr_decide(hdr_state()->live, &c);
}
static void hdr_calibration_end(bool keep) {
    if (!g_hdr_calibrating) return;
    g_hdr_calibrating = false;
    if (!keep) memcpy(g_settings.hdr_values, g_hdr_backup, sizeof g_hdr_backup);
    settings_save();
}
void settings_hdr_caps(const HdrCaps *caps) {
    g_hdr_caps = *caps;
    HdrConfirm *c = hdr_state();
    if (caps->failed && c->pending) {
        hdr_confirm_resolve(c, false);
        LOG("[hdr] the HDR10 output was refused: back to %s\n", hdr_mode_key(c->live));
    }
    if (settings_hdr_reason() != HDR_R_ACTIVE) hdr_calibration_end(false);
}
void settings_hdr_tick(uint64_t now_ns) {
    HdrConfirm *c = hdr_state();
    if (hdr_confirm_tick(c, now_ns)) LOG("[hdr] not confirmed in 15 s: back to %s\n", hdr_mode_key(c->live));
    if (g_hdr_calibrating && settings_hdr_reason() != HDR_R_ACTIVE) hdr_calibration_end(false);
}
bool settings_hdr_calibrating(void) { return g_hdr_calibrating; }
static bool hdr_wants_output(HdrMode m) {
    HdrCaps c = g_hdr_caps;
    c.pixel_format = g_settings.hdr_pixel_format;
    c.failed = false;  // (a new request tries again)
    return hdr_decide(m, &c) == HDR_R_ACTIVE;
}
static void hdr_bind_set(int bind, int v) {
    HdrConfirm *c = hdr_state();
    switch (bind) {
    case HDR_BIND_MODE: {
        HdrMode m = (HdrMode)(v < 0 ? 0 : v >= HDR_MODE_COUNT ? HDR_MODE_COUNT - 1 : v);
        bool changes = hdr_wants_output(m) != hdr_wants_output(c->live);
        if (hdr_wants_output(m)) g_hdr_caps.failed = false;
        bool saved = hdr_confirm_request(c, m, changes, plat_now_ns());
        LOG("[hdr] mode %s (%s)\n", hdr_mode_key(m), saved ? "saved" : c->pending ? "awaiting confirmation" : "unchanged");
        if (saved) g_settings.hdr_mode = c->saved, settings_save();
        if (!hdr_wants_output(c->live)) hdr_calibration_end(false);
        return;
    }
    case HDR_BIND_PEAK: case HDR_BIND_PAPER: case HDR_BIND_UI:
        g_settings.hdr_values[bind - HDR_BIND_PEAK] = hdr_value_clamp(bind - HDR_BIND_PEAK, v);
        break;
    case HDR_BIND_RESTORE:
        if (v != 1) return;
        for (int i = 0; i < HDR_VALUE_COUNT; i++) g_settings.hdr_values[i] = hdr_ranges[i].initial;
        break;
    case HDR_BIND_CALIBRATE:
        if (v == 1) {
            if (g_hdr_calibrating || settings_hdr_reason() != HDR_R_ACTIVE) return;
            memcpy(g_hdr_backup, g_settings.hdr_values, sizeof g_hdr_backup);
            g_hdr_calibrating = true;
            LOG("[hdr] calibration\n");
        } else {
            hdr_calibration_end(v == 2);
        }
        return;
    case HDR_BIND_KEEP:
        if (!c->pending) return;
        hdr_confirm_resolve(c, v == 1);
        LOG("[hdr] %s %s\n", v == 1 ? "kept" : "back to", hdr_mode_key(c->live));
        if (v == 1) g_settings.hdr_mode = c->saved;
        else return;
        break;
    default: return;
    }
    settings_save();
}
static int hdr_bind_get(int bind) {
    switch (bind) {
    case HDR_BIND_MODE: return hdr_state()->live;
    case HDR_BIND_PEAK: case HDR_BIND_PAPER: case HDR_BIND_UI: return g_settings.hdr_values[bind - HDR_BIND_PEAK];
    case HDR_BIND_CALIBRATE: return g_hdr_calibrating;
    case HDR_BIND_STATUS: return settings_hdr_reason();
    case HDR_BIND_KEEP: { int s = hdr_confirm_seconds(hdr_state(), plat_now_ns()); return s < 0 ? 0 : s; }  // (0: none)
    default: return 0;
    }
}

int settings_bind_get(int bind) {
    Settings *s = &g_settings;
    if (bind >= HDR_BIND_MODE && bind <= HDR_BIND_KEEP) return hdr_bind_get(bind);
    const int i = crt_param_index(bind);
    if (i >= 0) {
        return crt_param_to_menu(&crt_params[i], s->crt_values[i]);
    }
    switch (bind) {
    case CRT_BIND_PROFILE: return s->crt;
    case 1: return (int)lroundf(s->volume * 100);
    case 2: return s->reverb;
    case 3: return s->movie_audio;
    case 4: return s->mute_in_background;
    case 5: return s->language;
    case 6: return s->skip_intro;
    case 7: return s->show_memory;
    case 8: return s->show_fps;
    case 9: return s->prompts;
    case 10: return s->menu_ab_swap;
    case 11: return s->mods_order;
    case 21: return clampi(s->output_res, 0, 2);
    case 22:
        for (int i = 0; i < N_INTERNAL; i++)
            if (k_internal[i] == s->res_mode) return i;
        return N_INTERNAL - 1;
    case 23: return s->frame_gen == FRAMEGEN_120;
    case 24: return clampi(s->frame_gen_by, 0, FG_BY_COUNT - 1);
    case 25: return clampi(s->hud_corner, 0, 3);
    case 26: return s->touch_pointer;
    case 31:
        for (int i = 0; i < 4; i++)
            if (k_scale_menu[i] == s->scaling_filter) return i;
        return 3;
    case 30:
        for (int i = 0; i < 5; i++)
            if (k_aniso[i] == s->anisotropy) return i;
        return 0;
    case 69: return clampi(s->vibration, 0, 100);
    case 70: return clampi(s->controls_map, 0, 1);
    case 71: return s->show_frametime;
    case 72: return clampi(s->menu_size, 0, 4);
    default: return (bind >= 12 && bind <= 20) || (bind >= 27 && bind <= 29) ? game_mod_bind_get(bind) : 0;
    }
}
void settings_bind_set(int bind, int v) {
    Settings *s = &g_settings;
    if (bind >= HDR_BIND_MODE && bind <= HDR_BIND_KEEP) { hdr_bind_set(bind, v); return; }
    const int i = crt_param_index(bind);
    if (i >= 0) {
        s->crt_values[i] = crt_param_from_menu(&crt_params[i], v);
        settings_save();
        return;
    }
    switch (bind) {
    case CRT_BIND_PROFILE: s->crt = (CrtProfile)clampi(v, CRT_LOTTES, CRT_OFF); break;
    case CRT_BIND_RESTORE:
        if (v != 1 || s->crt == CRT_OFF) return;
        crt_reset(s->crt_values, s->crt);
        break;
    case 1: s->volume = clampi(v, 0, 200) / 100.0f; break;
    case 2: s->reverb = v != 0; break;
    case 3: s->movie_audio = v != 0; break;
    case 4: s->mute_in_background = v != 0; break;
    case 5: s->language = clampi(v, LANG_AUTO, N_LANGUAGES - 1); break;
    case 6: s->skip_intro = v != 0; break;
    case 7: s->show_memory = v != 0; break;
    case 8: s->show_fps = v != 0; break;
    case 9: s->prompts = clampi(v, PROMPTS_AUTO, PROMPTS_PLAYSTATION); break;
    case 10: s->menu_ab_swap = v != 0; break;
    case 11: s->mods_order = clampi(v, 0, 1); break;
    case 21: s->output_res = clampi(v, 0, 2); break;
    case 22: s->res_mode = k_internal[clampi(v, 0, N_INTERNAL - 1)]; break;
    case 23: s->frame_gen = v ? FRAMEGEN_120 : FRAMEGEN_OFF; break;
    case 24: s->frame_gen_by = clampi(v, 0, FG_BY_COUNT - 1); break;
    case 25: s->hud_corner = clampi(v, 0, 3); break;
    case 26: s->touch_pointer = v != 0; break;
    case 69: {
        s->vibration = clampi(v, 0, 100);
        extern void input_vibration_pulse(int percent) __attribute__((weak));
        if (input_vibration_pulse) input_vibration_pulse(s->vibration);
        break;
    }
    case 70: s->controls_map = clampi(v, 0, 1); break;
    case 71: s->show_frametime = v != 0; break;
    case 72: s->menu_size = clampi(v, 0, 4); break;
    case 30: s->anisotropy = k_aniso[clampi(v, 0, 4)]; break;
    case 31: s->scaling_filter = k_scale_menu[clampi(v, 0, 3)]; break;
    default:
        if ((bind >= 12 && bind <= 20) || (bind >= 27 && bind <= 29)) game_mod_bind_set(bind, v);  // (the game keeps its own file)
        return;
    }
    settings_save();
}
uint64_t settings_bind_memory(void) {
    uint64_t left = 0;  // (some platforms write it unasked)
    return plat_memory_used(&left);
}
