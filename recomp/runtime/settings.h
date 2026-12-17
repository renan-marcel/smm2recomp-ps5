// User settings (larecomp.ini next to the executable's working directory), edited from the in-game menu.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "nvn/crt_params.h"
#include "nvn/hdr.h"

enum { ASPECT_UNLOCKED = 0, ASPECT_ORIGINAL = 1 };
enum { RES_MATCH = 0, /* 1..8 = 1x..8x */ RES_DYNAMIC = 9, RES_Q75 = 10, RES_Q25 = 11, RES_Q50 = 12,
       // the PS5 menu's shares of the display (its Internal resolution card): 33, 58, 67, 83, 92%
       RES_P33 = 13, RES_P58 = 14, RES_P67 = 15, RES_P83 = 16, RES_P92 = 17 };
// (11 was 67% of the display, once loaded as RES_Q75: "67%" is RES_P67 again since the PS5 menu offers it)
enum { UPSCALE_BILINEAR = 0, UPSCALE_METALFX = 1 /* macOS */, UPSCALE_FSR1 = 2 /* Windows: AMD FSR 1 */ };
#ifdef __APPLE__
#define UPSCALE_SHARP UPSCALE_METALFX  // each OS's non-bilinear upscaler (the default)
#else
#define UPSCALE_SHARP UPSCALE_FSR1
#endif
enum { AA_OFF = 0, AA_SMAA = 1 };
// Vulkan's present mode (Video > Frame pacing, #85; not on Apple's platforms, which present through Metal)
enum { PRESENT_LOW_LATENCY = 0 /* mailbox */, PRESENT_VSYNC = 1 /* FIFO */ };
// V-Sync on Windows, where mailbox left a hitch every couple of seconds while scrolling (#85, #129); low latency elsewhere
#ifdef _WIN32
#define PRESENT_DEFAULT PRESENT_VSYNC
#else
#define PRESENT_DEFAULT PRESENT_LOW_LATENCY
#endif
enum { FRAMEGEN_OFF = 0, FRAMEGEN_120 = 1, FRAMEGEN_REPLAY = 2 };  // runtime/nvn/framegen.h; REPLAY: Metal's frame replay
                                                                  // (renderer.m), elsewhere the same as 120
// Menu colour themes (runtime/ui/menu.mm kThemes: the palettes, in this order; names are the ini values)
enum { THEME_DEFAULT = 0, THEME_NES = 1, N_THEMES = 2 };
extern const char *const g_theme_names[N_THEMES];  // the ini's value and the menu's label: "Default", "NES"
enum { PROMPTS_AUTO = 0, PROMPTS_NINTENDO = 1, PROMPTS_XBOX = 2, PROMPTS_PLAYSTATION = 3 };
enum { CHAOS_LETTERS_OFF = 0, CHAOS_LETTERS_EXPLORED = 1, CHAOS_LETTERS_MAP = 2 /* explored, all with the Map */ };
// System language served to the game (runtime/services/am.c GetDesiredLanguage, services/hid_set.c GetLanguageCode):
// the game picks its text language from it, as it would from the Switch's own system setting. LANG_AUTO follows the
// host locale ($LC_ALL / $LC_MESSAGES / $LANG); the rest are the codes of the languages the game has text for.
enum { LANG_AUTO = 0, N_LANGUAGES = 12 };
extern const char *const g_language_codes[N_LANGUAGES];  // what the game is told: "ja", "en-US", "es", ...
extern const char *const g_language_names[N_LANGUAGES];  // for the menu ("Auto", "Japanese", ..., "Spanish")

