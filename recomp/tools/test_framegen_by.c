// Tests of runtime/nvn/framegen_by.c: which frame generator makes the in-between frames (the PS5 menu's "Gerador"),
// and the fall back to the built-in one with its reason (plan docs/superpowers/plans/2026-12-16-ps5-framegen.md,
// task 1). Built and run on the host:
//   clang -std=gnu11 -Iruntime tools/test_framegen_by.c runtime/nvn/framegen_by.c -o build/test_framegen_by
#include <stdio.h>
#include <string.h>

#include "nvn/framegen_by.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    // keys and names
    CHECK(fg_by_parse("zerofg") == FG_BY_ZEROFG, "zerofg parses");
    CHECK(fg_by_parse("x") == FG_BY_BUILTIN, "an unknown key is the built-in one");
    CHECK(fg_by_parse(NULL) == FG_BY_BUILTIN, "no key is the built-in one");
    for (int i = 0; i < FG_BY_COUNT; i++) {
        CHECK(fg_by_parse(fg_by_key(i)) == i, "key round trip %d (%s)", i, fg_by_key(i));
        CHECK(fg_by_name(i) && fg_by_name(i)[0], "name %d", i);
    }
    CHECK(!strcmp(fg_by_name(FG_BY_FFX_OF), "FidelityFX Optical Flow"), "ffx_of's name: %s", fg_by_name(FG_BY_FFX_OF));
    CHECK(!strcmp(fg_by_name(FG_BY_MAKO), "MAKO FG"), "mako's name: %s", fg_by_name(FG_BY_MAKO));
    CHECK(fg_by_parse(fg_by_key(99)) == FG_BY_BUILTIN && fg_by_parse(fg_by_key(-1)) == FG_BY_BUILTIN, "out of range");

    // the choice, and the history reset when it changes
    FgByState s;
    memset(&s, 0, sizeof s);
    CHECK(fg_by_pick(&s, FG_BY_MIHAWKGEN) == FG_BY_MIHAWKGEN, "MihawkGen chosen");
    CHECK(fg_by_take_reset(&s), "a first choice resets the history");
    CHECK(!fg_by_take_reset(&s), "once");
    CHECK(fg_by_pick(&s, FG_BY_MIHAWKGEN) == FG_BY_MIHAWKGEN && !fg_by_take_reset(&s), "the same choice: no reset");

    // a refusal, said once, the built-in one in its place until the refusals are cleared
    CHECK(fg_by_refuse(&s, FG_BY_MIHAWKGEN, "no network"), "the first refusal is new");
    CHECK(!fg_by_refuse(&s, FG_BY_MIHAWKGEN, "no network"), "the second is not");
    CHECK(fg_by_pick(&s, FG_BY_MIHAWKGEN) == FG_BY_BUILTIN, "refused: the built-in one");
    CHECK(strstr(s.why[FG_BY_MIHAWKGEN], "no network") != NULL, "its reason: %s", s.why[FG_BY_MIHAWKGEN]);
    fg_by_clear_refusals(&s);
    CHECK(fg_by_pick(&s, FG_BY_MIHAWKGEN) == FG_BY_MIHAWKGEN, "tried again after the refusals are cleared");
    CHECK(!fg_by_refuse(&s, FG_BY_BUILTIN, "x"), "the built-in one is never refused");
    CHECK(fg_by_pick(&s, FG_BY_BUILTIN) == FG_BY_BUILTIN, "built-in");
    CHECK(fg_by_take_reset(&s), "MihawkGen -> built-in resets");
    fg_by_pick(&s, FG_BY_MIHAWKGEN);
    fg_by_take_reset(&s);
    CHECK(fg_by_pick(&s, FG_BY_ZEROFG) == FG_BY_ZEROFG && fg_by_take_reset(&s), "MihawkGen -> ZeroFG resets");
    CHECK(fg_by_pick(&s, 42) == FG_BY_BUILTIN, "an out-of-range choice is the built-in one");
    char longwhy[400];
    memset(longwhy, 'a', sizeof longwhy - 1);
    longwhy[sizeof longwhy - 1] = 0;
    fg_by_refuse(&s, FG_BY_MAKO, longwhy);
    CHECK(strlen(s.why[FG_BY_MAKO]) < sizeof s.why[FG_BY_MAKO], "a long reason is cut");

    // the generator of the last in-between frame (the menu's stamp): none before the first, then what the present set
    CHECK(framegen_by_active() == -1, "no in-between frame yet: -1, got %d", framegen_by_active());
    framegen_by_set_active(FG_BY_ZEROFG);
    CHECK(framegen_by_active() == FG_BY_ZEROFG, "ZeroFG made the last one");
    framegen_by_set_active(-1);
    CHECK(framegen_by_active() == -1, "generation off again: -1");

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
