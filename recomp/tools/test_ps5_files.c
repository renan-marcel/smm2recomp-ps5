// Tests of runtime/platform/ps5/files.h: the modes of the folders the PS5 title makes. The umask is 0, as on the console.
//   cc -Wall -pthread -Iruntime tools/test_ps5_files.c -o /tmp/t && /tmp/t     (Linux, in a container: it makes /app0)
#include "platform/ps5/user_data.h"

#include <stdio.h>
#include <unistd.h>

static int failed;
static void mode_is(const char *path, unsigned want) {
    struct stat st;
    unsigned got = stat(path, &st) ? 0xffff : st.st_mode & 07777;
    if (got != want) failed++;
    printf("%s %s %04o (want %04o)\n", got == want ? "ok  " : "FAIL", path, got, want);
}
static void check(const char *what, int ok) {
    if (!ok) failed++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

int main(int argc, char **argv) {
    (void)argv;
    umask(0);
    (mkdir)("/app0", 0755);  // (the plain call: the title's own folder, made by the installer)
    check("a new folder", mkdir("/app0/save", 0755) == 0);
    mode_is("/app0/save", 0777);
    check("a private folder", mkdir("/app0/net", 0700) == 0);
    mode_is("/app0/net", 0700);
    (mkdir)("/app0/cache", 0755);  // (by an earlier build)
    check("one there already: EEXIST", mkdir("/app0/cache", 0755) == -1 && errno == EEXIST);
    mode_is("/app0/cache", 0777);
    check("a private one asked for again", mkdir("/app0/net", 0700) == -1 && errno == EEXIST);
    mode_is("/app0/net", 0700);
    check("the root on the way: EEXIST", mkdir("/app0", 0755) == -1 && errno == EEXIST);
    mode_is("/app0", 0755);  // (never changed)
    check("no parent: ENOENT", mkdir("/app0/none/x", 0755) == -1 && errno == ENOENT);
    // argc 1: /data is missing (a title kept to its sandbox); else it's there, with an earlier build's 0755 save folder
    if (argc > 1) {
        (mkdir)("/data", 0755), (mkdir)("/data/smm2", 0755), (mkdir)("/data/smm2/save", 0755);
        check("/data is used", ps5_user_data());
        check("its settings", !strcmp(PS5_CONFIG_PATH("smm2.ini"), "/data/smm2/config/smm2.ini"));
        check("its saves", !strcmp(PS5_USER_PATH("save"), "/data/smm2/save"));
        mode_is("/data", 0755);
        mode_is("/data/smm2/save", 0777);
        mode_is("/data/smm2/config", 0777);
        check("nothing left behind", access("/data/smm2/.smm2-write-test", F_OK) != 0);
    } else {
        check("no /data: /app0", !ps5_user_data());
        check("its settings", !strcmp(PS5_CONFIG_PATH("smm2.ini"), "/app0/smm2.ini"));
        check("its saves", !strcmp(PS5_USER_PATH("save"), "/app0/save"));
    }
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
