// The PS5 settings preview's state and input, apart from drawing (ui/ps5_menu.mm draws it; tools/test_ps5_cursor.cpp
// tests it without ImGui). docs/Menu-04/Prompt-04 over Prompts 01-03:
//   - descriptors (MenuData.inc, generated from docs/Menu-04/data): stable ids, translation keys, types, defaults,
//     choices or limits, visibility (frame generation's mode) and the reasons a control is locked;
//   - the values live in memory: reopening the menu keeps them, restarting the process restores the defaults; nothing
//     here touches the game's options, files, devices or the renderer (the "simulated values" of the footer);
//   - the body scrolls on its own (tabs, header and footer fixed), the focus is kept by field id per tab, so is the
//     scroll; hidden fields leave no target; the choice popup (Prompt 02) and the slider editor edit a copy;
//   - the DualSense pointer (Prompt 03): touchpad as a trackpad, right stick, clicks on release over the same target;
//   - the Amiibo tab: a simulated reader (Reader below: configure / select / touch / status), a synthetic catalog;
//   - the memory HUD (and the preview's fictitious FPS counter) over the game while the menu is closed.
// Every position is in the reference frame's units (1920 x 1080, or 1040 x 1350 on a narrow output): the drawing
// scales them once, and the rectangles of the targets here are the ones it draws.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "ChoiceState.hpp"
#include "MenuAtlas.hpp"

#include "MenuData.inc"  // (menu_ps5::data: the generated tables)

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
constexpr float kRepeatDelay = 0.4f, kRepeatEvery = 0.06f;  // the slider editor's held arrows

struct Rect {
    float x, y, w, h;
    bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    float cx() const { return x + w * 0.5f; }
    float cy() const { return y + h * 0.5f; }
    float bottom() const { return y + h; }
};

// ---- the frame: two layouts of the reference (Prompt 04 §3; the HTML preview's, narrow below an aspect of 5:4)
struct Geo {
    bool thin;
    float W, H;
    Rect panel, header, nav, keyL1, keyR1, body, foot, scrollbar;
    float tabs_x0, tabs_x1, tab_y, tab_h, tab_font, gap_tabs;
    float content_x, content_w, content_top, pad_bottom;
    int columns;
    float col_gap, row_gap, label_h, card_h, group_h;
    // the Amiibo tab: the rows' list (its own clip) and the figure's card
    Rect ami_list, ami_bar, poster, help;
    float row_w, row_h, row_gap_ami;
};
inline Geo geo(bool thin) {
    Geo g;
    g.thin = thin;
    if (!thin) {
        g.W = 1920, g.H = 1080;
        g.panel = {115, 56, 1690, 968};
        g.header = {115, 56, 1690, 111};
        g.nav = {115, 167, 1690, 105};
        g.keyL1 = {165, 177, 88, 59}, g.keyR1 = {1667, 177, 88, 59};
        g.tabs_x0 = 278, g.tabs_x1 = 1642, g.tab_y = 175, g.tab_h = 69, g.tab_font = 33, g.gap_tabs = 15;
        g.body = {149, 291, 1622, 615};
        g.foot = {165, 926, 1590, 98};
        g.content_x = 166, g.content_w = 1570, g.content_top = 302, g.pad_bottom = 18;
        g.scrollbar = {1750, 302, 12, 586};
        g.columns = 2, g.col_gap = 38, g.row_gap = 28, g.label_h = 46, g.card_h = 111, g.group_h = 53;
        g.ami_list = {149, 291, 950, 615};
        g.ami_bar = {1078, 302, 12, 586};
        g.poster = {1139, 302, 617, 476};
        g.help = {1139, 793, 617, 113};
        g.row_w = 901, g.row_h = 74, g.row_gap_ami = 13;
    } else {
        g.W = 1040, g.H = 1350;
        g.panel = {24, 24, 992, 1302};
        g.header = {24, 24, 992, 100};
        g.nav = {24, 124, 992, 120};
        g.keyL1 = {49, 141, 52, 52}, g.keyR1 = {939, 141, 52, 52};
        g.tabs_x0 = 109, g.tabs_x1 = 931, g.tab_y = 137, g.tab_h = 61, g.tab_font = 20, g.gap_tabs = 8;
        g.body = {42, 259, 956, 955};
        g.foot = {48, 1228, 944, 98};
        g.content_x = 59, g.content_w = 900, g.content_top = 270, g.pad_bottom = 18;
        g.scrollbar = {973, 270, 12, 926};
        g.columns = 1, g.col_gap = 0, g.row_gap = 28, g.label_h = 46, g.card_h = 111, g.group_h = 53;
        g.ami_list = {42, 259, 956, 703};
        g.ami_bar = {973, 270, 12, 674};
        g.poster = {57, 974, 555, 225};
        g.help = {627, 974, 356, 225};
        g.row_w = 900, g.row_h = 79, g.row_gap_ami = 13;
    }
    return g;
}

