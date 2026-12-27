// player life meter: a bordered bar with its trail, an item mark and a segment
// gauge. the results screen draws the gauge by itself

#include <math.h>
#include <stdlib.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "character/info.h"
#include "game/frame.h"
#include "game/play.h"
#include "hud/hud.h"
#include "hud/life_meter.h"
#include "item/table.h"
#include "map/map.h"
#include "math/float.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/quad.h"
#include "sound/play.h"
#include "ui/draw_list.h"
#include "ui/sprite.h"
#include "hud/life_meter/values.inc"

// the game keeps the next two among its read-only tables.
// the bar's length in pixels before meter_scale, at a life max of
// player_script_total or less
extern const float bar_length = 171.0F;

// the scale every layout draws the meter at
extern const float meter_scale = 0.68F;

// bank sounds
#define METER_GAIN_SOUND 0xa1
#define SEGMENT_FILL_SOUND 0xa6

// a flame's scale across, 0.9 of METER_SEGMENT_SCALE
#define FLAME_SCALE_X 0.765F

// a segment's filling or emptying, in 60ths of a second
#define SEGMENT_TURN 20
// the parts of that time. an emptying segment's flame swells for
// FLAME_SWELL_TIME, and goes out over as long again. a filling segment's flame
// rises over FLAME_RISE_TIME, and settles over FLAME_SETTLE_TIME
#define FLAME_SWELL_TIME 10
#define FLAME_RISE_TIME 15
#define FLAME_SETTLE_TIME 5

struct ItemMark {
    int item;
    int image; // the image of its mark
};

// the meter's places in one value of life_meter_layout
struct MeterLayout {
    int x;
    int y;
    float bar_x; // the bar's left past x * scale
    int bar_y; // the bar's top past y * scale
    int mark_x;
    int mark_y;
    int border[3]; // the border's images: its left end, middle and right end
};

int item_mark_image(unsigned short id);
void meter_segments_draw(unsigned short capacity, unsigned short fill,
                         unsigned short unused);
void panel_shade_queue(short x, short y, short width, short height,
                       float alpha);
int life_trail_set(int gain, unsigned short max, unsigned short life);
void life_trail_step(unsigned short max, unsigned short life);
void panel_color_queue(short x, short y, short width, short height,
                       unsigned int color, float alpha);
void life_bar_queue(unsigned short life, unsigned short max, short x, short y,
                    short width, short height, float alpha);
void life_meter_border_queue(const int *images, short x, short y, float stretch,
                             float alpha);
void item_mark_queue(int image, unsigned short fill, unsigned short cost, int x,
                     int y, float alpha);

extern const MeterLayout life_meter_layouts[LIFE_METER_LAYOUTS] = {
#include "hud/life_meter/life_meter_layouts.inc"
};

#define ITEM_MARKS 10

// ITEM_MARKS items, then one of ITEM_NONE that ends them
ItemMark item_marks[ITEM_MARKS + 1] = {
#include "hud/life_meter/item_marks.inc"
};

// the places of the first segment and, below, of its flame.
// meter_segments_draw sets both by the layout before it reads them, so their
// first values go unread
int meter_segment_x = METER_SEGMENT_X_INITIAL;

int meter_segment_y = METER_SEGMENT_Y_INITIAL;

// from one segment to the next, before METER_SEGMENT_SCALE. nothing sets it
int meter_segment_spacing = METER_SEGMENT_SPACING_INITIAL;

int meter_flame_x = METER_FLAME_X_INITIAL;

int meter_flame_y = METER_FLAME_Y_INITIAL;

// from one flame to the next, before METER_SEGMENT_SCALE. nothing sets it
int meter_flame_spacing = METER_FLAME_SPACING_INITIAL;

// the item mark's place, which life_meter_draw sets by layout before its use
int item_mark_x = ITEM_MARK_X_INITIAL;

int item_mark_y = ITEM_MARK_Y_INITIAL;

// life_trail_set's last result, which only its next call reads
int life_gain = 0;

// clamp part to the range 0.01 to 1 for flame size and alpha
inline float flame_fraction(float part)
{
    if (part > 1.0F) {
        part = 1.0F;
    } else if (part < 0.01F) {
        part = 0.01F;
    }
    return part;
}

#define FLAME_FRAMES 17 // the frames of a flame's animation

// a flame's frame at turn, 0 to FLAME_FRAMES - 1. each frame lasts two turns
inline unsigned int flame_frame(unsigned int turn)
{
    unsigned int frame = turn % (FLAME_FRAMES * 2) / 2;
    if (frame > FLAME_FRAMES) {
        frame = FLAME_FRAMES;
    }
    return frame;
}

