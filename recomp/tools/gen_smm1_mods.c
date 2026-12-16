// The SMM1 (Wii U) mods' files for the PS5 title, made on the PC from the player's own dump (the PS5 only serves them:
// games/smm2/mods/romfs_overlay.c ROV_SERVE_ONLY, smm1/smm1_data.c, smm1/costume_index.c). The same generators the
// desktop game runs at its first start, run here once per state the PS5 can be in:
//   <out>/mods-generated/romfs-costumes/, romfs-lanky/, romfs-costumes-lanky/  the RomFS overlay (Pack/M1_Model.pack
//                                       and the costumes' appeal frames), each with its stamp (romfs-<variant>.id)
//   <out>/mods-generated/smm1-ui-v6/    the SMM1 cache: fonts, messages, the costumes' sounds, the layouts
//   <out>/mods-generated/costumes.txt   the costumes' names, one a line
// Nothing of the dump or of the game goes anywhere but <out>: the owner sends the folder to their console
// (ps5/deploy_files.py <out>/mods-generated=mods-generated). Linux / WSL (it forks).
//   make HOSTCC_TEST=clang build/gen_smm1_mods
//   build/gen_smm1_mods --dump <SMM1 dump folder> --romfs <SMM2's extracted romfs> --out <folder>
#define _GNU_SOURCE
#include <errno.h>
#include <ftw.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

const char *game_romfs_overlay(void);   // games/smm2/mods/romfs_overlay.c (generates at its first call)
bool smm1_data_open(void);              // games/smm2/mods/smm1/smm1_data.c (makes the cache)
void costume_list(void);                // games/smm2/mods/smm1/costume_gen.c (the dump's costumes)
int costume_count(void);                // games/smm2/mods/smm1/costume_index.c
const char *costume_res(int i);

// ---- what the generators ask of the game and of the mods: the state of the variant being made
static bool g_costumes, g_lanky;
bool costumes_on(void) { return g_costumes; }
bool lanky_on(void) { return g_lanky; }
int costume_item_form(void) { return 6; }  // (the Big Mushroom: smm2mods.ini's default; the PS5 has no other)
bool mod_hundred_offered(void) { return false; }
int mod_challenge(void) { return 0; }
// the player's own mods: none (the PS5's are its own; the stamp check leaves them aside)
bool usermods_find(const char *rel, char *out, size_t cap) { (void)rel, (void)out, (void)cap; return false; }
size_t usermods_overlay(char *buf, size_t cap) { if (cap) buf[0] = 0; return 0; }
void usermods_identity(char *buf, size_t cap) { if (cap) buf[0] = 0; }
const char *g_romfs_dir;
void rt_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vfprintf(stderr, fmt, a);
    va_end(a);
}
static int rm_one(const char *p, const struct stat *st, int flag, struct FTW *f) {
    (void)st, (void)flag, (void)f;
    return remove(p);
}
bool plat_remove_tree(const char *dir) {
    struct stat st;
    if (stat(dir, &st)) return true;
    return nftw(dir, rm_one, 16, FTW_DEPTH | FTW_PHYS) == 0;
}

static bool mkdirs(const char *path) {
    char p[4096];
    snprintf(p, sizeof p, "%s", path);
    for (char *s = p + 1; *s; s++)
        if (*s == '/') {
            *s = 0;
            if (mkdir(p, 0755) && errno != EEXIST) return false;
            *s = '/';
        }
    return !mkdir(p, 0755) || errno == EEXIST;
}

static uint64_t g_sum;
static int g_files;
static int add_size(const char *p, const struct stat *st, int flag, struct FTW *f) {
    (void)p, (void)f;
    if (flag == FTW_F) g_sum += (uint64_t)st->st_size, g_files++;
    return 0;
}
static uint64_t tree_size(const char *dir, int *files) {
    g_sum = 0, g_files = 0;
    nftw(dir, add_size, 16, FTW_PHYS);
    *files = g_files;
    return g_sum;
}

