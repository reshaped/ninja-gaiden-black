// the draw list and the quads on it, the image banks' loads by index and their
// palettes, and the panels round the safe area

#include <d3d8types.h>
#include <list>
#include <math.h>
#include <xbox.h>
#include "d3d8/resource.h"
#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#include "kept_shape.h"
#endif
#include "math/float_word.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/point_sprite.h"
#include "render/quad.h"
#include "render/vertex.h"
#include "ui/draw_list.h"
#include "ui/image_bank.h"
#include "ui/sprite.h"
#include "ui/draw_list/values.inc"

// shift quad corners up and left by half a pixel to align texel and pixel
// centers
#define HALF_PIXEL 0.5F

struct DrawListEntry {
    unsigned int kind : 2; // a DrawKind
    unsigned int order : 15;
    unsigned int slot : 15; // its quad's index in quad_queue
#ifdef NGB_ARM64
    bool meter_end = false;
#endif

    bool operator<(const DrawListEntry &other) const
    {
        return order < other.order;
    }
};

int subpixel_sprite_quad_fill(QuadHeader *header, QuadVertex *corners,
                              const SubpixelSprite *sprite,
                              const unsigned int *size, const float *uv);
void safe_area_panels_set(void);

int draw_list_enabled = DRAW_LIST_ENABLED_INITIAL;

float draw_list_alpha_scale = DRAW_LIST_ALPHA_SCALE_INITIAL;

float draw_list_color_scale = DRAW_LIST_COLOR_SCALE_INITIAL;

int draw_list_bucket = DRAW_LIST_BUCKET_INITIAL;

int unread_43b4c4 = DRAW_LIST_UNREAD_INITIAL;

QuadDraw quad_draws[QUAD_QUEUE_SIZE];

// quad_queue's arrays
QuadHeader quad_headers[QUAD_QUEUE_SIZE];

QuadCorners quad_corners[QUAD_QUEUE_SIZE];

struct Panel safe_area_border[4];

struct QuadQueue quad_queue;

Panel safe_area; // nothing queues it

std::list<DrawListEntry> draw_list;

#ifdef NGB_ARM64
// keep the right end of the life meter with its layer through the sort
void draw_list_mark_life_meter(void)
{
    draw_list.back().meter_end = true;
}
#endif

void draw_list_add(int kind, unsigned short order, int slot)
{
    DrawListEntry entry;
    entry.kind = kind;
    entry.order = order;
    entry.slot = slot;
    draw_list.push_back(entry);
#ifdef NGB_ARM64
    // a line has only its two ends
    ngb::KeptShape::keep(quad_queue.quads[slot].corners,
                         kind == DRAW_LINE ? 2 : 4, kind == DRAW_SPRITE);
#endif
}

void draw_init(void)
{
    for (int i = 0; i < IMAGE_BANKS; i++) {
        image_bank_release(&image_banks[i]);
    }
    point_buffers_create();
    quad_queue.headers = quad_headers;
    quad_queue.quads = quad_corners;
    quad_queue.capacity = QUAD_QUEUE_SIZE;
    quad_queue.count = 0;
    safe_area_panels_set();
}

void draw_list_queue(void)
{
    if (steps_left().count != 0) {
        return;
    }
    DrawItem item;
    item.argument = 0;
    item.function = DRAW_CALLBACK(draw_list_clear);
    item.key.order = DRAW_LIST_CLEAR_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, draw_list_bucket);
    // @hack redundant: item.argument is still zero
    item.argument = 0;
    item.function = DRAW_CALLBACK(draw_list_states_set);
    item.key.order = DRAW_LIST_STATES_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, draw_list_bucket);
    item.argument = 0;
    item.function = DRAW_CALLBACK(draw_list_draw);
    item.key.order = DRAW_LIST_DRAW_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, draw_list_bucket);
}

int subpixel_sprite_queue(const SubpixelSprite *sprite)
{
    if (draw_list_enabled != 1) {
        return 0;
    }
    if (quad_queue.count >= quad_queue.capacity) {
        return 0;
    }
    if (!subpixel_sprite_quad_fill(&quad_queue.headers[quad_queue.count],
                                   quad_queue.quads[quad_queue.count].corners,
                                   sprite, 0, 0)) {
        return 0;
    }
    draw_list_add(DRAW_SPRITE, sprite->order, quad_queue.count);
    quad_queue.count++;
    return 1;
}