// set panel to a plain rectangle from its top left. the caller sets its color
// and its order
static inline void meter_panel_set(Panel *panel, short x, short y, short width,
                                   short height)
{
    panel->color_top_right = panel->color_bottom_left =
        panel->color_bottom_right = OPAQUE_BLACK;
    panel->x = x;
    panel->y = y;
    panel->width = width;
    panel->height = height;
    panel->anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel->blend = QUAD_BLEND_ALPHA;
    panel->blended = 0;
    panel->outline = 0;
}

// put the trail at rest on missing, the life missing
static inline void life_trail_rest(unsigned short missing)
{
    life_trail_left = 0;
    life_trail_total = missing;
    life_missing_shown = missing;
    life_missing = missing;
    life_trail_delay = 0;
}

void life_meter_reset(void)
{
    unsigned short max = character_infos[0].health_max_total;
    unsigned short missing = max - character_infos[0].health_total;
    life_meter_max = max;
    life_meter_length = max;
    life_trail_rest(missing);
    meter_segments_reset();
}

void meter_segments_reset(void)
{
    unsigned short points = character_infos[0].points;
    for (int i = 0; i < METER_SEGMENTS; i++) {
        meter_segments[i].random = rand();
        meter_segments[i].steps_left = 0;
        if (points - i * METER_SEGMENT_FILL <= 0) {
            meter_segments[i].state = METER_SEGMENT_EMPTY;
        } else if (points < METER_SEGMENT_FILL) {
            meter_segments[i].state = METER_SEGMENT_EMPTY;
        } else {
            meter_segments[i].state = points >= (i + 1) * METER_SEGMENT_FILL
                                          ? METER_SEGMENT_FULL
                                          : METER_SEGMENT_EMPTY;
        }
    }
}

// from the image of an item's mark in the HUD to that in the menu
#define MENU_MARK_OFFSET 0x71

void life_meter_draw(unsigned short id, unsigned short life, unsigned short max,
                     unsigned short fill, unsigned short capacity)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    unsigned short cost = item_cost(id);
    unsigned short script_total = player_script_total;
    int mark = item_mark_image(id);
    int paused = 0;
    int grew = 0;
    unsigned char layout = life_meter_layout;
    if ((layout == LIFE_METER_PLAY && hud_shown != 1) ||
        (layout != LIFE_METER_SAVES && map_state != MAP_STATE_STARTED &&
         map_state != MAP_STATE_RUNNING)) {
        return;
    }
    int x = life_meter_layouts[layout].x;
    int y = life_meter_layouts[layout].y;
    float bar_x = life_meter_layouts[layout].bar_x;
    int bar_y = life_meter_layouts[layout].bar_y;
    item_mark_x = life_meter_layouts[layout].mark_x;
    item_mark_y = life_meter_layouts[layout].mark_y;
    int border[3];
    border[0] = life_meter_layouts[layout].border[0];
    border[1] = life_meter_layouts[layout].border[1];
    border[2] = life_meter_layouts[layout].border[2];
    switch (layout) {
    case LIFE_METER_MENU:
        if (mark > 0) {
            mark += MENU_MARK_OFFSET;
        }
        break;
    default:
        if (world_paused) {
            paused = 1;
        }
        break;
    }
    // @hack type: the paused and running paths use different precision for the
    // same scale
    long double layout_scale = 0.68;
    float scale = paused ? meter_scale : (float)layout_scale;
    int left_whole = float_to_int(x * scale + bar_x);
    short top = bar_y + float_to_int(y * scale);
    float left = (short)left_whole;
    if (life_meter_max < max) {
        grew = 1;
        life_meter_length = life_meter_max;
        if (!world_paused) {
            bank_sound_start(METER_GAIN_SOUND, SOUND_NO_UNIT);
            scale = meter_scale;
        }
    } else if (life_meter_max > max) {
        life_meter_max = max;
        life_meter_length = max;
    }
    // @bug logic: only an exact match stops the growth. menu upgrades use
    // LIMIT_HEALTH_STEP, a multiple of four. after a scripted rise that isn't
    // one, the length grows at every draw until max changes or the meter is
    // reset
    if (life_meter_length != life_meter_max) {
        life_meter_length += 4;
    }
    // reach is the bar's length at max. length is the border's length at
    // life_meter_length. each is bar_length while max is script_total or
    // less, and longer in proportion past it
    float reach;
    float length;
    float stretch;
    if (max > script_total) {
        float step = bar_length / script_total;
        reach = (max - script_total) * step + bar_length;
        length = (life_meter_length - script_total) * step + bar_length;
        stretch = (float)life_meter_length / script_total;
    } else {
        length = bar_length;
        reach = length;
        stretch = 1.0F;
    }
    float most = max;
    // the bar's pixels a point of life. a max below 100 counts as 100
    float per_life = reach / (most > 100.0F ? most : 100.0F) * scale;
    // the bar's shade, a pixel past the border's length all round
    panel_shade_queue(
        float_to_int(left) - 1, top - 1,
        float_to_int((length / (most > 100.0F ? most : 100.0F) * scale) *
                     most) +
            2,
        float_to_int(15 * meter_scale), hud_level);
    // the mark's shade
    panel_shade_queue(x + float_to_int(16 * meter_scale),
                      y + float_to_int(28.75F * meter_scale),
                      float_to_int(44 * meter_scale),
                      float_to_int(44 * meter_scale), hud_level);
    unsigned int trail_color;
    float filled;
    float trail;
    if (life_meter_restart == 0 && grew == 0) {
        life_gain = life_trail_set(life_gain, max, life);
    } else {
        unsigned short missing = max - life;
        life_trail_rest(missing);
        life_meter_restart = 0;
        life_meter_max = max;
    }
    // the bar shows the life, and past it the trail shows in red the loss
    // still to follow. during a gain the bar stops short of the life by the
    // gain still to follow, which the trail shows in blue
    if (life_trail_left < 0) {
        int before = life + life_trail_left;
        trail_color = 0xff00a8ff;
        filled = ceil(before * per_life);
        trail = floor(life * per_life) - filled;
    } else {
        trail_color = 0xffff0000;
        filled = ceil(life * per_life);
        // @hack type: promote the product to double
        trail = (float)floor((double)(life_trail_left * per_life));
    }
    if (paused != 1) {
        life_trail_step(max, life);
    }
    if (trail > 0.0F) {
        panel_color_queue(float_to_int(filled + left), top, float_to_int(trail),
                          float_to_int(13 * meter_scale), trail_color,
                          hud_level);
    }
    if (filled > 0.0F) {
        life_bar_queue(life, max, float_to_int(left), top, float_to_int(filled),
                       float_to_int(13 * meter_scale), hud_level);
    }
    life_meter_border_queue(border, x, y - 2, stretch, hud_level);
    if (mark > 0) {
        item_mark_queue(mark, fill, cost, item_mark_x + 1, item_mark_y,
                        hud_level);
    }
    if (capacity > 0) {
        meter_segments_draw(capacity, fill, cost);
    }
}

