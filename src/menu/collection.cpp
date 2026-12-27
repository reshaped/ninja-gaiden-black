// the collection and its raises, and the points gauge's raise

#include <math.h>
#include <xbox.h>
#include "character/info.h"
#include "character/vitals.h"
#include "hud/hud.h"
#include "hud/life_meter.h"
#include "item/inventory.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "menu/inventory.h"
#include "menu/item_view.h"
#include "menu/pages.h"
#include "menu/status.h"
#include "menu/tabs.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "screen/screen.h"
#include "sound/play.h"
#include "system/main.h"
#include "ui/draw_list.h"
#include "ui/sprite.h"
#include "unit/unit.h"

#define GLOW_IMAGE 0x27
#define RAISE_SHADE_ORDER 0x1de // a ring's shade takes RAISE_MIDDLE_ORDER
#define RAISE_BACK_ORDER 0x1df
#define RAISE_MIDDLE_ORDER 0x1e0
#define RAISE_FRONT_ORDER 0x1e1
#define RING_AWAY_STEP 180 // the ring spins away and the row fades out

// where each piece lands and its glow stands, in pixels
short collection_piece_x[PIECES_SET] = {
#include "menu/collection/collection_piece_x.inc"
};

short collection_piece_y[PIECES_SET] = {
#include "menu/collection/collection_piece_y.inc"
};

// where each piece of the ring starts, in pixels. it moves before it shows
short collection_ring_x[PIECES_SET] = {
#include "menu/collection/collection_ring_x.inc"
};

short collection_ring_y[PIECES_SET] = {
#include "menu/collection/collection_ring_y.inc"
};

int gauge_raise_ending;

Sprite collection_ring_glow;

int collection_ring_follows;

Sprite collection_piece_glow;

unsigned short collection_raise_mode;

Sprite collection_pieces[PIECES_SET];

Sprite collection_ring_wash; // red, as the ring forms

Panel collection_piece_flash; // red, as a piece reaches the middle

Sprite collection_ring_flash; // white, as the ring goes

float collection_row_fade; // the alpha of the pieces a raise brings in

int collection_raise_active;

unsigned short collection_raise_mode_before;

int collection_raise_ending;

// the middle of the new segment's flash, in pixels
short gauge_raise_x;

short gauge_raise_y;

Panel collection_shade;

unsigned int collection_raise_steps;

#define PIECE_IMAGE 0x1e2 // the first piece's
#define COVER_IMAGE 0x161 // the wash's and the flash's
#define COVER_IMAGE_WIDTH 512.0F
// the middle of the ring's glow, in pixels
#define RING_GLOW_X 127
#define RING_GLOW_Y 150
#define WASH_ORDER 0x1e4
#define FLASH_ORDER 0x1e5
#define PIECE_FLASH_ORDER 0x1ea