int sprite_queue(const Sprite *sprite)
{
    // @hack link: use a pointer to quad_queue for the inlined copies of
    // sprite_queue in combo_counters_draw, list_page_tabs_draw and
    // shop_page_step_draw
    QuadQueue *queue = &quad_queue;
    if (draw_list_enabled != 1) {
        return 0;
    }
    if (queue->count >= queue->capacity) {
        return 0;
    }
    if (!sprite_quad_fill(&queue->headers[queue->count],
                          queue->quads[queue->count].corners, sprite, 0, 0)) {
        return 0;
    }
    draw_list_add(DRAW_SPRITE, sprite->order, queue->count);
    queue->count++;
    return 1;
}

void draw_list_states_set(int argument)
{
    quad_states_begin();
}

void draw_list_clear(int argument)
{
    quad_queue.count = 0;
    draw_list.clear();
    quad_states_end();
}

int image_bank_load_index(unsigned int index, XPR_HEADER *header)
{
    ImageBank *bank = image_bank(index);
    if (!bank) {
        return 0;
    }
    PalettedTexture *textures = paletted_texture(bank->first_texture);
    if (!textures) {
        return 0;
    }
    int count;
    if (image_bank_load(bank, header, textures, &count, bank->texture_count)) {
        return 0;
    }
    return 1;
}

int image_bank_release_index(unsigned int index)
{
    ImageBank *bank = image_bank(index);
    if (!bank) {
        return 0;
    }
    image_bank_release(bank);
    return 1;
}

void point_sprites_queue(void)
{
    DrawItem item;
    item.argument = 0;
    item.function = DRAW_CALLBACK(point_sprites_end);
    item.key.order = POINT_SPRITES_END_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
    // @hack redundant: item.argument is still zero
    item.argument = 0;
    item.function = DRAW_CALLBACK(point_sprites_begin);
    item.key.order = POINT_SPRITES_BEGIN_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
}

int image_palette_set(int number, unsigned char index, const float *color)
{
    if (!color) {
        return 0;
    }
    Image *image = image_find(number);
    if (!image) {
        return 0;
    }
    PalettedTexture *pair = paletted_texture(image->texture);
    if (!pair) {
        return 0;
    }
    D3DResource *palette = pair->palette;
    switch (palette->Common >> D3DPALETTE_COMMON_PALETTESIZE_SHIFT) {
    case D3DPALETTE_32:
        if (index >= 32) {
            return 0;
        }
        break;
    case D3DPALETTE_64:
        if (index >= 64) {
            return 0;
        }
        break;
    case D3DPALETTE_128:
        if (index >= 128) {
            return 0;
        }
        break;
    case D3DPALETTE_256:
        // @hack redundant: a test no unsigned char index passes
        if (index >= 256) {
            return 0;
        }
        break;
    }
    resource_block_until_not_busy(palette);
#ifdef NGB_ARM64
    unsigned int *colors = image_bank_palette(palette);
#else
    unsigned int *colors = (unsigned int *)(palette->Data | PHYSICAL_MAP);
#endif
    colors[index] = color_pack(color);
    return 1;
}

static inline void sin_cos_single_sine_first(float radians, float *sine,
                                             float *cosine)
{
    *sine = sinf(radians);
    *cosine = cosf(radians);
}

static inline void quad_set_uv(QuadVertex *corners, float u0, float v0,
                               float u1, float v1)
{
    corners[0].u = u0;
    corners[0].v = v0;
    corners[1].u = u1;
    corners[1].v = v0;
    corners[2].u = u0;
    corners[2].v = v1;
    corners[3].u = u1;
    corners[3].v = v1;
}

static inline void quad_set_x(QuadVertex *corners, float left, float width)
{
    corners[0].x = left;
    corners[1].x = left + width;
    corners[2].x = left;
    corners[3].x = left + width;
}

static inline void quad_set_y(QuadVertex *corners, float top, float height)
{
    corners[0].y = top;
    corners[1].y = top;
    top += height;
    corners[2].y = top;
    corners[3].y = top;
}

static inline void quad_depth_set(QuadVertex *corners)
{
    corners[0].z = 0.0F;
    corners[1].z = 0.0F;
    corners[2].z = 0.0F;
    corners[3].z = 0.0F;
    corners[0].w = 1.0F;
    corners[1].w = 1.0F;
    corners[2].w = 1.0F;
    corners[3].w = 1.0F;
}

// an angle this near 0, in radians, leaves a sprite unturned
#define UNTURNED_MOST 0.01F
// the first of the eight images that are drawn as triangles: the halves of
// hud/combo.cpp's pictures
#define TRIANGLE_IMAGES 0x107