#define ITEM_MARK_OTHER_IMAGE 0x11f

// the image of id's mark, or ITEM_MARK_OTHER_IMAGE where item_marks has none
int item_mark_image(unsigned short id)
{
    int image = ITEM_MARK_OTHER_IMAGE;
    ItemMark *mark = item_marks;
    if (id >= ITEM_NONE) {
        return image;
    }
    while (mark->item != ITEM_NONE) {
        if (id == mark->item) {
            image = mark->image;
            break;
        }
        mark++;
    }
    return image;
}

// advance the gauge's segment at index by a step: toward METER_SEGMENT_FULL if
// fill covers it whole, or else toward METER_SEGMENT_EMPTY. in LIFE_METER_SAVES
// it takes the new state at once
void meter_segment_step(MeterSegment *segment, unsigned short fill, int index,
                        unsigned short unused)
{
    unsigned short next;
    int start = index * METER_SEGMENT_FILL;
    if (fill - start > 0 && fill >= METER_SEGMENT_FILL &&
        fill >= start + METER_SEGMENT_FILL) {
        next = METER_SEGMENT_FULL;
        if (life_meter_layout != LIFE_METER_SAVES &&
            (segment->state == METER_SEGMENT_EMPTY ||
             segment->state == METER_SEGMENT_NONE) &&
            segment->steps_left == 0) {
            segment->state = METER_SEGMENT_FILLING;
            segment->steps_left = SIXTIETHS_IN_STEPS(SEGMENT_TURN);
        }
    } else {
        if (life_meter_layout != LIFE_METER_SAVES &&
            segment->state == METER_SEGMENT_FULL && segment->steps_left == 0) {
            segment->state = METER_SEGMENT_EMPTYING;
            segment->steps_left = SIXTIETHS_IN_STEPS(SEGMENT_TURN);
        }
        next = METER_SEGMENT_EMPTY;
    }
    if (segment->steps_left) {
        segment->steps_left--;
    } else {
        segment->state = next;
    }
}

