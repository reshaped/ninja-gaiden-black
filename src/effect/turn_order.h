#ifndef EFFECT_TURN_ORDER_H
#define EFFECT_TURN_ORDER_H

#ifdef NGB_ARM64
#include "math/vector.h"

// most callers pass three random numbers, the others one and two zeros. msvc
// takes the arguments from right to left and clang from left to right, so take
// about_y's number first here
#define turn_set(to, about_z, about_x, about_y)                                \
    do {                                                                       \
        float last = (about_y);                                                \
        float middle = (about_x);                                              \
        (turn_set)((to), (about_z), middle, last);                             \
    } while (0)
#endif

#endif
