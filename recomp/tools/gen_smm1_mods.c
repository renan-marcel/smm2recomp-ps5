// The SMM1 (Wii U) mods' files for the PS5 title, made on the PC from the player's own dump (the PS5 only serves them:
// games/smm2/mods/romfs_overlay.c ROV_SERVE_ONLY, smm1/smm1_data.c, smm1/costume_index.c). The same generators the
// desktop game runs at its first start, run here once per state the PS5 can be in:
//   <out>/mods-generated/romfs-costumes/, romfs-lanky/, romfs-costumes-lanky/  the RomFS overlay (Pack/M1_Model.pack
//                                       and the costumes' appeal frames), each with its stamp (romfs-<variant>.id)
//   <out>/mods-generated/smm1-ui-v6/    the SMM1 cache: fonts, messages, the costumes' sounds, the layouts
//   <out>/mods-generated/costumes.txt   the costumes' names, one a line
// Nothing of the dump or of the game goes anywhere but <out>: the owner sends the folder to their console
// (ps5/deploy_files.py <out>/mods-generated=mods-generated). Linux, WSL or Windows (ps5/windows/build.py runs it there).
//   make HOSTCC_TEST=clang build/gen_smm1_mods
//   build/gen_smm1_mods --dump <SMM1 dump folder> --romfs <SMM2's extracted romfs> --out <folder>
//   build/gen_smm1_mods --id            (what sources it was made of: ps5/windows/make_smm1_tool.sh)
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <sys/wait.h>
#endif

#include "platform.h"  // plat_remove_tree; Windows: mkdir with a mode, realpath, setenv

#ifndef SOURCES_ID
#define SOURCES_ID "unknown"
#endif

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
// Every file under dir (then the folders themselves): summed, or removed. Links are not followed where there are any.
static bool walk(const char *dir, bool del, uint64_t *sum, int *files) {
    DIR *d = opendir(dir);
    if (!d) return false;
    bool ok = true;
    for (struct dirent *e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[4400];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
#ifdef _WIN32
        DWORD a = GetFileAttributesA(p);
        bool link = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
        if (stat(p, &st)) { ok = false; continue; }
#else
        if (lstat(p, &st)) { ok = false; continue; }
        bool link = S_ISLNK(st.st_mode);
#endif
        if (S_ISDIR(st.st_mode) && !link) ok = walk(p, del, sum, files) && ok;
        else if (del) ok = !(S_ISDIR(st.st_mode) ? rmdir(p) : remove(p)) && ok;
        else *sum += (uint64_t)st.st_size, ++*files;
    }
    closedir(d);
    return (!del || !rmdir(dir)) && ok;
}
bool plat_remove_tree(const char *dir) {
    struct stat st;
    return stat(dir, &st) || walk(dir, true, NULL, NULL);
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

static const struct { const char *name; bool costumes, lanky; } variants[] = {
    {"costumes", true, false}, {"lanky", false, true}, {"costumes-lanky", true, true}};

// The generation itself, in a process of its own (the overlay generates once a process), in the current folder
static int generate_variant(int i) {
    g_costumes = variants[i].costumes, g_lanky = variants[i].lanky;
    game_romfs_overlay();
    struct stat st;
    return stat("mods-generated/romfs.id", &st) ? 1 : 0;  // (written only when every generator succeeded)
}

#define VARIANT_ENV "GEN_SMM1_VARIANT"
#define ROMFS_ENV "GEN_SMM1_ROMFS"
static int run_variant(const char *dir, int i) {
#ifdef _WIN32
    // no fork: this program again, told by its environment what to make (paths in a command line would need quoting)
    static char exe[4096], back[4096], n[2] = "0";
    if (!GetModuleFileNameA(NULL, exe, sizeof exe) || !getcwd(back, sizeof back) || chdir(dir)) return 2;
    n[0] = (char)('0' + i);
    setenv(VARIANT_ENV, n, 1), setenv(ROMFS_ENV, g_romfs_dir, 1);
    intptr_t r = _spawnl(_P_WAIT, exe, "gen_smm1_mods", NULL);
    unsetenv(VARIANT_ENV);
    return chdir(back) || r ? 1 : 0;
#else
    pid_t pid = fork();
    if (pid == 0) _exit(chdir(dir) ? 2 : generate_variant(i));
    int status = 0;
    waitpid(pid, &status, 0);
    return pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status);
#endif
}