// a flame's first frame and the segment under it: in LIFE_METER_MENU, in the
// other layouts, and in the results
#define MENU_FLAME_IMAGE 0x195
#define MENU_SEGMENT_IMAGE 0x1a7
#define FLAME_IMAGE 0xd9
#define SEGMENT_IMAGE 0xeb
#define RESULTS_FLAME_IMAGE 0x21e
#define RESULTS_SEGMENT_IMAGE 0x230
// the first segment's place and its flame's y, scaled. the two share an x
#define SEGMENT_X (METER_SEGMENT_X * METER_SEGMENT_SCALE)
#define SEGMENT_Y (METER_SEGMENT_Y * METER_SEGMENT_SCALE)
#define FLAME_Y (91 * METER_SEGMENT_SCALE)
// the same on the results screen
#define RESULTS_SEGMENT_X 306
#define RESULTS_SEGMENT_Y 324
#define RESULTS_FLAME_Y 318

// draw the gauge of fill out of capacity under the meter, and advance each
// segment drawn by a step
void meter_segments_draw(unsigned short capacity, unsigned short fill,
                         unsigned short unused)
{
    float fade = 1.0F;
    int sounded = 0;
    int segment_image, flame_image;
    int step, flame_step;
    switch (life_meter_layout) {
    case LIFE_METER_MENU:
        meter_segment_x = float_to_int(SEGMENT_X) + 59;
        meter_segment_y = float_to_int(SEGMENT_Y) + 92;
        meter_flame_x = float_to_int(SEGMENT_X) + 59;
        meter_flame_y = float_to_int(FLAME_Y) + 92;
        flame_image = MENU_FLAME_IMAGE;
        segment_image = MENU_SEGMENT_IMAGE;
        step = float_to_int(meter_segment_spacing * METER_SEGMENT_SCALE);
        flame_step = float_to_int(meter_flame_spacing * METER_SEGMENT_SCALE);
        break;
    default:
        meter_segment_x = float_to_int(SEGMENT_X) + 10;
        meter_segment_y = float_to_int(SEGMENT_Y) + 6;
        meter_flame_x = float_to_int(SEGMENT_X) + 10;
        meter_flame_y = float_to_int(FLAME_Y) + 6;
        flame_image = FLAME_IMAGE;
        segment_image = SEGMENT_IMAGE;
        step = float_to_int(meter_segment_spacing * METER_SEGMENT_SCALE);
        flame_step = float_to_int(meter_flame_spacing * METER_SEGMENT_SCALE);
        break;
    }
    unsigned short count = capacity / METER_SEGMENT_FILL;
    if (count > METER_SEGMENTS) {
        count = METER_SEGMENTS;
    }
    Sprite sprite;
    unsigned int flame_x = 0;
    unsigned short turn_index = 0;
    MeterSegment *segment = meter_segments;
    unsigned short fill_index = 0;
    unsigned short step_index = 0;
    for (unsigned short i = 0; i < count; flame_x += flame_step, ++step_index,
                        ++turn_index, ++fill_index, ++i, ++segment) {
        int end = (fill_index + 1) * METER_SEGMENT_FILL;
        int &turn = meter_flame_draws[turn_index];
        ++turn;
        sprite_init(&sprite, segment_image, step * i + meter_segment_x,
                    meter_segment_y, 0x1d6);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_END);
        // @bug logic: an emptying segment uses fade before updating it. the
        // previous filling or emptying segment supplies the value, or it starts
        // at 1. at full opacity this image hides the fading copy drawn below
        float shown = segment->state != METER_SEGMENT_EMPTYING ? 1.0F : fade;
        sprite.alpha = hud_level * shown;
        sprite.scale_x = METER_SEGMENT_SCALE;
        sprite.scale_y = METER_SEGMENT_SCALE;
        sprite_queue(&sprite);
        meter_segment_step(segment, fill, step_index, unused);
        // fade controls the second draw of an emptying segment. it stays zero
        // as the flame grows and rises to one as the flame goes out
        if (segment->state == METER_SEGMENT_EMPTYING) {
            int elapsed =
                SIXTIETHS_IN_STEPS(SEGMENT_TURN) - segment->steps_left;
            float wide, tall, alpha;
            int length = SIXTIETHS_IN_STEPS(FLAME_SWELL_TIME);
            if (elapsed < length) {
                float part = flame_fraction((1.0F / length) * elapsed);
                alpha = 1.0F;
                wide = part * 0.4F + 1.0F;
                tall = part * 0.6F + 1.0F;
                fade = 0.0F;
            } else {
                float part = flame_fraction(
                    1.0F - (1.0F / length) * (elapsed - FLAME_SWELL_TIME));
                wide = part * 1.4F;
                tall = 1.6F;
                alpha = part;
                fade = 1.0F - part;
            }
            unsigned int frame = flame_frame(turn);
            sprite.alpha = alpha * hud_level;
            sprite.image = flame_image + frame;
            sprite.x = flame_x + meter_flame_x;
            sprite.y = meter_flame_y;
            sprite.order = 0x1d7;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.scale_x = wide * FLAME_SCALE_X;
            sprite.scale_y = tall * METER_SEGMENT_SCALE;
            sprite_queue(&sprite);
        } else if (segment->state == METER_SEGMENT_FILLING) {
            int elapsed =
                SIXTIETHS_IN_STEPS(SEGMENT_TURN) - segment->steps_left;
            float wide, tall, alpha;
            if (life_meter_layout == LIFE_METER_MENU &&
                elapsed == SIXTIETHS_IN_STEPS(FLAME_RISE_TIME) && !sounded) {
                bank_sound_start(SEGMENT_FILL_SOUND, SOUND_NO_UNIT);
                sounded = 1;
            }
            int length = SIXTIETHS_IN_STEPS(FLAME_RISE_TIME);
            if (elapsed < length) {
                float part = flame_fraction((1.0F / length) * elapsed);
                wide = part * 1.4F;
                tall = part * 1.6F;
                alpha = part;
                fade = part;
            } else {
                int tail = SIXTIETHS_IN_STEPS(FLAME_SETTLE_TIME);
                float part = flame_fraction(
                    1.0F - (1.0F / tail) * (elapsed - FLAME_RISE_TIME));
                wide = part * 0.4F + 1.0F;
                tall = part * 0.6F + 1.0F;
                alpha = 1.0F;
                fade = 0.0F;
            }
            unsigned int frame = flame_frame(turn);
            sprite.alpha = alpha * hud_level;
            sprite.image = flame_image + frame;
            sprite.x = flame_x + meter_flame_x;
            sprite.y = meter_flame_y;
            sprite.order = 0x1d7;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.scale_x = wide * FLAME_SCALE_X;
            sprite.scale_y = tall * METER_SEGMENT_SCALE;
            sprite_queue(&sprite);
        }
        int over = fill - fill_index * METER_SEGMENT_FILL;
        if (over <= 0) {
            sprite.image = segment_image;
            sprite.x = step * i + meter_segment_x;
            sprite.y = meter_segment_y;
            sprite.order = 0x1d6;
            sprite.blend = QUAD_BLEND_ALPHA;
            shown = segment->state != METER_SEGMENT_EMPTYING ? 1.0F : fade;
            sprite.alpha = hud_level * shown;
            sprite.scale_x = METER_SEGMENT_SCALE;
            sprite.scale_y = METER_SEGMENT_SCALE;
            sprite_queue(&sprite);
        } else if (fill >= METER_SEGMENT_FILL) {
            if (fill >= end) {
                sprite.image = flame_image + flame_frame(turn);
                sprite.x = flame_x + meter_flame_x;
                sprite.y = meter_flame_y;
                sprite.order = 0x1d6;
                shown = 1.0F;
                sprite.blend = QUAD_BLEND_ADD_ALPHA;
                sprite.scale_x = FLAME_SCALE_X;
                sprite.scale_y = METER_SEGMENT_SCALE;
                if (segment->state == METER_SEGMENT_EMPTYING) {
                    shown = fade;
                }
                sprite.alpha = hud_level * shown;
                if (segment->state != METER_SEGMENT_FILLING) {
                    sprite_queue(&sprite);
                }
            } else {
                // @hack type: keep the fifths in a 16-bit word
                sprite.image =
                    segment_image +
                    (unsigned short)(over / (METER_SEGMENT_FILL / 5));
                sprite.x = step * i + meter_segment_x;
                sprite.y = meter_segment_y;
                sprite.order = 0x1d6;
                sprite.blend = QUAD_BLEND_ALPHA;
                shown = segment->state != METER_SEGMENT_EMPTYING ? 1.0F : fade;
                sprite.alpha = hud_level * shown;
                sprite.scale_x = METER_SEGMENT_SCALE;
                sprite.scale_y = METER_SEGMENT_SCALE;
                sprite_queue(&sprite);
            }
        }
    }
}

