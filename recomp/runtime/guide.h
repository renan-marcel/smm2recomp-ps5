// The game's Play Guide (the offline web applet, services/am.c) on the PS5: our own guide, drawn by the settings menu
// (ui/ps5_menu.mm; its text: ui/ps5menu/GuideText.hpp). This is only what the two share: open or not, and who waits.
#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void guide_set_viewer(bool there);  // something draws it (the PS5's menu; elsewhere nothing does)
// Opens it; closed is called once, when the player leaves it. False: nothing draws it, or it is open already.
bool guide_open(void (*closed)(void *), void *arg);
bool guide_is_open(void);
void guide_close(void);

#ifdef __cplusplus
}
#endif
