// Which frame generator makes the in-between frames: framegen_by.h
#include "framegen_by.h"

#include <stdio.h>
#include <string.h>

static const char *const k_keys[FG_BY_COUNT] = {"builtin", "mihawkgen", "zerofg", "ffx_of", "mako"};
static const char *const k_names[FG_BY_COUNT] = {"Built-in", "MihawkGen", "ZeroFG", "FidelityFX Optical Flow", "MAKO FG"};

static bool in_range(int by) { return by >= 0 && by < FG_BY_COUNT; }

const char *fg_by_key(int by) { return k_keys[in_range(by) ? by : FG_BY_BUILTIN]; }
const char *fg_by_name(int by) { return k_names[in_range(by) ? by : FG_BY_BUILTIN]; }

int fg_by_parse(const char *key) {
    for (int i = 0; key && i < FG_BY_COUNT; i++)
        if (!strcmp(key, k_keys[i])) return i;
    return FG_BY_BUILTIN;
}

int fg_by_pick(FgByState *s, int chosen) {
    if (!in_range(chosen)) chosen = FG_BY_BUILTIN;
    if (!s->picked || chosen != s->chosen) s->reset = true;
    s->picked = true, s->chosen = chosen;
    return s->refused[chosen] ? FG_BY_BUILTIN : chosen;
}

bool fg_by_refuse(FgByState *s, int by, const char *why) {
    if (!in_range(by) || by == FG_BY_BUILTIN || s->refused[by]) return false;
    s->refused[by] = true;
    snprintf(s->why[by], sizeof s->why[by], "%s", why ? why : "");
    return true;
}

void fg_by_clear_refusals(FgByState *s) {
    memset(s->refused, 0, sizeof s->refused);
}

bool fg_by_take_reset(FgByState *s) {
    bool r = s->reset;
    s->reset = false;
    return r;
}

static int g_active = -1;
int framegen_by_active(void) { return __atomic_load_n(&g_active, __ATOMIC_RELAXED); }
void framegen_by_set_active(int by) { __atomic_store_n(&g_active, by, __ATOMIC_RELAXED); }