// queue a black rectangle at half of alpha
void panel_shade_queue(short x, short y, short width, short height, float alpha)
{
    Panel panel;
    meter_panel_set(&panel, x, y, width, height);
    panel.color = 0xbf000000;
    panel.order = 0x1cc;
    panel_set_alpha(&panel, alpha * 0.5F);
    panel_queue(&panel);
}

// a trail's wait, in steps. a change of TRAIL_DELAY_MOVE or less has none
#define TRAIL_LOSS_DELAY 60
#define TRAIL_GAIN_DELAY 30
#define TRAIL_DELAY_MOVE 10

// start a trail when missing health changes, except on the save screen or
// during a gain. a new trail returns its negative length for a gain or 0 for a
// loss. without a new trail, return the incoming gain unchanged
int life_trail_set(int gain, unsigned short max, unsigned short life)
{
    int missing = (unsigned short)(max - life);
    int before = life_missing;
    int change = missing - before;
    int distance;
    if (change > 0) {
        distance = change;
    } else {
        missing = (unsigned short)(max - life);
        distance = before - missing;
    }
    if (life_meter_layout != LIFE_METER_SAVES &&
        life_trail_state != LIFE_TRAIL_GAIN && before != missing) {
        int trail = missing - life_missing_shown;
        life_missing = missing;
        life_trail_left = trail;
        life_trail_total = trail;
        gain = trail < 0 ? trail : 0;
        // @hack type: compare the distance as a 16-bit word
        if (trail > 0) {
            life_trail_delay = (unsigned short)distance > TRAIL_DELAY_MOVE
                                   ? TRAIL_LOSS_DELAY
                                   : 0;
            life_trail_state = LIFE_TRAIL_LOSS;
        } else {
            life_trail_delay = (unsigned short)distance > TRAIL_DELAY_MOVE
                                   ? TRAIL_GAIN_DELAY
                                   : 0;
            life_trail_state = LIFE_TRAIL_GAIN;
        }
    }
    return gain;
}

