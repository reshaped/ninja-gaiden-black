#include "math/float_word.h"
#include "render/color.h"

unsigned int color_blend(unsigned int from, unsigned int to, float t)
{
    unsigned char from_blue = (unsigned char)from;
    unsigned char from_green = (unsigned char)(from >> 8);
    unsigned char from_red = (unsigned char)(from >> 16);
    unsigned char from_alpha = (unsigned char)(from >> 24);
    unsigned char blue = (unsigned char)FLOAT_WORD(
        (((unsigned char)to - from_blue) * t + from_blue));
    unsigned char green = (unsigned char)FLOAT_WORD(
        (((unsigned char)(to >> 8) - from_green) * t + from_green));
    unsigned char red = (unsigned char)FLOAT_WORD(
        (((unsigned char)(to >> 16) - from_red) * t + from_red));
    unsigned char alpha = (unsigned char)FLOAT_WORD(
        (((unsigned char)(to >> 24) - from_alpha) * t + from_alpha));
    return (alpha << 24) | (red << 16) | (green << 8) | blue;
}

unsigned int color_scale(unsigned int color, float scale, float alpha_scale)
{
    unsigned char blue =
        (unsigned char)FLOAT_WORD(((unsigned char)color * scale));
    unsigned char green =
        (unsigned char)FLOAT_WORD(((unsigned char)(color >> 8) * scale));
    unsigned char red =
        (unsigned char)FLOAT_WORD(((unsigned char)(color >> 16) * scale));
    unsigned char alpha =
        (unsigned char)FLOAT_WORD(((unsigned char)(color >> 24) * alpha_scale));
    return (alpha << 24) | (red << 16) | (green << 8) | blue;
}
