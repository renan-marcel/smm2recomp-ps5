// The PS5 game's touch pointer: the Switch's touch screen from player 1's DualSense, with the settings menu's pointer
// rules (PointerMotion.hpp). The right stick and the touchpad (a trackpad) move it; R3 or the touchpad's click touch at
// it, moving while held drags, releasing lifts. The touchpad's click waits kClickWait first: the menu's shortcut is that
// click with Options, and opening the menu must not tap the game. While it is on (and the menu closed) the game no longer gets R3, the
// touchpad's click or the right stick (the caller neutralises the stick). The click with Cross is the game's "-"
// (ui/ps5_pad_shortcut.h), as Create: it touches nothing, and lifts a touch the click had begun.
// No ImGui, no platform header: ui/ps5_menu.mm feeds it, draws it and hands its touches to hle/touch.c (touch_feed);
// tools/test_ps5_game_pointer.cpp tests it.
#pragma once
#include "PointerMotion.hpp"

namespace menu_ps5 {

struct TouchEv {
    int kind;    // 0 down, 1 move, 2 up
    float x, y;  // 0..1 of the screen
};

constexpr float kClickWait = 0.08f;  // s a touchpad click waits for Options before it touches

class GamePointer {
public:
    float px = 960, py = 540;  // reference units (1920 x 1080)
    bool shown = false, pressed = false;

    // One sample of player 1's pad (pad::* bits). on: the option; menu_open: the settings menu is up (it has the
    // pad then). Returns the buttons the game gets.
    uint32_t sample(const PadSample &s, bool on, bool menu_open) {
        const bool active = on && !menu_open && s.connected;
        if (!active) {
            waiting = false;  // (the shortcut's click: never a touch)
            lift();
            stick_x = stick_y = 0;
            wait_neutral = true;  // (the stick may be tilted when it comes back: not until it centres)
            trackpad.ref = false;
            if (s.fingers > 0) trackpad.wait_lift = true;  // (the finger of the menu's shortcut, say)
            synced = false;
            active_ = false;
            if (!on) shown = false;
            return s.buttons;
        }
        active_ = true;
        stick_x = pointer::axis(s.rx), stick_y = pointer::axis(s.ry);
        if (wait_neutral && sqrtf(stick_x * stick_x + stick_y * stick_y) <= kStickDeadZone) wait_neutral = false;
        fingers = s.fingers;
        float dx, dy;
        if (trackpad.step(s, shown, &dx, &dy)) move(dx, dy);
        const uint32_t mine = pad::R3 | pad::Touch, b = s.buttons & mine;
        const bool minus = (s.buttons & (pad::Touch | pad::Cross)) == (pad::Touch | pad::Cross);
        if (minus) {  // (the click stays spent until it is let go: prev has it)
            waiting = false;
            if (!(b & pad::R3)) lift();
            prev = b, synced = true;
        } else if (!synced) {  // (what was held before: no edges from it)
            prev = b, synced = true;
        } else {
            const uint32_t down = b & ~prev;
            if (!pressed && (down & pad::R3)) {
                start();
            } else if (!pressed && !waiting && (down & pad::Touch)) {
                waiting = true, wait_t = 0, shown = true, idle = 0;
            }
            if (!b && waiting) start();  // (a quick click: a tap)
            if (!b && pressed) lift();
            prev = b;
        }
        return s.buttons & ~mine;
    }

    // the stick over dt (each frame); the pointer hides after kIdleHide s without motion, press or finger
    void advance(float dt) {
        if (!active_) return;
        dt = dt < 0 ? 0 : dt > kMaxDt ? kMaxDt : dt;
        if (waiting && (wait_t += dt) >= kClickWait) start();
        bool moved = false;
        float dx, dy;
        if (!wait_neutral && !(fingers == 1 && trackpad.ref) && pointer::stick_step(stick_x, stick_y, dt, &dx, &dy))
            moved = move(dx, dy);
        if (moved || pressed || waiting || fingers > 0) idle = 0;
        else if (shown && (idle += dt) >= kIdleHide) shown = false;
    }

    // the touches since the last take, in order (moves in a row coalesce: the game reads the touch once a frame)
    int take(TouchEv *out, int cap) {
        int n = nq < cap ? nq : cap;
        for (int i = 0; i < n; i++) out[i] = q[i];
        nq = 0;
        return n;
    }

    bool visible(bool on, bool menu_open) const { return on && !menu_open && shown; }

private:
    float stick_x = 0, stick_y = 0, idle = 0;
    bool wait_neutral = true, synced = false, active_ = false, waiting = false;
    float wait_t = 0;
    uint8_t fingers = 0;
    uint32_t prev = 0;
    pointer::Trackpad trackpad;
    TouchEv q[64];
    int nq = 0;

    bool move(float dx, float dy) {
        if (dx == 0 && dy == 0) return false;
        float x = px + dx, y = py + dy;
        x = x < 0 ? 0 : x > 1919 ? 1919 : x;
        y = y < 0 ? 0 : y > 1079 ? 1079 : y;
        shown = true, idle = 0;
        if (x == px && y == py) return false;
        px = x, py = y;
        if (pressed) push(1);
        return true;
    }
    void start() {
        waiting = false, pressed = true, shown = true, idle = 0;
        push(0);
    }
    void lift() {
        if (!pressed) return;
        pressed = false;
        push(2);
    }
    void push(int kind) {
        TouchEv e = {kind, px / 1920.0f, py / 1080.0f};
        if (kind == 1 && nq > 0 && q[nq - 1].kind == 1) q[nq - 1] = e;  // (one move stands for the ones in a row)
        else if (nq < 64) q[nq++] = e;
        else if (kind != 1) q[63] = e;  // (full: an end or a start is never lost)
    }
};

}  // namespace menu_ps5
