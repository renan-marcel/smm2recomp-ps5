// The PS5 pointer's motion, shared by the settings menu's pointer (MenuModel.hpp) and the game's touch pointer
// (GamePointer.hpp): the right stick (a dead zone, a curve, a rate) and the touchpad as a trackpad (one finger, moves
// relative to where it landed; under kIntent units it is noise while the pointer is hidden). docs/Menu-04/Prompt-03.
// Units are the 1920 x 1080 reference frame's; no ImGui, no platform header.
#pragma once
#include <math.h>
#include <stdint.h>

namespace menu_ps5 {

// one DualSense sample (the platform's Smm2PS5PadSample, without its C header)
struct PadSample {
    uint32_t buttons = 0;
    uint8_t rx = 128, ry = 128;
    bool connected = true;
    uint8_t fingers = 0;
    struct { uint16_t x, y; uint8_t id; } touch[2] = {};
    uint16_t touch_w = 0, touch_h = 0;  // 0: no resolution from the host, no touch pointer
};

namespace pad {  // scePad's bits (platform/ps5/ps5_abi.h)
constexpr uint32_t R3 = 0x0004, Options = 0x0008, Up = 0x0010, Right = 0x0020, Down = 0x0040, Left = 0x0080,
                   L1 = 0x0400, R1 = 0x0800, Triangle = 0x1000, Circle = 0x2000, Cross = 0x4000, Square = 0x8000,
                   Touch = 0x100000;
constexpr uint32_t Dpad = Up | Right | Down | Left;
}  // namespace pad

// the tunables of Prompt 03, as constants
constexpr float kStickDeadZone = 0.16f, kStickSpeed = 1500, kStickCurve = 1.65f, kMaxDt = 0.05f;
constexpr float kIdleHide = 3.0f;    // seconds without movement, press or contact: the pointer hides
constexpr float kIntent = 6.0f;      // units a finger travels before it takes the pointer (less: noise)

namespace pointer {

// a stick axis, 0..255 (128 the middle) -> -1..1
inline float axis(uint8_t v) {
    float f = ((int)v - 128) / 127.0f;
    return f < -1 ? -1 : f > 1 ? 1 : f;
}

// the stick (sx, sy in -1..1, screen orientation: y grows down) over dt: kStickSpeed units a second at full tilt, the
// tilt past the dead zone raised to kStickCurve. False inside the dead zone.
inline bool stick_step(float sx, float sy, float dt, float *dx, float *dy) {
    float r = sqrtf(sx * sx + sy * sy);
    if (r <= kStickDeadZone) return false;
    float t = (r - kStickDeadZone) / (1 - kStickDeadZone);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float k = kStickSpeed * powf(t, kStickCurve) * dt / r;
    *dx = sx * k, *dy = sy * k;
    return true;
}

// one finger as a trackpad: a new finger (or another id) is a new reference, no jump; none, two fingers or no
// resolution start over; wait_lift (set by the owner: the finger that opened something) holds until no finger is down
struct Trackpad {
    bool ref = false, wait_lift = false;
    uint8_t id = 0;
    float x = 0, y = 0, travel = 0;
    // the finger's travel since the last sample, in reference units; shown: the pointer is visible (no noise
    // threshold then). False: no motion to apply.
    bool step(const PadSample &s, bool shown, float *dx, float *dy) {
        if (s.fingers != 1 || s.touch_w == 0 || s.touch_h == 0) {
            ref = false;
            if (s.fingers == 0) wait_lift = false;
            return false;
        }
        if (wait_lift) return false;
        const float nx = s.touch[0].x * 1920.0f / s.touch_w, ny = s.touch[0].y * 1080.0f / s.touch_h;
        if (!ref || s.touch[0].id != id) {
            ref = true, id = s.touch[0].id, x = nx, y = ny, travel = 0;
            return false;
        }
        float mx = nx - x, my = ny - y;
        x = nx, y = ny;
        if (mx == 0 && my == 0) return false;
        if (!shown) {  // (until it has travelled far enough it is noise, or a finger resting)
            travel += fabsf(mx) + fabsf(my);
            if (travel < kIntent) return false;
        }
        *dx = mx, *dy = my;
        return true;
    }
};

}  // namespace pointer
}  // namespace menu_ps5
