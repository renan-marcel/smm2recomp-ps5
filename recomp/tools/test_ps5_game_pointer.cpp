// The PS5 pointer's motion (runtime/ui/ps5menu/PointerMotion.hpp: the settings menu's and the game's touch pointer's
// shared rules) and the game's touch pointer (GamePointer.hpp), on synthetic DualSense samples.
// From recomp/:
//   clang++ -std=c++17 -O2 -Wall -Wextra tools/test_ps5_game_pointer.cpp -o build/test_ps5_game_pointer && build/test_ps5_game_pointer
#include <math.h>
#include <stdio.h>

#include "../runtime/ui/ps5menu/PointerMotion.hpp"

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

int main(void) {
    motion();
    printf(failures ? "%d FAILED of %d\n" : "all passed: %d checks\n", failures ? failures : checks, checks);
    return failures != 0;
}
