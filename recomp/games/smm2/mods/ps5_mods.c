// The PS5 title's side of the game mods (only the title links it; the desktop's is settings.c). The PS5 menu's Mods
// tab shows the mods that work offline with nothing but the game (docs/superpowers/specs/2026-12-15-ps5-menu-mods-design.md):
// each card is a bind (runtime/settings.c settings_bind_get 12..20 -> game_mod_bind_get / _set), found by its label in
// the mod's own switch list (*_toggles, as the desktop's Mods tab shows them) and applied by the mod's *_toggles_changed,
// which writes its key to smm2mods.ini. What settings.c would give the linked mods is here, with the mods it serves
// off: no Endless, online or 100 Mario in the title (settings.c's constructor registers those overrides, so it isn't
// linked). The SMM1 (Wii U) mods - Lanky Mario, the Mystery Mushroom costumes, the title letters - use the files made
// on the PC from the player's dump (tools/gen_smm1_mods.c) under /app0/mods-generated: the RomFS overlay serves them
// (romfs_overlay.c, ROV_SERVE_ONLY), smm1_data.c reads its cache; nothing is generated here.
#if defined(__PROSPERO__) || defined(SMM2_PS5_MODS_TEST)
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "romfs_overlay.h"

typedef struct { const char *label, *desc; bool *value; bool def; } GameModToggle;  // (runtime/game_hooks.c)
int smm1_extras_toggles(GameModToggle *out, int room);
void smm1_extras_toggles_changed(void);
int smw_goal_toggles(GameModToggle *out, int room);
void smw_goal_toggles_changed(void);
int muncher_hitbox_toggles(GameModToggle *out, int room);
void muncher_hitbox_toggles_changed(void);
int lanky_toggles(GameModToggle *out, int room);  // lanky.c
void lanky_toggles_changed(void);
bool costumes_setting(void);  // costume.c (a setting, no list: at the next start)
void costumes_set_setting(bool on);

#define PS5_MOD_INI "/app0/smm2mods.ini"  // (the title's working directory isn't /app0)

__attribute__((constructor)) static void ps5_mods_env(void) {
    setenv("RECOMP_MOD_INI", PS5_MOD_INI, 0);  // (the mods read their keys from it: smm1_extras.c, smw_goal.c ...)
}

// ---- the menu's binds: settings.h's numbering (12..20, 27..29: the generator's BINDS order), each a label's start in
// a list (or, for the costumes, the mod's own setting)
typedef struct {
    int bind;
    int (*toggles)(GameModToggle *out, int room);
    void (*changed)(void);
    const char *label;
} ModBind;
static const ModBind kBinds[] = {
    {12, smm1_extras_toggles, smm1_extras_toggles_changed, "Mid-air shell jumps"},
    {13, smm1_extras_toggles, smm1_extras_toggles_changed, "Ground pound hop"},
    {14, smm1_extras_toggles, smm1_extras_toggles_changed, "Catch while spin jumping"},
    {15, smm1_extras_toggles, smm1_extras_toggles_changed, "One-way wall ledge"},
    {16, smm1_extras_toggles, smm1_extras_toggles_changed, "Fire Flower wall climb"},
    {17, muncher_hitbox_toggles, muncher_hitbox_toggles_changed, "Muncher hit box"},
    {18, smm1_extras_toggles, smm1_extras_toggles_changed, "Overlapping pipes"},
    {19, smm1_extras_toggles, smm1_extras_toggles_changed, "Full death fanfare"},
    {20, smw_goal_toggles, smw_goal_toggles_changed, "SMW goal wipe"},
    {27, lanky_toggles, lanky_toggles_changed, "Lanky Mario"},
    {29, smm1_extras_toggles, smm1_extras_toggles_changed, "SMM1 title letters"},
};
#define B_COSTUMES 28

// The switch of a bind, from its mod's list as it is now (the list reads the mod's state): NULL when none
static bool *find(int bind, const ModBind **mb) {
    static GameModToggle list[32];
    for (size_t i = 0; i < sizeof kBinds / sizeof *kBinds; i++) {
        if (kBinds[i].bind != bind) continue;
        int n = kBinds[i].toggles(list, (int)(sizeof list / sizeof *list));
        for (int k = 0; k < n; k++)
            if (list[k].value && !strncmp(list[k].label, kBinds[i].label, strlen(kBinds[i].label))) {
                *mb = &kBinds[i];
                return list[k].value;
            }
        return NULL;
    }
    return NULL;
}

int game_mod_bind_get(int bind) {
    if (bind == B_COSTUMES) return costumes_setting();
    const ModBind *mb = NULL;
    bool *v = find(bind, &mb);
    return v && *v;
}

void game_mod_bind_set(int bind, int value) {
    if (bind == B_COSTUMES) {
        costumes_set_setting(value != 0);  // (writes costumes= to smm2mods.ini; the models at the next start)
        return;
    }
    const ModBind *mb = NULL;
    bool *v = find(bind, &mb);
    if (!v) return;
    *v = value != 0;
    mb->changed();  // (applies the list's values and writes the mod's keys)
}

// ---- what the linked mods take from settings.c on the desktop
void mod_ini_set(const char *key, const char *val) {  // replace or add one key=value line
    const char *path = getenv("RECOMP_MOD_INI") ? getenv("RECOMP_MOD_INI") : PS5_MOD_INI;
    static char lines[64][512];
    int n = 0;
    bool done = false;
    size_t kl = strlen(key);
    FILE *f = fopen(path, "r");
    if (f) {
        while (n < 64 && fgets(lines[n], sizeof lines[n], f)) {
            if (!strncmp(lines[n], key, kl) && lines[n][kl] == '=') snprintf(lines[n], sizeof lines[n], "%s=%s\n", key, val), done = true;
            n++;
        }
        fclose(f);
    }
    if (!done && n < 64) snprintf(lines[n++], sizeof lines[0], "%s=%s\n", key, val);
    if ((f = fopen(path, "w"))) {
        for (int i = 0; i < n; i++) fputs(lines[i], f);
        fclose(f);
    }
}

bool quick_retry_on(void) { return false; }  // (quick level return is an Endless / 100 Mario mod: not in the title)
void quick_retry_miss(void) {}            // (costume.c's death fanfare hook: nothing to cut short)
bool bridge_endless_course(void) { return false; }  // (lanky.c, costume.c: no Endless or 100 Mario run here)
void endless_miss_demo(void) {}           // (costume.c: no Endless here)
int mod_challenge(void) { return 0; }     // (romfs_overlay.c: no 100 Mario / Challenge Modes)
bool mod_hundred_offered(void) { return false; }  // (its stamp line: "hundred offered:0", as the PC made it)

// ---- what the game draws over its frame (runtime/game_hooks.c, drawn by runtime/ui/ps5_menu.mm once a frame): the
// SMW goal wipe's circle, else the SMM1 title letters' animations, or none (smm1/flow.c's order on the desktop, minus
// the 100 Mario flow)
void smw_goal_poll(void);
const uint8_t *smw_goal_image(int *w, int *h, int *full, uint64_t *seq);
const uint8_t *title_letters_image(int *w, int *h, int *full, uint64_t *seq);
const uint8_t *game_overlay_image(int *w, int *h, int *full, uint64_t *seq) {
    smw_goal_poll();
    const uint8_t *img = smw_goal_image(w, h, full, seq);
    return img ? img : title_letters_image(w, h, full, seq);
}
#endif
