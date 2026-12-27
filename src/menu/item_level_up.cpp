// the level-up over the item view. the picture of the item to spend pulses over
// the item it raises. once the level-up runs, copies of it spiral in, and then
// it flies to the new level's place in the row

#include <math.h>
#include <xbox.h>
#include "item/level.h"
#include "item/table.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/inventory.h"
#include "menu/item_view.h"
#include "menu/pages.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "sound/play.h"
#include "system/main.h"
#include "ui/draw_list.h"
#include "ui/pulse.h"
#include "ui/sprite.h"
#include "unit/unit.h"

#define SPIRAL_PIECES 10

Panel level_up_wash; // magenta, over the screen as the copies spiral in

Sprite level_up_mark; // over the new level's place as it lights

Panel level_up_white_wash; // over the screen as the picture flies

Sprite level_up_lit_piece; // the new level's piece

Sprite level_up_picture;

Sprite level_up_glow;

Panel level_up_shade;

Sprite level_up_spiral[SPIRAL_PIECES];

Sprite level_up_flash; // a copy of the picture that swells as it fades

#define GLOW_IMAGE 0x27
#define MARK_IMAGE 0x1e1
#define GLOW_Y 242 // never seen: the glow moves to the picture first
#define GLOW_SCALE 7.0F // as it fades in
#define SHADE_ORDER 0x1de
#define PICTURE_ORDER 0x1e0
#define GLOW_ORDER 0x1e1
#define FLASH_ORDER 0x1e8
#define WHITE_WASH_ORDER 0x1e9
#define WASH_ORDER 0x1ea
// the panels' colors, as 0xrrggbb
#define SHADE_COLOR 0
#define WHITE_WASH_COLOR 0xffffe1
#define WASH_COLOR 0xe400e1

void item_level_up_prepare(unsigned short image)
{
    item_level_up_mode = ITEM_LEVEL_UP_SHOWN;
    level_up_steps = 0;
    level_up_lit = 0;
    // @hack type: stores the scale in scale.x of a Vector instead of a float
    Vector scale;
    scale.x = (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)
                  ? ITEM_PICTURE_WIDESCREEN_SQUEEZE
                  : 1.0F;
    sprite_init(&level_up_picture, image, ITEM_PICTURE_X, ITEM_PICTURE_Y,
                PICTURE_ORDER);
    level_up_picture.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    level_up_picture.alpha = 1.0F;
    level_up_picture.scale_x = scale.x;
    sprite_init(&level_up_flash, image, ITEM_PICTURE_X, ITEM_PICTURE_Y,
                FLASH_ORDER);
    level_up_flash.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    level_up_flash.alpha = 1.0F;
    level_up_flash.scale_x = scale.x;
    Sprite *piece = level_up_spiral;
    for (int i = 0; i < SPIRAL_PIECES; i++, piece++) {
        sprite_init(piece, image, ITEM_PICTURE_X, ITEM_PICTURE_Y,
                    PICTURE_ORDER);
        piece->anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        piece->alpha = 1.0F;
        piece->scale_x = scale.x;
    }
    sprite_init(&level_up_glow, GLOW_IMAGE, ITEM_PICTURE_X, GLOW_Y, GLOW_ORDER);
    level_up_glow.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    level_up_glow.scale_x = level_up_glow.scale_y = GLOW_SCALE;
    level_up_glow.alpha = 0.0F;
    sprite_init(&level_up_mark, MARK_IMAGE, 0, 0, PICTURE_ORDER);
    level_up_mark.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    level_up_mark.alpha = 0.0F;
    sprite_init(&level_up_lit_piece, ITEM_LEVEL_LIT_IMAGE, 0, 0, PICTURE_ORDER);
    level_up_lit_piece.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    level_up_lit_piece.alpha = 0.0F;
    panel_cover_screen(&level_up_shade, SHADE_ORDER);
    panel_set_colors(&level_up_shade, SHADE_COLOR);
    panel_cover_screen(&level_up_wash, WASH_ORDER);
    level_up_wash.blend = QUAD_BLEND_ADD_ALPHA;
    panel_set_colors(&level_up_wash, WASH_COLOR);
    panel_cover_screen(&level_up_white_wash, WHITE_WASH_ORDER);
    level_up_white_wash.blend = QUAD_BLEND_ADD_ALPHA;
    panel_set_colors(&level_up_white_wash, WHITE_WASH_COLOR);
}