void collection_raise_start(int mode)
{
    collection_raise_ending = 0;
    collection_raise_active = 1;
    collection_raise_steps = 0;
    collection_raise_mode_before = collection_raise_mode;
    collection_raise_mode = (unsigned char)mode;
    Sprite *piece = collection_pieces;
    for (int i = 0; i < PIECES_SET; i++, piece++) {
        if (collection_raise_mode < COLLECTION_RAISE_RING) {
            sprite_init(piece, PIECE_IMAGE + i, SCREEN_MIDDLE_X,
                        SCREEN_MIDDLE_Y, RAISE_FRONT_ORDER);
        } else {
            sprite_init(piece, PIECE_IMAGE + i, collection_ring_x[i],
                        collection_ring_y[i], RAISE_FRONT_ORDER);
        }
        piece->anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        piece->blend = QUAD_BLEND_ADD_ALPHA;
        piece->color = 0xffff0000;
        piece->alpha = 0.0F;
    }
    sprite_init(&collection_piece_glow, GLOW_IMAGE, SCREEN_MIDDLE_X,
                SCREEN_MIDDLE_Y, RAISE_MIDDLE_ORDER);
    collection_piece_glow.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    collection_piece_glow.blend = QUAD_BLEND_ADD_ALPHA;
    // @hack redundant: the white set by sprite_init stored again here and on
    // the ring's glow and flash
    collection_piece_glow.color = OPAQUE_WHITE;
    collection_piece_glow.alpha = 0.0F;
    sprite_init(&collection_ring_glow, GLOW_IMAGE, RING_GLOW_X, RING_GLOW_Y,
                RAISE_MIDDLE_ORDER);
    collection_ring_glow.scale_x = collection_ring_glow.scale_y = 3.0F;
    collection_ring_glow.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    collection_ring_glow.blend = QUAD_BLEND_ADD_ALPHA;
    collection_ring_glow.color = OPAQUE_WHITE;
    collection_ring_glow.alpha = 0.0F;
    // @hack type: the scale lives in scale.x of a Vector. a float can hold it
    Vector scale;
    scale.x =
        (float)present_parameters.BackBufferWidth * (1.0F / COVER_IMAGE_WIDTH);
    sprite_init(&collection_ring_wash, COVER_IMAGE, 0, 0, WASH_ORDER);
    collection_ring_wash.scale_x = collection_ring_wash.scale_y = scale.x;
    collection_ring_wash.blend = QUAD_BLEND_ADD_ALPHA;
    collection_ring_wash.color = 0xffff0000;
    collection_ring_wash.alpha = 0.0F;
    sprite_init(&collection_ring_flash, COVER_IMAGE, 0, 0, FLASH_ORDER);
    collection_ring_flash.scale_x = collection_ring_flash.scale_y = scale.x;
    collection_ring_flash.blend = QUAD_BLEND_ADD_ALPHA;
    collection_ring_flash.color = OPAQUE_WHITE;
    collection_ring_flash.alpha = 0.0F;
    collection_row_fade = 0.0F;
    panel_cover_screen(&collection_shade, RAISE_SHADE_ORDER);
    panel_set_colors(&collection_shade, 0);
    panel_cover_screen(&collection_piece_flash, PIECE_FLASH_ORDER);
    panel_set_colors(&collection_piece_flash, 0xff0000);
    collection_piece_flash.blend = QUAD_BLEND_ADD_ALPHA;
}

// the fade in of the next item's picture, as the last of an item is spent
#define PICTURE_RISE_STEPS 10

// @hack link: __forceinline in place of inline expands raise_item_spend in
// collection_raise_step and gauge_raise_step
static __forceinline void raise_item_spend(void)
{
    // @hack redundant: count <= 99 before count == 1
    unsigned short count = inventory_count(item_shown);
    if (count <= 99 && count == 1) {
        item_picture_fade.left = PICTURE_RISE_STEPS;
        item_picture_fade.length = PICTURE_RISE_STEPS;
        item_picture_fade.mode = FADE_RISE;
        item_picture_fade.level = 0.0F;
    }
    inventory_sublist_return();
}

// the new piece shrinks at screen center and moves into the row. its glow fades
// once it arrives
#define PIECE_IN_STEP 15
#define PIECE_MOVE_STEP 45
#define PIECE_PLACED_STEP 60
#define PIECE_END_STEP 90
#define PIECE_FLASH_STEPS 15 // from PIECE_IN_STEP
#define PIECE_IN_SOUND 0x9c
#define PIECE_PLACED_SOUND 0x9e
// the pieces circle in, turn white and spin away. the player's maximum health
// increases at RING_RAISE_STEP
#define RING_SHOWN_STEP 30
#define RING_IN_STEP 40
#define RING_WHITEN_STEP 80
#define RING_GONE_STEP 210
#define RING_RAISE_STEP 240
#define RING_FADED_STEP 300
#define RING_END_STEP 360
#define RING_START_SOUND 0x9f
#define RING_START_SOUND_STEP 1
#define RING_IN_SOUND 0xa0
#define RING_IN_SOUND_STEP 35
#define RING_WHITEN_SOUND 0x9c
#define RING_WHITEN_SOUND_STEP 75
#define RING_RAISE_SOUND 0xa1
#define RING_RAISE_SOUND_STEP 225
#define RING_FLASH_SOUND 0x9d
#define RING_AWAY_SOUND 0x9e
#define RING_RADIUS 151.0F
#define RING_START_RADIUS 450.0F
// how far the ring moves as it spins away
#define RING_AWAY_X -220.0F
#define RING_AWAY_Y -87.0F

