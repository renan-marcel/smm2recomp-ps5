// Tests of games/smm2/mods/ps5_mods.c, the PS5 title's side of the game mods: the menu's mod binds found by label in
// each mod's own switch list, mod_ini_set, the "mod off" answers (plan docs/superpowers/plans/2026-12-15-ps5-menu-mods.md,
// task 4). Built and run in WSL by the plan's t.sh:
//   clang -std=gnu11 -w -DSMM2_PS5_MODS_TEST -Iruntime -Igames/smm2/mods tools/test_ps5_mods.c games/smm2/mods/ps5_mods.c
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *label, *desc; bool *value; bool def; } GameModToggle;

// ---- the mods' switch lists, as the real ones are (entries the PS5 doesn't show included)
static bool ex[9], goal = true, munch;
static int ex_changed, goal_changed, munch_changed;
static bool muncher_listed = true;
int smm1_extras_toggles(GameModToggle *out, int room) {
    static const char *labels[9] = {"Mid-air shell jumps (SMM1)", "Overlapping pipes (SMM1)", "SMM1 course card (100 Mario)",
                                    "Ground pound hop (SMM1)", "Catch while spin jumping (SMM1)",
                                    "Full death fanfare in pits (SMM1)", "One-way wall ledge (SMM1)",
                                    "Fire Flower wall climb (SMM1)", "SMM1 title letters"};
    int n = 0;
    for (int i = 0; i < 9 && n < room; i++) out[n++] = (GameModToggle){labels[i], "", &ex[i], false};
    return n;
}
void smm1_extras_toggles_changed(void) { ex_changed++; }
int smw_goal_toggles(GameModToggle *out, int room) {
    if (room < 1) return 0;
    out[0] = (GameModToggle){"SMW goal wipe", "", &goal, true};
    return 1;
}
void smw_goal_toggles_changed(void) { goal_changed++; }
int muncher_hitbox_toggles(GameModToggle *out, int room) {
    if (!muncher_listed || room < 1) return 0;
    out[0] = (GameModToggle){"Muncher hit box (SMM1)", "", &munch, false};
    return 1;
}
void muncher_hitbox_toggles_changed(void) { munch_changed++; }
// Lanky Mario's list (lanky.c) and the costumes' switch (costume.c: no list, a setting)
static bool lanky;
static int lanky_changed, costumes_set = -1;
int lanky_toggles(GameModToggle *out, int room) {
    if (room < 1) return 0;
    out[0] = (GameModToggle){"Lanky Mario (Weird Mushroom)", "", &lanky, false};
    return 1;
}
void lanky_toggles_changed(void) { lanky_changed++; }
bool costumes_setting(void) { return costumes_set == 1; }
void costumes_set_setting(bool on) { costumes_set = on; }
// the images over the game (smw_goal.c, title_letters/): which one shows
static int polls;
static unsigned char goal_px[4], letters_px[4];
static bool goal_img, letters_img;
void smw_goal_poll(void) { polls++; }
const unsigned char *smw_goal_image(int *w, int *h, int *full, unsigned long long *seq) {
    if (!goal_img) return NULL;
    *w = *h = 1, *full = 0, *seq = 7;
    return goal_px;
}
const unsigned char *title_letters_image(int *w, int *h, int *full, unsigned long long *seq) {
    if (!letters_img) return NULL;
    *w = *h = 1, *full = 0, *seq = 9;
    return letters_px;
}

// ---- the player's mods (runtime/usermods.h): none
bool usermods_find(const char *rel, char *out, size_t cap) { (void)rel, (void)out, (void)cap; return false; }
size_t usermods_overlay(char *buf, size_t cap) { if (cap) buf[0] = 0; return 0; }

int game_mod_bind_get(int bind);
void game_mod_bind_set(int bind, int v);
void mod_ini_set(const char *key, const char *val);
bool quick_retry_on(void);
const unsigned char *game_overlay_image(int *w, int *h, int *full, unsigned long long *seq);

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int count_lines(const char *p, const char *prefix, char *last, size_t cap) {
    FILE *f = fopen(p, "r");
    char l[256];
    int n = 0;
    while (f && fgets(l, sizeof l, f))
        if (!strncmp(l, prefix, strlen(prefix))) n++, snprintf(last, cap, "%s", l);
    if (f) fclose(f);
    return n;
}