// the popup (ChoicePopup.hpp drawChoice's layout, centred in the reference frame) and the slider editor
inline int popup_rows(int count) { return count < ChoiceState::visible ? count : ChoiceState::visible; }
inline float popup_h(int count) { return 270.f + popup_rows(count) * 123.f; }
struct PopupGeo {
    float x, y, h;
    Rect row(int j) const { return {x + 48, y + 150 + 123.f * j, 880, 102}; }
    Rect confirm() const { return {x + 180, y + h - 88, 300, 70}; }
    Rect cancel() const { return {x + 527, y + h - 88, 340, 70}; }
};
inline PopupGeo popup_geo(const Geo &g, int count) {
    float h = popup_h(count);
    return {(g.W - 976) * 0.5f, (g.H - h) * 0.5f, h};
}
// (more choices than rows: one step up or down, above the first row and below the last)
inline Rect popup_scroll_up(const Geo &g, int count) { PopupGeo p = popup_geo(g, count); return {p.x + 388, p.y + 110, 200, 38}; }
inline Rect popup_scroll_down(const Geo &g, int count) {
    PopupGeo p = popup_geo(g, count);
    return {p.x + 388, p.y + 130 + 123.f * popup_rows(count), 200, 34};
}
struct SliderGeo {
    float x, y, w, h;
    Rect minus() const { return {x + 48, y + 262, 70, 64}; }
    Rect plus() const { return {x + w - 118, y + 262, 70, 64}; }
    Rect track() const { return {x + 158, y + 276, w - 316, 36}; }  // (the hit area; the bar is 18 tall in it)
    Rect confirm() const { return {x + 180, y + h - 88, 300, 70}; }
    Rect cancel() const { return {x + 527, y + h - 88, 340, 70}; }
};
inline SliderGeo slider_geo(const Geo &g) { return {(g.W - 976) * 0.5f, (g.H - 470) * 0.5f, 976, 470}; }

// ---- the simulated Amiibo reader (Prompt 04 §8): configure / select / touch / status, nothing of the host's
struct Reader {
    enum State : uint8_t { Ready, Seeking, Mounted, Read, Removed, Inactive };
    State state = Ready;
    bool emulation = true, random_uid = true, auto_touch = true;
    int selected = -1, mounted = -1;  // (catalog indices; -1: none)
    void configure(bool emu, bool uid, bool autot) {
        if (emu != emulation) mounted = -1, state = emu ? Ready : Inactive;  // (back on: the start again)
        emulation = emu, random_uid = uid, auto_touch = autot;
    }
    void select(int figure) { selected = figure; }  // (the mounted one stays)
    // on: present the selection to a seeking reader; off: take the mounted figure away
    void touch(bool on) {
        if (on) {
            if (state == Seeking && emulation && selected >= 0) mounted = selected, state = Mounted;
        } else if (mounted >= 0) {
            mounted = -1, state = Removed;
        }
    }
    State status() const { return state; }
    // the preview's test control: a game's request, its stop, the end of a reading
    void simulate() {
        if (state == Mounted) state = Read;
        else state = state == Seeking ? Ready : Seeking;
    }
};

enum class Kind : uint8_t {
    None, Tab, PrevTab, NextTab, Item, Blocked, Thumb,                  // the panel
    Row, Confirm, Cancel, ScrollUp, ScrollDown, Track, Minus, Plus,    // a popup (it blocks the panel)
};
enum class Layer : uint8_t { Panel, Popup };
struct Target {
    int id = -1;  // stable: kind * 1000 + index (the tab, the field's position in the descriptors, the choice)
    Kind kind = Kind::None;
    int index = -1;
    Rect r = {0, 0, 0, 0};
    Layer layer() const { return kind >= Kind::Row ? Layer::Popup : Layer::Panel; }
    bool clickable() const { return kind != Kind::None && kind != Kind::Blocked; }
};

// one laid-out field (or group header) of the current tab, in content coordinates (y before the scroll)
struct Slot {
    int f;        // data::Fid; -1: a group header
    data::Str group;
    Rect item;    // label and card (the whole slot)
    Rect card;    // the card (the target); a header: its line
};

// Where a bound field's value lives (data::Field::bind): the runtime's settings in the title (ps5_menu.mm, over
// runtime/settings.c), memory in the tests. A toggle is 0 / 1, a choice its option's index, a slider its value.
struct Store {
    virtual int load(data::Bind b) = 0;
    virtual void save(data::Bind b, int v) = 0;  // (applied and written: a confirmed change only)
    virtual ~Store() = default;
};

// The player's installed mods (the Mods tab's list): runtime/usermods.h in the title (ps5_menu.mm), memory in the tests.
// In priority order (the last one wins); a toggle or a move is applied and written at once, as on the desktop.
struct ModList {
    virtual int count() = 0;
    virtual bool get(int i, char *name, size_t cap, bool *on) = 0;
    virtual void set_enabled(int i, bool on) = 0;
    virtual void move(int i, int delta) = 0;
    virtual void rescan() = 0;  // (at each open: folders come and go over FTP)
    virtual ~ModList() = default;
};

struct Model {
    // ---- the values: a bound field's from the store at each open (sync), the preview's in memory (the defaults
    // again at each start of the process)
    int16_t val[data::F_count];
    Store *store = nullptr;       // (none: nothing read or saved)
    ModList *mods = nullptr;      // (none: the installed-mods card has nothing to open)
    int mods_rows[64];            // the list's rows: folder indices in the order shown
    int mods_n = 0;
    int figure = -1;              // the selected figure (catalog index); its id is amiibo_figure_id's value
    const data::Figure *catalog = data::kFigures;
    int ncatalog = (int)(sizeof data::kFigures / sizeof data::kFigures[0]);
    Reader reader;
    uint32_t rng = 0x9E3779B9u;   // (Escolher ao acaso)

    // ---- the page
    Geo g = geo(false);
    int tab = 0;
    int focus[data::T_count];     // the focused field of each tab (its id)
    float scroll[data::T_count] = {};
    float tab_x[data::T_count] = {}, tab_w[data::T_count] = {};  // the tabs, as drawn (their widths from the font)
    Slot slots[48];
    int nslots = 0;
    float content_h = 0;          // the body's content, padding included
    unsigned gen = 0;             // changes with the tab, an edit, the opening: a press across it is void

