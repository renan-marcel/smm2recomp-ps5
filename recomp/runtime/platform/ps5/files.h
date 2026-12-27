// The PS5 title's folders, readable and writable by everyone (the Makefile includes this before every runtime source).
//
// The console's kernel applies the mode a program asks for as it is (no umask: ps5platform/libc.h), so the runtime's
// usual mkdir(path, 0755) left folders only their owner can write: seen on the console as cache/ and save/save_0 at
// 0755 beside the 0777 the FTP server gives. Here a folder asked for as a shared one (any group / other bit in its
// mode) is made 0777, and one an earlier build made is opened up the next time it is asked for. A private one (0700:
// net/, the online account's keys) stays private.
#pragma once
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

// The player's files: PS5_USER_PATH("mods/x") is /data/smm2/mods/x where the title can write in /data, else /app0/mods/x;
// PS5_CONFIG_PATH("smm2.ini") is /data/smm2/config/smm2.ini, else /app0/smm2.ini (platform/ps5/user_data.h decides).
#define PS5_USER_DATA "/data/smm2"
#ifdef __cplusplus
extern "C"
#endif
int ps5_user_data(void);
#define PS5_USER_PATH(name) (ps5_user_data() ? PS5_USER_DATA "/" name : "/app0/" name)
#define PS5_CONFIG_PATH(name) (ps5_user_data() ? PS5_USER_DATA "/config/" name : "/app0/" name)

// The title's own folders, never /app0, /data or /data/homebrew themselves (callers make each parent on the way too)
static inline int ps5_own_folder(const char *path) {
    static const char *const roots[] = {"/app0/", PS5_USER_DATA "/", "/data/homebrew/SMMP20001/", "/download0/"};
    for (unsigned i = 0; i < sizeof roots / sizeof *roots; i++) {
        size_t n = strlen(roots[i]);
        if (!strncmp(path, roots[i], n) && path[n]) return 1;
    }
    return 0;
}

static inline int ps5_mkdir(const char *path, mode_t mode) {
    int shared = (mode & 0077) != 0;
    if (mkdir(path, shared ? 0777 : mode) == 0) {
        if (shared) (void)chmod(path, 0777);
        return 0;
    }
    int error = errno;
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        error = EEXIST;  // (whatever the sandbox answers for a folder that is there, such as /app0)
        if (shared && (st.st_mode & 0777) != 0777 && ps5_own_folder(path)) (void)chmod(path, 0777);
    }
    errno = error;
    return -1;
}
#define mkdir(path, mode) ps5_mkdir(path, mode)