// the Graphics tab's Scaling filter (smm2.ini scaling_filter = off|catmull_rom|lanczos|auto)
enum { SCALE_FILTER_OFF = 0, SCALE_FILTER_CATMULL_ROM = 1, SCALE_FILTER_LANCZOS = 2, SCALE_FILTER_AUTO = 3 };
typedef struct {
    int aspect;          // ASPECT_*: unlocked = fill the window (wider/taller views), original = 16:9 with bars
    bool fullscreen;
    int res_mode;        // RES_MATCH, 1..4 (N x the Switch's 1080p), RES_DYNAMIC, RES_Q75/50/25 (share of the display)
    int upscaler;        // UPSCALE_*: how a lower internal resolution reaches the window (MetalFX: macOS, FSR 1: Windows)
    int antialias;       // AA_*: anti-aliasing of the game image before it is scaled to the window
    int frame_gen;       // FRAMEGEN_*: an in-between frame per real one for 120 Hz displays (the game stays at 60)
    int frame_gen_by;    // FG_BY_* (runtime/nvn/framegen_by.h): the generator that makes them (smm2.ini frame_gen_by)
    int present;         // PRESENT_*: how frames reach the display on Vulkan (runtime/nvn/vulkan/device.c present_mode)
    float volume;        // master volume, 1 = 100%
    bool reverb;         // room reverb effect
    bool movie_audio;
    bool mute_in_background;  // silence the output while the window is unfocused / minimized or the app is in the
                              // background (Audio tab, #76): runtime/services/audio.c, bg_mute.h
    bool show_fps;
    bool show_memory;  // the app's memory use in the corner (menu.mm, platform.h plat_memory_used)
    bool show_frametime;  // per-frame time graph in the HUD (Debug > Tempo por quadro)
    int menu_size;        // PS5 menu scale index: 0=80%, 1=90%, 2=100%, 3=110%, 4=120%
    bool touch_pointer;  // the PS5 touch pointer (right stick, touchpad; R3 or its click touch): runtime/ui/ps5_menu.mm
    int hud_corner;    // the PS5 HUD's corner (FPS, memory): 0 top left, 1 top right, 2 bottom left, 3 bottom right
    CrtProfile crt;
    float crt_values[CRT_PARAM_COUNT];
    int hdr_mode;        // HdrMode (runtime/nvn/hdr.h): the one kept - a change is written once confirmed (settings_hdr_*)
    int hdr_values[HDR_VALUE_COUNT];  // nits: peak, paper white, UI white (hdr_ranges)
    uint64_t hdr_pixel_format;  // VideoOut's HDR10 pixel format (hdr_videoout_pixel_format; 0: none, never guessed)
    int hdr_layout;      // HDR_LAYOUT_*: the Vulkan format laid out as that pixel format (hdr_videoout_layout)
    int scaling_filter;  // SCALE_FILTER_*: the game image's last scale to the screen (runtime/nvn/scale_filter.h; live)
    int anisotropy;    // anisotropic filtering forced on the game's mipmapped linear samplers: 0 off (the game's own),
                       // 2, 4, 8 or 16; at the next start (runtime/nvn/vulkan/aniso.h, textures.c vk_sampler)
    bool dpad_move;      // the d-pad (and arrow keys) move Link like the stick
    bool menu_ab_swap;   // a controller's A and B trade places in the game's menus, not in play (#84): runtime/hle/input.c
    int vibration;       // controller vibration intensity, 0..100 percent (0 = off): runtime/hle/input.c
    int controls_map;    // 0 = Standard (Switch layout), 1 = Alternate (swapped face buttons A<->B, X<->Y): runtime/hle/input.c
    int output_res;      // the PS5's output (VideoOut buffer) size: 0 3840x2160, 1 2560x1440, 2 1920x1080 (at the next
                         // start: runtime/platform/ps5/sdl_video.c); other platforms keep it and ignore it
    int mods_order;      // the PS5 menu's installed-mods list: 0 its priority order, 1 alphabetical (shown only)
    bool pads_from_p2;   // every controller is player 2, 3, 4 (the keyboard / on-screen controls stay player 1):
                         // runtime/hle/input.c
    int stick_deadzone_l;  // a controller's left stick reads 0 within this much of its centre, percent of a full tilt
    int stick_deadzone_r;  // (0..30, 0 = off; the right stick's): Controls > Sticks (#98), runtime/hle/stick_deadzone.h
    bool move_360;       // analog movement in any direction (the game snaps the stick to 8): runtime/hle/qol.c
    bool blur_removal;   // no tilt-shift blur at the top / bottom of the screen
    bool hide_hero_icon; // no Hero Mode icon on the HUD
    bool mirror_mode;    // the world mirrored left to right (Gameplay tab): renderers + runtime/hle/input.c
    int language;        // LANG_AUTO or an index into g_language_codes: the game's text language
    int prompts;         // PROMPTS_*: button glyphs (auto = follow the controller SDL reports): runtime/nvn/texpatch.c
    bool inv_keys;       // randomizer: show every dungeon's keys on the pause menu's Items page
    bool tracker;        // randomizer: check tracker on the pause menu's Map page
    int chaos_letters;   // CHAOS_LETTERS_*: room-shuffle doorway letters on the dungeon map
    bool aspect_asked;   // the start screen's one-time "authentic 16:9 or unlocked?" question was answered
    bool menu_tip_seen;  // the start screen's one-time "how to open the menu" note was shown (first PLAY ever)
    // cheats (runtime/ui/cheats.mm), applied every frame while a save is loaded
    bool cheat_hearts;   // health kept full
    bool cheat_ammo;     // bombs / arrows / magic powder kept full (for the bags Link owns)
    bool cheat_rupees;   // rupees kept at 999
    bool cheat_hookshot; // hookshot latches onto any surface (Gameplay tab; runtime/hle/hookshot.c; seeds made with it: always)
    bool no_buff_drops;  // no Guardian Acorns / Pieces of Power (Gameplay tab; runtime/hle/qol.c; seeds made with it: always)
    // difficulty (runtime/ui/difficulty.mm)
    float diff_damage;   // damage taken multiplier (1 = normal)
    bool diff_ohko;      // any hit kills
    bool diff_hero;      // Hero Mode flag forced on in the loaded save (2x damage, no recovery hearts)
    // cosmetics (runtime/ui/cosmetics.mm; applied live by runtime/nvn/texpatch.c), never part of a seed
    int tunic;           // index into g_tunic_colours (0 = Default: the game's / the seed's own)
    int hearts;          // index into g_heart_colours (0 = Default red)
    char rando_seed[128];  // active randomizer seed (rando/<name>/), empty = vanilla
    bool skip_intro;     // skip the boot logo presentation animations
    int theme;           // THEME_*: the look of the menu (Video tab > Theme)
    bool ahead_fast;     // prepare shaders at full speed (all cores, no waiting for quiet moments): Video > Shaders
    // virtual amiibo (runtime/services/amiibo_core.h, runtime/ui/ps5_menu.mm)
    bool amiibo_emulation;
    bool amiibo_random_uid;
    bool amiibo_auto_touch;
    char amiibo_series[48];
    char amiibo_figure_id[24];
} Settings;