    // ---- the editors: the choice popup (Prompt 02) and the slider's
    enum class Edit : uint8_t { None, Choice, Slider, Mods };  // (Mods: the installed list, on popup's cursor and rows)
    Edit edit = Edit::None;
    int edit_f = -1;
    ChoiceState popup;
    int choice_ids[16];           // the popup's rows: option indices (the figure: catalog indices)
    int slider = 0;               // the slider's copy
    int hold_dir = 0;
    float hold_t = 0;

    // ---- the pointer (Prompt 03)
    float px = 960, py = 540;
    bool pointer = false;
    float idle = 0;
    bool popup_moved = false;     // (the pointer moved since the popup opened: its hover leads the rows)
    bool row_picked = false;      // (a row was clicked: the pending choice stays, the hover no longer moves it)
    bool touch_ok = false;
    bool touch_ref = false, touch_wait_lift = false;
    uint8_t touch_id = 0;
    float touch_x = 0, touch_y = 0, touch_travel = 0;
    bool stick_wait_neutral = false;
    float stick_x = 0, stick_y = 0;
    int fingers = 0;
    Target hover;
    struct Press {
        bool on = false;
        int target = -1;
        Kind kind = Kind::None;
        Layer layer = Layer::Panel;
        uint32_t button = 0;
        unsigned gen = 0;
        float grab = 0;  // a drag of the scroll bar: where the pointer holds the thumb
    } press;
    bool activation_held = false;
    uint32_t prev = 0;
    bool synced = false;

    // ---- the menu and the overlays
    bool open_ = false;
    float ui_time = 0;            // seconds of the UI's own clock (the meter's simulated signal)
    float hud_time = 0;           // runs only while the memory block shows (no samples while hidden)

    Model() {
        for (int f = 0; f < data::F_count; f++) val[f] = data::kFields[f].initial;
        for (int t = 0; t < data::T_count; t++) focus[t] = -1;
        restore_figure("0000000000000001");  // (Prompt 04: amiibo_figure_id's initial value)
        apply_reader();
        layout();
    }
    void set_view(bool thin) {
        if (g.thin == thin) return;
        g = geo(thin);
        layout();
    }

    // ---- reading the values
    bool on(int f) const { return data::kFields[f].type == data::Type::Toggle && val[f] == 1; }
    int locale() const { return val[data::F_locale]; }  // 0 pt-BR, 1 en-US
    const data::Option *option(int f) const {
        const data::Field &d = data::kFields[f];
        return d.options && val[f] >= 0 && val[f] < d.count ? &d.options[val[f]] : nullptr;
    }
    bool editing() const { return edit != Edit::None; }
    bool amiibo() const { return tab == data::T_amiibo; }
    int visible_figures(int *out, int max) const {  // the catalog through the series filter
        int n = 0;
        const char *sid = data::kSeries[val[data::F_series]].id;
        for (int i = 0; i < ncatalog; i++)
            if (!strcmp(sid, "all") || !strcmp(catalog[i].series, sid))
                if (n < max) out[n++] = i;
        return n;
    }
    // the figure of a restored id: in another series the filter goes to Todas; missing: none
    void restore_figure(const char *id) {
        figure = -1;
        for (int i = 0; i < ncatalog; i++)
            if (!strcmp(catalog[i].id, id)) figure = i;
        if (figure < 0) return;
        const char *sid = data::kSeries[val[data::F_series]].id;
        if (strcmp(sid, "all") && strcmp(sid, catalog[figure].series)) val[data::F_series] = 0;
    }
    void set_catalog(const data::Figure *c, int n, const char *restore_id) {
        catalog = c, ncatalog = n;
        reader = Reader();
        restore_figure(restore_id);
        apply_reader();
        layout();
    }
    void apply_reader() {
        reader.configure(on(data::F_amiibo_emulation), on(data::F_random_tag_id), on(data::F_touch_when_the_game_asks));
        reader.select(figure);
    }

    // which fields show: this tab's, and frame generation's own after its mode
    bool visible(int f) const {
        const data::Field &d = data::kFields[f];
        if (d.page != tab) return false;
        const char *mode = data::kFields[data::F_generation].options[val[data::F_generation]].id;
        if (d.when == data::When::Enabled) return strcmp(mode, "off") != 0;
        if (d.when == data::When::Fixed) return strcmp(mode, "fixed") == 0;
        return true;
    }
    // a control that does nothing now (drawn muted, the blocked pointer): the reasons of Prompt 04
    bool locked(int f) const {
        const data::Field &d = data::kFields[f];
        if (d.type == data::Type::Future || d.type == data::Type::Read || d.type == data::Type::Meter) return true;
        int vis[16];
        bool any = visible_figures(vis, 16) > 0;
        if (f == data::F_touch_remove)
            return !reader.emulation || (reader.mounted < 0 && !(reader.state == Reader::Seeking && figure >= 0));
        if (f == data::F_simulate) return !reader.emulation || ncatalog == 0 || reader.state == Reader::Read;
        if (f == data::F_figure || f == data::F_surprise_me) return !any;
        return false;
    }
    // a target at all (the meter and the read-only text are not buttons)
    bool button(int f) const {
        data::Type t = data::kFields[f].type;
        return t != data::Type::Meter && t != data::Type::Read;
    }
    bool navigable(int f) const { return f >= 0 && visible(f) && !locked(f); }