// one variant, in a child (the overlay generates once a process): its folder and stamp moved into out
static bool make_variant(const char *work, const char *gen, const char *name, bool costumes, bool lanky) {
    char dir[4096];
    snprintf(dir, sizeof dir, "%s/%s", work, name);
    plat_remove_tree(dir);
    if (!mkdirs(dir)) return false;
    pid_t pid = fork();
    if (pid == 0) {
        g_costumes = costumes, g_lanky = lanky;
        if (chdir(dir)) _exit(2);
        game_romfs_overlay();
        struct stat st;
        _exit(stat("mods-generated/romfs.id", &st) ? 1 : 0);  // (written only when every generator succeeded)
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status)) {
        fprintf(stderr, "gen_smm1_mods: the %s variant failed (above)\n", name);
        return false;
    }
    char from[4200], to[4200];
    snprintf(from, sizeof from, "%s/mods-generated/romfs", dir);
    snprintf(to, sizeof to, "%s/romfs-%s", gen, name);
    plat_remove_tree(to);
    if (rename(from, to)) return false;
    snprintf(from, sizeof from, "%s/mods-generated/romfs.id", dir);
    snprintf(to, sizeof to, "%s/romfs-%s.id", gen, name);
    return !rename(from, to);
}

static void usage(void) {
    fprintf(stderr, "usage: gen_smm1_mods --dump <SMM1 dump folder> --romfs <SMM2 extracted romfs> --out <folder>\n");
}

int main(int argc, char **argv) {
    const char *dump = NULL, *romfs = NULL, *out = NULL;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--dump")) dump = argv[i + 1];
        else if (!strcmp(argv[i], "--romfs")) romfs = argv[i + 1];
        else if (!strcmp(argv[i], "--out")) out = argv[i + 1];
        else return usage(), 2;
    }
    if (!dump || !romfs || !out) return usage(), 2;
    if (!mkdirs(out)) return fprintf(stderr, "gen_smm1_mods: cannot make %s\n", out), 1;
    char d[4096], r[4096], o[4096];
    if (!realpath(dump, d) || !realpath(romfs, r) || !realpath(out, o))
        return fprintf(stderr, "gen_smm1_mods: a folder is missing (%s)\n", strerror(errno)), 1;
    setenv("RECOMP_SMM1_DUMP", d, 1);
    g_romfs_dir = r;
    char gen[4200], work[4200];
    snprintf(gen, sizeof gen, "%s/mods-generated", o);
    snprintf(work, sizeof work, "%s/.work", o);
    if (!mkdirs(gen) || !mkdirs(work)) return 1;

    bool ok = make_variant(work, gen, "costumes", true, false) && make_variant(work, gen, "lanky", false, true) &&
              make_variant(work, gen, "costumes-lanky", true, true);
    plat_remove_tree(work);
    if (!ok) return 1;

    if (chdir(o)) return 1;  // (the cache goes to mods-generated/smm1-ui-v6 here)
    g_costumes = true;
    if (!smm1_data_open()) return fprintf(stderr, "gen_smm1_mods: the SMM1 cache could not be made\n"), 1;
    costume_list();
    FILE *f = fopen("mods-generated/costumes.txt", "w");
    if (!f) return 1;
    for (int i = 0; i < costume_count(); i++) fprintf(f, "%s\n", costume_res(i));
    fclose(f);

    uint64_t total = 0;
    int files;
    static const char *parts[] = {"romfs-costumes", "romfs-lanky", "romfs-costumes-lanky", "smm1-ui-v6"};
    for (int i = 0; i < 4; i++) {
        char p[4300];
        snprintf(p, sizeof p, "%s/%s", gen, parts[i]);
        uint64_t n = tree_size(p, &files);
        total += n;
        printf("%s: %d files, %.1f MB\n", parts[i], files, n / 1048576.0);
    }
    printf("costumes: %d\n", costume_count());
    printf("total: %.1f MB\n", total / 1048576.0);
    return costume_count() > 0 ? 0 : 1;
}
