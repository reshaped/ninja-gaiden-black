#include <stdlib.h>
#ifdef NGB_ARM64
#include "arm_random.h"

// the simulation thread replaces the Xbox main thread. its _mtinit leaves
// the seed at zero until the game seeds it. preserve the 32-bit wrap
typedef struct {
    unsigned int seed;
} _tiddata;

static _tiddata *_getptd(void)
{
    static _Thread_local _tiddata data;
    return &data;
}
#else
#include "libcmt/mtdll.h"
#endif

void srand(unsigned int seed)
{
    _getptd()->seed = seed;
}

// the seed's bit k repeats every 2^(k + 1) steps, so the lowest are dropped
#define SEED_MULTIPLIER 214013
#define SEED_INCREMENT 2531011
#define SEED_DROPPED_BITS 16

int rand(void)
{
    _tiddata *ptd = _getptd();

    ptd->seed = ptd->seed * SEED_MULTIPLIER + SEED_INCREMENT;
    return (ptd->seed >> SEED_DROPPED_BITS) & RAND_MAX;
}
