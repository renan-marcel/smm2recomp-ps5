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
#include <stdio.h>
#include <string.h>

#include "ChoiceState.hpp"
#include "MenuAtlas.hpp"
#include "PointerMotion.hpp"

#include "MenuData.inc"  // (menu_ps5::data: the generated tables)

namespace menu_ps5 {

// PadSample, pad::*, the pointer's tunables (kStick*, kMaxDt, kIdleHide, kIntent): PointerMotion.hpp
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
inline const char *slider_text(const data::Field &d, int value, char decimal_point, char *buf, size_t n) {
    if (d.decimals == 0) snprintf(buf, n, "%d%s", value, d.unit);
    else {
        constexpr unsigned factors[] = {1, 10, 100, 1000};
        const unsigned scale = factors[d.decimals];
        const unsigned magnitude = value < 0 ? 0u - (unsigned)value : (unsigned)value;
        snprintf(buf, n, "%s%u%c%0*u%s", value < 0 ? "-" : "", magnitude / scale,
                 decimal_point, (int)d.decimals, magnitude % scale, d.unit);
    }
    return buf;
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
// the HDR output's confirmation ("Manter esta configuração?"): the slider editor's box, Manter / Reverter
inline SliderGeo keep_geo(const Geo &g) { return slider_geo(g); }
// the HDR calibration: the panel hidden (the patterns show), a bar at the bottom - the three adjustments, Gravar / Cancelar
struct CalGeo {
    float x, y, w, h;
    Rect row(int i) const { return {x + 40, y + 92 + 62.f * i, w - 480, 56}; }
    Rect confirm() const { return {x + w - 400, y + 110, 340, 70}; }
    Rect cancel() const { return {x + w - 400, y + 200, 340, 70}; }
};
inline CalGeo cal_geo(const Geo &g) { return {(g.W - 1400) * 0.5f, g.H - 370, 1400, 334}; }
// the on-screen keyboard (Edit::Text): 4 x 10 keys + 5 action buttons
struct TextGeo {
    float x, y, w, h;
    Rect input() const { return {x + 40, y + 96, w - 80, 74}; }
    Rect key(int r, int c) const {
        const float pad = 40, gap = 10;
        const float kw = (w - pad * 2 - gap * 9) / 10.f, kh = 72;
        return {x + pad + c * (kw + gap), y + 194 + r * (kh + 10), kw, kh};
    }
    Rect action_btn(int c) const {
        const float pad = 40, gap = 14;
        const float bw = (w - pad * 2 - gap * 4) / 5.f, bh = 70;
        return {x + pad + c * (bw + gap), y + 194 + 4 * 82 + 8, bw, bh};
    }
};
inline TextGeo text_geo(const Geo &g) {
    const float w = g.W - 40 < 1120 ? g.W - 40 : 1120, h = 626;
    return {(g.W - w) * 0.5f, (g.H - h) * 0.5f, w, h};
}
inline const char *osk_row_chars(int page, int row) {
    static const char *const kPages[3][4] = {
        {"1234567890", "qwertyuiop", "asdfghjkl.", "zxcvbnm-_/"},
        {"1234567890", "QWERTYUIOP", "ASDFGHJKL:", "ZXCVBNM-_/"},
        {":/.-_?&=@#", "!$%^*()+~'", "[]{}<>,;\\\"", "1234567890"},
    };
    return kPages[page < 0 || page > 2 ? 0 : page][row < 0 || row > 3 ? 0 : row];
}
static_assert(data::F_hdr_paper_white_nits == data::F_hdr_peak_nits + 1 && data::F_hdr_ui_white_nits == data::F_hdr_peak_nits + 2,
              "the calibration's three adjustments follow each other");
constexpr int kHdrActive = 1;  // runtime/nvn/hdr.h HDR_R_ACTIVE (bind hdr_status's value with HDR10 on; 0 is off)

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

// Virtual Amiibo host bridge (ps5-amiibo-criacao-menu.md §5): configure / select / touch / status / save_prefs.
// Null in the host preview tests (uses the built-in simulated Reader); wired to amiibo_core.c + settings.c on PS5.
struct AmiiboHost {
    virtual void configure(bool emu, bool random_uid, bool auto_touch) = 0;
    virtual void select(const char *id_hex, const char *name) = 0;
    virtual void touch(bool on) = 0;
    virtual Reader::State status() = 0;
    virtual void save_prefs(bool emu, bool random_uid, bool auto_touch, const char *series_id, const char *figure_id) = 0;
    virtual ~AmiiboHost() = default;
};

struct Model {
    // ---- the values: a bound field's from the store at each open (sync), the preview's in memory (the defaults
    // again at each start of the process)
    int16_t val[data::F_count];
    Store *store = nullptr;       // (none: nothing read or saved)
    ModList *mods = nullptr;      // (none: the installed-mods card has nothing to open)
    AmiiboHost *amiibo_host = nullptr;  // (none: simulated Reader)
    int mods_rows[64];            // the list's rows: folder indices in the order shown
    int mods_n = 0;
    int figure = -1;              // the selected figure (catalog index); its id is amiibo_figure_id's value
    int amiibo_opened_figure = -1;
    const data::Figure *catalog = data::kFigures;
    int ncatalog = (int)(sizeof data::kFigures / sizeof data::kFigures[0]);
    const char *const *dyn_series = nullptr;  // optional dynamic series list (dyn_series[0] = "all")
    int ndyn_series = 0;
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
    // (Mods: the installed list, on popup's cursor and rows; Keep: the HDR output's 15 s confirmation; Calibrate: the
    // HDR patterns with the three adjustments)
    enum class Edit : uint8_t { None, Choice, Slider, Mods, Keep, Calibrate, Text };
    Edit edit = Edit::None;
    int edit_f = -1;
    ChoiceState popup;
    int choice_ids[1024];         // the popup's rows: option indices (the figure: catalog indices)
    int slider = 0;               // the slider's copy
    int hdr_status = 0;           // the store's hdr_status (kHdrActive: HDR10 on); its keep countdown (0: none)
    int hdr_keep_s = 0;
    bool nextendo_signed_in = false;  // updated by ps5_menu.mm while open (locks Sign in / Sign out)
    int cal_sel = 0;              // the calibration's adjustment: 0 peak, 1 paper white, 2 UI white
    int hold_dir = 0;
    float hold_t = 0;
    // the on-screen keyboard's state (Edit::Text)
    char text_buf[256] = {};
    int text_max = 128;
    int text_page = 0;            // 0 abc, 1 ABC, 2 #$%
    int text_row = 1, text_col = 0;
    bool text_secret = false;
    int text_load_req = -1;       // field id to prefill text_buf from (consumed by ps5_menu.mm)
    bool text_committed = false;  // set on Confirm (consumed by ps5_menu.mm)
    int text_commit_f = -1;

    // ---- the pointer (Prompt 03)
    float px = 960, py = 540;
    bool pointer = false;
    float idle = 0;
    bool popup_moved = false;     // (the pointer moved since the popup opened: its hover leads the rows)
    bool row_picked = false;      // (a row was clicked: the pending choice stays, the hover no longer moves it)
    bool touch_ok = false;
    pointer::Trackpad trackpad;  // (the touchpad as a trackpad: its reference, the lift it waits for)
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
    int series_count() const {
        return dyn_series && ndyn_series > 0 ? ndyn_series : (int)(sizeof data::kSeries / sizeof data::kSeries[0]);
    }
    const char *series_id_at(int idx) const {
        if (dyn_series && ndyn_series > 0) return idx >= 0 && idx < ndyn_series ? dyn_series[idx] : "all";
        constexpr int n = (int)(sizeof data::kSeries / sizeof data::kSeries[0]);
        return idx >= 0 && idx < n ? data::kSeries[idx].id : "all";
    }
    int visible_figures(int *out, int max) const {  // the catalog through the series filter
        int n = 0;
        const char *sid = series_id_at(val[data::F_series]);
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
        const char *sid = series_id_at(val[data::F_series]);
        if (strcmp(sid, "all") && strcmp(sid, catalog[figure].series)) val[data::F_series] = 0;
    }
    void set_catalog(const data::Figure *c, int n, const char *restore_id) {
        catalog = c, ncatalog = n;
        reader = Reader();
        restore_figure(restore_id);
        apply_reader();
        layout();
    }
    void apply_reader(bool persist = false) {
        const bool emu = on(data::F_amiibo_emulation), ruid = on(data::F_random_tag_id), autot = on(data::F_touch_when_the_game_asks);
        reader.configure(emu, ruid, autot);
        reader.select(figure);
        if (amiibo_host) {
            amiibo_host->configure(emu, ruid, autot);
            if (figure >= 0 && figure < ncatalog) amiibo_host->select(catalog[figure].id, catalog[figure].name);
            else amiibo_host->select(nullptr, nullptr);
            reader.state = amiibo_host->status();
            if (persist) {
                const char *fid = (figure >= 0 && figure < ncatalog) ? catalog[figure].id : "";
                amiibo_host->save_prefs(emu, ruid, autot, series_id_at(val[data::F_series]), fid);
            }
        }
    }
    void poll_amiibo() {
        if (!amiibo_host) return;
        const Reader::State st = amiibo_host->status();
        if (st != reader.state) reader.state = st, layout();
    }

    // which fields show: this tab's, and frame generation's own after its mode
    bool visible(int f) const {
        const data::Field &d = data::kFields[f];
        if (d.page != tab) return false;
        if (d.preview_only && (store != nullptr || amiibo_host != nullptr)) return false;
        if (d.show_field != data::F_count) {
            const unsigned option = val[d.show_field];
            if (option >= 32 || !(d.show_mask & (uint32_t{1} << option))) return false;
        }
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
        if (f == data::F_touch_remove) {
            if (amiibo_host) {
                const bool mounted = reader.state == Reader::Mounted || reader.state == Reader::Read;
                return !reader.emulation || (!mounted && !(reader.state == Reader::Seeking && figure >= 0));
            }
            return !reader.emulation || (reader.mounted < 0 && !(reader.state == Reader::Seeking && figure >= 0));
        }
        if (f == data::F_simulate) return amiibo_host != nullptr || !reader.emulation || ncatalog == 0 || reader.state == Reader::Read;
        if (f == data::F_figure || f == data::F_surprise_me) return !any;
        // the HDR adjustments and their patterns: only with HDR10 on (the mode itself never locks: SDR is always there)
        if (f == data::F_hdr_peak_nits || f == data::F_hdr_paper_white_nits || f == data::F_hdr_ui_white_nits ||
            f == data::F_hdr_calibrate)
            return hdr_status != kHdrActive;
        if (f == data::F_nextendoSignIn) return nextendo_signed_in;
        if (f == data::F_nextendoSignOut) return !nextendo_signed_in;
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
        if (edit == Edit::Keep || edit == Edit::Calibrate) {
            Rect ok = edit == Edit::Keep ? keep_geo(g).confirm() : cal_geo(g).confirm();
            Rect no = edit == Edit::Keep ? keep_geo(g).cancel() : cal_geo(g).cancel();
            fn(Target{int(Kind::Confirm) * 1000, Kind::Confirm, 0, ok});
            fn(Target{int(Kind::Cancel) * 1000, Kind::Cancel, 0, no});
            if (edit == Edit::Calibrate)
                for (int i = 0; i < 3; i++) fn(Target{int(Kind::Row) * 1000 + i, Kind::Row, i, cal_geo(g).row(i)});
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
        if (edit == Edit::Text) {
            TextGeo tg = text_geo(g);
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 10; c++)
                    fn(Target{int(Kind::Row) * 1000 + r * 10 + c, Kind::Row, r * 10 + c, tg.key(r, c)});
            for (int c = 0; c < 5; c++)
                fn(Target{int(Kind::Row) * 1000 + 40 + c, Kind::Row, 40 + c, tg.action_btn(c)});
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
            if (d.bind == data::B_none || d.type == data::Type::Action || d.type == data::Type::Read ||
                d.type == data::Type::Text || d.type == data::Type::Secret) continue;
            int v = store->load(d.bind), lo = 0, hi = d.count - 1;
            if (d.type == data::Type::Slider) lo = d.min, hi = d.max;
            val[f] = (int16_t)(v < lo ? lo : v > hi ? hi : v);
        }
        poll_hdr();
    }
    // the HDR output's state from the store (each frame while open): the effective output, a change waiting for its
    // confirmation (the dialog opens over whatever was being edited; gone - kept, reverted or timed out - it closes and
    // the mode reads again), the calibration running
    void poll_hdr() {
        if (!store) return;
        const int status = store->load(data::B_hdr_status), keep = store->load(data::B_hdr_keep);
        const bool cal = store->load(data::B_hdr_calibrate) == 1;
        const bool relayout = status != hdr_status;
        hdr_status = status, hdr_keep_s = keep;
        if (keep > 0 && edit != Edit::Keep && open_) {
            cancel_edit();
            edit = Edit::Keep, edit_f = data::F_hdrMode, gen++;
        } else if (keep <= 0 && edit == Edit::Keep) {
            end_edit();
            val[data::F_hdrMode] = (int16_t)store->load(data::B_hdr_mode);
        }
        if (cal && edit == Edit::None && open_) edit = Edit::Calibrate, edit_f = data::F_hdr_calibrate, cal_sel = 0, gen++;
        else if (!cal && edit == Edit::Calibrate) {
            end_edit();
            for (int f = data::F_hdr_peak_nits; f <= data::F_hdr_ui_white_nits; f++)
                val[f] = (int16_t)store->load(data::kFields[f].bind);
        }
        if (relayout) layout();
    }
    void open() {
        sync();
        if (mods) mods->rescan();
        amiibo_opened_figure = figure;
        poll_amiibo();
        open_ = true;
        cancel_edit();
        gen++;
        press = Press();
        pointer = false;
        idle = 0;
        trackpad.ref = false;
        trackpad.wait_lift = true;     // (the finger that opened it: not until lifted)
        stick_wait_neutral = true;  // (a stick already tilted: not until back in the dead zone)
        synced = false;
        layout();
        reveal();
        place_on_focus();
        hover = Target();
    }
    void close() {  // (the pending edit is discarded; a seeking reader gets the final choice once, if automatic)
        cancel_edit();  // (an HDR change not kept goes back; a calibration is cancelled)
        open_ = false;
        gen++;
        press = Press();
        pointer = false;
        trackpad.ref = false;
        if (amiibo_host) {
            if (figure != amiibo_opened_figure && figure >= 0 && reader.state == Reader::Seeking &&
                reader.emulation && reader.auto_touch)
                amiibo_host->touch(true);
        } else if (reader.state == Reader::Seeking && reader.auto_touch) {
            reader.touch(true);
        }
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
            int vis[1024];
            figure = visible_figures(vis, 1024) > 0 ? vis[0] : -1;
        }
        const bool amiibo_opt = data::kFields[f].page == data::T_amiibo;
        apply_reader(amiibo_opt);
        layout();
    }
    void set_figure(int i) {
        figure = i;
        apply_reader(true);
    }
    void action(int f) {
        if (locked(f)) return;
        if (const auto bind = data::kFields[f].bind; bind != data::B_none) {
            if (store) {
                store->save(bind, 1);
                sync();
            }
        } else if (f == data::F_surprise_me) {  // another of the series, when there is one
            static int vis[1024], others[1024];
            int n = visible_figures(vis, 1024), m = 0;
            for (int i = 0; i < n; i++)
                if (vis[i] != figure) others[m++] = vis[i];
            if (m) rng = rng * 1664525u + 1013904223u, set_figure(others[(rng >> 8) % m]);
        } else if (f == data::F_simulate) {
            reader.simulate();
        } else if (f == data::F_touch_remove) {
            if (amiibo_host) {
                const bool mounted = reader.state == Reader::Mounted || reader.state == Reader::Read;
                amiibo_host->touch(!mounted);
                reader.state = amiibo_host->status();
            } else {
                reader.touch(reader.mounted < 0);
            }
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
        case data::Type::Text: case data::Type::Secret:
            edit = Edit::Text, edit_f = f;
            text_secret = (d.type == data::Type::Secret);
            text_page = 0, text_row = 1, text_col = 0;
            text_buf[0] = 0, text_max = 128;
            text_load_req = f, text_committed = false, text_commit_f = -1;
            gen++;
            break;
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
                static int vis[1024];
                n = visible_figures(vis, 1024);
                for (int i = 0; i < n; i++) {
                    choice_ids[i] = vis[i];
                    if (vis[i] == figure) cur = i;
                }
            } else if (f == data::F_series && dyn_series && ndyn_series > 0) {
                n = ndyn_series < 1024 ? ndyn_series : 1024;
                for (int i = 0; i < n; i++) choice_ids[i] = i;
                cur = val[f] >= 0 && val[f] < n ? val[f] : 0;
            } else {
                n = d.count;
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
        } else if (edit == Edit::Keep) {
            if (store) store->save(data::B_hdr_keep, 1);
        } else if (edit == Edit::Calibrate) {
            if (store) store->save(data::B_hdr_calibrate, 2);
        } else if (edit == Edit::Text) {
            text_commit_f = edit_f;
            text_committed = true;
        }
        end_edit();
        if (store) sync();
    }
    void text_append(const char *s) {
        int len = (int)strlen(text_buf);
        const int lim = text_max > 0 && text_max < (int)sizeof text_buf - 1 ? text_max : (int)sizeof text_buf - 1;
        for (; *s && len < lim; s++) text_buf[len++] = *s;
        text_buf[len] = 0;
    }
    void text_backspace() {
        int len = (int)strlen(text_buf);
        if (len > 0) text_buf[len - 1] = 0;
    }
    void text_press(int r, int c) {
        if (r >= 0 && r < 4 && c >= 0 && c < 10) {
            char ch[2] = {osk_row_chars(text_page, r)[c], 0};
            text_append(ch);
        } else if (r == 4) {
            if (c == 0) text_page = (text_page + 1) % 3;
            else if (c == 1) text_append(text_buf[0] == 0 ? "http://" : " ");
            else if (c == 2) text_backspace();
            else if (c == 3) cancel_edit();
            else if (c == 4) confirm_edit();
        }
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
        const bool hdr = edit == Edit::Keep || edit == Edit::Calibrate;
        if (store && edit == Edit::Keep) store->save(data::B_hdr_keep, 0);
        if (store && edit == Edit::Calibrate) store->save(data::B_hdr_calibrate, 0);
        end_edit();
        if (hdr && store) sync();
    }
    // the calibration: one adjustment up or down a step, applied at once (the patterns follow it)
    void cal_step(int d) {
        const int f = data::F_hdr_peak_nits + cal_sel;
        const data::Field &fd = data::kFields[f];
        int v = val[f] + d * (fd.step > 1 ? fd.step : 1);
        v = v < fd.min ? fd.min : v > fd.max ? fd.max : v;
        val[f] = (int16_t)v;
        if (store) store->save(fd.bind, v);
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
        const int value = f.min + st * (int)lroundf(k * (f.max - f.min) / st);
        slider = value > f.max || k == 1 ? f.max : value;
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
            trackpad.ref = false;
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
        if (edit == Edit::Text) {
            if (down & pad::Square) { press = Press(); text_backspace(); return; }
            if (down & pad::Triangle) { press = Press(); text_page = (text_page + 1) % 3; return; }
            if (down & pad::Options) { press = Press(); confirm_edit(); return; }
        }
        if (down & pad::Dpad) {
            press = Press();
            dpad(down);
        } else if (down & (pad::L1 | pad::R1)) {
            press = Press();
            if (edit == Edit::Text) text_page = (text_page + ((down & pad::L1) ? 2 : 1)) % 3;
            else if (!editing() && ((b & pad::L1) != 0) != ((b & pad::R1) != 0)) set_tab(tab + ((down & pad::L1) ? -1 : 1));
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
            else if (edit == Edit::Text) text_press(text_row, text_col);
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
        if (hold_dir && (edit == Edit::Slider || edit == Edit::Calibrate)) {  // (a held arrow repeats after a delay)
            float before = hold_t;
            hold_t += dt;
            auto ticks = [](float t) { return t < kRepeatDelay ? 0 : 1 + (int)floorf((t - kRepeatDelay) / kRepeatEvery); };
            for (int i = ticks(before); i < ticks(hold_t); i++) edit == Edit::Slider ? slider_step(hold_dir) : cal_step(hold_dir);
        }
        if (open_) poll_hdr();
        float r = sqrtf(stick_x * stick_x + stick_y * stick_y);
        bool moved = false;
        if (stick_wait_neutral) {
            if (r <= kStickDeadZone) stick_wait_neutral = false;
        } else if (!(fingers == 1 && trackpad.ref) && r > kStickDeadZone) {  // (a finger leads: the stick adds nothing)
            float dx, dy;
            moved = pointer::stick_step(stick_x, stick_y, dt, &dx, &dy) && move(dx, dy);
        }
        if (moved || press.on || fingers > 0) idle = 0;
        else if (pointer && (idle += dt) >= kIdleHide) pointer = false;  // (the last focus stays)
        update_hover();
    }
    // the HUD (Prompt 04 §7): memory needs graph && !menuVisible, whatever the FPS counter; its clock only runs
    // while it shows (no samples while hidden)
    bool hud_memory() const { return !open_ && on(data::F_graph); }
    bool hud_fps() const { return !open_ && on(data::F_fpsCounter); }
    bool hud_frametime() const { return !open_ && on(data::F_framePlot); }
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
        stick_x = pointer::axis(rx), stick_y = pointer::axis(ry);  // (screen orientation: y 0 is up, the screen's y grows down)
    }
    void touch(const PadSample &s) {
        fingers = s.fingers;
        float dx, dy;
        if (trackpad.step(s, pointer, &dx, &dy) && move(dx, dy)) idle = 0;  // (no resolution: no trackpad)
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
            if (edit == Edit::Calibrate) { cal_sel = t.index; break; }
            if (edit == Edit::Text) { text_row = t.index / 10; text_col = t.index % 10; text_press(text_row, text_col); break; }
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
        if (fingers > 0) trackpad.wait_lift = true;
        trackpad.ref = false;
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
        if (edit == Edit::Keep) return;  // (Manter / Reverter: cross, circle, or the pointer)
        if (edit == Edit::Text) {
            if (down & pad::Up) text_row = (text_row + 4) % 5;
            else if (down & pad::Down) text_row = (text_row + 1) % 5;
            const int cols = text_row == 4 ? 5 : 10;
            if (text_col >= cols) text_col = cols - 1;
            if (down & pad::Left) text_col = (text_col + cols - 1) % cols;
            else if (down & pad::Right) text_col = (text_col + 1) % cols;
            return;
        }
        if (edit == Edit::Calibrate) {
            if (down & pad::Up) cal_sel = (cal_sel + 2) % 3;
            else if (down & pad::Down) cal_sel = (cal_sel + 1) % 3;
            int d = (down & pad::Left) ? -1 : (down & pad::Right) ? 1 : 0;
            if (d) cal_step(d), hold_dir = d, hold_t = 0;
            return;
        }
        int &f = focus[tab];
        // the Amiibo rows: left / right change the series, the figure or the toggle in place
        if (amiibo() && (down & (pad::Left | pad::Right)) && f >= 0) {
            if (locked(f)) return;
            int d = (down & pad::Left) ? -1 : 1;
            const data::Field &fd = data::kFields[f];
            if (fd.type == data::Type::Dynamic) {
                static int vis[1024];
                int n = visible_figures(vis, 1024), at = 0;
                for (int i = 0; i < n; i++) if (vis[i] == figure) at = i;
                if (n) set_figure(vis[(at + n + d) % n]);
            } else if (f == data::F_series && dyn_series && ndyn_series > 0) {
                commit(f, (val[f] + ndyn_series + d) % ndyn_series);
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
