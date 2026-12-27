// D3DCOLOR packs alpha, red, green and blue from the high byte down
#ifndef RENDER_COLOR_H
#define RENDER_COLOR_H

#define OPAQUE_WHITE 0xffffffff
#define OPAQUE_BLACK 0xff000000

struct FloatColor {
    float c[4]; // red, green, blue and alpha, from 0 to 255
};

// color_pack, color_blend and color_scale drop a channel's fraction and all but
// its low eight bits, so one out of range wraps

// pack a FloatColor's floats
unsigned int color_pack(const float *color);
// t runs from 0, which gives from, to 1, which gives to
unsigned int color_blend(unsigned int from, unsigned int to, float t);
// scale color's red, green and blue by scale, and its alpha by alpha_scale
unsigned int color_scale(unsigned int color, float scale, float alpha_scale);

// pack red, green, blue and alpha, from 0 to 1. each is clamped, and rounded to
// the nearest of 256 levels
unsigned int color_pack_unit(const float *color);
// the same, but each channel is rounded up. one that falls on an odd level goes
// up to the next
unsigned int color_pack_unit_up(const float *color);

#endif