void item_level_up_start(void)
{
    unsigned short item = item_shown;
    unsigned char level = item_level(item);
    int top = item_chain_top_level(item);
    int offset = (ITEM_TOP_LEVEL_MOST - top) * ITEM_LEVEL_SPACING;
    if (!item_has_levels_inline(item)) {
        return;
    }
    if (level == ITEM_LEVEL_NONE || top < 0 || level == top) {
        return;
    }
    level_up_raised_item = item;
    item_level_up_mode = ITEM_LEVEL_UP_RUNNING;
    level_up_steps = 0;
    level_up_lit = 0;
    short x = (level + 1) * ITEM_LEVEL_SPACING + ITEM_LEVEL_FIRST_X + offset;
    level_up_mark.x = x;
    level_up_mark.y = ITEM_LEVELS_Y;
    level_up_lit_piece.x = x;
    level_up_lit_piece.y = ITEM_LEVELS_Y;
}

// the steps of a level-up
#define LEVEL_UP_IN_STEP 20 // the shade is in, and the copies start in
#define LEVEL_UP_GLOW_STEP 40 // the glow starts to fade in
#define LEVEL_UP_FLY_STEP 80 // the picture starts to fly
#define LEVEL_UP_LANDED_STEP 110 // the new level starts to light
#define LEVEL_UP_LIT_STEP 130
#define LEVEL_UP_END_STEP 201 // the item is spent and the level raised
#define FLIGHT_STEPS (LEVEL_UP_LANDED_STEP - LEVEL_UP_FLY_STEP)
#define LIGHTING_STEPS (LEVEL_UP_LIT_STEP - LEVEL_UP_LANDED_STEP)
#define SPIRAL_SOUND 0xa0
#define SPIRAL_SOUND_STEP 25
#define FLY_SOUND 0x9f
#define LANDED_SOUND 0x9e
#define FLASH_STEPS 20 // the flash's, from LEVEL_UP_FLY_STEP
#define SPIRAL_STEPS 20 // each copy's, on its way in
#define SPIRAL_GAP 3 // the steps from one copy's start to the next's
#define SPIRAL_RADIUS 600.0F // where a copy starts, in pixels
// the picture's pulse before the level-up runs, in 255ths of full opacity
#define PULSE_HIGH 200
#define PULSE_LOW 64
#define PULSE_HALF 40 // the steps from one to the other

