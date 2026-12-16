// Which frame generator makes the in-between frames (runtime/nvn/framegen.h; the PS5 menu's "Gerador" card, smm2.ini
// frame_gen_by): the built-in one (vulkan/exec.c vk_framegen_encode) or an external one (vulkan/fg_ext.h). The chosen
// one is tried; one that cannot run (no files, a failed context, a missing driver feature) is refused with its reason
// and the built-in one makes the frames until the refusals are cleared (a new size). Plain C, tested on the host
// (tools/test_framegen_by.c).
#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { FG_BY_BUILTIN, FG_BY_MIHAWKGEN, FG_BY_ZEROFG, FG_BY_FFX_OF, FG_BY_MAKO, FG_BY_COUNT };

const char *fg_by_key(int by);     // the ini's word: "builtin" "mihawkgen" "zerofg" "ffx_of" "mako" (out of range: "builtin")
int fg_by_parse(const char *key);  // an unknown word or NULL: FG_BY_BUILTIN
const char *fg_by_name(int by);    // for the log: "Built-in" "MihawkGen" "ZeroFG" "FidelityFX Optical Flow" "MAKO FG"

typedef struct {
    int chosen;                  // the last choice fg_by_pick saw (-1 before the first)
    bool picked;                 // (a first choice resets too)
    bool reset;                  // the choice changed: the generators' history is gone
    bool refused[FG_BY_COUNT];
    char why[FG_BY_COUNT][192];  // the reason of each refusal
} FgByState;

// The generator to try this frame: chosen unless it was refused (or out of range), else FG_BY_BUILTIN. A change of
// chosen sets s->reset.
int fg_by_pick(FgByState *s, int chosen);
// Refuses by with its reason: true the first time (the caller logs it then). The built-in one is never refused.
bool fg_by_refuse(FgByState *s, int by, const char *why);
// A new size or device: every generator is tried again
void fg_by_clear_refusals(FgByState *s);
// True once after a change of choice
bool fg_by_take_reset(FgByState *s);
// The generator (FG_BY_*) that made the last in-between frame, -1 none (the menu's stamp, ui/ps5_menu.mm): the
// Vulkan present sets it; other backends leave it at -1
int framegen_by_active(void);
void framegen_by_set_active(int by);

#ifdef __cplusplus
}
#endif
