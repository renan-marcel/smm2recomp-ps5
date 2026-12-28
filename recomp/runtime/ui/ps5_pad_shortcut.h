// The PS5 settings preview's shortcut, on the DualSense's own bits (runtime/platform/ps5/gamepad.c, before they become
// SDL buttons: there the touchpad click and Create are one Back button). Pure: runtime/ui/ps5_menu.mm calls it for
// each pad update; tools/test_ps5_pad_shortcut.c tests it.
//  - the touchpad click and Options down together, in either order, on the same pad: one toggle; again only after
//    both are let go (a touch on the surface is no click: not in these bits; Create + Options: nothing)
//  - the two stay hidden from SDL (and the game) from the toggle until both are let go
//  - at a toggle (this pad's or another's: gen) the buttons each pad holds stay hidden until each is let go, so
//    nothing held while the menu opened or closed reaches the game
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define PS5_SHORTCUT_TOUCH_PAD 0x100000u  // (PS5_PAD_BUTTON_TOUCH_PAD, runtime/platform/ps5/ps5_abi.h)
#define PS5_SHORTCUT_OPTIONS 0x0008u      // (PS5_PAD_BUTTON_OPTIONS)
#define PS5_MINUS_CROSS 0x4000u           // (PS5_PAD_BUTTON_CROSS)
#define PS5_MINUS_CREATE 0x0001u          // (PS5_PAD_BUTTON_CREATE: the game's "-")

typedef struct {
    bool armed;        // both let go since the last toggle (the start: armed by the first update without them)
    unsigned gen;      // the toggle generation this pad has latched for
    uint32_t latched;  // held at a toggle and not let go since: hidden
} Ps5PadShortcut;

// One update of one pad: its buttons, the toggle generation all pads share. *toggle: open / close the menu now.
// Returns the buttons to pass on.
static inline uint32_t ps5_pad_shortcut(Ps5PadShortcut *s, uint32_t buttons, unsigned *gen, bool *toggle) {
    const uint32_t combo = PS5_SHORTCUT_TOUCH_PAD | PS5_SHORTCUT_OPTIONS;
    *toggle = false;
    if (!(buttons & combo)) s->armed = true;
    if (s->armed && (buttons & combo) == combo) {
        *toggle = true;
        s->armed = false;
        ++*gen;
    }
    if (s->gen != *gen) s->gen = *gen, s->latched = buttons;
    s->latched &= buttons;
    uint32_t out = buttons & ~s->latched;
    if (!s->armed) out &= ~combo;
    return out;
}

// The game's "-" (the owner's choice, 2026-12-27): the touchpad click and Cross together, in either order, or Create.
// The click alone is no "-" any more. Cross is hidden from the game from the moment both are down until it is let go
// (no jump at the end); what is held while the menu is open stays hidden until let go too. buttons: what
// ps5_pad_shortcut passed on; *hidden: this pad's, zero at the start. Returns the buttons to pass on.
static inline uint32_t ps5_pad_minus(uint32_t *hidden, uint32_t buttons, bool menu_open) {
    const uint32_t combo = PS5_SHORTCUT_TOUCH_PAD | PS5_MINUS_CROSS;
    const bool minus = !menu_open && (buttons & combo) == combo;
    *hidden = (minus || menu_open ? combo : *hidden) & buttons;
    const uint32_t out = menu_open ? buttons : buttons & ~*hidden;
    return (out & ~PS5_SHORTCUT_TOUCH_PAD) | (minus ? PS5_MINUS_CREATE : 0);
}