int item_level_up_step(void)
{
    unsigned int step = level_up_steps++;
    tabs_sides_lit = 0;
    if (item_level_up_mode == ITEM_LEVEL_UP_RUNNING) {
        switch (step) {
        case SPIRAL_SOUND_STEP:
            if (!units[0].sounds_and_effects_off) {
                bank_sound_start(SPIRAL_SOUND, 0);
            }
            break;
        case LEVEL_UP_FLY_STEP:
            if (!units[0].sounds_and_effects_off) {
                bank_sound_start(FLY_SOUND, 0);
            }
            break;
        case LEVEL_UP_LANDED_STEP:
            if (!units[0].sounds_and_effects_off) {
                bank_sound_start(LANDED_SOUND, 0);
            }
            break;
        }
        if (step <= LEVEL_UP_IN_STEP) {
            panel_set_alpha(&level_up_shade,
                            (step * (1.0F / LEVEL_UP_IN_STEP)) * 0.5F);
        } else if (step > LEVEL_UP_FLY_STEP && step <= LEVEL_UP_LANDED_STEP) {
            panel_set_alpha(
                &level_up_shade,
                (1.0F - (step - LEVEL_UP_FLY_STEP) * (1.0F / FLIGHT_STEPS)) *
                    0.5F);
        } else if (step > LEVEL_UP_LANDED_STEP) {
            panel_set_alpha(&level_up_shade, 0.0F);
        }
        if (step <= LEVEL_UP_IN_STEP) {
            panel_set_alpha(&level_up_wash, 0.0F);
        } else if (step <= LEVEL_UP_FLY_STEP) {
            panel_set_alpha(&level_up_wash,
                            ((step - LEVEL_UP_IN_STEP) *
                             (1.0F / (LEVEL_UP_FLY_STEP - LEVEL_UP_IN_STEP))) *
                                0.5F);
        } else if (step <= LEVEL_UP_LANDED_STEP) {
            panel_set_alpha(&level_up_wash, (1.0F - (step - LEVEL_UP_FLY_STEP) *
                                                        (1.0F / FLIGHT_STEPS)) *
                                                0.5F);
        } else {
            panel_set_alpha(&level_up_wash, 0.0F);
        }
        if (step > LEVEL_UP_FLY_STEP && step <= LEVEL_UP_LANDED_STEP) {
            panel_set_alpha(
                &level_up_white_wash,
                (1.0F - (step - LEVEL_UP_FLY_STEP) * (1.0F / FLIGHT_STEPS)) *
                    0.6F);
        } else {
            panel_set_alpha(&level_up_white_wash, 0.0F);
        }
        float part;
        if (step <= LEVEL_UP_IN_STEP) {
            level_up_picture.alpha =
                ((step * (1.0F / LEVEL_UP_IN_STEP)) * 0.5F) + 0.5F;
        } else if (step > LEVEL_UP_FLY_STEP && step <= LEVEL_UP_LANDED_STEP) {
            // @hack spelling: extra parentheses on part and flown, the flash
            // and spiral fractions and the spiral alpha
            part = ((step - LEVEL_UP_FLY_STEP) * (1.0F / FLIGHT_STEPS));
            float scale = (1.0F - part) * 0.7F + 0.3F;
            float flown = (part * part);
            level_up_picture.scale_y = scale;
            // @bug logic: the flight's scale drops the widescreen squeeze, so
            // on widescreen the picture widens by about a fifth as it takes
            // off. the flash's scale drops it too
            level_up_picture.scale_x = scale;
            // @hack type: casts each product to double for ceil. ceil can take
            // the float product directly
            level_up_picture.x =
                float_to_int(ceil((
                    double)(flown * (level_up_lit_piece.x - ITEM_PICTURE_X)))) +
                ITEM_PICTURE_X;
            level_up_picture.y =
                float_to_int(ceil((
                    double)(flown * (level_up_lit_piece.y - ITEM_PICTURE_Y)))) +
                ITEM_PICTURE_Y;
        } else if (step > LEVEL_UP_LANDED_STEP) {
            level_up_picture.alpha = 0.0F;
        }
        if (step > LEVEL_UP_FLY_STEP &&
            step <= LEVEL_UP_FLY_STEP + FLASH_STEPS) {
            part = ((step - LEVEL_UP_FLY_STEP) * (1.0F / FLASH_STEPS));
            level_up_flash.scale_x = level_up_flash.scale_y =
                part * 9.0F + 1.0F;
            level_up_flash.alpha = 1.0F - part;
        }
        // @hack redundant: every step passes the test on this else if. a bare
        // else covers the same cases
        else if (step <= LEVEL_UP_FLY_STEP || step > 10) {
            level_up_flash.alpha = 0.0F;
        }
        // each copy turns half a circle on its way in, and they start a tenth
        // of a circle apart
        Sprite *piece = level_up_spiral;
        for (int i = 0; i < SPIRAL_PIECES; i++, piece++) {
            int start = LEVEL_UP_IN_STEP + i * SPIRAL_GAP;
            if (step > start && step <= start + SPIRAL_STEPS) {
                part = ((step - start) * (1.0F / SPIRAL_STEPS));
                float left = 1.0F - part;
                // @hack spelling: build angle from left and two negative
                // factors instead of part * HALF_TURN_RADIANS - i *
                // (TURN_RADIANS / SPIRAL_PIECES)
                float angle = (i * -(TURN_RADIANS / SPIRAL_PIECES)) +
                              (left * -HALF_TURN_RADIANS) + HALF_TURN_RADIANS;
                piece->alpha = (1.0F - (part * part));
                float radius = left * SPIRAL_RADIUS;
                piece->x =
                    float_to_int(ceil(cos(angle) * radius)) + ITEM_PICTURE_X;
                piece->y =
                    float_to_int(ceil(sin(angle) * radius)) + ITEM_PICTURE_Y;
            } else {
                piece->alpha = 0.0F;
            }
        }
        if (step <= LEVEL_UP_GLOW_STEP) {
            level_up_glow.alpha = 0.0F;
        } else if (step <= LEVEL_UP_FLY_STEP) {
            level_up_glow.scale_x = level_up_glow.scale_y = GLOW_SCALE;
            level_up_glow.alpha =
                (step - LEVEL_UP_GLOW_STEP) *
                (1.0F / (LEVEL_UP_FLY_STEP - LEVEL_UP_GLOW_STEP));
            level_up_glow.x = level_up_picture.x;
            level_up_glow.y = level_up_picture.y;
        } else if (step <= LEVEL_UP_LANDED_STEP) {
            level_up_glow.alpha =
                1.0F - (step - LEVEL_UP_FLY_STEP) * (1.0F / FLIGHT_STEPS);
            level_up_glow.x = level_up_picture.x;
            level_up_glow.y = level_up_picture.y;
        } else if (step <= LEVEL_UP_LIT_STEP) {
            // @hack redundant: the fade calculated again for the scale
            part = (step - LEVEL_UP_LANDED_STEP) * (1.0F / LIGHTING_STEPS);
            level_up_glow.alpha = 1.0F - part;
            level_up_glow.scale_x = level_up_glow.scale_y =
                (1.0F - part) + 1.0F;
        } else {
            level_up_glow.alpha = 0.0F;
        }
        if (step <= LEVEL_UP_LANDED_STEP) {
            level_up_mark.alpha = 0.0F;
        } else if (step < LEVEL_UP_LIT_STEP) {
            level_up_mark.alpha =
                (step - LEVEL_UP_LANDED_STEP) * (1.0F / LIGHTING_STEPS);
        } else {
            level_up_mark.alpha = 1.0F;
        }
        // @hack redundant: the mark's alpha computed again for the lit piece
        if (step <= LEVEL_UP_LANDED_STEP) {
            level_up_lit_piece.alpha = 0.0F;
        } else if (step < LEVEL_UP_LIT_STEP) {
            level_up_lit_piece.alpha =
                (step - LEVEL_UP_LANDED_STEP) * (1.0F / LIGHTING_STEPS);
        } else {
            level_up_lit_piece.alpha = 1.0F;
        }
        if (step >= LEVEL_UP_LIT_STEP) {
            level_up_lit = 1;
        }
        if (step >= LEVEL_UP_END_STEP) {
            inventory_sublist_return();
            level_up_steps = 0;
            item_level_up_mode = ITEM_LEVEL_UP_NONE;
            level_up_lit = 0;
        }
        return 0;
    }
    level_up_picture.alpha =
        pulse(level_up_steps, PULSE_HIGH, PULSE_LOW, PULSE_HALF) *
        (1.0F / 255.0F);
    level_up_flash.alpha = 0.0F;
    for (int i = 0; i < SPIRAL_PIECES; i++) {
        level_up_spiral[i].alpha = 0.0F;
    }
    return 0;
}

int item_level_up_step_draw(void)
{
    int result = 0;
    Sprite *piece = level_up_spiral;
    if (item_level_up_mode == ITEM_LEVEL_UP_NONE) {
        return 0;
    }
    item_level_up_step();
    sprite_queue(&level_up_picture);
    sprite_queue(&level_up_flash);
    for (int i = 0; i < SPIRAL_PIECES; i++, piece++) {
        sprite_queue(piece);
    }
    sprite_queue(&level_up_glow);
    sprite_queue(&level_up_mark);
    sprite_queue(&level_up_lit_piece);
    panel_queue(&level_up_shade);
    panel_queue(&level_up_wash);
    panel_queue(&level_up_white_wash);
    if (item_level_up_mode == ITEM_LEVEL_UP_RUNNING) {
        result = 1;
    }
    return result;
}