    // ---- layout: the visible fields of this tab, in reading order, two columns (headers and wide ones across)
    void layout() {
        nslots = 0;
        if (amiibo()) {
            float y = g.content_top;
            for (int f = 0; f < data::F_count; f++) {
                if (!visible(f)) continue;
                Rect r = {g.content_x, y, g.row_w, g.row_h};
                slots[nslots++] = Slot{f, data::S_nil, r, r};
                y += g.row_h + g.row_gap_ami;
            }
            content_h = y - g.row_gap_ami + g.pad_bottom - g.ami_list.y;
        } else {
            float y = g.content_top, colw = (g.content_w - g.col_gap * (g.columns - 1)) / g.columns;
            const float item_h = g.label_h + g.card_h;
            int col = 0;
            auto newline = [&]() { if (col) col = 0, y += item_h + g.row_gap; };
            for (int f = 0; f < data::F_count; f++) {
                if (!visible(f)) continue;
                const data::Field &d = data::kFields[f];
                if (d.group != data::S_nil) {
                    newline();
                    Rect r = {g.content_x, y, g.content_w, g.group_h};
                    slots[nslots++] = Slot{-1, d.group, r, r};
                    y += g.group_h;
                }
                bool wide = d.full || g.columns == 1;
                if (wide) newline();
                float x = g.content_x + col * (colw + g.col_gap), w = wide ? g.content_w : colw;
                Rect item = {x, y, w, item_h}, card = {x, y + g.label_h, w, g.card_h};
                slots[nslots++] = Slot{f, data::S_nil, item, card};
                if (wide) y += item_h + g.row_gap;
                else if (++col == g.columns) col = 0, y += item_h + g.row_gap;
            }
            if (col) y += item_h + g.row_gap;
            content_h = y - g.row_gap + g.pad_bottom - g.body.y;
        }
        clamp_scroll();
        fix_focus();
    }
    Rect clip() const { return amiibo() ? g.ami_list : g.body; }
    float max_scroll() const { float m = content_h - clip().h; return m > 0 ? m : 0; }
    void clamp_scroll() {
        float &s = scroll[tab];
        if (s > max_scroll()) s = max_scroll();
        if (s < 0) s = 0;
    }
    const Slot *slot_of(int f) const {
        for (int i = 0; i < nslots; i++)
            if (f >= 0 && slots[i].f == f) return &slots[i];
        return nullptr;
    }
    // on screen (the reference frame): a slot's rectangle after the scroll
    Rect shown(const Rect &r) const { return {r.x, r.y - scroll[tab], r.w, r.h}; }
    // the scroll bar's thumb (none: nothing to scroll)
    bool thumb(Rect *out) const {
        float m = max_scroll();
        if (m <= 0) return false;
        Rect t = amiibo() ? g.ami_bar : g.scrollbar;
        float vis = clip().h, total = vis + m, h = fmaxf(60, t.h * vis / total);
        *out = {t.x, t.y + (t.h - h) * scroll[tab] / m, t.w, h};
        return true;
    }
    // the focus stays on its id; gone (hidden or locked): its dependency's controller, else the nearest navigable
    void fix_focus() {
        int &f = focus[tab];
        if (navigable(f)) return;
        int was = f;
        f = -1;
        if (was >= 0 && data::kFields[was].when != data::When::Always && navigable(data::F_generation)) {
            f = data::F_generation;
            return;
        }
        for (int d = 0; d < data::F_count && f < 0; d++) {
            int a = (was < 0 ? 0 : was) + d, b = (was < 0 ? 0 : was) - d;
            if (a < data::F_count && navigable(a)) f = a;
            else if (b >= 0 && navigable(b)) f = b;
        }
    }
    // scroll so the focused field shows whole, its label too
    void reveal() {
        const Slot *s = slot_of(focus[tab]);
        if (!s) return;
        Rect c = clip();
        float top = s->item.y - scroll[tab], bot = s->item.bottom() - scroll[tab];
        if (top < c.y + 6) scroll[tab] += top - c.y - 12;
        else if (bot > c.bottom() - 6) scroll[tab] += bot - c.bottom() + 12;
        clamp_scroll();
    }

    // ---- the targets under the pointer: an editor's alone while one is open (it blocks the panel)
    template <class F> void each_target(F &&fn) const {
        if (edit == Edit::Choice || edit == Edit::Mods) {
            const int n = popup.count, rows = popup_rows(n);
            PopupGeo p = popup_geo(g, n);
            for (int j = 0; j < rows; j++) fn(Target{int(Kind::Row) * 1000 + popup.first + j, Kind::Row, popup.first + j, p.row(j)});
            if (edit == Edit::Choice) fn(Target{int(Kind::Confirm) * 1000, Kind::Confirm, 0, p.confirm()});
            fn(Target{int(Kind::Cancel) * 1000, Kind::Cancel, 0, p.cancel()});
            if (n > rows) {
                fn(Target{int(Kind::ScrollUp) * 1000, Kind::ScrollUp, 0, popup_scroll_up(g, n)});
                fn(Target{int(Kind::ScrollDown) * 1000, Kind::ScrollDown, 0, popup_scroll_down(g, n)});
            }
            return;
        }
        if (edit == Edit::Slider) {
            SliderGeo s = slider_geo(g);
            fn(Target{int(Kind::Minus) * 1000, Kind::Minus, 0, s.minus()});
            fn(Target{int(Kind::Plus) * 1000, Kind::Plus, 0, s.plus()});
            fn(Target{int(Kind::Track) * 1000, Kind::Track, 0, s.track()});
            fn(Target{int(Kind::Confirm) * 1000, Kind::Confirm, 0, s.confirm()});
            fn(Target{int(Kind::Cancel) * 1000, Kind::Cancel, 0, s.cancel()});
            return;
        }
        fn(Target{int(Kind::PrevTab) * 1000, Kind::PrevTab, 0, g.keyL1});
        fn(Target{int(Kind::NextTab) * 1000, Kind::NextTab, 0, g.keyR1});
        for (int i = 0; i < data::T_count; i++)
            fn(Target{int(Kind::Tab) * 1000 + i, Kind::Tab, i, {tab_x[i], g.tab_y, tab_w[i], g.tab_h}});
        Rect t;
        if (thumb(&t)) fn(Target{int(Kind::Thumb) * 1000, Kind::Thumb, 0, {t.x - 10, t.y, t.w + 20, t.h}});
        for (int i = 0; i < nslots; i++) {
            const Slot &s = slots[i];
            if (s.f < 0 || !button(s.f)) continue;
            Kind k = locked(s.f) ? Kind::Blocked : Kind::Item;
            fn(Target{int(k) * 1000 + s.f, k, s.f, shown(s.card)});
        }
    }
    Target target_at(float x, float y) const {
        Target hit;
        const bool in_body = clip().has(x, y);
        each_target([&](const Target &t) {
            if (hit.kind != Kind::None || !t.r.has(x, y)) return;
            if ((t.kind == Kind::Item || t.kind == Kind::Blocked) && !in_body) return;  // (clipped away: no click)
            hit = t;
        });
        return hit;
    }

