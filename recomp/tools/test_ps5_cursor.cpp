// The PS5 settings preview's model (runtime/ui/ps5menu/MenuModel.hpp) on synthetic DualSense samples, without ImGui:
// docs/Menu-04/Prompt-04's acceptance - the descriptors' defaults, frame generation's visibility (values kept while
// hidden), the per-tab focus and scroll, hit tests only inside the body's clip, the scroll bar's drag (no click), the
// slider editor (a copy: confirm or cancel, held arrows, the track), toggles in place, the choice popup with L1 / R1
// blocked, the microphone meter's formula, the Amiibo reader's states and catalog rules, the HUD's conditions, the
// narrow layout - over Prompt 03's pointer rules (a click on release over the same target, the dead zone, the rate).
// From recomp/:
//   clang++ -std=c++17 -O2 -Wall -Wextra tools/test_ps5_cursor.cpp -o build/test_ps5_cursor && build/test_ps5_cursor
#include <math.h>
#include <stdio.h>

#include "../runtime/ui/ps5menu/MenuModel.hpp"

using namespace menu_ps5;

static int failures, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// a sample: buttons, the right stick, one finger at (x, y) in a 1920 x 1080 touchpad (one unit a reference unit)
static PadSample S(uint32_t b, int fingers = 0, float x = 0, float y = 0, uint8_t id = 1, uint8_t rx = 128, uint8_t ry = 128) {
    PadSample s;
    s.buttons = b, s.rx = rx, s.ry = ry, s.fingers = (uint8_t)fingers;
    s.touch[0].x = (uint16_t)x, s.touch[0].y = (uint16_t)y, s.touch[0].id = id;
    s.touch_w = 1920, s.touch_h = 1080;
    return s;
}
static void lay_tabs(Model &m) {  // (ps5_menu.mm records them as drawn)
    for (int i = 0; i < data::T_count; i++) m.tab_x[i] = 278 + i * 196.f, m.tab_w[i] = 180;
}
static Model *fresh() {
    Model *m = new Model;
    lay_tabs(*m);
    m->open();
    m->sample(S(0));  // (in sync: nothing held)
    m->advance(1 / 60.f);
    return m;
}
static void step(Model &m, uint32_t b = 0) { m.sample(S(b)); m.advance(1 / 60.f); }
static void press(Model &m, uint32_t b) { step(m, b); step(m, 0); }
static void slide(Model &m, float x, float y, float tx, float ty, uint32_t held = 0, int steps = 8, uint8_t id = 1) {
    for (int i = 0; i <= steps; i++) {
        float k = (float)i / steps;
        m.sample(S(held, 1, x + (tx - x) * k, y + (ty - y) * k, id));
        m.advance(1 / 60.f);
    }
}
static void lift(Model &m, uint32_t held = 0) { step(m, held); }
// put the pointer's tip on (x, y) by touch (from where it is)
static void point(Model &m, float x, float y) {
    float dx = x - m.px, dy = y - m.py;
    float sx = 960 - dx * 0.5f, sy = 540 - dy * 0.5f;  // (a stroke centred on the pad)
    slide(m, sx, sy, sx + dx, sy + dy);
    lift(m);
}
static void click(Model &m, uint32_t button = pad::Touch) { press(m, button); }
static Rect card_of(const Model &m, int f) { const Slot *s = m.slot_of(f); return s ? m.shown(s->card) : Rect{0, 0, 0, 0}; }
static bool shows(const Model &m, int f) { return m.slot_of(f) != nullptr; }
static int option_index(int f, const char *id) {
    for (int i = 0; i < data::kFields[f].count; i++)
        if (!strcmp(data::kFields[f].options[i].id, id)) return i;
    return -1;
}

// ---- the installed mods (ModList): folders in memory, recording what was asked
struct FakeModList : ModList {
    const char *names[8] = {"Zeta", "alpha", "Beta"};
    bool on[8] = {false, true, false};
    int n = 3, rescans = 0, sets = 0, moves = 0, last_i = -1, last_d = 0;
    bool last_on = false;
    int count() override { return n; }
    bool get(int i, char *name, size_t cap, bool *o) override {
        if (i < 0 || i >= n) return false;
        snprintf(name, cap, "%s", names[i]);
        *o = on[i];
        return true;
    }
    void set_enabled(int i, bool o) override { if (i >= 0 && i < n) on[i] = o; sets++, last_i = i, last_on = o; }
    void move(int i, int d) override {
        moves++, last_i = i, last_d = d;
        int j = i + d;
        if (i < 0 || i >= n || j < 0 || j >= n) return;
        const char *t = names[i]; names[i] = names[j], names[j] = t;
        bool b = on[i]; on[i] = on[j], on[j] = b;
    }
    void rescan() override { rescans++; }
};

