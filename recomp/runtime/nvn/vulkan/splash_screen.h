// The startup splash screen ("Gangue do Machado by Recapix"): rules in runtime/splash.h.
#pragma once
#include <stdbool.h>

#include "../../splash.h"

// Shows it once, on the thread that draws, with the window and the device ready: loads the files, draws and plays for
// c->duration from the first frame shown, and frees everything. It never stops the game from starting: without its
// logo it returns at once, without its sound it is silent. False: the player asked to quit.
bool splash_screen_run(const SplashConfig *c);
