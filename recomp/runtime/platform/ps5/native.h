// Shared declarations for the PS5 SDL backend.
#pragma once
#include <SDL3/SDL.h>
#include "ps5_abi.h"

void Smm2PS5_PollGamepads(void);
void Smm2PS5_CloseGamepads(void);
