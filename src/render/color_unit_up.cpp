#include "render/color.h"

// cvtss2si rounds to the nearest level, a tie to the even one. the half added
// here makes that a round up
static inline float channel_scale(const float *channel)
{
    return *channel >= 1.0F   ? 255.0F
           : *channel <= 0.0F ? 0.0F
                              : *channel * 255.0F + 0.5F;
}

// @hack implicit: the assembly leaves the packed colour in the return register
unsigned int color_pack_unit_up(const float *color)
{
    float red = channel_scale(&color[0]);
    float green = channel_scale(&color[1]);
    float blue = channel_scale(&color[2]);
    float alpha = channel_scale(&color[3]);
    // @asm operand: red, green, blue and alpha are each stored to the stack,
    // and cvtss2si reads them there
#ifdef NGB_ARM64
    return ((unsigned int)__builtin_nearbyintf(alpha) << 24) |
           ((unsigned int)__builtin_nearbyintf(red) << 16) |
           ((unsigned int)__builtin_nearbyintf(green) << 8) |
           (unsigned int)__builtin_nearbyintf(blue);
#else
    // clang-format off
    __asm {
        cvtss2si eax, blue
        cvtss2si edx, alpha
        shl edx, 24
        or eax, edx
        cvtss2si edx, red
        shl edx, 16
        or eax, edx
        cvtss2si edx, green
        shl edx, 8
        or eax, edx
    }
    // clang-format on
#endif
}
