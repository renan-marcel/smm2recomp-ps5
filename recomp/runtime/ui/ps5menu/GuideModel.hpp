// The PS5 guide's rules (runtime/guide.h, its text: GuideText.hpp): the section, each section's topic, the list or the
// text under the buttons, the scroll. No ImGui, no platform header, no lock (its owner, ui/ps5_menu.mm, has one).
// Units are the 1920 x 1080 reference frame's.
#pragma once
#include <stdint.h>

#include "GuideText.hpp"
#include "PointerMotion.hpp"

namespace menu_ps5 {
namespace guide {

constexpr uint64_t kMs = 1000000, kRepeatFirst = 380 * kMs, kRepeatNext = 110 * kMs, kLeaveWait = 2000 * kMs;
constexpr float kScrollSpeed = 900;  // units a second, a direction held or a stick at full tilt

struct Input { uint32_t buttons; uint8_t lx, ly, ry; };

struct Model {
    int section = 0, topic[kSectionCount] = {};
    bool reading = false;            // the buttons move the text (else the list)
    float scroll = 0, max_scroll = 0;  // max_scroll: the text's height less its room, from the last drawn frame
    uint64_t leave_until = 0;        // Circle in the list was pressed once: again before this leaves

    bool synced = false;             // the first sample since the opening came (what it holds is no press)
    uint32_t prev = 0;
    uint64_t last = 0, repeat = 0;

    const Section &sec() const { return kSections[section]; }
    const Topic &top() const { return sec().topics[topic[section]]; }

    void open() {  // (the section and the topics stay from the last time)
        reading = synced = false;
        scroll = 0, leave_until = 0;
    }
    void set_max_scroll(float m) {
        max_scroll = m > 0 ? m : 0;
        if (scroll > max_scroll) scroll = max_scroll;
    }
    // One sample of the pad that moves the guide. True: the player leaves it.
    bool input(const Input &in, uint64_t now) {
        uint32_t held = in.buttons;
        const float lx = pointer::axis(in.lx), ly = pointer::axis(in.ly);
        if (!(held & pad::Dpad)) {  // (the left stick as the D-pad, its larger axis)
            const float ax = lx < 0 ? -lx : lx, ay = ly < 0 ? -ly : ly;
            if (ay >= ax && ay > 0.5f) held |= ly < 0 ? pad::Up : pad::Down;
            else if (ax > ay && ax > 0.5f) held |= lx < 0 ? pad::Left : pad::Right;
        }
        if (!synced) {
            synced = true, prev = held, last = now, repeat = now + kRepeatFirst;
            return false;
        }
        float dt = now > last ? (float)(now - last) / 1e9f : 0;
        last = now;
        if (dt > kMaxDt) dt = kMaxDt;
        const uint32_t pressed = held & ~prev;
        prev = held;
        if (leave_until && now > leave_until) leave_until = 0;
        if (pressed & ~pad::Circle) leave_until = 0;

        const bool l1 = pressed & pad::L1, r1 = pressed & pad::R1;
        if (l1 != r1) go((section + (r1 ? 1 : kSectionCount - 1)) % kSectionCount);

        const uint32_t ud = held & (pad::Up | pad::Down);
        if (reading) {
            if (ud == pad::Up) move(-kScrollSpeed * dt);
            if (ud == pad::Down) move(kScrollSpeed * dt);
        } else if (ud == pad::Up || ud == pad::Down) {
            if (pressed & ud) step(ud), repeat = now + kRepeatFirst;
            else if (now >= repeat) step(ud), repeat = now + kRepeatNext;
        }
        const float ry = pointer::axis(in.ry), tilt = ry < 0 ? -ry : ry;
        if (tilt > kStickDeadZone) move((ry < 0 ? -1 : 1) * (tilt - kStickDeadZone) / (1 - kStickDeadZone) * kScrollSpeed * 1.5f * dt);

        if (pressed & (pad::Cross | pad::Right)) reading = true;
        else if (pressed & pad::Left) reading = false;
        else if (pressed & pad::Circle) {
            if (reading) reading = false;
            else if (leave_until) return true;
            else leave_until = now + kLeaveWait;
        }
        return false;
    }

private:
    void go(int s) { section = s, reading = false, scroll = 0; }
    void move(float d) {
        scroll += d;
        if (scroll > max_scroll) scroll = max_scroll;
        if (scroll < 0) scroll = 0;
    }
    void step(uint32_t dir) {
        int &t = topic[section];
        const int n = t + (dir == pad::Down ? 1 : -1);
        if (n < 0 || n >= sec().count) return;
        t = n, scroll = 0;
    }
};

}  // namespace guide
}  // namespace menu_ps5