// return 0 at the end of the animation, even if the last piece starts the ring
// animation on that same step
int collection_raise_step(void)
{
    float part;
    unsigned int step = collection_raise_steps++;
    if (collection_raise_mode < COLLECTION_RAISE_RING) {
        Sprite *piece = &collection_pieces[collection_raise_mode];
        switch (step) {
        case PIECE_IN_STEP:
            if (!units[0].sounds_and_effects_off) {
                bank_sound_start(PIECE_IN_SOUND, 0);
            }
            break;
        case PIECE_PLACED_STEP:
            if (!units[0].sounds_and_effects_off) {
                bank_sound_start(PIECE_PLACED_SOUND, 0);
            }
            break;
        }
        if (step <= PIECE_IN_STEP) {
            part = step * (1.0F / PIECE_IN_STEP);
            float squared = part * part;
            // @hack redundant: level_clamp on a shrink already in range
            float shrink = level_clamp(1.0F - squared);
            piece->alpha = squared;
            piece->scale_x = piece->scale_y = shrink * 14.0F + 6.0F;
            panel_set_alpha(&collection_shade, squared * 0.5F);
        } else if (step >= PIECE_MOVE_STEP && step <= PIECE_PLACED_STEP) {
            part = (step - PIECE_MOVE_STEP) *
                   (1.0F / (PIECE_PLACED_STEP - PIECE_MOVE_STEP));
            float left = 1.0F - part;
            // @hack redundant: shrink is capped at 1, though only the floor of
            // 0.01 is needed
            float shrink = left;
            if (shrink > 1.0F) {
                shrink = 1.0F;
            } else if (0.01F > shrink) {
                shrink = 0.01F;
            }
            float scale = shrink * shrink * 5.65F + 0.35F;
            piece->scale_x = piece->scale_y = scale;
            piece->x =
                float_to_int(ceil((collection_piece_x[collection_raise_mode] -
                                   SCREEN_MIDDLE_X) *
                                  part)) +
                SCREEN_MIDDLE_X;
            piece->y =
                float_to_int(ceil((collection_piece_y[collection_raise_mode] -
                                   SCREEN_MIDDLE_Y) *
                                  part)) +
                SCREEN_MIDDLE_Y;
            panel_set_alpha(&collection_shade, left * 0.5F);
        } else if (step > PIECE_PLACED_STEP) {
            piece->alpha = 0.0F;
        }
        if (step >= PIECE_PLACED_STEP) {
            if (step < PIECE_END_STEP) {
                collection_piece_glow.scale_x = collection_piece_glow.scale_y =
                    2.0F;
                collection_piece_glow.alpha =
                    1.0F - (step - PIECE_PLACED_STEP) *
                               (1.0F / (PIECE_END_STEP - PIECE_PLACED_STEP));
            }
            collection_row_fade = 1.0F;
        } else {
            collection_row_fade = 0.0F;
        }
        if (step >= PIECE_IN_STEP && step < PIECE_IN_STEP + PIECE_FLASH_STEPS) {
            panel_set_alpha(
                &collection_piece_flash,
                (1.0F - (step - PIECE_IN_STEP) * (1.0F / PIECE_FLASH_STEPS)) *
                    0.7F);
        } else {
            panel_set_alpha(&collection_piece_flash, 0.0F);
        }
        if (step == PIECE_END_STEP) {
            raise_item_spend();
            if (pieces_add(1)) {
                collection_raise_start(COLLECTION_RAISE_RING);
                collection_ring_follows = 1;
            } else {
                collection_raise_steps = 0;
                collection_raise_ending = 0;
                collection_raise_active = 0;
            }
            return 0;
        }
        // @hack redundant: this test always returns 1
        return step <= PIECE_END_STEP;
    }
    switch (step) {
    case RING_START_SOUND_STEP:
        if (!units[0].sounds_and_effects_off) {
            bank_sound_start(RING_START_SOUND, 0);
        }
        break;
    case RING_IN_SOUND_STEP:
        if (!units[0].sounds_and_effects_off) {
            bank_sound_start(RING_IN_SOUND, 0);
        }
        break;
    case RING_WHITEN_SOUND_STEP:
        if (!units[0].sounds_and_effects_off) {
            bank_sound_start(RING_WHITEN_SOUND, 0);
        }
        break;
    case RING_AWAY_STEP:
        if (!units[0].sounds_and_effects_off) {
            bank_sound_start(RING_FLASH_SOUND, 0);
        }
        // @hack redundant: the test made again for the second sound
        if (!units[0].sounds_and_effects_off) {
            bank_sound_start(RING_AWAY_SOUND, 0);
        }
        break;
    case RING_RAISE_SOUND_STEP:
        if (!units[0].sounds_and_effects_off) {
            bank_sound_start(RING_RAISE_SOUND, 0);
        }
        break;
    }
    collection_piece_glow.order = RAISE_BACK_ORDER;
    // @hack redundant: each step range already keeps part between 0 and 1
    if (step < RING_SHOWN_STEP) {
        part = step * (1.0F / RING_SHOWN_STEP);
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        collection_piece_glow.alpha = part;
        collection_row_fade = part;
    } else if (step >= RING_AWAY_STEP && step < RING_FADED_STEP) {
        part = (step - RING_AWAY_STEP) *
               (1.0F / (RING_FADED_STEP - RING_AWAY_STEP));
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        collection_piece_glow.alpha = 1.0F - part;
        collection_row_fade = 1.0F - part;
    }
    collection_shade.order = RAISE_MIDDLE_ORDER;
    if (step >= RING_IN_STEP && step < RING_WHITEN_STEP) {
        part =
            (step - RING_IN_STEP) * (1.0F / (RING_WHITEN_STEP - RING_IN_STEP));
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        panel_set_alpha(&collection_shade, part * 0.5F);
    } else if (step >= RING_AWAY_STEP && step < RING_FADED_STEP) {
        part = (step - RING_AWAY_STEP) *
               (1.0F / (RING_FADED_STEP - RING_AWAY_STEP));
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        panel_set_alpha(&collection_shade, (1.0F - part) * 0.5F);
    }
    if (step >= RING_IN_STEP && step < RING_AWAY_STEP) {
        part = (step - RING_IN_STEP) * (1.0F / (RING_AWAY_STEP - RING_IN_STEP));
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        collection_ring_wash.alpha = part;
    } else if (step >= RING_AWAY_STEP && step < RING_FADED_STEP) {
        part = (step - RING_AWAY_STEP) *
               (1.0F / (RING_FADED_STEP - RING_AWAY_STEP));
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        collection_ring_wash.alpha = 1.0F - part;
    }
    if (step >= RING_AWAY_STEP && step < RING_RAISE_STEP) {
        part = (step - RING_AWAY_STEP) *
               (1.0F / (RING_RAISE_STEP - RING_AWAY_STEP));
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        collection_ring_flash.alpha = 1.0F - part;
    }
    if (step >= RING_AWAY_STEP && step < RING_GONE_STEP) {
        part = (step - RING_AWAY_STEP) *
               (1.0F / (RING_GONE_STEP - RING_AWAY_STEP));
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        collection_ring_glow.alpha = part;
    } else if (step >= RING_RAISE_STEP && step < RING_FADED_STEP) {
        part = (step - RING_RAISE_STEP) *
               (1.0F / (RING_FADED_STEP - RING_RAISE_STEP));
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        collection_ring_glow.alpha = 1.0F - part;
    }
    // the pieces run clockwise from the top of the ring
    int i;
    if (step >= RING_IN_STEP && step < RING_WHITEN_STEP) {
        part =
            (step - RING_IN_STEP) * (1.0F / (RING_WHITEN_STEP - RING_IN_STEP));
        // @hack redundant: left already ranges from 1 to 1/40, inside the clamp
        // limits
        float left = 1.0F - part;
        if (left > 1.0F) {
            left = 1.0F;
        } else if (0.01F > left) {
            left = 0.01F;
        }
        left = left * left;
        i = 0;
        float turn = left * -HALF_TURN_RADIANS;
        float radius = left * (RING_START_RADIUS - RING_RADIUS) + RING_RADIUS;
        float scale = left * 2.35F + 1.45F;
        Sprite *circled = collection_pieces;
        for (; i < PIECES_SET; i++, circled++) {
            float angle =
                i * (TURN_RADIANS / PIECES_SET) + turn - QUARTER_TURN_RADIANS;
            circled->x =
                float_to_int(ceil(cos(angle) * radius)) + SCREEN_MIDDLE_X;
            circled->y =
                float_to_int(ceil(sin(angle) * radius)) + SCREEN_MIDDLE_Y;
            circled->scale_x = circled->scale_y = scale;
            circled->alpha = part;
        }
    } else if (step >= RING_WHITEN_STEP && step < RING_AWAY_STEP) {
        float level = (step - RING_WHITEN_STEP) *
                      (1.0F / (RING_AWAY_STEP - RING_WHITEN_STEP));
        float shade = level * 255.0F;
        Vector color = {255.0F, shade, shade, 255.0F};
        // @hack link: color_pack written out to keep the sum in line
        unsigned int packed =
            ((int)color.w << 24) | (((int)color.x & 0xff) << 16) |
            (((int)color.y & 0xff) << 8) | ((int)color.z & 0xff);
        for (unsigned char n = 0; n < PIECES_SET; n++) {
            collection_pieces[n].color = packed;
        }
    } else if (step >= RING_AWAY_STEP && step <= RING_GONE_STEP) {
        part = (step - RING_AWAY_STEP) *
               (1.0F / (RING_GONE_STEP - RING_AWAY_STEP));
        part = part > 1.0F ? 1.0F : (0.0F > part ? 0.0F : part);
        float left = 1.0F - part;
        float radius = left * RING_RADIUS;
        float scale = left * 1.1F + 0.35F;
        part = part * part;
        i = 0;
        float turn = part * (2 * TURN_RADIANS);
        float across = part * RING_AWAY_X;
        float down = part * RING_AWAY_Y;
        Sprite *circled = collection_pieces;
        for (; i < PIECES_SET; i++, circled++) {
            float angle =
                i * (TURN_RADIANS / PIECES_SET) + turn - QUARTER_TURN_RADIANS;
            circled->x = float_to_int(ceil(across)) +
                         float_to_int(ceil(cos(angle) * radius)) +
                         SCREEN_MIDDLE_X;
            circled->y = float_to_int(ceil(down)) +
                         float_to_int(ceil(sin(angle) * radius)) +
                         SCREEN_MIDDLE_Y;
            circled->scale_x = circled->scale_y = scale;
        }
    } else if (step > RING_GONE_STEP) {
        for (unsigned char n = 0; n < PIECES_SET; n++) {
            collection_pieces[n].alpha = 0.0F;
        }
    }
    if (step == RING_RAISE_STEP) {
        if (!collection_ring_follows) {
            raise_item_spend();
        }
        player_health_max_raise(vitals_limit(LIMIT_HEALTH_STEP));
    }
    if (step >= RING_RAISE_STEP) {
        collection_raise_ending = 1;
    }
    if (step >= RING_END_STEP) {
        collection_raise_steps = 0;
        collection_raise_ending = 0;
        collection_raise_active = 0;
        collection_ring_follows = 0;
        return 0;
    }
    return 1;
}