int main(void) {
    static char ini[] = "/tmp/test_ps5_mods_XXXXXX";
    int fd = mkstemp(ini);
    if (fd < 0) return 2;
    setenv("RECOMP_MOD_INI", ini, 1);  // (never the player's file)

    CHECK(game_mod_bind_get(20) == 1, "SMW goal wipe: its default, on (%d)", game_mod_bind_get(20));
    CHECK(game_mod_bind_get(12) == 0, "shell jumps: off");
    game_mod_bind_set(12, 1);
    CHECK(ex[0] && ex_changed == 1 && goal_changed == 0, "bind 12: Mid-air shell jumps on, its mod told once (%d)", ex_changed);
    CHECK(game_mod_bind_get(12) == 1, "bind 12 reads on");
    const struct { int bind, idx; } map[] = {{13, 3}, {14, 4}, {15, 6}, {16, 7}, {18, 1}, {19, 5}};
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) {
        game_mod_bind_set(map[i].bind, 1);
        CHECK(ex[map[i].idx], "bind %d: entry %d on", map[i].bind, map[i].idx);
    }
    CHECK(!ex[2] && !ex[8], "the 100 Mario card and the title letters untouched");
    game_mod_bind_set(20, 0);
    CHECK(!goal && goal_changed == 1, "bind 20: the goal wipe off");
    game_mod_bind_set(17, 1);
    CHECK(munch && munch_changed == 1, "bind 17: the Muncher hit box on");

    muncher_listed = false;  // (a list without the entry: nothing read, nothing written)
    CHECK(game_mod_bind_get(17) == 0, "missing label: reads 0");
    game_mod_bind_set(17, 0);
    CHECK(munch_changed == 1, "missing label: nothing told");
    game_mod_bind_set(99, 1);
    CHECK(game_mod_bind_get(99) == 0 && ex_changed == 7, "an unknown bind: nothing (%d)", ex_changed);

    char last[256] = "";
    mod_ini_set("a", "1");
    mod_ini_set("b", "1");
    mod_ini_set("a", "0");
    CHECK(count_lines(ini, "a=", last, sizeof last) == 1 && !strcmp(last, "a=0\n"), "mod_ini_set: one a=0 line (%s)", last);
    CHECK(count_lines(ini, "b=", last, sizeof last) == 1, "mod_ini_set: b kept");
    CHECK(!quick_retry_on(), "quick level return: off");

    // the SMM1 (Wii U) mods' cards (plan 2026-12-16-ps5-smm1-mods, task 5): 27 Lanky Mario, 28 the costumes, 29 the
    // title letters (smm1_extras' list)
    CHECK(game_mod_bind_get(27) == 0 && game_mod_bind_get(28) == 0 && game_mod_bind_get(29) == 0, "the SMM1 mods: off");
    game_mod_bind_set(27, 1);
    CHECK(lanky && lanky_changed == 1 && game_mod_bind_get(27) == 1, "bind 27: Lanky Mario on, told once");
    game_mod_bind_set(28, 1);
    CHECK(costumes_set == 1 && game_mod_bind_get(28) == 1, "bind 28: the costumes on (%d)", costumes_set);
    game_mod_bind_set(28, 0);
    CHECK(costumes_set == 0 && game_mod_bind_get(28) == 0, "bind 28: the costumes off");
    int before = ex_changed;
    game_mod_bind_set(29, 1);
    CHECK(ex[8] && ex_changed == before + 1 && game_mod_bind_get(29) == 1, "bind 29: the title letters on");
    int w = 0, h = 0, full = 1;
    unsigned long long seq = 0;
    CHECK(game_overlay_image(&w, &h, &full, &seq) == NULL && polls == 1, "no image: none, the goal wipe polled once");
    letters_img = true;
    CHECK(game_overlay_image(&w, &h, &full, &seq) == letters_px && seq == 9, "the title letters' image");
    goal_img = true;
    CHECK(game_overlay_image(&w, &h, &full, &seq) == goal_px && seq == 7 && polls == 3, "the goal wipe's circle first");

    remove(ini);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
