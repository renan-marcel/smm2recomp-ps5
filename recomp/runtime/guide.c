// guide.h
#include "guide.h"

#include <pthread.h>
#include <stddef.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_viewer, g_open;
static void (*g_closed)(void *);
static void *g_arg;

void guide_set_viewer(bool there) {
    pthread_mutex_lock(&g_lock);
    g_viewer = there;
    pthread_mutex_unlock(&g_lock);
}

bool guide_open(void (*closed)(void *), void *arg) {
    pthread_mutex_lock(&g_lock);
    bool ok = g_viewer && !g_open;
    if (ok) g_open = true, g_closed = closed, g_arg = arg;
    pthread_mutex_unlock(&g_lock);
    return ok;
}

bool guide_is_open(void) {
    pthread_mutex_lock(&g_lock);
    bool open = g_open;
    pthread_mutex_unlock(&g_lock);
    return open;
}

void guide_close(void) {
    pthread_mutex_lock(&g_lock);
    void (*closed)(void *) = g_open ? g_closed : NULL;
    void *arg = g_arg;
    g_open = false, g_closed = NULL;
    pthread_mutex_unlock(&g_lock);
    if (closed) closed(arg);  // (outside the lock: it takes the kernel's)
}
