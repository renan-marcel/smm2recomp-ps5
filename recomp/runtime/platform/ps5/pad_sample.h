// One DualSense sample as the PS5 pad driver read it (gamepad.c), handed to the runtime's settings preview
// (ui/ps5_menu.mm Smm2PS5_PadInput) before it becomes SDL's buttons and axes: the raw button bits, the right stick,
// the touchpad's contacts. Plain C: the SDL build and the runtime both include it.
#pragma once
#include <stdint.h>

typedef struct Smm2PS5PadTouch {
    uint16_t x, y;  // in the touchpad's own units, 0 .. touch_w / touch_h (top left origin)
    uint8_t id;     // the contact's id: the same finger keeps it while it stays down
} Smm2PS5PadTouch;

typedef struct Smm2PS5PadSample {
    uint32_t buttons;    // scePad's bits (ps5_abi.h PS5_PAD_BUTTON_*), 0 when not connected
    uint8_t rx, ry;      // the right stick, 0 .. 255, 128 the centre; y 0 is up
    uint8_t connected;   // the pad is connected and the system does not hold its input
    uint8_t fingers;     // contacts on the touchpad, 0 .. 2
    Smm2PS5PadTouch touch[2];
    // the touchpad's resolution from scePadGetControllerInformation, at the pad's opening: 0 when the host did not
    // give it (then the preview does not move its pointer by touch)
    uint16_t touch_w, touch_h;
    uint64_t timestamp;  // the sample's own
    uint8_t lx, ly;      // the left stick, as the right one (the guide's)
} Smm2PS5PadSample;
