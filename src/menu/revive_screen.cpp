// the revive screen's steps, its banner and its rings

#include <math.h>
#include <xbox.h>
#include "file/load.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/vector.h"
#include "menu/revive_screen.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "sound/play.h"
#include "system/main.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/message_window.h"
#include "ui/sprite.h"
#include "ui/text_box.h"

unsigned short revive_state;

unsigned short revive_timer;

void revive_screen_start(void)
{
    revive_state = REVIVE_LOADING;
    unsigned short banner = 0;
    item_slots_take(&banner, CATALOG_REVIVE_BANNER, 0, 1);
    play_texts_close();
    message_windows_reset();
}

void revive_screen_step(void)
{
    switch (revive_state) {
    case REVIVE_LOADING:
        if (!load_queue_busy_inline()) {
            revive_state = REVIVE_SHOWING;
            revive_timer = REVIVE_SHOWING_STEPS;
        }
        break;
    }
    if (revive_timer) {
        revive_timer--;
    } else {
        switch (revive_state) {
        case REVIVE_SHOWING:
            // @hack redundant: revive_timer is already zero
            revive_timer = 0;
            revive_state = REVIVE_OFF;
            break;
        }
    }
}

unsigned short revive_screen_run(void)
{
    revive_screen_step();
    if (revive_state == REVIVE_SHOWING && revive_timer != 0) {
        revive_screen_draw();
    }
    return revive_state;
}

// the timeline, in steps of REVIVE_SHOWING
#define BANNER_IN_STEPS 20
#define BANNER_BREAK_STEP 140
#define PIECES_FLY_STEPS 10
// each ring that closes in starts at a step of its own. it fades in over
// RING_FADE_STEPS, and is gone at RINGS_CLOSED_STEP
#define RING_0_STEP 40
#define RING_1_STEP 50
#define RING_2_STEP 60
#define RING_FADE_STEPS 10
#define RINGS_CLOSED_STEP 100
#define SPREAD_STEPS 20 // of the last ring, from BANNER_BREAK_STEP
#define SECOND_SOUND_STEP 64

#define BANNER_FIRST_SOUND 0xa0
#define BANNER_SECOND_SOUND 0x9d
#define BANNER_BREAK_SOUND 0x9c

#define BANNER_X 359 // the banner's middle, in pixels
#define BANNER_SLIDE 480.0F // how far left it comes in from, in pixels
#define BANNER_ALPHA_FIRST 0.2F
#define BANNER_ORDER 0x1e0
#define PIECES 4
#define FIRST_PIECE_IMAGE 0x567

#define RINGS 4 // three that close in, and one that spreads
#define RING_SIZE 15.0F // the scale a ring closes in from
#define SPREAD_SIZE 10.0F // the scale the last ring spreads to
#define RING_IMAGE 0x143
#define FIRST_RING_ORDER 0x1e1

