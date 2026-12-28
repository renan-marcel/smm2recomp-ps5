// The PS5 pointer's motion (runtime/ui/ps5menu/PointerMotion.hpp: the settings menu's and the game's touch pointer's
// shared rules) and the game's touch pointer (GamePointer.hpp), on synthetic DualSense samples.
// From recomp/:
//   clang++ -std=c++17 -O2 -Wall -Wextra tools/test_ps5_game_pointer.cpp -o build/test_ps5_game_pointer && build/test_ps5_game_pointer
#include <math.h>
#include <stdio.h>

#include "../runtime/ui/ps5menu/GamePointer.hpp"

using namespace menu_ps5;

static int failures, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// one finger at (x, y) on a 1920 x 1080 touchpad (a unit a reference unit), or none
static PadSample F(int fingers, float x = 0, float y = 0, uint8_t id = 1) {
    PadSample s;
    s.fingers = (uint8_t)fingers;
    s.touch[0].x = (uint16_t)x, s.touch[0].y = (uint16_t)y, s.touch[0].id = id;
    s.touch_w = 1920, s.touch_h = 1080;
    return s;
}

static void motion(void) {
    using namespace pointer;
    CHECK(axis(128) == 0 && axis(255) == 1 && axis(0) == -1, "axis: %f %f %f", axis(128), axis(255), axis(0));
    float dx = 0, dy = 0;
    CHECK(!stick_step(0.1f, 0, 0.016f, &dx, &dy), "inside the dead zone: no motion");
    float x = 0;
    for (int i = 0; i < 62; i++)
        if (stick_step(1, 0, 1 / 62.0f, &dx, &dy)) x += dx;
    CHECK(fabsf(x - 1500) <= 1, "full right for 1 s: 1500 units (%f)", x);
    x = 0;
    for (int i = 0; i < 62; i++)
        if (stick_step(0.5f, 0, 1 / 62.0f, &dx, &dy)) x += dx;
    float want = 1500 * powf((0.5f - 0.16f) / 0.84f, 1.65f);
    CHECK(fabsf(x - want) <= 1, "half right for 1 s: %f (%f)", want, x);
    CHECK(stick_step(0, -1, 0.1f, &dx, &dy) && dx == 0 && fabsf(dy + 150) < 0.01f, "up: y falls (%f %f)", dx, dy);

    Trackpad tp;
    CHECK(!tp.step(F(1, 100, 100), false, &dx, &dy), "a finger's first contact: no motion");
    CHECK(!tp.step(F(1, 105, 100), false, &dx, &dy), "5 units with the pointer hidden: noise");
    CHECK(tp.step(F(1, 107, 100), false, &dx, &dy) && dx == 2 && dy == 0, "7 units in all: the motion since the last (%f)", dx);
    CHECK(tp.step(F(1, 108, 101), true, &dx, &dy) && dx == 1 && dy == 1, "shown: every unit (%f %f)", dx, dy);
    CHECK(!tp.step(F(2, 500, 500), true, &dx, &dy) && !tp.ref, "two fingers: no motion, the reference starts over");
    CHECK(!tp.step(F(1, 900, 900), true, &dx, &dy), "back to one finger: a new reference, no jump");
    CHECK(tp.step(F(1, 910, 900), true, &dx, &dy) && dx == 10, "then it moves (%f)", dx);
    CHECK(!tp.step(F(1, 300, 300, 2), true, &dx, &dy), "another finger (a new id): no jump");
    tp.wait_lift = true;
    CHECK(!tp.step(F(1, 320, 300, 2), true, &dx, &dy), "waiting for the lift: nothing");
    CHECK(!tp.step(F(0), true, &dx, &dy) && !tp.wait_lift, "lifted: the wait ends");
    PadSample nores = F(1, 100, 100);
    nores.touch_w = 0;
    CHECK(!tp.step(nores, true, &dx, &dy) && !tp.ref, "no resolution: no trackpad");
}

// a sample: buttons and the right stick
static PadSample B(uint32_t b, uint8_t rx = 128, uint8_t ry = 128) {
    PadSample s = F(0);
    s.buttons = b, s.rx = rx, s.ry = ry;
    return s;
}
// the stick's motion over t seconds in 1/60 s frames
static void run(GamePointer &g, float t) {
    for (int i = 0; i < (int)lroundf(t * 60); i++) g.advance(1 / 60.0f);
}
static int take(GamePointer &g, TouchEv *ev) { return g.take(ev, 64); }