// sprite_quad_fill for a Sprite or a SubpixelSprite
//
// @hack link: quad_fill is __forceinline rather than inline. this keeps the
// fill in sprite_quad_fill and subpixel_sprite_quad_fill, and keeps both
// functions out of their callers
template <class S>
static __forceinline int quad_fill(QuadHeader *header, QuadVertex *corners,
                                   const S *sprite, const unsigned int *size,
                                   const float *uv)
{
    Image *image = image_find(sprite->image);
    if (!image) {
        return 0;
    }
    PalettedTexture *pair = paletted_texture(image->texture);
    if (!pair) {
        return 0;
    }
    header->texture = (D3DTexture *)pair->texture;
    if (!header->texture) {
        return 0;
    }
    header->palette = pair->palette;
    header->blend = sprite->blend;
    float x = sprite->x;
    float y = sprite->y;
    unsigned short texture_width = image->width;
    unsigned short texture_height = image->height;
    int flip_x = sprite->flip_x;
    int flip_y = sprite->flip_y;
    float width, height;
    if (!uv) {
        if (flip_x == SPRITE_FLIPPED) {
            if (flip_y == SPRITE_FLIPPED) {
                quad_set_uv(corners, image->u1, image->v1, image->u0,
                            image->v0);
            } else {
                quad_set_uv(corners, image->u1, image->v0, image->u0,
                            image->v1);
            }
        } else {
            if (flip_y == SPRITE_FLIPPED) {
                quad_set_uv(corners, image->u0, image->v1, image->u1,
                            image->v0);
            } else {
                quad_set_uv(corners, image->u0, image->v0, image->u1,
                            image->v1);
            }
        }
        width = (image->u1 - image->u0) * sprite->scale_x * texture_width *
                sprite_width_scale;
        height = (image->v1 - image->v0) * sprite->scale_y * texture_height;
    } else {
        float u0 = uv[0];
        float v0 = uv[1];
        float u1 = uv[2];
        float v1 = uv[3];
        if (flip_x == SPRITE_FLIPPED) {
            if (flip_y == SPRITE_FLIPPED) {
                quad_set_uv(corners, u1, v1, u0, v0);
            } else {
                quad_set_uv(corners, u1, v0, u0, v1);
            }
        } else {
            if (flip_y == SPRITE_FLIPPED) {
                quad_set_uv(corners, u0, v1, u1, v0);
            } else {
                quad_set_uv(corners, u0, v0, u1, v1);
            }
        }
        width =
            (u1 - u0) * sprite->scale_x * texture_width * sprite_width_scale;
        height = (v1 - v0) * sprite->scale_y * texture_height;
    }
    if (size) {
        width = (float)size[0];
        height = (float)size[1];
    }
    if (width <= 0.0F || height <= 0.0F) {
        return 0;
    }
    switch (ANCHOR_ACROSS(sprite->anchor)) {
    case ANCHOR_START:
        quad_set_x(corners, x - HALF_PIXEL, width);
        break;
    case ANCHOR_MIDDLE:
        quad_set_x(corners, x - width * 0.5F - HALF_PIXEL, width);
        break;
    case ANCHOR_END:
        quad_set_x(corners, x - width - HALF_PIXEL, width);
        break;
    }
    switch (ANCHOR_DOWN(sprite->anchor)) {
    case ANCHOR_START:
        y -= HALF_PIXEL;
        quad_set_y(corners, y, height);
        break;
    case ANCHOR_MIDDLE:
        y -= height * 0.5F;
        y -= HALF_PIXEL;
        quad_set_y(corners, y, height);
        break;
    case ANCHOR_END:
        y -= height;
        y -= HALF_PIXEL;
        quad_set_y(corners, y, height);
        break;
    }
    quad_depth_set(corners);
    unsigned int alpha =
        (unsigned int)FLOAT_WORD((((sprite->color >> 24) & 0xff) *
                                  sprite->alpha * draw_list_alpha_scale));
    unsigned int red =
        (unsigned int)FLOAT_WORD((((sprite->color >> 16) & 0xff) *
                                  sprite->shade * draw_list_color_scale)) &
        0xff;
    unsigned int green =
        (unsigned int)FLOAT_WORD((((sprite->color >> 8) & 0xff) *
                                  sprite->shade * draw_list_color_scale)) &
        0xff;
    unsigned int blue =
        (unsigned int)FLOAT_WORD(
            ((sprite->color & 0xff) * sprite->shade * draw_list_color_scale)) &
        0xff;
    quad_color_set(corners, alpha << 24 | red << 16 | green << 8 | blue);
    if (sprite->angle > UNTURNED_MOST || sprite->angle < -UNTURNED_MOST) {
        float sine, cosine;
        sin_cos_single_sine_first(sprite->angle, &sine, &cosine);
        float pivot_x, pivot_y;
        switch (ANCHOR_ACROSS(sprite->anchor)) {
        case ANCHOR_START:
            pivot_x = corners[0].x;
            break;
        case ANCHOR_MIDDLE:
            pivot_x = (corners[1].x - corners[0].x) * 0.5F + corners[0].x;
            break;
        case ANCHOR_END:
            pivot_x = corners[1].x;
            break;
        }
        switch (ANCHOR_DOWN(sprite->anchor)) {
        case ANCHOR_START:
            pivot_y = corners[0].y;
            break;
        case ANCHOR_MIDDLE:
            pivot_y = (corners[2].y - corners[0].y) * 0.5F + corners[0].y;
            break;
        case ANCHOR_END:
            pivot_y = corners[2].y;
            break;
        }
        for (int i = 0; i < 4; i++) {
            float dx = corners[i].x - pivot_x;
            float dy = corners[i].y - pivot_y;
            corners[i].x = dy * sine + dx * cosine + pivot_x;
            float turned = -(dx * sine);
            corners[i].y = turned + dy * cosine + pivot_y;
        }
    }
    // one corner moved onto the next makes an unturned quad a triangle
    switch (sprite->image) {
    case TRIANGLE_IMAGES:
    case TRIANGLE_IMAGES + 2:
    case TRIANGLE_IMAGES + 4:
    case TRIANGLE_IMAGES + 6:
        corners[3].x = corners[2].x;
        break;
    case TRIANGLE_IMAGES + 1:
    case TRIANGLE_IMAGES + 3:
    case TRIANGLE_IMAGES + 5:
    case TRIANGLE_IMAGES + 7:
        corners[0].x = corners[1].x;
        break;
    }
    return 1;
}

