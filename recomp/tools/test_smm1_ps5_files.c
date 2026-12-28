// The PS5 title's side of the SMM1 (Wii U) mods' files, made on the PC (tools/gen_smm1_mods.c) and only served there:
// the RomFS overlay serving one of the generated variants when its stamp matches the mods' state and the generators
// (games/smm2/mods/romfs_overlay.c with ROV_SERVE_ONLY), and the costume list read from costumes.txt
// (games/smm2/mods/smm1/costume_index.c). No game files. Built and run in WSL (it forks):
//   clang -std=gnu11 -w -DROV_SERVE_ONLY -Iruntime -Igames/smm2/mods tools/test_smm1_ps5_files.c \
//       games/smm2/mods/romfs_overlay.c games/smm2/mods/relabel.c games/smm2/mods/smm1/costume_index.c -o /tmp/t && /tmp/t
// (relabel.c: the title links it, and gen_smm1_mods does not: its generator must not count in the stamp)
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "romfs_overlay.h"

bool rov_identity_serves(const char *text, char *why, size_t cap);
const char *rov_variant(void);
const char *game_romfs_overlay(void);
const char *rov_not_served(void);
int costume_count(void);
const char *costume_res(int i);
int costume_list_from_index(const char *path);

// ---- what the overlay asks of the game and the mods, faked
static bool f_costumes = true, f_lanky = true;
static int f_item = 6;
bool costumes_on(void) { return f_costumes; }
bool lanky_on(void) { return f_lanky; }
int costume_item_form(void) { return f_item; }
static bool f_hundred;
bool mod_hundred_offered(void) { return f_hundred; }
int mod_challenge(void) { return f_hundred; }
bool usermods_find(const char *rel, char *out, size_t cap) { (void)rel, (void)out, (void)cap; return false; }
size_t usermods_overlay(char *buf, size_t cap) { if (cap) buf[0] = 0; return 0; }
void usermods_identity(char *buf, size_t cap) { if (cap) buf[0] = 0; }
bool plat_remove_tree(const char *dir) { (void)dir; return true; }
uint8_t *lyt_yaz0(const uint8_t *d, size_t n, size_t *out) { (void)d, (void)n, (void)out; return NULL; }
const char *g_romfs_dir = "/nonexistent";
static char g_log[4096];
void rt_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    size_t l = strlen(g_log);
    vsnprintf(g_log + l, sizeof g_log - l, fmt, a);
    va_end(a);
}
static int g_gen_runs;
static bool gen(void) { return ++g_gen_runs > 0; }

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (f) fputs(text, f), fclose(f);
}