// one variant: its folder and stamp moved into gen
static bool make_variant(const char *work, const char *gen, int i) {
    const char *name = variants[i].name;
    char dir[4300], from[4400], to[4400];
    snprintf(dir, sizeof dir, "%s/%s", work, name);
    plat_remove_tree(dir);
    if (!mkdirs(dir)) return false;
    if (run_variant(dir, i)) return fprintf(stderr, "gen_smm1_mods: the %s variant failed (above)\n", name), false;
    snprintf(from, sizeof from, "%s/mods-generated/romfs", dir);
    snprintf(to, sizeof to, "%s/romfs-%s", gen, name);
    plat_remove_tree(to);
    if (rename(from, to)) return fprintf(stderr, "gen_smm1_mods: %s: %s\n", to, strerror(errno)), false;
    snprintf(from, sizeof from, "%s/mods-generated/romfs.id", dir);
    snprintf(to, sizeof to, "%s/romfs-%s.id", gen, name);
    remove(to);
    return !rename(from, to);
}

static void usage(void) {
    fprintf(stderr, "usage: gen_smm1_mods --dump <SMM1 dump folder> --romfs <SMM2 extracted romfs> --out <folder>\n");
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--id")) return puts(SOURCES_ID), 0;
#ifdef _WIN32
    if (getenv(VARIANT_ENV)) return g_romfs_dir = getenv(ROMFS_ENV), generate_variant((getenv(VARIANT_ENV)[0] - '0') % 3);
#endif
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
    setenv("RECOMP_SMM1_DUMP", d, 1);  // (the variants' processes get it too)
    g_romfs_dir = r;
    char gen[4200], work[4200];
    snprintf(gen, sizeof gen, "%s/mods-generated", o);
    snprintf(work, sizeof work, "%s/.work", o);
    if (!mkdirs(gen) || !mkdirs(work)) return 1;

    bool ok = true;
    for (int i = 0; i < 3 && ok; i++) {
        ok = make_variant(work, gen, i);
#ifdef _WIN32  // (an antivirus with a new file open makes a rename fail: once more)
        if (!ok) Sleep(2000), ok = make_variant(work, gen, i);
#endif
    }
    plat_remove_tree(work);
    if (!ok) return 1;

    if (chdir(o)) return 1;  // (the cache goes to mods-generated/smm1-ui-v6 here)
    g_costumes = true;
    if (!smm1_data_open()) return fprintf(stderr, "gen_smm1_mods: the SMM1 cache could not be made\n"), 1;
    costume_list();
    FILE *f = fopen("mods-generated/costumes.txt", "wb");
    if (!f) return 1;
    for (int i = 0; i < costume_count(); i++) fprintf(f, "%s\n", costume_res(i));
    fclose(f);

    uint64_t total = 0;
    static const char *parts[] = {"romfs-costumes", "romfs-lanky", "romfs-costumes-lanky", "smm1-ui-v6"};
    for (int i = 0; i < 4; i++) {
        char p[4300];
        snprintf(p, sizeof p, "%s/%s", gen, parts[i]);
        uint64_t n = 0;
        int files = 0;
        walk(p, false, &n, &files);
        total += n;
        printf("%s: %d files, %.1f MB\n", parts[i], files, n / 1048576.0);
    }
    printf("costumes: %d\n", costume_count());
    printf("total: %.1f MB\n", total / 1048576.0);
    return costume_count() > 0 ? 0 : 1;
}
