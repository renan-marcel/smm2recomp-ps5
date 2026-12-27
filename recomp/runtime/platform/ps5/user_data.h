// Where the PS5 title keeps the player's files (files.h: PS5_USER_PATH, PS5_CONFIG_PATH). Included by platform/ps5.c,
// and by its host test (tools/test_ps5_files.c).
//
// /data/smm2 (save/, config/, net/, mods/) outlives the title's folder and is where the installed SMMP20001 keeps
// them. Not every console lets a title reach /data (ps5platform/elevation.h), so it is used only once a file was
// really written there; else the files stay in the title's own folder, /app0. Asked once: the answer holds for the
// whole run, so the files are never split between the two.
#pragma once
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>

#include "files.h"

static bool writable_dir(const char *path)
{
    if (mkdir(path, 0777) != 0 && errno != EEXIST) return false;
    char probe[256];
    snprintf(probe, sizeof probe, "%s/.smm2-write-test", path);
    int fd = open(probe, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return false;
    bool ok = write(fd, "ok", 2) == 2;
    close(fd);
    unlink(probe);
    return ok;
}

static bool g_user_data;
static void find_user_data(void)
{
    static const char *const dirs[] = {PS5_USER_DATA, PS5_USER_DATA "/config", PS5_USER_DATA "/save", PS5_USER_DATA "/mods"};
    bool ok = true;
    for (unsigned i = 0; ok && i < sizeof dirs / sizeof *dirs; i++) ok = writable_dir(dirs[i]);
    g_user_data = ok;
}

int ps5_user_data(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, find_user_data);
    return g_user_data;
}