int sprite_quad_fill(QuadHeader *header, QuadVertex *corners,
                     const Sprite *sprite, const unsigned int *size,
                     const float *uv)
{
    return quad_fill(header, corners, sprite, size, uv);
}

int subpixel_sprite_quad_fill(QuadHeader *header, QuadVertex *corners,
                              const SubpixelSprite *sprite,
                              const unsigned int *size, const float *uv)
{
    return quad_fill(header, corners, sprite, size, uv);
}

static inline void quad_colors_set(QuadVertex *corners, unsigned int top_left,
                                   unsigned int top_right,
                                   unsigned int bottom_left,
                                   unsigned int bottom_right)
{
    corners[0].color = top_left;
    corners[1].color = top_right;
    corners[2].color = bottom_left;
    corners[3].color = bottom_right;
}

static inline void quad_set_rect(QuadVertex *corners, float left, float top,
                                 float width, float height)
{
    quad_set_x(corners, left, width);
    quad_set_y(corners, top, height);
    quad_depth_set(corners);
}

int __stdcall quad_queue_panel(QuadQueue *queue, const Panel *panel)
{
    if (draw_list_enabled != 1) {
        return 0;
    }
    if (queue->count >= queue->capacity) {
        return 0;
    }
    QuadVertex *corners = queue->quads[queue->count].corners;
    QuadHeader *header = &queue->headers[queue->count];
    float x = panel->x;
    float y = panel->y;
    switch (ANCHOR_ACROSS(panel->anchor)) {
    case ANCHOR_MIDDLE:
        x -= (float)(panel->width / 2);
        break;
    case ANCHOR_END:
        x -= (float)panel->width;
        break;
    }
    switch (ANCHOR_DOWN(panel->anchor)) {
    case ANCHOR_MIDDLE:
        y -= (float)(panel->height / 2);
        break;
    case ANCHOR_END:
        y -= (float)panel->height;
        break;
    }
    quad_set_rect(corners, x - HALF_PIXEL, y - HALF_PIXEL, panel->width,
                  panel->height);
    if (panel->blended) {
        quad_colors_set(corners, panel->color, panel->color_top_right,
                        panel->color_bottom_left, panel->color_bottom_right);
    } else {
        quad_color_set(corners, panel->color);
    }
    // @hack spelling: the code stores header->blend first. the stores could
    // follow the field order of the header
    header->blend = panel->blend;
    header->texture = 0;
    header->palette = 0;
    // @hack redundant: unk_c, which nothing reads
    header->unk_c = 0;
    if (panel->outline > 0) {
        corners[0].z = (float)panel->outline;
        draw_list_add(DRAW_OUTLINE, panel->order, queue->count);
    } else {
        draw_list_add(DRAW_PANEL, panel->order, queue->count);
    }
    queue->count++;
    return 1;
}