static inline void layer_queue(const Sprite *layer)
{
    if (draw_list_enabled == 1 && quad_queue.count < quad_queue.capacity &&
        sprite_quad_fill(&quad_queue.headers[quad_queue.count],
                         quad_queue.quads[quad_queue.count].corners, layer, 0,
                         0)) {
        draw_list_add(DRAW_SPRITE, layer->order, quad_queue.count);
        quad_queue.count++;
    }
}

#define ROW_HEADING_IMAGE 0x1b6
#define ROW_PIECE_IMAGE 0x1b7 // the first piece's
// row offset from the tabs in pixels
#define ROW_Y 97
#define ROW_HEADING_X 214
// how far a piece stands left of row_x and above the heading
#define ROW_PIECE_SHIFT_X 15
#define ROW_PIECE_SHIFT_Y 1
#define ROW_HEADING_ORDER 0x1c3
#define ROW_ORDER 0x1c4

int collection_step_draw(MenuTabs *tabs, const PageRequest *request)
{
    short row_x[PIECES_SET] = {229, 253, 276, 297, 320, 341, 364, 386, 408};
    // the row is full when maximum health is at its limit or saved_game.pieces
    // is at least PIECES_MOST
    //
    // @hack type: the short from vitals_limit is cast to unsigned short, though
    // the short needs no cast
    unsigned int held;
    if ((unsigned short)vitals_limit(LIMIT_HEALTH_MAX) ==
        character_infos[0].health_max[0]) {
        held = PIECES_SET;
    } else if (saved_game.pieces >= PIECES_MOST) {
        held = PIECES_SET;
    } else {
        held = saved_game.pieces % PIECES_SET;
    }
    unsigned int shown;
    if (collection_raise_active) {
        if (collection_raise_mode < COLLECTION_RAISE_RING) {
            // @bug memory: at PIECES_MOST the row is full, but using a
            // piece still starts the animation if health_max can rise.
            // the tenth piece reads past row_x and uses the next image
            shown = held + 1;
        } else {
            shown = PIECES_SET;
        }
    } else {
        shown = held;
    }
    short y = tabs->offset_y + tabs->transition.drop + ROW_Y;
    Sprite sprite;
    sprite_init(&sprite, ROW_HEADING_IMAGE, ROW_HEADING_X, y,
                ROW_HEADING_ORDER);
    sprite_queue(&sprite);
    for (unsigned int i = 0; i < shown; i++) {
#ifdef NGB_ARM64
        // the row has no place for a tenth piece
        if (i == PIECES_SET) {
            break;
        }
#endif
        // @hack spelling: each pass reads the fade through a reference bound to
        // collection_row_fade instead of reading it directly
        const float &fade = collection_row_fade;
        sprite_init(&sprite, ROW_PIECE_IMAGE + i, row_x[i] - ROW_PIECE_SHIFT_X,
                    y - ROW_PIECE_SHIFT_Y, ROW_ORDER);
        // the pieces a raise brings in take collection_row_fade. a set just
        // completed leaves held at 0, and shows whole until the ring goes
        if (collection_raise_active) {
            if (collection_raise_mode < COLLECTION_RAISE_RING) {
                if (i == shown - 1) {
                    sprite.alpha = fade;
                }
            } else if (saved_game.pieces >= PIECES_SET &&
                       collection_raise_steps < RING_AWAY_STEP) {
                if (held && i >= held) {
                    sprite.alpha = fade;
                }
            } else if (i >= held) {
                sprite.alpha = fade;
            }
            sprite.order = RAISE_BACK_ORDER;
        }
        sprite_queue(&sprite);
    }
    if (!collection_raise_active) {
        return 0;
    }
    int result = collection_raise_step();
    Sprite *piece = collection_pieces;
    for (unsigned int i = 0; i < PIECES_SET; i++, piece++) {
        if (collection_raise_mode < COLLECTION_RAISE_RING &&
            collection_raise_mode != i) {
            continue;
        }
        sprite_queue(piece);
        collection_piece_glow.x = collection_piece_x[i];
        collection_piece_glow.y = collection_piece_y[i];
        sprite_queue(&collection_piece_glow);
    }
    // the flash and the glow are queued twice to add twice the light
    layer_queue(&collection_ring_wash);
    layer_queue(&collection_ring_flash);
    layer_queue(&collection_ring_flash);
    layer_queue(&collection_ring_glow);
    layer_queue(&collection_ring_glow);
    panel_queue(&collection_shade);
    panel_queue(&collection_piece_flash);
    return result;
}

