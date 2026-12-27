// a sprite: an image bank's image on the screen, scaled, turned and coloured
#ifndef UI_SPRITE_H
#define UI_SPRITE_H

struct QuadHeader;
struct QuadVertex;

// an anchor is the point of the picture that stands at (x, y): one of these
// across, and one down
#define ANCHOR_START 0 // its left, or its top
#define ANCHOR_MIDDLE 1
#define ANCHOR_END 2 // its right, or its bottom
#define ANCHOR(across, down) ((down) << 4 | (across))
#define ANCHOR_ACROSS(anchor) ((anchor) & 0xf)
#define ANCHOR_DOWN(anchor) ((anchor) >> 4)

// the width scale that keeps a 4:3 picture's shape in a 16:9 back buffer
#define WIDE_BUFFER_WIDTH_SCALE 0.75F

// the values of a sprite's flip_x and flip_y
#define SPRITE_UNFLIPPED 1
#define SPRITE_FLIPPED (-1)

struct Sprite {
    int image; // the number image_find takes
    short x;
    short y;
    // lower orders draw first. the draw list uses only the low 15 bits
    unsigned short order;
    unsigned char anchor; // an ANCHOR
    char flip_x;
    char flip_y;
    int blend; // a QuadBlend (render/quad.h)
    float scale_x;
    float scale_y;
    float shade; // multiplies red, green and blue, 0 to 1
    float alpha; // multiplies alpha, 0 to 1
    // in radians, counterclockwise about the anchor. one within 0.01 of 0
    // doesn't turn it
    float angle;
    unsigned int color; // ARGB
};

// a Sprite placed between pixels
struct SubpixelSprite {
    int image;
    float x;
    float y;
    unsigned short order;
    unsigned char anchor;
    char flip_x;
    char flip_y;
    int blend;
    float scale_x;
    float scale_y;
    float shade;
    float alpha;
    float angle;
    unsigned int color;
};

// scale sprite and label widths. an explicit size passed to sprite_quad_fill
// bypasses the scale. reset to 1 each step
extern float sprite_width_scale;

// queue a copy of sprite on the draw list (ui/draw_list.h). it returns 0, and
// queues nothing, while the list is off or full. it does the same for an image
// that isn't loaded, or a sprite of no size
int sprite_queue(const Sprite *sprite);
int subpixel_sprite_queue(const SubpixelSprite *sprite);
// fill the quad header and corners for the draw list. size overrides the scaled
// width and height in pixels. uv overrides the texture rectangle (u0, v0, u1,
// v1). either may be null. skip drawing if this returns 0 for an unloaded image
// or a sprite with no size
int sprite_quad_fill(QuadHeader *header, QuadVertex *corners,
                     const Sprite *sprite, const unsigned int *size,
                     const float *uv);

// set sprite to draw image from its top left at (x, y), as it is in its bank
// and blended by its alpha
inline void sprite_init(Sprite *sprite, int image, short x, short y,
                        unsigned short order)
{
    sprite->image = image;
    sprite->x = x;
    sprite->y = y;
    sprite->order = order;
    sprite->anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite->flip_x = SPRITE_UNFLIPPED;
    sprite->flip_y = SPRITE_UNFLIPPED;
    sprite->blend = 0;
    sprite->scale_x = 1.0F;
    sprite->scale_y = 1.0F;
    sprite->shade = 1.0F;
    sprite->alpha = 1.0F;
    sprite->angle = 0.0F;
    sprite->color = -1;
}

#endif