void revive_screen_draw(void)
{
    // each piece's place in the banner, and the place it flies to
    short rest_x[PIECES] = {307, 435, 285, 413};
    short rest_y[PIECES] = {191, 191, 319, 319};
    short away_x[PIECES] = {-100, 820, -92, 820};
    short away_y[PIECES] = {-60, -70, 550, 550};
    short piece_x[PIECES];
    short piece_y[PIECES];
    float piece_turns[PIECES] = {TURN_RADIANS, -TURN_RADIANS, TURN_RADIANS,
                                 -TURN_RADIANS};
    float piece_angle[PIECES];
    float ring_angle[RINGS];
    float ring_alpha[RINGS];
    float ring_size[RINGS];
    int banner_shown = 0;
    int flying = 0;
    int ring_shown[RINGS] = {0, 0, 0, 0};
    float banner_alpha;
    float banner_angle;
    int banner_offset;
    float fly_alpha;
    float fly_size;
    Sprite sprite;
    // @hack redundant: each sprite set to sprite_init's opaque white again
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    float narrow =
        (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) ? 0.8F : 1.0F;
    // @hack redundant: the horizontal centre, which nothing reads
    int middle_x = float_to_int(present_parameters.BackBufferWidth * 0.5F);
    int middle_y = float_to_int(present_parameters.BackBufferHeight * 0.5F);
    int step = REVIVE_SHOWING_STEPS - revive_timer;
    switch (step) {
    case RING_0_STEP:
        bank_sound_start(BANNER_FIRST_SOUND, SOUND_NO_UNIT);
        break;
    case SECOND_SOUND_STEP:
        bank_sound_start(BANNER_SECOND_SOUND, SOUND_NO_UNIT);
        break;
    case BANNER_BREAK_STEP:
        bank_sound_start(BANNER_BREAK_SOUND, SOUND_NO_UNIT);
        break;
    }
    if (step <= BANNER_IN_STEPS) {
        float part = FLOAT_QUOTIENT(step, (float)BANNER_IN_STEPS);
        float eased = sqrt(part);
        banner_shown = 1;
        banner_alpha = part * (1.0F - BANNER_ALPHA_FIRST) + BANNER_ALPHA_FIRST;
        banner_angle = eased * (-2 * TURN_RADIANS);
        banner_offset = -float_to_int((1.0F - eased) * BANNER_SLIDE);
    } else if (step <= BANNER_BREAK_STEP) {
        banner_shown = 1;
        banner_alpha = 1.0F;
        banner_angle = 0.0F;
        banner_offset = 0;
    }
    // @hack redundant: flying starts at zero on every step through
    // BANNER_BREAK_STEP
    if (step <= BANNER_BREAK_STEP) {
        flying = 0;
    } else if (step <= BANNER_BREAK_STEP + PIECES_FLY_STEPS) {
        float part =
            FLOAT_QUOTIENT((step - BANNER_BREAK_STEP), (float)PIECES_FLY_STEPS);
        flying = 1;
        fly_alpha = 1.0F - part;
        fly_size = part + 1.0F;
        float eased = part * part;
        for (int i = 0; i < PIECES; i++) {
            piece_x[i] =
                rest_x[i] + float_to_int((away_x[i] - rest_x[i]) * eased);
            piece_y[i] =
                rest_y[i] + float_to_int((away_y[i] - rest_y[i]) * eased);
            piece_angle[i] = (piece_turns[i] * 2.0F) * eased;
        }
    }
    if (step > RING_0_STEP && step <= RINGS_CLOSED_STEP) {
        float gone = step - RING_0_STEP;
        float eased =
            sqrt(FLOAT_QUOTIENT(gone, (RINGS_CLOSED_STEP - RING_0_STEP)));
        ring_shown[0] = 1;
        ring_angle[0] = eased * eased * (-3 * TURN_RADIANS);
        ring_size[0] = (1.0F - eased) * RING_SIZE;
        if (step <= RING_0_STEP + RING_FADE_STEPS) {
            ring_alpha[0] = FLOAT_QUOTIENT(gone, RING_FADE_STEPS);
        } else {
            ring_alpha[0] =
                1.0F - FLOAT_QUOTIENT((step - (RING_0_STEP + RING_FADE_STEPS)),
                                      (float)(RINGS_CLOSED_STEP - RING_0_STEP -
                                              RING_FADE_STEPS));
        }
    }
    if (step > RING_1_STEP && step <= RINGS_CLOSED_STEP) {
        float gone = step - RING_1_STEP;
        float eased =
            sqrt(FLOAT_QUOTIENT(gone, (RINGS_CLOSED_STEP - RING_1_STEP)));
        ring_shown[1] = 1;
        ring_angle[1] = eased * eased * (-3 * TURN_RADIANS);
        ring_size[1] = (1.0F - eased) * RING_SIZE;
        if (step <= RING_1_STEP + RING_FADE_STEPS) {
            ring_alpha[1] = (FLOAT_QUOTIENT(gone, RING_FADE_STEPS)) * 0.5F;
        } else {
            ring_alpha[1] =
                (1.0F - FLOAT_QUOTIENT((step - (RING_1_STEP + RING_FADE_STEPS)),
                                       (float)(RINGS_CLOSED_STEP - RING_1_STEP -
                                               RING_FADE_STEPS))) *
                0.5F;
        }
    }
    if (step > RING_2_STEP && step <= RINGS_CLOSED_STEP) {
        float gone = step - RING_2_STEP;
        float eased =
            sqrt(FLOAT_QUOTIENT(gone, (RINGS_CLOSED_STEP - RING_2_STEP)));
        ring_shown[2] = 1;
        ring_angle[2] = eased * eased * (-3 * TURN_RADIANS);
        ring_size[2] = (1.0F - eased) * RING_SIZE;
        if (step <= RING_2_STEP + RING_FADE_STEPS) {
            ring_alpha[2] = (FLOAT_QUOTIENT(gone, RING_FADE_STEPS)) * 0.25F;
        } else {
            ring_alpha[2] =
                (1.0F - FLOAT_QUOTIENT((step - (RING_2_STEP + RING_FADE_STEPS)),
                                       (float)(RINGS_CLOSED_STEP - RING_2_STEP -
                                               RING_FADE_STEPS))) *
                0.25F;
        }
    }
    if (step > BANNER_BREAK_STEP && step <= BANNER_BREAK_STEP + SPREAD_STEPS) {
        float part =
            FLOAT_QUOTIENT((step - BANNER_BREAK_STEP), (float)SPREAD_STEPS);
        float eased = sqrt(part);
        ring_angle[3] = 0.0F;
        ring_shown[3] = 1;
        ring_alpha[3] = (1.0F - part) * 0.5F;
        ring_size[3] = eased * SPREAD_SIZE;
    }
    if (banner_shown) {
        sprite_init(&sprite, REVIVE_BANNER_IMAGE, banner_offset + BANNER_X,
                    middle_y, BANNER_ORDER);
        sprite.color = color_from_vector(&white);
        sprite.angle = banner_angle;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha = banner_alpha;
        sprite.scale_x = narrow;
        sprite_queue(&sprite);
    }
    if (flying) {
        for (int i = 0; i < PIECES; i++) {
            sprite_init(&sprite, FIRST_PIECE_IMAGE + i, piece_x[i], piece_y[i],
                        BANNER_ORDER);
            sprite.color = color_from_vector(&white);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = fly_alpha;
            sprite.scale_x = fly_size * narrow;
            sprite.scale_y = fly_size;
            sprite.angle = piece_angle[i];
            sprite_queue(&sprite);
        }
    }
    for (int i = 0; i < RINGS; i++) {
        if (ring_shown[i]) {
            sprite_init(&sprite, RING_IMAGE, BANNER_X, middle_y,
                        FIRST_RING_ORDER + i);
            sprite.color = color_from_vector(&white);
            sprite.angle = ring_angle[i];
            sprite.alpha = ring_alpha[i];
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_x = ring_size[i];
            sprite.scale_y = ring_size[i];
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite_queue(&sprite);
        }
    }
}
