// Feed native Pad state into SDL3's public virtual-gamepad API.
#include "native.h"
#include "pad_sample.h"

static struct Pad {
    int user, handle;
    SDL_JoystickID id;
    SDL_Joystick *joystick;
} pads[4];
static bool initialized;
// Set when SDL cannot attach virtual gamepads: retrying would only reopen pads.
static bool attach_unavailable;
static Uint64 next_scan;

// Reads of the pads (update calls), for the title's frame-rate log: how often SDL pumps them
unsigned long long Smm2PS5_pad_reads;
// Each pad's touchpad resolution (scePadGetControllerInformation at the opening; 0: not given)
static Uint16 touch_w[4], touch_h[4];

// The title's look at each pad's own sample before it becomes SDL's buttons (the touchpad click and Create are one
// Back button there): it returns the buttons to pass on. The runtime's, when linked (its settings preview: the
// shortcut touchpad click + Options, and the pointer's touch, stick and clicks while it is open:
// runtime/ui/ps5_menu.mm); else all of them. Called for a new sample and for a change of connection, with no buttons
// for a pad that is not connected or whose input the system has taken.
__attribute__((weak)) Uint32 Smm2PS5_PadInput(int slot, const Smm2PS5PadSample *sample)
{
    (void)slot;
    return sample->buttons;
}

// The right stick of a pad is the runtime's (the game's touch pointer, runtime/ui/ps5_menu.mm): SDL gets it centred.
// Else the game's.
__attribute__((weak)) bool Smm2PS5_PadTakesRightStick(int slot)
{
    (void)slot;
    return false;
}