// in a child: the overlay list as the game opens its RomFS (pthread_once: once a process); 1 if it holds want
static int overlay_has_in_child(const char *want) {
    pid_t pid = fork();
    if (pid == 0) {
        const char *o = game_romfs_overlay();
        printf("%s", g_log);
        bool served = o && strstr(o, want);
        if (served == (rov_not_served()[0] != 0)) _exit(9);  // (the reason, and only when it is not served)
        _exit(served ? 1 : 0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static const char *const kBoth =
    "hundred offered:0\ncostumes on:1\nlanky on:1\ncostumes:4\nlanky:1\nplayer mods:\nsomething\n";

int main(void) {
    rov_register("costumes", 4, gen);
    rov_register("lanky", 1, gen);
    char why[256];

    // ---- the stamp: every line the mods' state and the generators give, whole lines; the player's mods aside
    CHECK(rov_identity_serves(kBoth, why, sizeof why), "costumes + lanky, both generators: served (%s)", why);
    CHECK(!rov_identity_serves("hundred offered:0\ncostumes on:1\nlanky on:1\ncostumes:4\n", why, sizeof why) &&
          strstr(why, "lanky:1"), "lanky:1 missing: not served (%s)", why);
    CHECK(!rov_identity_serves("hundred offered:0\ncostumes on:1\nlanky on:1\ncostumes:3\nlanky:1\n", why, sizeof why) &&
          strstr(why, "costumes:4"), "another costumes version: not served (%s)", why);
    CHECK(!rov_identity_serves("hundred offered:0\ncostumes on:1\nlanky on:1\ncostumes:40\nlanky:1\n", why, sizeof why),
          "costumes:40 is no costumes:4 (whole lines)");
    CHECK(!rov_identity_serves("", why, sizeof why) && !rov_identity_serves(NULL, why, sizeof why) && why[0],
          "no stamp: not served (%s)", why);
    f_hundred = true;  // (100 Mario changes only texts, which nothing makes for the title: the same models serve)
    CHECK(rov_identity_serves(kBoth, why, sizeof why), "100 Mario offered: still served (%s)", why);
    f_hundred = false;
    f_lanky = false;
    CHECK(!rov_identity_serves(kBoth, why, sizeof why), "lanky off: the both variant is not this state");
    CHECK(rov_identity_serves("hundred offered:0\ncostumes on:1\ncostumes:4\nlanky:1\n", why, sizeof why),
          "costumes alone: served (%s)", why);
    f_item = 1;
    CHECK(!rov_identity_serves("hundred offered:0\ncostumes on:1\ncostumes:4\nlanky:1\n", why, sizeof why) &&
          strstr(why, "costume item:super"), "the Super Mushroom item asked: another generation (%s)", why);
    f_item = 6;

    // ---- the variant: which of the generated folders the mods' state wants
    f_costumes = true, f_lanky = true;
    CHECK(rov_variant() && !strcmp(rov_variant(), "costumes-lanky"), "both: costumes-lanky");
    f_lanky = false;
    CHECK(rov_variant() && !strcmp(rov_variant(), "costumes"), "costumes alone");
    f_costumes = false, f_lanky = true;
    CHECK(rov_variant() && !strcmp(rov_variant(), "lanky"), "lanky alone");
    f_lanky = false;
    CHECK(rov_variant() == NULL, "neither: none");

    // ---- serving: the folder when its stamp matches, else nothing (and the reason in the log); never a generation
    char dir[] = "/tmp/test_smm1_ps5_XXXXXX";
    if (!mkdtemp(dir) || chdir(dir)) return 2;
    mkdir("mods-generated", 0755);
    f_costumes = true, f_lanky = true;
    CHECK(overlay_has_in_child("mods-generated") == 0, "no generated folder: no overlay, the game's own files");
    mkdir("mods-generated/romfs-costumes-lanky", 0755);
    write_text("mods-generated/romfs-costumes-lanky.id", "hundred offered:0\ncostumes on:1\nlanky on:1\ncostumes:3\nlanky:1\n");
    CHECK(overlay_has_in_child("mods-generated") == 0, "a stale stamp: no overlay");
    write_text("mods-generated/romfs-costumes-lanky.id", kBoth);
    CHECK(overlay_has_in_child("mods-generated/romfs-costumes-lanky\n") == 1, "a matching stamp: the folder served");
    f_hundred = true;
    CHECK(overlay_has_in_child("mods-generated/romfs-costumes-lanky\n") == 1, "100 Mario offered: the folder served");
    f_hundred = false;
    f_lanky = false;
    CHECK(overlay_has_in_child("mods-generated") == 0, "costumes alone, only the both variant there: no overlay");
    CHECK(g_gen_runs == 0, "nothing generated (%d)", g_gen_runs);

    // ---- the costumes' list from costumes.txt: one name a line, blank lines and \r skipped
    write_text("costumes.txt", "Mario_Lui\n\nSamus\r\n");
    CHECK(costume_list_from_index("costumes.txt") == 2 && costume_count() == 2, "two costumes (%d)", costume_count());
    CHECK(costume_res(0) && !strcmp(costume_res(0), "Mario_Lui") && costume_res(1) && !strcmp(costume_res(1), "Samus"),
          "in order, \\r gone");
    CHECK(costume_res(2) == NULL && costume_res(-1) == NULL, "past the ends: none");
    CHECK(costume_list_from_index("missing.txt") == 0 && costume_count() == 2, "a missing index: nothing read, the list kept");

    remove("costumes.txt");
    remove("mods-generated/romfs-costumes-lanky.id");
    rmdir("mods-generated/romfs-costumes-lanky");
    rmdir("mods-generated");
    if (chdir("/tmp") == 0) rmdir(dir);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