#define GAUGE_RAISE_IMAGE 0x442
#define GAUGE_FLASH_IMAGE 0x27
#define GAUGE_FLASH_Y 242 // over the item's picture, in pixels
#define GAUGE_SEGMENT_SPACING 28 // before scaling by METER_SEGMENT_SCALE
// from the first segment's place to the middle of the flash, in pixels
#define GAUGE_X 37
#define GAUGE_Y 78

void gauge_raise_start(void)
{
    gauge_raise_active = 1;
    gauge_raise_steps = 0;
    gauge_raise_ending = 0;
    float width_scale = (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)
                            ? ITEM_PICTURE_WIDESCREEN_SQUEEZE
                            : 1.0F;
    sprite_init(&gauge_raise_sprite, GAUGE_RAISE_IMAGE, ITEM_PICTURE_X,
                ITEM_PICTURE_Y, RAISE_MIDDLE_ORDER);
    gauge_raise_sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    gauge_raise_sprite.scale_x = width_scale;
    sprite_init(&gauge_raise_flash, GAUGE_FLASH_IMAGE, ITEM_PICTURE_X,
                GAUGE_FLASH_Y, RAISE_FRONT_ORDER);
    gauge_raise_flash.scale_x = gauge_raise_flash.scale_y = 7.0F;
    gauge_raise_flash.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    // @hack redundant: the white set by sprite_init stored again
    gauge_raise_flash.color = OPAQUE_WHITE;
    gauge_raise_flash.alpha = 0.0F;
    int segment_x = float_to_int(METER_SEGMENT_X * METER_SEGMENT_SCALE);
    gauge_raise_y =
        float_to_int(METER_SEGMENT_Y * METER_SEGMENT_SCALE) + GAUGE_Y;
    gauge_raise_x =
        (character_infos[0].points_max / METER_SEGMENT_FILL + 1) *
            float_to_int(GAUGE_SEGMENT_SPACING * METER_SEGMENT_SCALE) +
        segment_x + GAUGE_X;
}