// smallest distance a trail moves in one step while more than that
// distance remains
#define TRAIL_STEP_LEAST 8

// advance the trail one step and reset it when a gain finishes
void life_trail_step(unsigned short max, unsigned short life)
{
    if (life_trail_delay > 0) {
        life_trail_delay--;
        // the menu plays the gain sound with one step of delay left
        if (life_meter_layout == LIFE_METER_MENU && life_trail_delay == 1 &&
            life_trail_left < 0) {
            bank_sound_start(METER_GAIN_SOUND, SOUND_NO_UNIT);
        }
        return;
    }
    // a step moves the trail a hundredth of its total, TRAIL_STEP_LEAST at the
    // least, and no further than it has left
    if (life_trail_left != 0) {
        short step = life_trail_total / 100;
        if (step) {
            if (ABS(step) > ABS(life_trail_left)) {
                step = life_trail_left;
            } else if (ABS(step) < TRAIL_STEP_LEAST) {
                step = ABS(life_trail_left) > TRAIL_STEP_LEAST
                           ? (life_trail_total > 0 ? TRAIL_STEP_LEAST
                                                   : -TRAIL_STEP_LEAST)
                           : life_trail_left;
            }
        } else {
            step = ABS(life_trail_left) > TRAIL_STEP_LEAST
                       ? (life_trail_total > 0 ? TRAIL_STEP_LEAST
                                               : -TRAIL_STEP_LEAST)
                       : life_trail_left;
        }
        life_trail_left -= step;
        life_missing_shown += step;
        return;
    }
    if (life_trail_state == LIFE_TRAIL_GAIN) {
        unsigned short missing = max - life;
        life_trail_total = missing;
        life_missing_shown = missing;
        life_missing = missing;
        life_trail_state = LIFE_TRAIL_IDLE;
        life_trail_left = 0;
        life_trail_delay = 0;
        life_meter_restart = 0;
        life_meter_max = max;
    }
}

void panel_color_queue(short x, short y, short width, short height,
                       unsigned int color, float alpha)
{
    Panel panel;
    meter_panel_set(&panel, x, y, width, height);
    panel.color = color;
    panel.order = 0x1cd;
    panel_set_alpha(&panel, alpha);
    panel_queue(&panel);
}