    // ---- opening and closing (the shortcut)
    // the bound fields from the store, each within its field's range
    void sync() {
        if (!store) return;
        for (int f = 0; f < data::F_count; f++) {
            const data::Field &d = data::kFields[f];
            if (d.bind == data::B_none) continue;
            int v = store->load(d.bind), lo = 0, hi = d.count - 1;
            if (d.type == data::Type::Slider) lo = d.min, hi = d.max;
            val[f] = (int16_t)(v < lo ? lo : v > hi ? hi : v);
        }
    }
    void open() {
        sync();
        if (mods) mods->rescan();
        open_ = true;
        cancel_edit();
        gen++;
        press = Press();
        pointer = false;
        idle = 0;
        touch_ref = false;
        touch_wait_lift = true;     // (the finger that opened it: not until lifted)
        stick_wait_neutral = true;  // (a stick already tilted: not until back in the dead zone)
        synced = false;
        layout();
        reveal();
        place_on_focus();
        hover = Target();
    }
    void close() {  // (the pending edit is discarded; a seeking reader gets the final choice once, if automatic)
        open_ = false;
        cancel_edit();
        gen++;
        press = Press();
        pointer = false;
        touch_ref = false;
        if (reader.state == Reader::Seeking && reader.auto_touch) reader.touch(true);
    }
    void place_on_focus() {
        const Slot *s = slot_of(focus[tab]);
        Rect r = s ? shown(s->card) : g.body;
        px = r.cx(), py = r.cy();
    }

