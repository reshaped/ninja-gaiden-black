// the draw list holds the sprites, panels and lines of a frame, each as a quad
// of quad_queue. the frame draw queue (render/draw_queue.h) runs the list, and
// the list draws its quads by order
#ifndef UI_DRAW_LIST_H
#define UI_DRAW_LIST_H

#include "math/vector.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "render/vertex.h"
#include "ui/sprite.h"

// the orders of the list's three items, in draw_list_bucket of
// DRAW_GROUP_FRAME. an item queued there between the first two draws under the
// whole list
#define DRAW_LIST_STATES_ORDER 0x12c
#define DRAW_LIST_DRAW_ORDER 0x1cc
#define DRAW_LIST_CLEAR_ORDER 0x200
// the orders of point_sprites_queue's two items, in DRAW_LAST of
// DRAW_GROUP_FRAME. a point sprite's draw goes between them
#define POINT_SPRITES_BEGIN_ORDER 0x113
#define POINT_SPRITES_END_ORDER 0x11d

enum DrawKind {
    DRAW_SPRITE,
    DRAW_PANEL,
    DRAW_OUTLINE, // the outline of a panel
    DRAW_LINE
};

#define QUAD_QUEUE_SIZE 0x300

struct QuadCorners {
    QuadVertex corners[4]; // top left, top right, bottom left, bottom right
};

struct QuadQueue {
    struct QuadHeader *headers;
    struct QuadCorners *quads;
    unsigned int capacity;
    unsigned int count; // the quads that the frame has queued so far
};

// a rectangle to fill or to outline
struct Panel {
    union {
        // ARGB per corner. color sets the top left and fills the whole panel
        // when blended is 0
        struct {
            unsigned int color;
            unsigned int color_top_right;
            unsigned int color_bottom_left;
            unsigned int color_bottom_right;
        };
        unsigned int colors[4]; // the four above
    };
    short x;
    short y;
    short width;
    short height;
    // the width of its outline in pixels, drawn in color, or 0 to fill it
    short outline;
    unsigned short order; // as a Sprite's (ui/sprite.h)
    unsigned char anchor; // as a Sprite's
    int blend; // a QuadBlend
    int blended; // 1 to blend the four colours across the panel
};

struct ScreenLine {
    unsigned int color; // ARGB
    unsigned int color_end; // read while blended is 1
    short x0;
    short y0;
    short x1;
    short y1;
    short width; // in pixels
    unsigned short order; // as a Sprite's
    int blend; // no effect: a line blends by its alpha
    int blended; // 1 to blend color into color_end along the line
};

extern int draw_list_enabled; // nothing is queued unless it is 1
// these scale the alpha and colour of queued sprites, not of panels or lines
extern float draw_list_alpha_scale;
extern float draw_list_color_scale;
extern struct QuadQueue quad_queue;
extern int draw_list_bucket; // the DrawBucket that the list runs in
// the panels round the safe area: left, top, right and bottom
extern struct Panel safe_area_border[4];

// release every image bank, and set up quad_queue, the point sprites' buffers
// and safe_area_border. call it once, after graphics_start (render/graphics.h)
// and before anything is queued
void draw_init(void);
// put the list on the frame's draw queue. on a step that isn't the frame's last
// it does nothing
void draw_list_queue(void);
// the list's three items, in the order they run. the first sets the states that
// quads draw with. the last empties the list and ends those states. they read
// no argument
void draw_list_states_set(int argument);
void draw_list_draw(int argument);
void draw_list_clear(int argument);
// put the quad at slot of quad_queue on the list, to be drawn as kind, a
// DrawKind. the caller fills the quad, and adds 1 to quad_queue.count
void draw_list_add(int kind, unsigned short order, int slot);
#ifdef NGB_ARM64
void draw_list_mark_life_meter(void);
#endif
// queue point_sprites_begin and point_sprites_end (render/point_sprite.h)
void point_sprites_queue(void);

// queue a copy of panel, or of line. queue must be quad_queue. they return 0,
// and queue nothing, while the draw list is off or full
int __stdcall quad_queue_panel(struct QuadQueue *queue,
                               const struct Panel *panel);
int __stdcall quad_queue_line(struct QuadQueue *queue,
                              const struct ScreenLine *line);
// set line to run across from x0 to x1, one pixel wide
void screen_line_set_across(struct ScreenLine *line, int x0, int y, int x1,
                            unsigned int color);

// the orders that a quad gets on the list, where a caller gives none
#define DRAW_INIT_ORDER 0x1ea // from panel_init and screen_line_set
#define PANEL_FILL_ORDER 0x1cc // from panel_fill_queue

// set the alpha of panel's four colours, 0 to 1
void panel_set_alpha(struct Panel *panel, float alpha);
// set panel to fill a rectangle in opaque black, with its top left at (x, y).
// P must be Panel, which menu/task_work.cpp instantiates it for
template <class P>
void panel_init(P *panel, int x, int y, int width, int height);

inline int panel_queue(const struct Panel *panel)
{
    return quad_queue_panel(&quad_queue, panel);
}

// set panel to fill a rectangle in color, blended by its alpha, and queue it
inline void panel_fill_queue(struct Panel *panel, short x, short y, short width,
                             short height, unsigned int color,
                             unsigned char anchor, int order = PANEL_FILL_ORDER)
{
    panel->color_top_right = panel->color_bottom_left =
        panel->color_bottom_right = OPAQUE_BLACK;
    panel->x = x;
    panel->y = y;
    panel->width = width;
    panel->height = height;
    panel->blend = QUAD_BLEND_ALPHA;
    panel->blended = 0;
    panel->outline = 0;
    panel->color = color;
    panel->order = order;
    panel->anchor = anchor;
    panel_queue(panel);
}

// cover the screen using the existing color and alpha. leave all four corner
// colors intact
inline void panel_cover_screen(struct Panel *panel, int order)
{
    panel->x = 0;
    panel->y = 0;
    panel->width = present_parameters.BackBufferWidth;
    panel->height = present_parameters.BackBufferHeight;
    panel->blend = QUAD_BLEND_ALPHA;
    panel->blended = 0;
    panel->outline = 0;
    panel->order = order;
    panel->anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
}
// set color, and clear the other three
inline void panel_set_colors(struct Panel *panel, unsigned int color)
{
    panel->color = color;
    panel->color_top_right = 0;
    panel->color_bottom_left = 0;
    panel->color_bottom_right = 0;
}

// set line to run from (x0, y0) to (x1, y1) in color, blended by its alpha
inline void screen_line_set(struct ScreenLine *line, int x0, int y0, int x1,
                            int y1, unsigned int color, short width)
{
    line->color = line->color_end = color;
    line->x0 = x0;
    line->y0 = y0;
    line->x1 = x1;
    line->y1 = y1;
    line->blend = QUAD_BLEND_ALPHA;
    line->blended = 0;
    line->order = DRAW_INIT_ORDER;
    line->width = width;
}

// pack x, y, z and w as red, green, blue and alpha into ARGB. components range
// from 0 to 255
inline unsigned int color_from_vector(const Vector *color)
{
    return ((int)color->w << 24) | ((int)color->x << 16) |
           ((int)color->y << 8) | (int)color->z;
}

inline void quad_color_set(QuadVertex *corners, unsigned int color)
{
    corners[0].color = color;
    corners[1].color = corners[0].color;
    corners[2].color = corners[0].color;
    corners[3].color = corners[0].color;
}

#endif