// queue the bar, coloured by the share of max it shows. during a gain it shows
// the life less the gain still to follow. at a share of 0.15 or less the bar
// pulses
void life_bar_queue(unsigned short life, unsigned short max, short x, short y,
                    short width, short height, float alpha)
{
    float part;
    if (life_trail_left < 0) {
        part = (float)(life + life_trail_left) / (float)max;
    } else {
        part = (float)life / max;
    }
    unsigned int colors[4];
    float t;
    if (part >= 0.7F) {
        t = (1.0F - part) * (1.0F / 0.3F);
        bar_colors_blend(colors, 0xff9063d7, 0xffa779d7, 0xffbf71a0, t);
    } else if (part >= 0.5F) {
        t = (0.7F - part) * (1.0F / (0.7F - 0.5F));
        bar_colors_blend(colors, 0xffa779d7, 0xffbf71a0, 0xffffa44a, t);
    } else if (part >= 0.3F) {
        t = (0.5F - part) * (1.0F / (0.5F - 0.3F));
        bar_colors_blend(colors, 0xffbf71a0, 0xffffa44a, 0xffff3f3b, t);
    } else {
        t = (0.3F - part) * (1.0F / 0.3F);
        bar_colors_blend(colors, 0xffffa44a, 0xffff3f3b, 0xffff3f3b, t);
    }
    if (part <= 0.15F) {
        life_bar_pulse_steps++;
        float light =
            pulse_between(life_bar_pulse_steps, steps_per_second / 3, 64, 230);
        for (int i = 0; i < 4; i++) {
            colors[i] = color_scale(colors[i], light, 1.0F);
        }
    } else {
        life_bar_pulse_steps = 0;
    }
    Panel panel;
    meter_panel_set(&panel, x, y, width, height);
    panel.color = colors[0];
    panel.color_top_right = colors[1];
    panel.color_bottom_left = colors[2];
    panel.color_bottom_right = colors[3];
    panel.blended = 1;
    panel.order = 0x1cd;
    panel_set_alpha(&panel, alpha);
    panel_queue(&panel);
}

// the border's middle past its left end, in pixels
#define BORDER_MIDDLE_X 51.0F

// queue the border at (x, y): its left end, its middle at stretch times its
// width, and its right end after that. the middle's image is bar_length wide
void life_meter_border_queue(const int *images, short x, short y, float stretch,
                             float alpha)
{
    Sprite sprite;
    sprite_init(&sprite, images[0], x, y, 0x1ce);
    sprite.scale_x = meter_scale;
    sprite.scale_y = meter_scale;
    sprite.alpha = alpha;
    sprite_queue(&sprite);
    sprite.image = images[1];
    // @hack spelling: convert BORDER_MIDDLE_X at runtime
    sprite.x = x + float_to_int(BORDER_MIDDLE_X);
    sprite.scale_x = stretch * meter_scale;
    sprite_queue(&sprite);
    sprite.image = images[2];
    sprite.x += float_to_int(sprite.scale_x * bar_length);
    sprite.scale_x = meter_scale;
#ifdef NGB_ARM64
    if (sprite_queue(&sprite) && life_meter_layout == LIFE_METER_PLAY) {
        draw_list_mark_life_meter();
    }
#else
    sprite_queue(&sprite);
#endif
}

// the mark's shade while fill is below the item's cost
#define ITEM_MARK_DIM 0.6F

void item_mark_queue(int image, unsigned short fill, unsigned short cost, int x,
                     int y, float alpha)
{
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    float shade = 1.0F;
    if (fill < cost) {
        shade = ITEM_MARK_DIM;
    }
    Sprite sprite;
    sprite_init(&sprite, image, x, y, 0x1cd);
    sprite.color = color_pack(&white.x);
    if (life_meter_layout == LIFE_METER_SAVES) {
        sprite.scale_x = 0.8F;
        sprite.scale_y = 0.8F;
        sprite.x = x - 4;
        sprite.y = y - 3;
    } else {
        sprite.scale_x = 0.85F;
        sprite.scale_y = 0.85F;
        sprite.x = x + 9;
        sprite.y = y + 6;
    }
    sprite.alpha = alpha;
    sprite.shade = shade;
    sprite_queue(&sprite);
}

