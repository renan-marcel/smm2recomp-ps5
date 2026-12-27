// The PS5 settings preview (roadmap phase 5A): the overlay menu's window, drawn instead of the settings tabs while
// the menu is open - docs/Menu-04/Prompt-04's seven tabs of simulated options (a scrolling body, the choice popup and
// the slider editor, the Amiibo tab's simulated reader, pt-BR / en-US), L1 / R1 to change tab, the D-pad's focus,
// the DualSense pointer by touchpad and right stick (docs/Cursor-PS5/Prompt-03), and while closed the memory HUD /
// FPS counter when on. It reads and writes no option: the values live in memory, the game, the settings file and
// the renderer stay as they are.
// runtime/ui/ps5_menu.mm; the sprites and the font: runtime/ps5_menu_assets.c (tools/gen_ps5_menu_assets.c).
#pragma once
#include <stdbool.h>
#include <stdint.h>

struct ImFontAtlas;
struct Smm2PS5PadSample;  // runtime/platform/ps5/pad_sample.h

#ifdef __cplusplus
extern "C" {  // (C linkage: runtime/ui/menu.mm includes this inside its own extern "C" block)
#endif

// The menu shows this preview: on by default on the PS5 (SMM2_PS5_MENU_PREVIEW=0 at build time: the settings tabs
// there too); elsewhere off unless LARECOMP_PS5_MENU=1 (a look at it on the PC). Never on the Apple platforms (Metal:
// no texture path here).
bool ps5_menu_preview(void);
// Adds the preview's fonts to the menu's atlas (runtime/ui/menu.mm fonts_build, after its own; atlas_scale as there).
void ps5_menu_fonts(ImFontAtlas *atlas, float atlas_scale);
// Inside an ImGui frame (the menu open, or the HUD on): takes the input since the last frame (the pad driver's samples through
// ps5_menu_pad_route; without them - a PC - the ImGui gamepad keys), moves the pointer by the stick over the frame's
// DeltaTime, then draws the veil and the panel on the background draw list and the popup and the pointer on the
// foreground one, fitted to w x h. Makes the sprite texture the first time.
void ps5_menu_frame(float w, float h);
// The tab shown, 0 (Gráficos) to 6 (Depuração): kept while the game runs.
int ps5_menu_section(void);
// Characters of the preview's texts its fonts lack (0: all drawn; after ps5_menu_fonts and the atlas build).
int ps5_menu_missing_glyphs(void);
int ps5_menu_section_count(void);
// The section after one update (ps5_menu_frame's rule, for tests): L1 back, R1 on, around the ends, one step a press;
// both shoulders down: none.
int ps5_menu_step(int section, bool l1_down, bool r1_down, bool l1_pressed, bool r1_pressed);
// One DualSense sample of pad slot (0-3), on the thread that pumps the pads: the shortcut touchpad click + Options
// (toggled: the menu is to open or close - the caller calls menu_toggle), and while open the samples of the pad
// that opened it, kept for the next ps5_menu_frame. Returns the buttons to pass on to SDL (ps5_pad_shortcut.h).
uint32_t ps5_menu_pad_route(int slot, const struct Smm2PS5PadSample *sample, bool *toggled);
// For tests and logs: the pointer (shown, and its tip in reference units), the field whose editor is open (-1:
// none), a field's value (its option index or slider value; the figure field: the catalog index), the outlined field
// (-1: none). Fields: menu_ps5::data::Fid (ps5menu/MenuData.inc).
bool ps5_menu_pointer(float *x, float *y);
int ps5_menu_choosing(void);
int ps5_menu_choice(int card);
int ps5_menu_focus(void);
// The HUD (Prompt 04 §7: Jogo > Gráfico de memória, Depuração > Contador de FPS) is on: the presenter draws a frame
// while the menu is closed too (ps5_menu_frame then draws the HUD alone). With the game's layer (the PS5 title,
// SMM2_PS5_GAME_LAYER) always: the touch pointer and a game's host-drawn image are drawn over the game each frame.
bool ps5_menu_hud_active(void);
// The game's touch pointer (Controles > Ponteiro de toque, bind touch_pointer; ps5menu/GamePointer.hpp): one sample
// of pad slot after ps5_menu_pad_route (out: the buttons it passes on). Player 1's moves the pointer, and R3 or the
// touchpad's click touch the game at it (hle/touch.c touch_feed, from ps5_menu_frame). Returns the buttons to pass on:
// without R3 and the touchpad's click while the pointer is on and the menu closed. Other pads: out.
uint32_t ps5_menu_game_input(int slot, const struct Smm2PS5PadSample *sample, uint32_t out);
// The guide (runtime/guide.h, SMM2_PS5_GAME_LAYER): a sample of pad slot before anything else has it. True: it is the
// guide's, or holds a button from before it closed, and *out is all the game gets of its buttons.
bool ps5_menu_guide_pad(int slot, const struct Smm2PS5PadSample *sample, uint64_t now_ns, uint32_t *out);
// The right stick of pad slot is the pointer's (the game reads it centred): player 1's while the option is on.
bool ps5_menu_takes_right_stick(int slot);
// For tests: the game's pointer is shown (its tip in reference units).
bool ps5_menu_game_pointer(float *x, float *y);
// For tests: the last ps5_menu_frame drew this text (whole, as one call drew it).
bool ps5_menu_drew(const char *text);
// the HUD's i-th block in the last frame, reference units (1920 x 1080): false past the last one (tests)
bool ps5_menu_hud_box(int i, float *x, float *y, float *w, float *h);

#ifdef __cplusplus
}
#endif