    // ---- the values' rules
    void commit(int f, int v) {
        val[f] = (int16_t)v;
        if (store && data::kFields[f].bind != data::B_none) store->save(data::kFields[f].bind, v);
        if (f == data::F_series) {  // (the filter: its first figure)
            int vis[16];
            figure = visible_figures(vis, 16) > 0 ? vis[0] : -1;
        }
        apply_reader();
        layout();
    }
    void set_figure(int i) {
        figure = i;
        apply_reader();
    }
    void action(int f) {
        if (locked(f)) return;
        if (f == data::F_surprise_me) {  // another of the series, when there is one
            int vis[16], n = visible_figures(vis, 16), others[16], m = 0;
            for (int i = 0; i < n; i++)
                if (vis[i] != figure) others[m++] = vis[i];
            if (m) rng = rng * 1664525u + 1013904223u, set_figure(others[(rng >> 8) % m]);
        } else if (f == data::F_simulate) {
            reader.simulate();
        } else if (f == data::F_touch_remove) {
            reader.touch(reader.mounted < 0);
        }
        layout();
    }
    // cross, or a click: a list opens, a toggle flips, an action runs, a slider's editor opens
    void activate(int f) {
        if (f < 0 || !visible(f) || locked(f)) return;
        const data::Field &d = data::kFields[f];
        switch (d.type) {
        case data::Type::Toggle: commit(f, 1 - val[f]); break;
        case data::Type::Action: action(f); break;
        case data::Type::ModList:
            mods_n = mods ? mods_shown(mods_rows, 64) : 0;
            if (mods_n > 0 && popup.open(f, 0, mods_n)) edit = Edit::Mods, edit_f = f, gen++, popup_moved = row_picked = false;
            break;
        case data::Type::Slider:
            edit = Edit::Slider, edit_f = f, slider = val[f], gen++;
            popup_moved = false;
            break;
        case data::Type::Choice: case data::Type::Dynamic: {
            int n = 0, cur = 0;
            if (d.type == data::Type::Dynamic) {
                int vis[16];
                n = visible_figures(vis, 16);
                for (int i = 0; i < n; i++) {
                    choice_ids[i] = vis[i];
                    if (vis[i] == figure) cur = i;
                }
            } else {
                n = d.count < 16 ? d.count : 16;
                for (int i = 0; i < n; i++) choice_ids[i] = i;
                cur = val[f];
            }
            if (n > 0 && popup.open(f, cur, n)) edit = Edit::Choice, edit_f = f, gen++, popup_moved = row_picked = false;
            break;
        }
        default: break;
        }
    }
    void confirm_edit() {
        if (edit == Edit::Choice) {
            int v = 0;
            const int f = edit_f;
            if (popup.handle(Command::Confirm, v) == Result::Accepted) {
                if (data::kFields[f].type == data::Type::Dynamic) set_figure(choice_ids[v]);
                else commit(f, choice_ids[v]);  // (exactly once)
            }
        } else if (edit == Edit::Slider) {
            commit(edit_f, slider);
        }
        end_edit();
    }
    // ---- the installed mods' list: the rows in the order shown (Ordem: 0 priority, 1 alphabetical, a stable sort by
    // name, case aside); a toggle or a move acts on the folder under the cursor at once
    int mods_shown(int *rows, int cap) {
        int n = mods ? mods->count() : 0;
        if (n > cap) n = cap;
        if (n < 0) n = 0;
        static char names[64][96];
        for (int i = 0; i < n; i++) {
            bool on = false;
            rows[i] = i;
            if (!mods->get(i, names[i % 64], sizeof names[0], &on)) names[i % 64][0] = 0;
        }
        if (val[data::F_order] == 1)
            for (int i = 1; i < n; i++)  // (insertion: stable)
                for (int j = i; j > 0 && name_less(names[rows[j] % 64], names[rows[j - 1] % 64]); j--) {
                    int t = rows[j]; rows[j] = rows[j - 1], rows[j - 1] = t;
                }
        return n;
    }
    static bool name_less(const char *a, const char *b) {
        for (;; a++, b++) {
            int x = (*a >= 'A' && *a <= 'Z') ? *a + 32 : (unsigned char)*a, y = (*b >= 'A' && *b <= 'Z') ? *b + 32 : (unsigned char)*b;
            if (x != y || !x) return x < y;
        }
    }
    void mods_toggle() {
        if (edit != Edit::Mods || !mods || popup.cursor < 0 || popup.cursor >= mods_n) return;
        char name[96];
        bool on = false;
        const int i = mods_rows[popup.cursor];
        if (mods->get(i, name, sizeof name, &on)) mods->set_enabled(i, !on);
    }
    void mods_move(int d) {
        if (edit != Edit::Mods || !mods || val[data::F_order] == 1) return;  // (alphabetical: the order isn't shown)
        const int c = popup.cursor;
        if (c < 0 || c >= mods_n || c + d < 0 || c + d >= mods_n) return;
        mods->move(mods_rows[c], d);
        mods_n = mods_shown(mods_rows, 64);
        int v = 0;
        popup.handle(d < 0 ? Command::Up : Command::Down, v);  // (the cursor follows the folder; the view scrolls)
    }
    void cancel_edit() {
        if (edit == Edit::Choice) { int v = 0; popup.handle(Command::Cancel, v); }
        end_edit();
    }
    void end_edit() {
        if (edit == Edit::None) return;
        const int f = edit_f;
        edit = Edit::None, edit_f = -1, hold_dir = 0;
        popup.origin = -1;
        gen++;
        layout();
        if (navigable(f)) focus[tab] = f;  // (back to the field it came from)
    }
    void slider_step(int d) {
        const data::Field &f = data::kFields[edit_f];
        const int st = f.step > 1 ? f.step : 1, off = ((slider - f.min) % st + st) % st;
        if (off && d > 0) slider += st - off;  // (off the grid, as a file may have it: to the next mark that way)
        else if (off && d < 0) slider -= off;
        else slider += d * st;
        if (slider < f.min) slider = f.min;
        if (slider > f.max) slider = f.max;
    }
    void slider_at(float x) {  // the value under x on the track
        const data::Field &f = data::kFields[edit_f];
        Rect t = slider_geo(g).track();
        float k = (x - t.x) / t.w;
        k = k < 0 ? 0 : k > 1 ? 1 : k;
        const int st = f.step > 1 ? f.step : 1;
        slider = f.min + st * (int)lroundf(k * (f.max - f.min) / st);
    }
    void set_tab(int t) {
        t = (t + data::T_count) % data::T_count;
        if (t == tab) return;
        tab = t;
        gen++;
        layout();
        if (!pointer) place_on_focus();
    }
    void scroll_by(float d) {  // (the wheel on a PC; the D-pad's reveal moves it otherwise)
        if (editing()) return;
        scroll[tab] += d;
        clamp_scroll();
    }

    // ---- one sample of the owner's pad (in order, as many as came since the last frame)
    void sample(const PadSample &s) {
        if (!s.connected) {  // (disconnected or taken by the system: nothing pending, nothing held)
            press = Press();
            touch_ref = false;
            fingers = 0;
            stick_x = stick_y = 0;
            synced = false;
            activation_held = false;
            hold_dir = 0;
            return;
        }
        touch_ok = s.touch_w > 0 && s.touch_h > 0;
        stick(s.rx, s.ry);
        touch(s);
        const uint32_t b = s.buttons;
        if (!synced) {  // (what was held before: no edges from it)
            prev = b;
            synced = true;
            activation_held = (b & (pad::Touch | pad::R3 | pad::Cross)) != 0;
            return;
        }
        const uint32_t down = b & ~prev, up = prev & ~b;
        prev = b;
        if ((up & (pad::Left | pad::Right)) && hold_dir) hold_dir = 0;
        // the shortcut (touchpad + Options together) is the pad driver's: what reaches here never has both
        if ((b & (pad::Touch | pad::Options)) == (pad::Touch | pad::Options)) {
            press = Press();
            return;
        }
        if (down & pad::Circle) {  // (cancel wins over a confirm in the same sample)
            press = Press();
            if (editing()) cancel_edit();
            return;
        }
        if (edit == Edit::Mods && (down & (pad::Square | pad::Triangle))) {
            press = Press();
            mods_move((down & pad::Square) ? -1 : 1);
        }
        if (down & pad::Dpad) {
            press = Press();
            dpad(down);
        } else if (down & (pad::L1 | pad::R1)) {
            press = Press();
            if (!editing() && ((b & pad::L1) != 0) != ((b & pad::R1) != 0)) set_tab(tab + ((down & pad::L1) ? -1 : 1));
        }
        if (press.on && (up & press.button)) release();  // (the click acts on its release; a drag ends)
        const uint32_t clicked = down & (pad::Touch | pad::R3 | (pointer ? pad::Cross : 0));
        if (activation_held || press.on) {
            // (a click button already down: a second one does nothing until all are let go)
        } else if (clicked && pointer) {
            update_hover();
            if (hover.clickable()) {
                press = Press{true, hover.id, hover.kind, hover.layer(), clicked & ~(clicked - 1), gen, 0};
                if (hover.kind == Kind::Thumb) press.grab = py;
                if (hover.kind == Kind::Track) slider_at(px);  // (the click on the track sets it; a drag follows)
            }
        } else if ((down & pad::Cross) && !pointer) {
            if (edit == Edit::Mods) mods_toggle();  // (the list stays: one folder after another)
            else if (editing()) confirm_edit();  // (the focus leads: cross confirms on its press)
            else activate(focus[tab]);
        }
        activation_held = (b & (pad::Touch | pad::R3 | pad::Cross)) != 0;
    }