static void game(void) {
    TouchEv ev[64];
    {  // the stick moves it and shows it
        GamePointer g;
        g.sample(B(0), true, false);
        CHECK(!g.shown, "hidden at first");
        g.sample(B(0, 255), true, false);
        run(g, 0.5f);
        CHECK(g.shown && fabsf(g.px - (960 + 750)) <= 1 && g.py == 540, "right for 0.5 s: 750 units (%f)", g.px);
        CHECK(take(g, ev) == 0, "moving without a press: no touch");
        run(g, 2.0f);
        CHECK(g.px == 1919, "held at the right edge (%f)", g.px);
    }
    {  // R3 touches at the pointer; moving while held drags; releasing ends it
        GamePointer g;
        g.sample(B(0), true, false);
        g.sample(B(pad::R3), true, false);
        g.sample(B(pad::R3, 255), true, false);
        run(g, 0.1f);
        g.sample(B(0), true, false);
        int n = take(g, ev);
        CHECK(n >= 3 && ev[0].kind == 0 && ev[n - 1].kind == 2, "down, moves, up (%d events)", n);
        bool moves = n >= 3;
        for (int i = 1; i < n - 1; i++) moves = moves && ev[i].kind == 1 && ev[i].x > ev[i - 1].x;
        CHECK(moves, "the moves go right");
        CHECK(fabsf(ev[0].x - 0.5f) < 0.001f && fabsf(ev[0].y - 0.5f) < 0.001f, "down at the pointer, 0..1 (%f %f)", ev[0].x, ev[0].y);
        CHECK(g.shown && !g.pressed, "shown, released");
        CHECK(take(g, ev) == 0, "taken once");
    }
    {  // the touchpad's click touches too; what the game gets
        GamePointer g;
        g.sample(B(0), true, false);
        CHECK(g.sample(B(pad::R3 | pad::Cross), true, false) == pad::Cross, "on: R3 is the pointer's, Cross the game's");
        g.sample(B(0), true, false);
        CHECK(g.sample(B(pad::Touch), true, false) == 0, "on: the touchpad's click is the pointer's");
        const uint32_t create = 0x1;  // (any other bit: Create's, the game's "-" with the click gone)
        CHECK(g.sample(B(pad::Touch | create), true, false) == create, "Create still reaches the game");
        g.sample(B(0), true, false);
        int n = take(g, ev);
        CHECK(n == 4 && ev[0].kind == 0 && ev[1].kind == 2 && ev[2].kind == 0 && ev[3].kind == 2, "R3: a tap; the click: a tap (%d)", n);
        CHECK(g.sample(B(pad::R3 | pad::Touch), false, false) == (pad::R3 | pad::Touch), "off: everything to the game");
        CHECK(take(g, ev) == 0, "off: no touch");
        CHECK(!g.visible(false, false), "off: never drawn");
    }
    {  // a touch going on when the menu opens (the touchpad's click of the shortcut): it ends
        GamePointer g;
        g.sample(B(0), true, false);
        g.sample(B(pad::Touch), true, false);
        run(g, 0.1f);
        CHECK(g.pressed, "pressed (the click held past the shortcut's wait)");
        CHECK(g.sample(B(pad::Touch | pad::Options), true, true) == (pad::Touch | pad::Options), "menu open: the menu's");
        int n = take(g, ev);
        CHECK(n == 2 && ev[1].kind == 2 && !g.pressed, "the menu opened: up (%d)", n);
        g.sample(B(pad::R3), true, true);
        CHECK(take(g, ev) == 0 && !g.visible(true, true), "menu open: no touch, not drawn");
        g.sample(B(pad::R3), true, false);
        CHECK(take(g, ev) == 0, "closed with R3 held: no edge from it");
        g.sample(B(0), true, false);
        g.sample(B(pad::R3), true, false);
        CHECK(take(g, ev) == 1 && g.pressed, "a new press touches");
        g.sample(B(pad::R3), false, false);
        CHECK(take(g, ev) == 1 && ev[0].kind == 2 && !g.pressed, "the option off mid-touch: up");
    }
    {  // the shortcut (touchpad click, Options a moment later): the menu opens, the game gets no tap
        GamePointer g;
        g.sample(B(0), true, false);
        g.sample(B(pad::Touch), true, false);
        g.advance(0.03f);
        CHECK(!g.pressed, "the click waits a moment for Options");
        g.sample(B(pad::Touch | pad::Options), true, true);
        g.sample(B(0), true, true);
        g.sample(B(0), true, false);
        CHECK(take(g, ev) == 0 && !g.pressed, "opening the menu taps nothing");
        g.sample(B(pad::Touch), true, false);
        g.advance(0.03f);
        g.sample(B(0), true, false);
        int n = take(g, ev);
        CHECK(n == 2 && ev[0].kind == 0 && ev[1].kind == 2, "a quick click alone: a tap (%d)", n);
        g.sample(B(pad::Options), true, false);
        g.sample(B(pad::Options | pad::Touch), true, true);
        g.sample(B(0), true, false);
        CHECK(take(g, ev) == 0, "Options first, then the click: nothing");
        g.sample(B(pad::Touch), true, false);
        run(g, 0.1f);
        CHECK(g.pressed && take(g, ev) == 1, "held past the wait: the touch starts");
        g.sample(B(0), true, false);
    }
    {  // a stick already tilted when the option comes on (or the menu closes): nothing until it centres
        GamePointer g;
        g.sample(B(0, 255), false, false);
        g.sample(B(0, 255), true, false);
        run(g, 0.5f);
        CHECK(g.px == 960 && !g.shown, "tilted since before: no motion (%f)", g.px);
        g.sample(B(0), true, false);
        g.sample(B(0, 255), true, false);
        run(g, 0.1f);
        CHECK(g.px > 960, "centred, then tilted: it moves (%f)", g.px);
        float x = g.px;
        g.sample(B(0, 255), true, true);
        g.sample(B(0, 255), true, false);
        run(g, 0.5f);
        CHECK(g.px == x, "the menu closed with it tilted: no motion (%f)", g.px);
    }
    {  // idle 3 s: hidden; the touchpad as a trackpad; two fingers
        GamePointer g;
        g.sample(B(0), true, false);
        g.sample(B(0, 255), true, false);
        run(g, 0.1f);
        g.sample(B(0), true, false);
        run(g, 2.9f);
        CHECK(g.shown, "2.9 s: still shown");
        run(g, 0.2f);
        CHECK(!g.shown, "3 s idle: hidden");
        float x = g.px;
        g.sample(F(1, 100, 100), true, false);
        g.sample(F(1, 110, 100), true, false);
        CHECK(g.shown && g.px == x + 10, "the trackpad moves it (%f)", g.px - x);
        g.sample(F(2, 500, 500), true, false);
        g.sample(F(2, 900, 900), true, false);
        CHECK(g.px == x + 10, "two fingers: no jump");
        PadSample s = F(1, 100, 100);
        s.rx = 255;
        g.sample(s, true, false);
        run(g, 0.5f);
        CHECK(g.px == x + 10, "a finger leads: the stick adds nothing (%f)", g.px - x);
    }
    {  // the click with Cross is the game's "-": no touch, or the begun one lifted, and none until the click is let go
        GamePointer g;
        g.sample(B(0), true, false);
        g.sample(B(pad::Touch), true, false);
        CHECK(g.sample(B(pad::Touch | pad::Cross), true, false) == pad::Cross, "Cross is the caller's to hide");
        run(g, 0.2f);
        g.sample(B(pad::Touch), true, false);
        run(g, 0.2f);
        g.sample(B(0), true, false);
        CHECK(take(g, ev) == 0, "together: no touch");
        g.sample(B(pad::Touch), true, false);
        run(g, 0.2f);
        g.sample(B(pad::Touch | pad::Cross), true, false);
        CHECK(take(g, ev) == 2 && ev[1].kind == 2 && !g.pressed, "a begun touch: lifted");
        g.sample(B(0), true, false);
        g.sample(B(pad::Touch), true, false);
        g.sample(B(0), true, false);
        CHECK(take(g, ev) == 2, "the click alone taps again");
    }
    {  // disconnected mid-touch: up
        GamePointer g;
        g.sample(B(0), true, false);
        g.sample(B(pad::R3), true, false);
        PadSample s = B(0);
        s.connected = false;
        g.sample(s, true, false);
        CHECK(take(g, ev) == 2 && ev[1].kind == 2 && !g.pressed, "disconnected: up");
    }
}

int main(void) {
    motion();
    game();
    printf(failures ? "%d FAILED of %d\n" : "all passed: %d checks\n", failures ? failures : checks, checks);
    return failures != 0;
}
