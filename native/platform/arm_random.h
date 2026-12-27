#pragma once

// Applied to recovered game objects only. Keep the native CRT's RNG and
// state out of the game and the game's RNG out of framework calls.
#include <stdlib.h>

#undef RAND_MAX
#define RAND_MAX 0x7fff
#ifdef __cplusplus
extern "C" {
#endif
int rand(void) __asm("_ngb_game_rand");
void srand(unsigned int seed) __asm("_ngb_game_srand");
#ifdef __cplusplus
}
#endif