enum { N_TUNIC_COLOURS = 13, N_HEART_COLOURS = 9 };
extern const char *const g_tunic_colours[N_TUNIC_COLOURS];
extern const char *const g_heart_colours[N_HEART_COLOURS];

extern Settings g_settings;

void settings_load(void);
void settings_save(void);
// The language code to serve the game ("es", "en-US", ...): the setting, or the host locale for LANG_AUTO
const char *settings_language(void);
// That code's name for the menu ("Spanish")
const char *settings_language_name(void);
// The PS5 menu's settings cards (runtime/ui/ps5_menu.mm, docs/Menu-04/data/menu.json "bind"): a setting by number -
// 1 volume (percent), 2 reverb, 3 movie_audio, 4 mute_in_background, 5 language (LANG_*), 6 skip_intro,
// 7 show_memory, 8 show_fps, 9 prompts (PROMPTS_*), 10 menu_ab_swap, 11 mods_order; 12..20 a game mod's switch, read
// and written by the game (game_mod_bind_get / _set: games/smm2/mods/ps5_mods.c; none elsewhere) and kept in its own
// file, not this one (the generator's BINDS order: add only at the end). _set applies the value, kept within its
// range, and saves the settings file; an unknown number does nothing.
int settings_bind_get(int bind);  // (21 output_res, 22 internal_res: the PS5 menu's option index; 23 frame_gen: 0 off, 1 120;
                                  //  24 frame_gen_by: FG_BY_*; 25 hud_corner: 0 top left .. 3 bottom right;
                                  //  26 touch_pointer; 27..29 the SMM1 mods, the game's as 12..20;
                                  //  30 anisotropy: 0 off, 1 2x, 2 4x, 3 8x, 4 16x;
                                  //  31 scaling_filter: 0 Catmull-Rom, 1 Lanczos, 2 Auto, 3 Off (menu order);
                                  //  32..52 CRT profile, adjustments and restore (nvn/crt_params.h);
                                  //  53..60 HDR: mode, nits, restore, calibration, status, confirmation (nvn/hdr.h);
                                  //  61..68 Online: service, OCW (domain/ip/token), Nextendo (sign in/out), own server (address/token);
                                  //  69 vibration (0..100), 70 controls_map (0 Standard, 1 Alternate);
                                  //  71 show_frametime, 72 menu_size (0..4 = 80%..120%))
void settings_bind_set(int bind, int value);
int settings_internal_mode(int index);
// HDR10 (runtime/nvn/hdr.h; the renderer's side, nvn/vulkan/device.c): the mode the output follows now (a change from
// the menu applies at once and is written only when kept), what the platform offered at the last swapchain, the
// effective output's reason, the 15 s deadline (checked each presented frame, before any image is acquired), the
// calibration patterns' state.
HdrMode settings_hdr_live(void);
void settings_hdr_caps(const HdrCaps *caps);   // (caps->failed: the HDR10 swapchain was refused - a pending change goes back)
HdrReason settings_hdr_reason(void);
void settings_hdr_tick(uint64_t now_ns);
bool settings_hdr_calibrating(void);  // the res_mode of the Internal resolution card's option (bind 22)
// The app's memory in use, bytes (plat_memory_used): the PS5 menu's HUD
uint64_t settings_bind_memory(void);
int game_mod_bind_get(int bind);          // (runtime/game_hooks.c: 0, nothing)
void game_mod_bind_set(int bind, int value);
