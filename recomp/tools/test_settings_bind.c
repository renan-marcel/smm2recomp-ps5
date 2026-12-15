// Tests of runtime/settings.c's menu bridge (settings_bind_get / _set): the settings' own binds, mods_order kept in the
// file, the mod binds forwarded to the game (plan docs/superpowers/plans/2026-12-15-ps5-menu-mods.md, task 2).
// Built and run in WSL by the plan's t.sh (runtime/rt.h needs pthreads):
//   clang -std=gnu11 -w -Iruntime tools/test_settings_bind.c runtime/settings.c -lm -o /tmp/test_settings_bind
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "input_bind.h"
#include "platform.h"
#include "settings.h"

// ---- what settings.c needs from the rest of the runtime
const char *const g_tunic_colours[N_TUNIC_COLOURS] = {0};
const char *const g_heart_colours[N_HEART_COLOURS] = {0};
bool bind_settings_load(const char *key, const char *val) { (void)key, (void)val; return false; }
void bind_settings_save(FILE *f) { (void)f; }
uint64_t plat_memory_used(uint64_t *left) { if (left) *left = 0; return 0; }
void rt_log(const char *fmt, ...) { (void)fmt; }

// ---- the game's side of the mod binds (games/smm2/mods/ps5_mods.c in the PS5 title)
static int g_get_bind, g_set_bind = -1, g_set_v = -1, g_sets;
int game_mod_bind_get(int bind) { g_get_bind = bind; return 40 + bind; }
void game_mod_bind_set(int bind, int v) { g_set_bind = bind, g_set_v = v, g_sets++; }

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static long file_size(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fclose(f);
    return n;
}
static int file_has(const char *p, const char *line) {
    FILE *f = fopen(p, "r");
    char l[512];
    int found = 0;
    while (f && fgets(l, sizeof l, f)) found |= !strncmp(l, line, strlen(line));
    if (f) fclose(f);
    return found;
}

int settings_bind_get(int bind);
void settings_bind_set(int bind, int v);

int main(void) {
    static char path[] = "/tmp/test_settings_bind_XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return 2;
    setenv("LARECOMP_SETTINGS", path, 1);  // (never the player's file)

    settings_bind_set(11, 1);
    CHECK(settings_bind_get(11) == 1, "mods_order: %d", settings_bind_get(11));
    CHECK(file_has(path, "mods_order = 1"), "mods_order = 1 written");
    settings_bind_set(11, 7);
    CHECK(settings_bind_get(11) == 1, "mods_order clamped to 1: %d", settings_bind_get(11));
    settings_bind_set(11, 0);
    g_settings.mods_order = 1;
    settings_load();
    CHECK(g_settings.mods_order == 0, "mods_order read back: %d", g_settings.mods_order);

    long before = file_size(path);
    for (int b = 12; b <= 20; b++) {
        CHECK(settings_bind_get(b) == 40 + b && g_get_bind == b, "bind %d read from the game: %d", b, settings_bind_get(b));
        settings_bind_set(b, b & 1);
        CHECK(g_set_bind == b && g_set_v == (b & 1), "bind %d written to the game (%d = %d)", b, g_set_bind, g_set_v);
    }
    CHECK(g_sets == 9, "nine forwarded writes: %d", g_sets);
    CHECK(file_size(path) == before, "the mod binds leave smm2.ini alone (%ld -> %ld)", before, file_size(path));

    settings_bind_set(1, 105);
    CHECK(settings_bind_get(1) == 105, "volume 105 round trip: %d", settings_bind_get(1));
    before = file_size(path);
    remove(path);
    settings_bind_set(99, 1);
    CHECK(settings_bind_get(99) == 0, "an unknown bind reads 0");
    CHECK(file_size(path) == -1 && g_sets == 9, "an unknown bind writes nothing");

    remove(path);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