// the flash fades over the item's picture as the segment flies, and again
// over the gauge until the points_max rises
#define GAUGE_RAISE_FROM_Y 267
#define GAUGE_FLOWN_STEP 10
#define GAUGE_RAISE_STEP 30
#define GAUGE_END_STEP 34
#define GAUGE_FLY_SOUND 0x9d
#define GAUGE_FLY_SOUND_STEP 1
#define GAUGE_RAISE_SOUND 0x9f

int gauge_raise_step(void)
{
    unsigned int step = gauge_raise_steps++;
    if (gauge_raise_active == 1) {
        switch (step) {
        case GAUGE_FLY_SOUND_STEP:
            if (!units[0].sounds_and_effects_off) {
                bank_sound_start(GAUGE_FLY_SOUND, 0);
            }
            break;
        case GAUGE_RAISE_STEP:
            if (!units[0].sounds_and_effects_off) {
                bank_sound_start(GAUGE_RAISE_SOUND, 0);
            }
            break;
        }
        if (step <= GAUGE_FLOWN_STEP) {
            float part = step * (1.0F / GAUGE_FLOWN_STEP);
            gauge_raise_sprite.x =
                float_to_int(ceil((gauge_raise_x - ITEM_PICTURE_X) * part)) +
                ITEM_PICTURE_X;
            gauge_raise_sprite.y =
                float_to_int(
                    ceil((gauge_raise_y - GAUGE_RAISE_FROM_Y) * part)) +
                GAUGE_RAISE_FROM_Y;
            // @bug logic: the first step replaces the widescreen scale_x
            // before the first draw. the sprite always appears at its full
            // width
            gauge_raise_sprite.scale_x = gauge_raise_sprite.scale_y =
                (1.0F - part) * 0.7F + 0.3F;
        } else {
            gauge_raise_sprite.alpha = 0.0F;
        }
        if (step <= GAUGE_FLOWN_STEP) {
            gauge_raise_flash.alpha = 1.0F - step * (1.0F / GAUGE_FLOWN_STEP);
            gauge_raise_flash.scale_x = gauge_raise_flash.scale_y = 7.0F;
        } else if (step < GAUGE_RAISE_STEP) {
            float part = (step - GAUGE_FLOWN_STEP) *
                         (1.0F / (GAUGE_RAISE_STEP - GAUGE_FLOWN_STEP));
            gauge_raise_flash.alpha = 1.0F - part;
            gauge_raise_flash.scale_x = gauge_raise_flash.scale_y = 2.0F;
            gauge_raise_flash.x = gauge_raise_x;
            gauge_raise_flash.y = gauge_raise_y;
        } else {
            gauge_raise_flash.alpha = 0.0F;
        }
        if (step == GAUGE_RAISE_STEP) {
            raise_item_spend();
            player_points_max_raise();
        }
        if (step >= GAUGE_RAISE_STEP) {
            gauge_raise_ending = 1;
        }
        if (step >= GAUGE_END_STEP) {
            gauge_raise_steps = 0;
            gauge_raise_active = 0;
            gauge_raise_ending = 0;
        }
    }
    return 0;
}
