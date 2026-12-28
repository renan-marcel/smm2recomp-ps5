// runtime/ui/ps5_pad_shortcut.h: the PS5 settings preview's shortcut (touchpad click + Options) and the buttons it
// keeps from the game. From recomp/:
//   clang -O2 tools/test_ps5_pad_shortcut.c -o build/test_ps5_pad_shortcut && build/test_ps5_pad_shortcut
#include <stdio.h>

#include "../runtime/ui/ps5_pad_shortcut.h"

#define TOUCH PS5_SHORTCUT_TOUCH_PAD
#define OPT PS5_SHORTCUT_OPTIONS
#define CREATE 0x0001u
#define R1 0x0800u
#define CROSS 0x4000u

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static Ps5PadShortcut pad[2];
static unsigned gen;
static int toggles;

static uint32_t step(int p, uint32_t buttons) {
    bool t;
    uint32_t out = ps5_pad_shortcut(&pad[p], buttons, &gen, &t);
    toggles += t;
    return out;
}

int main(void) {
    // alone, each passes and nothing toggles
    CHECK(step(0, 0) == 0, "idle");
    CHECK(step(0, TOUCH) == TOUCH && toggles == 0, "touchpad alone: passed on, no toggle");
    step(0, 0);
    CHECK(step(0, OPT) == OPT && toggles == 0, "Options alone: passed on, no toggle");
    step(0, 0);
    CHECK(step(0, CREATE | OPT) == (CREATE | OPT) && toggles == 0, "Create + Options: no toggle");
    step(0, 0);

    // together, in either order: one toggle, hidden until both are let go, held two seconds: still one
    step(0, OPT);
    CHECK(step(0, OPT | TOUCH) == 0 && toggles == 1, "Options then touchpad: one toggle, both hidden");
    for (int i = 0; i < 120; i++) CHECK(step(0, OPT | TOUCH) == 0, "held: hidden");
    CHECK(toggles == 1, "held two seconds: one toggle (%d)", toggles);
    CHECK(step(0, OPT) == 0, "one let go: the other still hidden");
    CHECK(step(0, OPT | TOUCH) == 0 && toggles == 1, "not re-armed until both are let go");
    step(0, 0);
    step(0, TOUCH);
    CHECK(step(0, TOUCH | OPT) == 0 && toggles == 2, "touchpad then Options, after letting go: the second toggle");
    step(0, 0);
    CHECK(step(0, OPT) == OPT, "after the toggle, let go: Options goes to the game again");
    step(0, 0);

    // held across a toggle: hidden until let go, on this pad and another
    step(1, R1);
    step(0, R1);
    CHECK(step(0, R1 | TOUCH | OPT) == 0 && toggles == 3, "R1 held through the toggle: hidden");
    CHECK(step(0, R1) == 0, "R1 still held after the shortcut is let go: hidden");
    CHECK(step(1, R1) == 0, "the other pad, its next update: its held R1 hidden");
    CHECK(step(1, R1 | CROSS) == CROSS, "the other pad: R1 still hidden, a new press passes");
    CHECK(step(0, 0) == 0 && step(0, R1) == R1, "R1 let go and pressed again: passes");
    CHECK(step(1, CROSS) == CROSS && step(1, CROSS | R1) == (CROSS | R1), "the other pad's R1 after its release: passes");

    // a disconnected pad (all zero) clears what it held
    step(1, R1);
    step(0, TOUCH | OPT);
    CHECK(toggles == 4, "fourth toggle");
    CHECK(step(1, 0) == 0 && step(1, R1) == R1, "released by the disconnect: passes again");

    // the game's "-": touchpad click + Cross, in either order
    uint32_t h = 0;
    CHECK(ps5_pad_minus(&h, TOUCH, false) == 0, "the click alone: nothing");
    CHECK(ps5_pad_minus(&h, TOUCH | CROSS, false) == CREATE, "with Cross: minus, no Cross");
    CHECK(ps5_pad_minus(&h, CROSS, false) == 0, "the click let go first: Cross still hidden");
    CHECK(ps5_pad_minus(&h, 0, false) == 0 && ps5_pad_minus(&h, CROSS, false) == CROSS, "pressed again: Cross passes");
    CHECK(ps5_pad_minus(&h, TOUCH | CROSS | R1, false) == (CREATE | R1), "Cross then the click: minus; the rest passes");
    CHECK(ps5_pad_minus(&h, TOUCH, false) == 0 && ps5_pad_minus(&h, TOUCH | CROSS, false) == CREATE, "Cross again on a held click: minus again");
    ps5_pad_minus(&h, 0, false);
    CHECK(ps5_pad_minus(&h, CREATE, false) == CREATE, "Create: minus as before");
    CHECK(ps5_pad_minus(&h, TOUCH | CROSS, true) == CROSS, "the menu open: no minus");
    CHECK(ps5_pad_minus(&h, CROSS, false) == 0 && ps5_pad_minus(&h, 0, false) == 0, "held as it closes: hidden until let go");
    step(0, 0), step(0, TOUCH);
    CHECK(ps5_pad_minus(&h, step(0, TOUCH | OPT), false) == 0 && toggles == 5, "the menu's shortcut: a toggle, no minus");

    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