// ---- the settings a field is bound to (Store): a store in memory, counting what was saved
struct FakeStore : Store {
    int v[data::B_count] = {};
    int saves = 0, last_bind = -1, last_value = -1;
    int load(data::Bind b) override { return v[b]; }
    void save(data::Bind b, int x) override { v[b] = x, saves++, last_bind = b, last_value = x; }
};
static void act(Model &m, int f) {  // (on its tab, as the player gets there: then cross)
    m.set_tab(data::kFields[f].page);
    m.activate(f);
}
static void pick(Model &m, int f, int row) {  // (the list open on f: down to row, confirmed)
    act(m, f);
    int pv = 0;
    for (int i = m.popup.cursor; i < row; i++) m.popup.handle(Command::Down, pv);
    for (int i = m.popup.cursor; i > row; i--) m.popup.handle(Command::Up, pv);
    m.confirm_edit();
}

int main() {
    // ---- the descriptors: seven tabs (Jogo, not Jogabilidade), the defaults of Prompt 04
    {
        CHECK(data::T_count == 8, "tabs %d", (int)data::T_count);
        CHECK(!strcmp(data::kStrings[data::kTabNames[data::T_game]][0], "Jogo"), "the third tab: %s", data::kStrings[data::kTabNames[2]][0]);
        CHECK(!strcmp(data::kStrings[data::kTabNames[data::T_game]][1], "Game"), "en: %s", data::kStrings[data::kTabNames[2]][1]);
        int missing = 0;
        for (int k = 0; k < data::S_count; k++) missing += !data::kStrings[k][0] || !data::kStrings[k][1];
        CHECK(missing == 0, "%d keys without a text in one language", missing);
        Model *m = fresh();
        CHECK(m->tab == 0 && m->focus[0] == data::F_output, "opens on Gráficos, output focused: %d %d", m->tab, m->focus[0]);
        CHECK(data::kFields[data::F_internal].count == 8, "8 internal presets");
        CHECK(!strcmp(data::kFields[data::F_internal].options[m->val[data::F_internal]].badge, "1280 \xc3\x97 720"),
              "Native 100%%: 1280 x 720");
        CHECK(m->val[data::F_micGain] == 45, "gain %d", m->val[data::F_micGain]);
        CHECK(!m->on(data::F_mic) && !m->on(data::F_graph) && !m->on(data::F_fpsCounter), "mic, graph, FPS off");
        CHECK(!m->locked(data::F_size) && data::kFields[data::F_size].type == data::Type::Choice && data::kFields[data::F_size].count == 5, "Tamanho do menu: 5 choices, unlocked");
        CHECK(data::kFields[data::F_multiple].count == 7 && !strcmp(data::kFields[data::F_multiple].options[0].id, "2x"), "2x..8x");
        CHECK(m->figure == 0 && !strcmp(m->catalog[0].id, "0000000000000001"), "figure: Nico");
        delete m;
    }
    // ---- frame generation: Off hides method, multiplier and limit; "to 120" (the PS5's one mode, plan
    // 2026-12-16-ps5-framegen) shows method and limit, never the multiplier (no Fixo: the game is 60 -> 120); the hidden
    // ones keep their values; a focus on a hidden field goes to the mode
    {
        Model *m = fresh();
        const int off = option_index(data::F_generation, "off"), to120 = option_index(data::F_generation, "to120");
        CHECK(off == 0 && to120 == 1 && data::kFields[data::F_generation].count == 2, "generation's modes: off, to120");
        CHECK(option_index(data::F_generation, "to60") < 0 && option_index(data::F_generation, "fixed") < 0, "no to60, no fixed");
        m->commit(data::F_generation, off);
        CHECK(!shows(*m, data::F_fgMethod) && !shows(*m, data::F_multiple) && !shows(*m, data::F_limit), "off: none");
        m->commit(data::F_generation, to120);
        CHECK(shows(*m, data::F_fgMethod) && !shows(*m, data::F_multiple) && shows(*m, data::F_limit), "to120: method, limit");
        m->commit(data::F_fgMethod, 2);
        m->focus[0] = data::F_fgMethod;
        m->commit(data::F_generation, off);
        CHECK(m->focus[0] == data::F_generation, "the hidden focus goes to the mode: %d", m->focus[0]);
        m->commit(data::F_generation, to120);
        CHECK(m->val[data::F_fgMethod] == 2, "the generator kept while hidden: %d", m->val[data::F_fgMethod]);
        delete m;
    }
    // ---- the body scrolls; the D-pad reveals the focus; each tab keeps its scroll and focus
    {
        Model *m = fresh();
        CHECK(m->max_scroll() > 0, "Gráficos is taller than its body: %.0f", m->max_scroll());
        for (int i = 0; i < 12; i++) press(*m, pad::Down);
        const Slot *s = m->slot_of(m->focus[0]);
        Rect r = m->shown(s->item), c = m->clip();
        CHECK(m->scroll[0] > 0, "scrolled: %.0f", m->scroll[0]);
        CHECK(r.y >= c.y - 0.5f && r.bottom() <= c.bottom() + 0.5f, "the focus whole in view: %.0f..%.0f in %.0f..%.0f", r.y, r.bottom(), c.y, c.bottom());
        const float kept = m->scroll[0];
        const int kept_focus = m->focus[0];
        press(*m, pad::R1);
        CHECK(m->tab == 1 && m->scroll[1] == 0, "Áudio: its own scroll");
        press(*m, pad::L1);
        CHECK(m->tab == 0 && m->scroll[0] == kept && m->focus[0] == kept_focus, "back: scroll %.0f focus %d", m->scroll[0], m->focus[0]);
        // a card scrolled out of the clip: the pointer over where it would be finds nothing of it
        const Rect out = card_of(*m, data::F_output);
        CHECK(out.bottom() < c.y || out.y < c.y, "the first card is above the clip");
        Target t = m->target_at(out.cx(), fmaxf(out.y + 5, m->g.nav.y + 20));
        CHECK(t.kind != Kind::Item || t.index != data::F_output, "no hit outside the clip");
        // D-pad up all the way: back to the top
        for (int i = 0; i < 16; i++) press(*m, pad::Up);
        CHECK(m->scroll[0] == 0 && m->focus[0] == data::F_output, "top again: %.0f %d", m->scroll[0], m->focus[0]);
        delete m;
    }
    // ---- the scroll bar: dragging its thumb scrolls, its release clicks nothing
    {
        Model *m = fresh();
        Rect th;
        CHECK(m->thumb(&th), "a thumb");
        point(*m, th.cx(), th.cy());
        CHECK(m->hover.kind == Kind::Thumb, "over the thumb: %d", (int)m->hover.kind);
        step(*m, pad::Touch);  // (held)
        m->sample(S(pad::Touch, 1, 900, 300, 7)); m->advance(1 / 60.f);
        for (int i = 1; i <= 10; i++) { m->sample(S(pad::Touch, 1, 900, 300 + i * 20.f, 7)); m->advance(1 / 60.f); }
        CHECK(m->scroll[0] > 0, "dragged: scroll %.0f", m->scroll[0]);
        const int focus = m->focus[0];
        step(*m, 0);
        CHECK(!m->editing() && m->focus[0] == focus, "the release opened nothing");
        delete m;
    }
    // ---- the slider editor: a copy, ←/→ one step, held arrows repeat, the track, cancel restores, confirm applies
    {
        Model *m = fresh();
        m->set_tab(data::T_audio);  // (Ganho do microfone: a preview slider at 45)
        m->focus[data::T_audio] = data::F_micGain;
        press(*m, pad::Cross);
        CHECK(m->edit == Model::Edit::Slider && m->edit_f == data::F_micGain, "the slider's editor");
        press(*m, pad::Right);
        CHECK(m->slider == 46 && m->val[data::F_micGain] == 45, "a copy: %d / %d", m->slider, m->val[data::F_micGain]);
        press(*m, pad::Circle);
        CHECK(!m->editing() && m->val[data::F_micGain] == 45 && m->focus[data::T_audio] == data::F_micGain, "cancelled");
        press(*m, pad::Cross);
        step(*m, pad::Right);
        for (int i = 0; i < 60; i++) { m->sample(S(pad::Right)); m->advance(1 / 60.f); }  // (held one second)
        const int held = m->slider;
        CHECK(held > 50 && held < 70, "held: %d", held);
        step(*m, 0);
        for (int i = 0; i < 30; i++) m->advance(1 / 60.f);
        CHECK(m->slider == held, "let go: stops at %d", m->slider);
        press(*m, pad::Cross);
        CHECK(m->val[data::F_micGain] == held, "confirmed: %d", m->val[data::F_micGain]);
        // the pointer: the track's left end is 0, the plus button one step up, Confirmar applies
        m->focus[data::T_audio] = data::F_micGain;
        m->reveal();  // (in view: Ganho do microfone sits low on Áudio)
        Rect c = card_of(*m, data::F_micGain);
        point(*m, c.cx(), c.cy());
        click(*m);
        CHECK(m->edit == Model::Edit::Slider, "a click opened it");
        SliderGeo sg = slider_geo(m->g);
        point(*m, sg.track().x + 1, sg.track().cy());
        click(*m);
        CHECK(m->slider == 0, "the track's start: %d", m->slider);
        point(*m, sg.plus().cx(), sg.plus().cy());
        click(*m);
        CHECK(m->slider == 1, "plus: %d", m->slider);
        point(*m, sg.confirm().cx(), sg.confirm().cy());
        click(*m);
        CHECK(!m->editing() && m->val[data::F_micGain] == 1, "Confirmar: %d", m->val[data::F_micGain]);
        delete m;
    }
    // ---- toggles switch in place; a choice goes through the popup (L1 / R1 do nothing there)
    {
        Model *m = fresh();
        m->focus[0] = data::F_profile;  // (a preview toggle: Perfil, TV -> portátil)
        press(*m, pad::Cross);
        CHECK(!m->editing() && m->val[data::F_profile] == 1, "profile flipped: %d", m->val[data::F_profile]);
        m->focus[0] = data::F_output;
        press(*m, pad::Cross);
        CHECK(m->edit == Model::Edit::Choice && m->popup.count == 3, "output's list: 2160p, 1440p, 1080p");
        press(*m, pad::R1);
        CHECK(m->tab == 0 && m->editing(), "R1 blocked in the popup");
        press(*m, pad::Down), press(*m, pad::Down);
        press(*m, pad::Cross);
        CHECK(!m->editing() && m->val[data::F_output] == 2, "1080p: %d", m->val[data::F_output]);
        // the language: en-US at once (the model's locale; the drawing reads it)
        m->set_tab(data::T_game);
        m->focus[data::T_game] = data::F_locale;
        press(*m, pad::Cross), press(*m, pad::Down), press(*m, pad::Cross);
        CHECK(m->locale() == 1, "en-US: %d", m->locale());
        delete m;
    }
    // ---- the microphone's meter: lit = clamp(round(12 * signal * gain / 100)), none while off
    {
        Model *m = fresh();
        CHECK(m->meter_lit() == 0, "mic off: dark");
        m->commit(data::F_mic, 1);
        int lo = 12, hi = 0;
        for (int i = 0; i < 120; i++) {
            m->advance(1 / 60.f);
            int n = m->meter_lit();
            lo = n < lo ? n : lo, hi = n > hi ? n : hi;
        }
        CHECK(lo >= 1 && hi <= 6 && hi > lo, "gain 45: %d..%d", lo, hi);
        m->val[data::F_micGain] = 0;
        CHECK(m->meter_lit() == 0, "gain 0: dark");
        m->val[data::F_micGain] = 100;
        hi = 0;
        for (int i = 0; i < 120; i++) { m->advance(1 / 60.f); int n = m->meter_lit(); hi = n > hi ? n : hi; }
        CHECK(hi == 12, "gain 100 reaches 12: %d", hi);
        CHECK(data::kFields[data::F_level].segments == 12 && m->locked(data::F_level), "12 cells, not a button");
        delete m;
    }
    // ---- the Amiibo reader: ready -> seeking -> mounted -> read; remove; emulation off; auto touch at the close
    {
        Model *m = fresh();
        m->set_tab(data::T_amiibo);
        CHECK(m->reader.state == Reader::Ready && m->locked(data::F_touch_remove), "ready, touch locked");
        m->action(data::F_simulate);
        CHECK(m->reader.state == Reader::Seeking && !m->locked(data::F_touch_remove), "seeking: touch free");
        m->action(data::F_touch_remove);
        CHECK(m->reader.state == Reader::Mounted && m->reader.mounted == 0, "mounted Nico");
        m->set_figure(2);
        CHECK(m->reader.mounted == 0, "a new selection leaves the mounted one");
        m->action(data::F_simulate);
        CHECK(m->reader.state == Reader::Read && m->locked(data::F_simulate), "read");
        m->action(data::F_touch_remove);
        CHECK(m->reader.state == Reader::Removed && m->reader.mounted < 0, "removed");
        m->commit(data::F_amiibo_emulation, 0);
        CHECK(m->reader.state == Reader::Inactive && m->locked(data::F_simulate) && m->locked(data::F_touch_remove), "inactive");
        m->commit(data::F_amiibo_emulation, 1);
        CHECK(m->reader.state == Reader::Ready, "on again: ready");
        // closing while seeking: the selection once, if automatic
        m->action(data::F_simulate);
        m->close();
        CHECK(m->reader.state == Reader::Mounted && m->reader.mounted == 2, "auto touch: %d %d", m->reader.state, m->reader.mounted);
        m->open();
        m->action(data::F_touch_remove);
        m->commit(data::F_touch_when_the_game_asks, 0);
        m->action(data::F_simulate);
        m->close();
        CHECK(m->reader.state == Reader::Seeking, "manual: still seeking");
        delete m;
    }
    // ---- the catalog: series filter, surprise avoiding the current figure, empty catalog, a missing ID
    {
        Model *m = fresh();
        m->set_tab(data::T_amiibo);
        m->commit(data::F_series, 2);  // (polar)
        CHECK(m->figure == 2, "polar: Pico first: %d", m->figure);
        m->commit(data::F_series, 1);  // (orbit)
        CHECK(m->figure == 0, "orbit: Nico first: %d", m->figure);
        for (int i = 0; i < 6; i++) {
            int before = m->figure;
            m->action(data::F_surprise_me);
            CHECK(m->figure != before && (m->figure == 0 || m->figure == 1), "surprise: another of orbit: %d", m->figure);
        }
        m->focus[data::T_amiibo] = data::F_figure;
        press(*m, pad::Cross);
        CHECK(m->edit == Model::Edit::Choice && m->popup.count == 2, "the figure list: the series' two");
        press(*m, pad::Circle);
        m->commit(data::F_series, 2);
        m->restore_figure("0000000000000001");
        CHECK(m->figure == 0 && m->val[data::F_series] == 0, "an ID of another series: the filter to Todas");
        m->set_catalog(nullptr, 0, "0000000000000001");
        CHECK(m->figure < 0 && m->locked(data::F_figure) && m->locked(data::F_surprise_me) && m->locked(data::F_simulate),
              "empty catalog: nothing to choose or simulate");
        m->set_catalog(data::kFigures, 3, "00000000000000ff");
        CHECK(m->figure < 0, "a missing ID: none");
        delete m;
    }
    // ---- the HUD: memory with the menu closed and the graph on (under the FPS block); its clock stops while hidden
    {
        Model *m = fresh();
        m->commit(data::F_graph, 1);
        CHECK(!m->hud_memory(), "open: no HUD");
        m->close();
        CHECK(m->hud_memory() && !m->hud_fps(), "closed: the memory");
        m->hud_advance(0.5f);
        float a[53], b[53];
        m->hud_samples(a, 53);
        m->hud_advance(0.5f);
        m->hud_samples(b, 53);
        CHECK(fabsf(a[52] - b[51]) < 1e-5f, "one sample each 500 ms");
        CHECK(a[0] > 3.9f && a[0] < 5.1f, "around 4.5 GiB: %.2f", a[0]);
        m->open();
        float t = m->hud_time;
        m->hud_advance(1);
        CHECK(m->hud_time == t, "hidden: no samples");
        m->commit(data::F_fpsCounter, 1);
        m->close();
        CHECK(m->hud_fps() && m->hud_memory(), "both");
        delete m;
    }
    // ---- the pointer over a locked control: the blocked cursor, no click; the tabs and the shoulder keys click
    {
        Model *m = fresh();
        m->set_tab(data::T_amiibo);
        Rect c = card_of(*m, data::F_touch_remove);
        point(*m, c.cx(), c.cy());
        CHECK(m->cursor() == Model::Cursor::Blocked, "locked control: blocked");
        click(*m);
        CHECK(!m->editing(), "nothing opens");
        point(*m, m->tab_x[4] + 50, m->g.tab_y + 30);
        click(*m);
        CHECK(m->tab == data::T_amiibo, "a tab's click: %d", m->tab);
        point(*m, m->g.keyR1.cx(), m->g.keyR1.cy());
        click(*m);
        CHECK(m->tab == data::T_mods, "R1's key: %d", m->tab);
        point(*m, m->g.keyL1.cx(), m->g.keyL1.cy());
        click(*m);
        CHECK(m->tab == data::T_amiibo, "L1's key: %d", m->tab);
        delete m;
    }
    // ---- Prompt 03 still: a click acts on release over the same target; off it nothing; a disconnection drops it
    {
        Model *m = fresh();
        m->focus[0] = data::F_profile;
        m->reveal();
        Rect c = card_of(*m, data::F_profile);
        point(*m, c.cx(), c.cy());
        step(*m, pad::Touch);
        CHECK(m->val[data::F_profile] == 0, "not on the press");
        step(*m, 0);
        CHECK(m->val[data::F_profile] == 1, "on the release");
        step(*m, pad::Touch);
        slide(*m, 960, 540, 960, 300, pad::Touch, 8, 9);
        step(*m, 0);
        CHECK(m->val[data::F_profile] == 1, "released off it: nothing");
        m->focus[0] = data::F_output;
        m->reveal();
        Rect u = card_of(*m, data::F_output);
        point(*m, u.cx(), u.cy());
        step(*m, pad::Touch);
        PadSample d = S(0);
        d.connected = false;
        m->sample(d);
        m->sample(S(0));
        step(*m, 0);
        CHECK(!m->editing(), "disconnected: no click");
        // the stick: nothing inside the dead zone, the same travel at 30 and 120 Hz
        Model *a = fresh(), *b = fresh();
        a->sample(S(0, 0, 0, 0, 1, 128 + 18, 128)); b->sample(S(0, 0, 0, 0, 1, 128 + 18, 128));
        for (int i = 0; i < 30; i++) a->advance(1 / 30.f);
        CHECK(!a->pointer, "dead zone");
        a->sample(S(0, 0, 0, 0, 1, 230, 128)); b->sample(S(0, 0, 0, 0, 1, 230, 128));
        float ax = a->px, bx = b->px;
        for (int i = 0; i < 6; i++) a->advance(1 / 30.f);
        for (int i = 0; i < 24; i++) b->advance(1 / 120.f);
        CHECK(fabsf((a->px - ax) - (b->px - bx)) < 1, "30 vs 120 Hz: %.1f / %.1f", a->px - ax, b->px - bx);
        delete a, delete b, delete m;
    }
    // ---- narrow: one column, the cards across the body's width
    {
        Model *m = fresh();
        m->set_view(true);
        bool one = true;
        for (int i = 0; i < m->nslots; i++)
            if (m->slots[i].f >= 0 && m->slots[i].card.x != m->g.content_x) one = false;
        CHECK(one && m->g.columns == 1, "one column");
        CHECK(m->slot_of(data::F_output)->card.w == m->g.content_w, "full width");
        for (int i = 0; i < 20; i++) press(*m, pad::Down);
        const Slot *s = m->slot_of(m->focus[0]);
        Rect r = m->shown(s->item), c = m->clip();
        CHECK(r.y >= c.y - 0.5f && r.bottom() <= c.bottom() + 0.5f, "narrow: the focus in view");
        m->set_view(false);
        CHECK(m->g.columns == 2, "wide again");
        delete m;
    }
    // ---- the settings binds (plan 2026-12-15 task 2): read at open, saved at a confirmed change, never otherwise
    {
        FakeStore st;
        st.v[data::B_volume] = 150, st.v[data::B_reverb] = 0, st.v[data::B_movie_audio] = 1;
        Model *m = new Model;
        lay_tabs(*m);
        m->store = &st;
        m->open();
        CHECK(m->val[data::F_volume] == 150 && m->val[data::F_reverb] == 0 && m->val[data::F_movieAudio] == 1,
              "read at open: volume %d reverb %d movie %d", m->val[data::F_volume], m->val[data::F_reverb], m->val[data::F_movieAudio]);
        CHECK(st.saves == 0, "opening saves nothing: %d", st.saves);
        pick(*m, data::F_gameLang, 3);
        CHECK(st.saves == 1 && st.last_bind == data::B_language && st.last_value == 3, "the list confirmed: saved once (%d, %d = %d)",
              st.saves, st.last_bind, st.last_value);
        act(*m, data::F_gameLang);
        CHECK(m->edit == Model::Edit::Choice && m->popup.count == 12, "the language list: 12");
        int pv = 0;
        m->popup.handle(Command::Down, pv);
        m->close();
        CHECK(st.saves == 1, "closed with the list open: nothing saved (%d)", st.saves);
        m->open();
        act(*m, data::F_volume);
        m->slider_step(1);
        m->cancel_edit();
        CHECK(st.saves == 1 && m->val[data::F_volume] == 150, "a slider cancelled: nothing saved (%d, %d)", st.saves, m->val[data::F_volume]);
        m->commit(data::F_speakers, 2);
        CHECK(st.saves == 1 && st.v[data::B_none] == 0, "a preview field: nothing saved (%d)", st.saves);
        act(*m, data::F_reverb);
        CHECK(st.saves == 2 && st.v[data::B_reverb] == 1, "a toggle: saved at once (%d, %d)", st.saves, st.v[data::B_reverb]);
        // out of range in the file: clamped to the field's range
        m->close();
        st.v[data::B_language] = 99, st.v[data::B_volume] = -20;
        m->open();
        CHECK(m->val[data::F_gameLang] == 11 && m->val[data::F_volume] == 0, "clamped: language %d volume %d",
              m->val[data::F_gameLang], m->val[data::F_volume]);
        // changed elsewhere while the menu was closed: the new value shows
        m->close();
        st.v[data::B_show_fps] = 1;
        m->open();
        CHECK(m->on(data::F_fpsCounter), "changed while closed: shown at open");
        // a step of 5 from off the grid: to the next multiple in its direction
        m->close();
        st.v[data::B_volume] = 103;
        m->open();
        act(*m, data::F_volume);
        m->slider_step(1);
        CHECK(m->slider == 105, "103 + a step: %d", m->slider);
        m->cancel_edit();
        act(*m, data::F_volume);
        m->slider_step(-1);
        CHECK(m->slider == 100, "103 - a step: %d", m->slider);
        m->slider_step(-1);
        CHECK(m->slider == 95, "100 - a step: %d", m->slider);
        m->confirm_edit();
        CHECK(st.v[data::B_volume] == 95, "the slider confirmed: saved %d", st.v[data::B_volume]);
        // runtime mode (store != nullptr): previewOnly fields are hidden across every tab
        m->set_tab(data::T_graphics);
        m->commit(data::F_generation, option_index(data::F_generation, "to120"));
        CHECK(!shows(*m, data::F_profile) && !shows(*m, data::F_multiple) && !shows(*m, data::F_limit),
              "runtime graphics: preview-only fields hidden");
        m->set_tab(data::T_audio);
        CHECK(!shows(*m, data::F_speakers) && !shows(*m, data::F_mic) && !shows(*m, data::F_micGain) && !shows(*m, data::F_level),
              "runtime audio: preview-only fields hidden");
        m->set_tab(data::T_amiibo);
        CHECK(!shows(*m, data::F_simulate), "runtime amiibo: preview-only simulate hidden");
        int stray_preview = 0;
        for (int t = 0; t < data::T_count; t++) {
            m->set_tab(t);
            for (int i = 0; i < m->nslots; i++) {
                int f = m->slots[i].f;
                if (f < 0) continue;
                const data::Field &d = data::kFields[f];
                bool ctrl = d.type == data::Type::Choice || d.type == data::Type::Toggle || d.type == data::Type::Slider;
                if (d.preview_only || (ctrl && d.bind == data::B_none && f != data::F_locale && d.page != data::T_amiibo))
                    stray_preview++;
            }
        }
        CHECK(stray_preview == 0, "runtime mode has 0 preview-only or unbound controls: %d", stray_preview);
        delete m;
    }
    // ---- the installed mods' list (plan docs/superpowers/plans/2026-12-15-ps5-menu-mods.md, task 3)
    {
        FakeModList ml;
        Model *m = new Model;
        lay_tabs(*m);
        m->mods = &ml;
        m->open();
        step(*m);  // (in sync: nothing held)
        CHECK(ml.rescans == 1, "the folders read again at the open: %d", ml.rescans);
        act(*m, data::F_installed);
        CHECK(m->edit == Model::Edit::Mods && m->popup.cursor == 0 && m->popup.count == 3, "the list: open, on the first");
        press(*m, pad::Down);
        press(*m, pad::Cross);
        CHECK(ml.last_i == 1 && !ml.last_on && ml.sets == 1, "cross on row 1: folder 1 off (%d, %d)", ml.last_i, ml.last_on);
        CHECK(m->edit == Model::Edit::Mods, "the list stays open after a toggle");
        press(*m, 0x8000);  // (Square: up)
        CHECK(ml.moves == 1 && ml.last_i == 1 && ml.last_d == -1 && m->popup.cursor == 0, "square: moved up, the cursor follows (%d)",
              m->popup.cursor);
        CHECK(!strcmp(ml.names[0], "alpha"), "alpha first now: %s", ml.names[0]);
        press(*m, 0x8000);
        CHECK(ml.moves == 1, "square on the first: nothing (%d)", ml.moves);
        press(*m, pad::Down), press(*m, pad::Down);
        press(*m, 0x1000);  // (Triangle: down)
        CHECK(ml.moves == 1 && m->popup.cursor == 2, "triangle on the last: nothing (%d, row %d)", ml.moves, m->popup.cursor);
        press(*m, pad::Up);
        press(*m, 0x1000);
        CHECK(ml.moves == 2 && ml.last_i == 1 && ml.last_d == 1 && m->popup.cursor == 2, "triangle: moved down, followed");
        press(*m, pad::Circle);
        CHECK(m->edit == Model::Edit::None, "circle closes the list");

        // alphabetical: shown sorted, the real folder acted on, no moving
        FakeModList al;
        m->mods = &al;
        m->val[data::F_order] = 1;
        act(*m, data::F_installed);
        int rows[8], n = m->mods_shown(rows, 8);
        CHECK(n == 3 && rows[0] == 1 && rows[1] == 2 && rows[2] == 0, "alpha, Beta, Zeta: %d %d %d", rows[0], rows[1], rows[2]);
        press(*m, pad::Cross);
        CHECK(al.last_i == 1 && !al.last_on, "row 0 (alpha) is folder 1: %d", al.last_i);
        press(*m, 0x8000), press(*m, pad::Down), press(*m, 0x1000);
        CHECK(al.moves == 0, "no moving in alphabetical order: %d", al.moves);
        m->close();
        CHECK(m->edit == Model::Edit::None && al.sets == 1, "closed with the list open: closed, nothing more (%d)", al.sets);

        // a folder removed while the menu was closed
        al.n = 1;
        m->val[data::F_order] = 0;
        m->open();
        step(*m);  // (in sync: nothing held)
        act(*m, data::F_installed);
        CHECK(m->edit == Model::Edit::Mods && m->popup.count == 1 && m->popup.cursor == 0, "one folder left: %d", m->popup.count);
        press(*m, pad::Down), press(*m, 0x1000), press(*m, 0x8000);
        CHECK(al.moves == 0 && m->popup.cursor == 0, "nothing out of range");
        m->cancel_edit();

        // no folders, no list
        al.n = 0;
        act(*m, data::F_installed);
        CHECK(m->edit == Model::Edit::None, "no folders: no list");
        m->mods = nullptr;
        act(*m, data::F_installed);
        CHECK(m->edit == Model::Edit::None, "no ModList: no list");
        delete m;
    }
    printf("%s: %d checks, %d failed\n", failures ? "FAILED" : "all passed", checks, failures);
    return failures ? 1 : 0;
}