    // ---- the frame: the stick over dt seconds of the UI's own clock, the held arrows, the idle timer, the hover
    void advance(float dt) {
        if (dt < 0) dt = 0;
        if (dt > kMaxDt) dt = kMaxDt;
        ui_time += dt;
        if (hold_dir && edit == Edit::Slider) {  // (a held arrow repeats after a delay)
            float before = hold_t;
            hold_t += dt;
            auto ticks = [](float t) { return t < kRepeatDelay ? 0 : 1 + (int)floorf((t - kRepeatDelay) / kRepeatEvery); };
            for (int i = ticks(before); i < ticks(hold_t); i++) slider_step(hold_dir);
        }
        float r = sqrtf(stick_x * stick_x + stick_y * stick_y);
        bool moved = false;
        if (stick_wait_neutral) {
            if (r <= kStickDeadZone) stick_wait_neutral = false;
        } else if (!(fingers == 1 && touch_ref) && r > kStickDeadZone) {  // (a finger leads: the stick adds nothing)
            float t = (r - kStickDeadZone) / (1 - kStickDeadZone);
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            float k = kStickSpeed * powf(t, kStickCurve) * dt / r;
            moved = move(stick_x * k, stick_y * k);
        }
        if (moved || press.on || fingers > 0) idle = 0;
        else if (pointer && (idle += dt) >= kIdleHide) pointer = false;  // (the last focus stays)
        update_hover();
    }
    // the HUD (Prompt 04 §7): memory needs graph && !menuVisible, whatever the FPS counter; its clock only runs
    // while it shows (no samples while hidden)
    bool hud_memory() const { return !open_ && on(data::F_graph); }
    bool hud_fps() const { return !open_ && on(data::F_fpsCounter); }
    void hud_advance(float dt) { if (hud_memory()) hud_time += dt; }
    // the memory graph's simulated samples (the preview's formula), one each 500 ms; the newest last
    void hud_samples(float *out, int n) const {
        long t = (long)floorf(hud_time / 0.5f);
        for (int i = 0; i < n; i++) {
            float k = (float)(t + i);
            out[i] = 4.5f + 0.31f * sinf(k * 0.27f) + 0.15f * cosf(k * 0.83f) + 0.05f * sinf(k * 2.3f);
        }
    }
    // the microphone meter's lit squares: a simulated signal times the gain, none while off or at zero gain
    int meter_lit() const {
        if (!on(data::F_mic)) return 0;
        float signal = 0.64f + 0.35f * sinf(ui_time / 0.2f);
        int lit = (int)lroundf(12 * signal * val[data::F_micGain] / 100.0f);
        return lit < 0 ? 0 : lit > 12 ? 12 : lit;
    }

    // which cursor: pressing (still over its target), blocked, over a target, or the arrow
    enum class Cursor { Arrow, Hover, Pressed, Blocked };
    Cursor cursor() const {
        if (press.on && (hover.id == press.target || press.kind == Kind::Thumb || press.kind == Kind::Track)) return Cursor::Pressed;
        if (hover.kind == Kind::Blocked) return Cursor::Blocked;
        return hover.clickable() ? Cursor::Hover : Cursor::Arrow;
    }
    // the field drawn with the focus outline (-1: none): the focus, or with the pointer the field under it
    int outlined() const {
        if (editing()) return -1;
        if (pointer) return hover.kind == Kind::Item || hover.kind == Kind::Blocked ? hover.index : -1;
        return focus[tab];
    }
    int tab_hover() const { return hover.kind == Kind::Tab ? hover.index : -1; }

