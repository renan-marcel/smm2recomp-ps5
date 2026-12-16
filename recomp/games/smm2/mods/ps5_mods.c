// The PS5 title's side of the game mods (only the title links it; the desktop's is settings.c). The PS5 menu's Mods
// tab shows the mods that work offline with nothing but the game (docs/superpowers/specs/2026-12-15-ps5-menu-mods-design.md):
// each card is a bind (runtime/settings.c settings_bind_get 12..20 -> game_mod_bind_get / _set), found by its label in
// the mod's own switch list (*_toggles, as the desktop's Mods tab shows them) and applied by the mod's *_toggles_changed,
// which writes its key to smm2mods.ini. What settings.c would give the linked mods is here, with the mods it serves
// off: no Endless, online, 100 Mario or SMM1 dump in the title (settings.c's constructor registers those overrides, so
// it isn't linked).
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
bool usermods_find(const char *rel, char *out, size_t cap);
size_t usermods_overlay(char *buf, size_t cap);

#define PS5_MOD_INI "/app0/smm2mods.ini"  // (the title's working directory isn't /app0)
#define PS5_ROMFS "/app0/extracted/romfs"

__attribute__((constructor)) static void ps5_mods_env(void) {
    setenv("RECOMP_MOD_INI", PS5_MOD_INI, 0);  // (the mods read their keys from it: smm1_extras.c, smw_goal.c ...)
}

// ---- the menu's binds: settings.h's numbering (12..20, the generator's BINDS order), each a label's start in a list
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
};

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
    const ModBind *mb = NULL;
    bool *v = find(bind, &mb);
    return v && *v;
}

void game_mod_bind_set(int bind, int value) {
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

uint8_t *smm1_sound_file(const char *name, size_t *n) {  // (no SMM1 dump in the title)
    (void)name;
    if (n) *n = 0;
    return NULL;
}

// ---- the game's own files (the mods' sounds): the player's mods first, then the extracted RomFS
static bool read_host(const char *p, RovBuf *out) {
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out->d = n > 0 ? malloc((size_t)n) : NULL;
    out->n = out->d && fread(out->d, 1, (size_t)n, f) == (size_t)n ? (size_t)n : 0;
    fclose(f);
    if (!out->n) free(out->d), out->d = NULL;
    return out->n != 0;
}

bool rov_read_game(const char *rel, RovBuf *out) {
    char p[1200];
    out->d = NULL, out->n = 0;
    if (usermods_find(rel, p, sizeof p) && read_host(p, out)) return true;
    snprintf(p, sizeof p, "%s/%s", PS5_ROMFS, rel);
    return read_host(p, out);
}

void rov_free(RovBuf *b) {
    if (!b) return;
    free(b->d);
    b->d = NULL, b->n = 0;
}

// The overlay folders the game's RomFS is opened with (runtime/mods.c): the player's enabled mods only
const char *game_romfs_overlay(void) {
    static char buf[16384];
    usermods_overlay(buf, sizeof buf);
    return buf;
}
#endif