void meter_segments_queue(unsigned short capacity, unsigned short fill,
                          int unused, float alpha, int y)
{
    // each field of sprite is set before its first queue
    Sprite sprite;
    int step = float_to_int(meter_segment_spacing * METER_SEGMENT_SCALE);
    int flame_step = float_to_int(meter_flame_spacing * METER_SEGMENT_SCALE);
    unsigned short count = capacity / METER_SEGMENT_FILL;
    if (count > METER_SEGMENTS) {
        count = METER_SEGMENTS;
    }
    unsigned short flame_x = 0;
    unsigned short segment_x = 0;
    MeterSegment *segment = meter_segments;
    for (unsigned short i = 0; i < count;
         flame_x += flame_step, ++i, segment_x += step, ++segment) {
        int end = (i + 1) * METER_SEGMENT_FILL;
        int &turn = meter_flame_draws[i];
        float fade;
        sprite.flip_x = SPRITE_UNFLIPPED;
        sprite.flip_y = SPRITE_UNFLIPPED;
        sprite.shade = 1.0F;
        sprite.angle = 0.0F;
        sprite.color = OPAQUE_WHITE;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_END);
        ++turn;
        meter_segment_step(segment, fill, i, unused);
        if (segment->state == METER_SEGMENT_EMPTYING) {
            int elapsed =
                SIXTIETHS_IN_STEPS(SEGMENT_TURN) - segment->steps_left;
            int length = SIXTIETHS_IN_STEPS(FLAME_SWELL_TIME);
            float wide, tall, shown;
            if (elapsed < length) {
                float part = flame_fraction((1.0F / length) * elapsed);
                shown = 1.0F;
                wide = part * 0.4F + 1.0F;
                tall = part * 0.6F + 1.0F;
                fade = 0.0F;
            } else {
                float part = flame_fraction(
                    1.0F - (1.0F / length) * (elapsed - FLAME_SWELL_TIME));
                wide = part * 1.4F;
                tall = 1.6F;
                shown = part;
                fade = 1.0F - part;
            }
            sprite.image = flame_frame(turn) + RESULTS_FLAME_IMAGE;
            sprite.x = RESULTS_SEGMENT_X + flame_x;
            sprite.y = y + RESULTS_FLAME_Y;
            sprite.order = 0x1cd;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.alpha = shown * alpha;
            sprite.scale_x = wide * FLAME_SCALE_X;
            sprite.scale_y = tall * METER_SEGMENT_SCALE;
            sprite_queue(&sprite);
        }
        int over = fill - i * METER_SEGMENT_FILL;
        if (over <= 0) {
            sprite.image = RESULTS_SEGMENT_IMAGE;
            sprite.x = RESULTS_SEGMENT_X + segment_x;
            sprite.y = y + RESULTS_SEGMENT_Y;
            sprite.order = 0x1cc;
            sprite.blend = QUAD_BLEND_ALPHA;
            sprite.alpha =
                (segment->state != METER_SEGMENT_EMPTYING ? 1.0F : fade) *
                alpha;
            sprite.scale_x = METER_SEGMENT_SCALE;
            sprite.scale_y = METER_SEGMENT_SCALE;
            sprite_queue(&sprite);
        }
        // @hack redundant: the last branch also handles fills below one segment
        else if (fill < METER_SEGMENT_FILL) {
            // @hack type: both fill paths narrow fifths to 16 bits
            sprite.image = (unsigned short)(fill / (METER_SEGMENT_FILL / 5)) +
                           RESULTS_SEGMENT_IMAGE;
            sprite.x = RESULTS_SEGMENT_X + segment_x;
            sprite.y = y + RESULTS_SEGMENT_Y;
            sprite.order = 0x1cc;
            sprite.blend = QUAD_BLEND_ALPHA;
            sprite.alpha =
                (segment->state != METER_SEGMENT_EMPTYING ? 1.0F : fade) *
                alpha;
            sprite.scale_x = METER_SEGMENT_SCALE;
            sprite.scale_y = METER_SEGMENT_SCALE;
            sprite_queue(&sprite);
        } else if (fill >= end) {
            sprite.image = flame_frame(turn) + RESULTS_FLAME_IMAGE;
            sprite.x = RESULTS_SEGMENT_X + flame_x;
            sprite.y = y + RESULTS_FLAME_Y;
            sprite.order = 0x1cd;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.scale_x = FLAME_SCALE_X;
            sprite.scale_y = METER_SEGMENT_SCALE;
            sprite.alpha =
                (segment->state != METER_SEGMENT_EMPTYING ? 1.0F : fade) *
                alpha;
            sprite_queue(&sprite);
            sprite.image = RESULTS_SEGMENT_IMAGE;
            sprite.x = RESULTS_SEGMENT_X + segment_x;
            sprite.y = y + RESULTS_SEGMENT_Y;
            sprite.order = 0x1cc;
            sprite.blend = QUAD_BLEND_ALPHA;
            sprite.alpha =
                (segment->state != METER_SEGMENT_EMPTYING ? 1.0F : fade) *
                alpha;
            sprite.scale_x = METER_SEGMENT_SCALE;
            sprite.scale_y = METER_SEGMENT_SCALE;
            sprite_queue(&sprite);
        } else {
            sprite.image = (unsigned short)(over / (METER_SEGMENT_FILL / 5)) +
                           RESULTS_SEGMENT_IMAGE;
            sprite.x = RESULTS_SEGMENT_X + segment_x;
            sprite.y = y + RESULTS_SEGMENT_Y;
            sprite.order = 0x1cc;
            sprite.blend = QUAD_BLEND_ALPHA;
            sprite.alpha =
                (segment->state != METER_SEGMENT_EMPTYING ? 1.0F : fade) *
                alpha;
            sprite.scale_x = METER_SEGMENT_SCALE;
            sprite.scale_y = METER_SEGMENT_SCALE;
            sprite_queue(&sprite);
        }
    }
}