    // ---- the pointer's rules
    void stick(uint8_t rx, uint8_t ry) {
        auto axis = [](uint8_t v) { float f = ((int)v - 128) / 127.0f; return f < -1 ? -1 : f > 1 ? 1 : f; };
        stick_x = axis(rx), stick_y = axis(ry);  // (screen orientation: y 0 is up, the screen's y grows down)
    }
    void touch(const PadSample &s) {
        fingers = s.fingers;
        if (s.fingers != 1 || !touch_ok) {  // (none, two fingers, or no resolution: the reference starts over)
            touch_ref = false;
            if (s.fingers == 0) touch_wait_lift = false;
            return;
        }
        if (touch_wait_lift) return;
        const float x = s.touch[0].x * 1920.0f / s.touch_w, y = s.touch[0].y * 1080.0f / s.touch_h;
        if (!touch_ref || s.touch[0].id != touch_id) {  // (a new finger: a new reference, no jump)
            touch_ref = true, touch_id = s.touch[0].id, touch_x = x, touch_y = y, touch_travel = 0;
            return;
        }
        float dx = x - touch_x, dy = y - touch_y;
        touch_x = x, touch_y = y;
        if (dx == 0 && dy == 0) return;
        if (!pointer) {  // (until it has travelled far enough it is noise, or a finger resting)
            touch_travel += fabsf(dx) + fabsf(dy);
            if (touch_travel < kIntent) return;
        }
        if (move(dx, dy)) idle = 0;
    }
    bool move(float dx, float dy) {
        if (dx == 0 && dy == 0) return false;
        pointer = true;
        px += dx, py += dy;
        const Rect &p = g.panel;
        px = px < p.x ? p.x : px > p.x + p.w - 1 ? p.x + p.w - 1 : px;
        py = py < p.y ? p.y : py > p.y + p.h - 1 ? p.y + p.h - 1 : py;
        if (editing()) popup_moved = true;
        if (press.on && press.kind == Kind::Thumb) drag_thumb();
        if (press.on && press.kind == Kind::Track) slider_at(px);
        return true;
    }
    void drag_thumb() {  // the pointer holds the thumb: the body follows
        Rect t = amiibo() ? g.ami_bar : g.scrollbar, th;
        if (!thumb(&th)) return;
        float room = t.h - th.h;
        if (room > 0) scroll[tab] += (py - press.grab) * max_scroll() / room;
        press.grab = py;
        clamp_scroll();
    }
    void update_hover() {
        hover = pointer ? target_at(px, py) : Target();
        const bool drag = press.kind == Kind::Thumb || press.kind == Kind::Track;
        if (press.on && (press.gen != gen || (!drag && (hover.id != press.target || hover.layer() != press.layer))))
            press = Press();  // (off its target, or the page changed under it: the click is void)
        if (!(press.on && drag) && hover.kind == Kind::Item && navigable(hover.index)) focus[tab] = hover.index;
        if (hover.kind == Kind::Row && popup_moved && !row_picked) popup.cursor = hover.index;
    }
    void release() {
        Press p = press;
        press = Press();
        if (p.kind == Kind::Thumb || p.kind == Kind::Track) return;  // (a drag: it ends, nothing is clicked)
        update_hover();
        if (p.gen != gen || hover.id != p.target || hover.layer() != p.layer) return;  // (not the same target)
        act(hover);
    }
    void act(const Target &t) {
        switch (t.kind) {
        case Kind::Tab: set_tab(t.index); break;
        case Kind::PrevTab: set_tab(tab - 1); break;
        case Kind::NextTab: set_tab(tab + 1); break;
        case Kind::Item: focus[tab] = t.index; activate(t.index); break;
        case Kind::Row:
            popup.cursor = t.index, row_picked = true;  // (the pending choice: Confirmar applies it)
            if (edit == Edit::Mods) mods_toggle();      // (the list: a click flips the folder)
            break;
        case Kind::Confirm: confirm_edit(); break;
        case Kind::Cancel: cancel_edit(); break;
        case Kind::ScrollUp: popup_scroll(-1); break;
        case Kind::ScrollDown: popup_scroll(1); break;
        case Kind::Minus: slider_step(-1); break;
        case Kind::Plus: slider_step(1); break;
        default: break;  // (a locked control, empty space: nothing)
        }
    }
    void popup_scroll(int d) {  // one row, the choice in view (nothing confirmed)
        const int rows = popup_rows(popup.count);
        int first = popup.first + d;
        if (first < 0 || first > popup.count - rows) return;
        popup.first = first;
        if (popup.cursor < first) popup.cursor = first;
        if (popup.cursor > first + rows - 1) popup.cursor = first + rows - 1;
    }
    void dpad(uint32_t down) {
        // the focus leads again: the pointer hides until the stick is back at rest and a finger moves anew
        pointer = false;
        stick_wait_neutral = true;
        if (fingers > 0) touch_wait_lift = true;
        touch_ref = false;
        if (edit == Edit::Choice || edit == Edit::Mods) {
            int v = 0;
            if (down & pad::Up) popup.handle(Command::Up, v);
            else if (down & pad::Down) popup.handle(Command::Down, v);
            return;
        }
        if (edit == Edit::Slider) {
            int d = (down & pad::Left) ? -1 : (down & pad::Right) ? 1 : 0;
            if (d) slider_step(d), hold_dir = d, hold_t = 0;
            return;
        }
        int &f = focus[tab];
        // the Amiibo rows: left / right change the series, the figure or the toggle in place
        if (amiibo() && (down & (pad::Left | pad::Right)) && f >= 0) {
            if (locked(f)) return;
            int d = (down & pad::Left) ? -1 : 1;
            const data::Field &fd = data::kFields[f];
            if (fd.type == data::Type::Dynamic) {
                int vis[16], n = visible_figures(vis, 16), at = 0;
                for (int i = 0; i < n; i++) if (vis[i] == figure) at = i;
                if (n) set_figure(vis[(at + n + d) % n]);
            } else if (fd.type == data::Type::Choice || fd.type == data::Type::Toggle) {
                commit(f, (val[f] + fd.count + d) % fd.count);
            }
            return;
        }
        // the grid: the nearest navigable card that way (the reference's rule: distance, the side a little)
        const Slot *cur = slot_of(f);
        if (!cur) { fix_focus(); reveal(); place_on_focus(); return; }
        const bool h = (down & (pad::Left | pad::Right)) != 0;
        const float sign = (down & (pad::Up | pad::Left)) ? -1.f : 1.f;
        const float cx = cur->card.cx(), cy = cur->card.cy();
        int best = -1;
        float bestd = 1e9f;
        for (int i = 0; i < nslots; i++) {
            const Slot &s = slots[i];
            if (s.f < 0 || s.f == f || !navigable(s.f)) continue;
            float dx = s.card.cx() - cx, dy = s.card.cy() - cy, d = h ? dx : dy, side = fabsf(h ? dy : dx);
            if (d * sign <= 3 || (h && side >= 50)) continue;
            float score = fabsf(d) + side * 0.18f;
            if (score < bestd) bestd = score, best = s.f;
        }
        if (best >= 0) f = best;
        reveal();
        place_on_focus();
    }
};

}  // namespace menu_ps5
