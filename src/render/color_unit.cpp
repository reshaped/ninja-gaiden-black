#include "math/float_word.h"
#include "render/color.h"

static inline unsigned int channel_round(const float *channel)
{
    if (*channel >= 1.0F) {
        return 255;
    }
    if (*channel <= 0.0F) {
        return 0;
    }
    return (unsigned int)FLOAT_WORD((*channel * 255.0F + 0.5F));
}

unsigned int color_pack_unit(const float *color)
{
    unsigned int red = channel_round(&color[0]);
    unsigned int green = channel_round(&color[1]);
    unsigned int blue = channel_round(&color[2]);
    unsigned int alpha = channel_round(&color[3]);
    return alpha << 24 | red << 16 | green << 8 | blue;
}
