// Tests of runtime/platform/ps5/keyboard.h: what the system keyboard is asked for is something it accepts.
//   cc -Wall -Iruntime tools/test_ps5_keyboard.c -o /tmp/t && /tmp/t
#include <stddef.h>
#include <stdio.h>

#include "platform/ps5/keyboard.h"

static int failed;
static void check(const char *what, int ok) {
    if (!ok) failed++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

// the system's own rules, by the values it documents (not by our names for them)
static unsigned refused(const Ps5ImeDialogParam *p) {
    if (p->option & 4 && (p->type < 1 || p->type > 3)) return 0x80bc0030;  // a password: Latin types only
    if (p->option & 4 && p->option & 1) return 0x80bc0030;                 // ... and one line
    if (p->option & 8 && !p->supportedLanguages) return 0x80bc0030;        // "only these languages": none given
    if (p->posx < 0 || p->posx >= 1920) return 0x80bc0018;
    if (p->posy < 0 || p->posy >= 1080) return 0x80bc0019;
    if (!p->inputTextBuffer) return 0x80bc0017;
    if (p->maxTextLength == 0 || p->maxTextLength > 2048) return 0x80bc0016;
    if (p->userId == -1 || p->userId == 0xff) return 0x80bc0010;
    return 0;
}

int main(void) {
    uint16_t text[16] = {0}, title[4] = {'I', 'D', 0}, none[1] = {0};
    Ps5ImeDialogParam p;
    ps5_keyboard_param(&p, 0x10000001, 9, false, text, title);
    check("a course ID: accepted", refused(&p) == 0);
    check("a course ID: not hidden as a password", !(p.option & 4));
    check("a course ID: nine characters, its title", p.maxTextLength == 9 && p.title == title);
    ps5_keyboard_param(&p, 0x10000001, 22, true, text, none);
    check("a token: accepted", refused(&p) == 0);
    check("a token: hidden as a password", (p.option & 4) != 0);
    check("no title: none given", p.title == 0);
    ps5_keyboard_param(&p, -1, 9, false, text, title);
    check("the user not known: accepted", refused(&p) == 0);
    check("the layout", offsetof(Ps5ImeDialogParam, inputTextBuffer) == 40 && offsetof(Ps5ImeDialogParam, title) == 72);
    // what was asked before (0x4 | 0x8 with the default type), which showed no keyboard
    p.type = 0, p.option = 0xc;
    check("the old request: refused", refused(&p) == 0x80bc0030);
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