static inline void line_corners_set(QuadVertex *corners, float x0, float y0,
                                    float x1, float y1)
{
    x0 -= HALF_PIXEL;
    x1 -= HALF_PIXEL;
    corners[0].x = x0;
    corners[1].x = x1;
    y0 -= HALF_PIXEL;
    y1 -= HALF_PIXEL;
    corners[0].y = y0;
    corners[1].y = y1;
    // @hack redundant: these depth and w values go unread. the width replaces
    // the first z
    quad_depth_set(corners);
}

static inline void line_colors_set(QuadVertex *corners, unsigned int start,
                                   unsigned int end)
{
    corners[0].color = start;
    corners[1].color = end;
}

int __stdcall quad_queue_line(QuadQueue *queue, const ScreenLine *line)
{
    if (draw_list_enabled != 1) {
        return 0;
    }
    if (queue->count >= queue->capacity) {
        return 0;
    }
    QuadVertex *corners = queue->quads[queue->count].corners;
    QuadHeader *header = &queue->headers[queue->count];
    line_corners_set(corners, line->x0, line->y0, line->x1, line->y1);
    if (line->blended) {
        line_colors_set(corners, line->color, line->color_end);
    } else {
        line_colors_set(corners, line->color, line->color);
    }
    // @hack redundant: the header, which quad_line_draw doesn't read
    header->blend = line->blend;
    header->texture = 0;
    header->palette = 0;
    header->unk_c = 0;
    corners[0].z = (float)line->width;
    draw_list_add(DRAW_LINE, line->order, queue->count);
    queue->count++;
    return 1;
}

#define SAFE_AREA_COLOR 0x90ff0000
// how much of the screen's width and height is safe
#define SAFE_AREA_SCALE 0.85F
#define SAFE_AREA_HDTV_SCALE 0.9F

static inline void safe_area_panel_set(Panel *panel, short x, short y,
                                       short width, short height)
{
    panel_init(panel, x, y, width, height);
    panel->color = SAFE_AREA_COLOR;
}

void safe_area_panels_set(void)
{
    float scale;
    if (XGetAVPack() == XC_AV_PACK_HDTV &&
        (XGetVideoFlags() & XC_VIDEO_FLAGS_HDTV_480p)) {
        scale = SAFE_AREA_HDTV_SCALE;
    } else {
        scale = SAFE_AREA_SCALE;
    }
    float width = (float)present_parameters.BackBufferWidth;
    float height = (float)present_parameters.BackBufferHeight;
    float inner_width = width * scale;
    float inner_height = height * scale;
    float left = (width - inner_width) * 0.5F;
    float top = (height - inner_height) * 0.5F;
    safe_area_panel_set(&safe_area, (short)left, (short)top, (short)inner_width,
                        (short)inner_height);
    safe_area_panel_set(&safe_area_border[0], 0, 0, (short)left, (short)height);
    safe_area_panel_set(&safe_area_border[1], (short)left, 0,
                        (short)inner_width, (short)top);
    safe_area_panel_set(&safe_area_border[2], (short)(width - left), 0,
                        (short)left, (short)height);
    safe_area_panel_set(&safe_area_border[3], (short)left,
                        (short)(height - top), (short)inner_width, (short)top);
}

static inline QuadDraw *draw_list_quad_set(const DrawListEntry *entry)
{
    QuadDraw *draw = &quad_draws[entry->slot];
    draw->vertices = quad_queue.quads[entry->slot].corners;
    draw->header = &quad_queue.headers[entry->slot];
    return draw;
}

void draw_list_draw(int argument)
{
    draw_list.sort();
    for (std::list<DrawListEntry>::iterator it = draw_list.begin();
         it != draw_list.end(); ++it) {
        switch (it->kind) {
        case DRAW_SPRITE:
        case DRAW_PANEL:
            quad_draw(draw_list_quad_set(&*it));
#ifdef NGB_ARM64
            if (it->meter_end && ngb::flash_step) {
                ngb::flash_step->meter(quad_queue.quads[it->slot].corners);
            }
#endif
            break;
        case DRAW_OUTLINE:
            quad_outline_draw(draw_list_quad_set(&*it));
            break;
        case DRAW_LINE:
            quad_line_draw(draw_list_quad_set(&*it));
            break;
        }
    }
}