static void update(void *userdata)
{
    Smm2PS5_pad_reads++;
    struct Pad *pad = userdata;
    if (!pad->joystick) return;
    // scePadRead, not scePadReadState: on the console the state read left every button released (log 39, the
    // DualSense opened and no press reached the game); the buffered samples are what the template title reads.
    // The newest sample counts; no sample since the last read keeps the last state.
    static PS5_PadData samples[8];
    static PS5_PadData last[4];
    static bool have[4];
    static int logged;
    const int slot = (int)(pad - pads);
    const int n = scePadRead(pad->handle, samples, (int)SDL_arraysize(samples));
    if (logged < 3) {
        logged++;
        SDL_Log("pad: player %d scePadRead %d (connected %d, buttons 0x%x)", slot + 1, n,
                n > 0 ? samples[n - 1].connected : -1, n > 0 ? (unsigned)samples[n - 1].buttons : 0u);
    }
    if (n > 0) {
        last[slot] = samples[n - 1];
        have[slot] = true;
    } else if (n < 0) {
        have[slot] = false;
    }
    PS5_PadData state = last[slot];
    static unsigned first_press;
    if (have[slot] && state.buttons && !first_press) {
        first_press = state.buttons;
        SDL_Log("pad: player %d first press 0x%x", slot + 1, first_press);
    }
    // Input the system has taken (the PS menu is open) reads as a neutral pad,
    // as for a disconnected one (ProsperoEden headless/pad.cpp).
    bool connected = have[slot] && state.connected && (state.buttons & PS5_PAD_BUTTON_INTERCEPTED) == 0;
    // (the hook sees new samples and changes of connection; between them the last answer stands)
    static Uint32 passed[4];
    static bool was_connected[4];
    if (n > 0 || connected != was_connected[slot]) {
        was_connected[slot] = connected;
        Smm2PS5PadSample sample;
        SDL_zero(sample);
        sample.buttons = connected ? state.buttons : 0;
        sample.rx = connected ? state.rightStick.x : 128;
        sample.ry = connected ? state.rightStick.y : 128;
        sample.lx = connected ? state.leftStick.x : 128;
        sample.ly = connected ? state.leftStick.y : 128;
        sample.connected = connected;
        sample.fingers = connected ? (state.touch.fingers > 2 ? 2 : state.touch.fingers) : 0;
        for (int i = 0; i < sample.fingers; ++i) {
            sample.touch[i].x = state.touch.touch[i].x;
            sample.touch[i].y = state.touch.touch[i].y;
            sample.touch[i].id = state.touch.touch[i].finger;
        }
        sample.touch_w = touch_w[slot];
        sample.touch_h = touch_h[slot];
        sample.timestamp = state.timestamp;
        passed[slot] = Smm2PS5_PadInput(slot, &sample);
    }
    const Uint32 buttons = connected ? passed[slot] : 0;
    // SDL gamepad button order: south, east, west, north, back, guide, start,
    // left stick, right stick, left shoulder, right shoulder, d-pad up, down,
    // left, right. Back is the touchpad or Create (the runtime's look passes Create for the click with Cross, and
    // never the click alone: runtime/ui/ps5_pad_shortcut.h); the PS button is the system's.
    static const Uint32 masks[] = {
        PS5_PAD_BUTTON_CROSS, PS5_PAD_BUTTON_CIRCLE, PS5_PAD_BUTTON_SQUARE, PS5_PAD_BUTTON_TRIANGLE,
        PS5_PAD_BUTTON_TOUCH_PAD | PS5_PAD_BUTTON_CREATE, 0, PS5_PAD_BUTTON_OPTIONS,
        PS5_PAD_BUTTON_L3, PS5_PAD_BUTTON_R3, PS5_PAD_BUTTON_L1, PS5_PAD_BUTTON_R1,
        PS5_PAD_BUTTON_UP, PS5_PAD_BUTTON_DOWN, PS5_PAD_BUTTON_LEFT, PS5_PAD_BUTTON_RIGHT
    };
    for (int i = 0; i < (int)SDL_arraysize(masks); ++i)
        SDL_SetJoystickVirtualButton(pad->joystick, i, connected && (buttons & masks[i]) != 0);
    const bool pointer_stick = connected && Smm2PS5_PadTakesRightStick(slot);
    const Uint8 axes[] = {state.leftStick.x, state.leftStick.y,
        pointer_stick ? 128 : state.rightStick.x, pointer_stick ? 128 : state.rightStick.y,
        state.analogButtons.l2, state.analogButtons.r2};
    for (int i = 0; i < 6; ++i) {
        Sint16 value = connected ? (Sint16)((int)axes[i] * 257 - 32768) : (i >= 4 ? -32768 : 0);
        SDL_SetJoystickVirtualAxis(pad->joystick, i, value);
    }
}
static bool rumble(void *userdata, Uint16 low, Uint16 high)
{
    struct Pad *pad = userdata;
    PS5_PadVibration vibration = {(Uint8)(low >> 8), (Uint8)(high >> 8)};
    int result = scePadSetVibration(pad->handle, &vibration);
    return result >= 0 || SDL_SetError("scePadSetVibration: 0x%x", result);
}
static void close_pad(struct Pad *pad)
{
    // SDL_Quit shuts joysticks down before video (whose quit closes the pads):
    // by then SDL has already closed and detached the virtual devices.
    if (SDL_WasInit(SDL_INIT_JOYSTICK)) {
        if (pad->joystick) SDL_CloseJoystick(pad->joystick);
        if (pad->id) SDL_DetachVirtualJoystick(pad->id);
    }
    if (pad->handle >= 0) scePadClose(pad->handle);
    SDL_zero(*pad);
    pad->handle = -1;
    pad->user = -1;
}
void Smm2PS5_CloseGamepads(void)
{
    if (!initialized) return;
    for (int i = 0; i < 4; ++i) close_pad(&pads[i]);
    initialized = false;
    next_scan = 0;
}
// Opens the user's pad and attaches it to SDL as a virtual gamepad.
static void open_pad(int slot, int user)
{
    struct Pad *pad = &pads[slot];
    pad->handle = scePadOpen(user, PS5_PAD_PORT_TYPE_STANDARD, 0, NULL);
    // A pad this process already holds (after a reinitialisation) is reused.
    if (pad->handle < 0) pad->handle = scePadGetHandle(user, PS5_PAD_PORT_TYPE_STANDARD, 0);
    SDL_Log("pad: player %d user 0x%x handle 0x%x", slot + 1, (unsigned)user, (unsigned)pad->handle);
    if (pad->handle < 0) {
        pad->handle = -1;
        return;
    }
    pad->user = user;
    // The touchpad's resolution, for the settings preview's pointer: what the pad reports, or nothing (a bigger
    // zeroed buffer than the PS4 layout, in case the console's is longer; a size of 0 or past 4096 is not taken)
    union { PS5_PadControllerInformation info; Uint8 room[256]; } ci;
    SDL_zero(ci);
    int info = scePadGetControllerInformation(pad->handle, &ci.info);
    bool sane = info >= 0 && ci.info.touch_w > 0 && ci.info.touch_h > 0 && ci.info.touch_w <= 4096 && ci.info.touch_h <= 4096;
    touch_w[slot] = sane ? ci.info.touch_w : 0;
    touch_h[slot] = sane ? ci.info.touch_h : 0;
    SDL_Log("pad: player %d touchpad %ux%u (scePadGetControllerInformation 0x%x, density %.2f)%s", slot + 1,
            (unsigned)ci.info.touch_w, (unsigned)ci.info.touch_h, (unsigned)info, (double)ci.info.touch_pixel_density,
            sane ? "" : ": not taken, no touch pointer");
    // Rumble needs the pad's vibration mode set (ps5-payload-dev/SDL);
    // the pad still works for input without it.
    int mode = scePadSetVibrationMode(pad->handle, 2);
    if (mode < 0) SDL_Log("pad: scePadSetVibrationMode 0x%x", (unsigned)mode);
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = 6;
    desc.nbuttons = 15;
    desc.vendor_id = 0x054c;
    desc.product_id = 0x0ce6;
    desc.name = "DualSense (native)";
    desc.button_mask = (1u << 15) - 1;
    desc.axis_mask = (1u << 6) - 1;
    desc.userdata = pad;
    desc.Update = update;
    desc.Rumble = rumble;
    pad->id = SDL_AttachVirtualJoystick(&desc);
    if (pad->id) pad->joystick = SDL_OpenJoystick(pad->id);
    if (!pad->joystick) {
        SDL_Log("pad: SDL virtual gamepad failed: %s", SDL_GetError());
        attach_unavailable = true;
        close_pad(pad);
        return;
    }
    SDL_SetJoystickPlayerIndex(pad->joystick, slot);
}

static bool user_signed_in(const int users[4], int user)
{
    for (int i = 0; i < 4; ++i) {
        if (users[i] == user) return true;
    }
    return false;
}

// The sequence the console-validated titles use (PS5_Vulkan docs/RECIPES.md,
// ProsperoEden headless/pad.cpp and radio_input.c): User Service, then
// scePadInit, then player 1 opened for the title's initial user (else the
// foreground user), who keeps it. Players 2-4 follow the signed-in users.
void Smm2PS5_PollGamepads(void)
{
    if (!initialized) {
        const int service = sceUserServiceInitialize(NULL);
        const int result = scePadInit();
        SDL_Log("pad: sceUserServiceInitialize 0x%x scePadInit 0x%x", (unsigned)service, (unsigned)result);
        if (result < 0) return;
        for (int i = 0; i < 4; ++i) { SDL_zero(pads[i]); pads[i].handle = -1; pads[i].user = -1; }
        initialized = true;
        int user = -1;
        int found = sceUserServiceGetInitialUser(&user);
        if (found < 0 || user < 0) found = sceUserServiceGetForegroundUser(&user);
        SDL_Log("pad: player 1 user 0x%x (0x%x)", (unsigned)user, (unsigned)found);
        if (found >= 0 && user >= 0) open_pad(0, user);
        if (attach_unavailable) return;
    }
    Uint64 now = SDL_GetTicks();
    if (attach_unavailable || now < next_scan) return;
    next_scan = now + 500;
    int users[4] = {-1, -1, -1, -1};
    if (sceUserServiceGetLoginUserIdList(users) < 0) return;
    for (int slot = 1; slot < 4; ++slot) {
        if (pads[slot].handle >= 0 && !user_signed_in(users, pads[slot].user)) close_pad(&pads[slot]);
    }
    for (int i = 0; i < 4; ++i) {
        if (users[i] < 0) continue;
        bool known = false;
        for (int slot = 0; slot < 4; ++slot) known |= pads[slot].handle >= 0 && pads[slot].user == users[i];
        if (known) continue;
        // Player 1 is taken by the first signed-in user if the initial user
        // could not be opened.
        for (int slot = 0; slot < 4; ++slot) {
            if (pads[slot].handle < 0) {
                open_pad(slot, users[i]);
                break;
            }
        }
    }
}
