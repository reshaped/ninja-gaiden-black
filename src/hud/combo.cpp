#include "game/frame.h"
#include "game/world.h"
#include "hud/combo.h"
#include "math/float.h"
#include "math/vector.h"
#include "render/color.h"
#include "save/saved_game.h"
#include "sound/play.h"
#include "ui/sprite.h"

// the center of both halves of the milestone image before they part
#define COMBO_MILESTONE_X 360
#define COMBO_MILESTONE_Y 240
#define COMBO_MILESTONE_SOUND 0x81

#define COMBO_WIDE_GLOW_IMAGE 0x27
#define COMBO_50_LEFT_IMAGE 0x107
#define COMBO_50_RIGHT_IMAGE 0x108
#define COMBO_100_LEFT_IMAGE 0x109
#define COMBO_100_RIGHT_IMAGE 0x10a
#define COMBO_200_LEFT_IMAGE 0x10b
#define COMBO_200_RIGHT_IMAGE 0x10c
#define COMBO_300_LEFT_IMAGE 0x10d
#define COMBO_300_RIGHT_IMAGE 0x10e
// the first flash uses four consecutive frames
#define COMBO_FLASH_FIRST_IMAGE 0x10f
#define COMBO_FLASH_SECOND_IMAGE 0x113

// one step per 60th of a second
#define COMBO_ENDED_TIME 120
#define COMBO_FADE_TIME 10
// steps into COMBO_ENDED when the glow finishes fading in and out
#define GLOW_IN_TIME 10
#define GLOW_OUT_TIME 30

void combo_counter_reset(ComboCounter *counter)
{
    Sprite *sprites = counter->sprites;
    sprite_init(&sprites[COMBO_SPRITE_COUNT], COMBO_DIGIT_IMAGE, COMBO_COUNT_X,
                COMBO_COUNT_Y, 0x1d6);
    sprites[COMBO_SPRITE_COUNT].anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprites[COMBO_SPRITE_COUNT].color = OPAQUE_WHITE;
    sprite_init(&sprites[COMBO_SPRITE_COUNT_GLOW], COMBO_DIGIT_GLOW_IMAGE,
                COMBO_COUNT_X, COMBO_COUNT_Y, 0x1d7);
    sprites[COMBO_SPRITE_COUNT_GLOW].anchor =
        ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprites[COMBO_SPRITE_COUNT_GLOW].color = OPAQUE_WHITE;
    sprite_init(&sprites[COMBO_SPRITE_MARK], COMBO_MARK_IMAGE, COMBO_MARK_X,
                COMBO_MARK_Y, 0x1d6);
    sprites[COMBO_SPRITE_MARK].anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_init(&sprites[COMBO_SPRITE_MARK_GLOW], COMBO_MARK_GLOW_IMAGE,
                COMBO_MARK_X, COMBO_MARK_Y, 0x1d7);
    sprites[COMBO_SPRITE_MARK_GLOW].anchor =
        ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprites[COMBO_SPRITE_MARK_GLOW].color = OPAQUE_WHITE;
    sprite_init(&sprites[COMBO_SPRITE_WIDE_GLOW], COMBO_WIDE_GLOW_IMAGE,
                COMBO_WIDE_GLOW_X, 115, 0x1d8);
    sprites[COMBO_SPRITE_WIDE_GLOW].anchor =
        ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    sprite_init(&sprites[COMBO_SPRITE_MILESTONE_LEFT], COMBO_50_LEFT_IMAGE,
                COMBO_MILESTONE_X, COMBO_MILESTONE_Y, 0x1d6);
    sprites[COMBO_SPRITE_MILESTONE_LEFT].anchor =
        ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_init(&sprites[COMBO_SPRITE_MILESTONE_RIGHT], COMBO_50_RIGHT_IMAGE,
                COMBO_MILESTONE_X, COMBO_MILESTONE_Y, 0x1d6);
    sprites[COMBO_SPRITE_MILESTONE_RIGHT].anchor =
        ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_init(&sprites[COMBO_SPRITE_FLASH_FIRST], COMBO_FLASH_FIRST_IMAGE,
                COMBO_MILESTONE_X - float_to_int(192.0F),
                float_to_int(96.0F) + COMBO_MILESTONE_Y, 0x1d6);
    sprites[COMBO_SPRITE_FLASH_FIRST].anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
    sprites[COMBO_SPRITE_FLASH_FIRST].scale_x =
        sprites[COMBO_SPRITE_FLASH_FIRST].scale_y = 3.0F;
    sprite_init(&sprites[COMBO_SPRITE_FLASH_SECOND], COMBO_FLASH_SECOND_IMAGE,
                COMBO_MILESTONE_X - float_to_int(192.0F),
                float_to_int(96.0F) + COMBO_MILESTONE_Y, 0x1d6);
    sprites[COMBO_SPRITE_FLASH_SECOND].anchor =
        ANCHOR(ANCHOR_START, ANCHOR_END);
    sprites[COMBO_SPRITE_FLASH_SECOND].scale_x =
        sprites[COMBO_SPRITE_FLASH_SECOND].scale_y = 3.0F;
    counter->count_alpha = 1.0F;
    counter->mark_alpha = 1.0F;
    counter->steps_left = 0;
    counter->milestone_steps_left = 0;
    counter->state = COMBO_OFF;
    counter->glow = COMBO_GLOW_NONE;
    counter->count = 0;
    counter->count_dx = 0;
    counter->count_dy = 0;
    counter->mark_dx = 0;
    counter->mark_dy = 0;
    counter->milestone_shown = 0;
    counter->flashing = 1;
}

// sync the active counter with saved_game.combo_hits
void combo_count_take(void)
{
    ComboCounter *current = &combo_counters[combo_current];
    ComboCounter *other = &combo_counters[combo_current ^ 1];
    Vector orange = {255.0F, 168.0F, 0.0F, 255.0F};
    if (saved_game.streak_on_before[0] == 1 && saved_game.streak_on == 0 &&
        saved_game.combo_hits > 1) {
        if (current->count > 1) {
            current->state = COMBO_ENDED;
            current->glow = COMBO_GLOW_OVER;
            current->steps_left = SIXTIETHS_IN_STEPS(COMBO_ENDED_TIME);
            current->flashing = 1;
            current->flash_color = color_pack(&orange.x);
            current->sprites[COMBO_SPRITE_COUNT].alpha = 1.0F;
            current->count_alpha = 1.0F;
            current->sprites[COMBO_SPRITE_MARK].alpha = 1.0F;
            current->mark_alpha = 1.0F;
            combo_current ^= 1;
        } else {
            combo_counter_reset(current);
        }
        return;
    }
    unsigned short hits = saved_game.combo_hits;
    if (hits > 1) {
        if (hits != saved_game.combo_hits_before[0]) {
            if (hits != 2) {
                current->count = saved_game.combo_hits;
                current->steps_left = SIXTIETHS_IN_STEPS(COMBO_FADE_TIME);
                current->state = COMBO_BUMPED;
                if (hits % 10 != 0) {
                    current->flash_color = color_pack(&orange.x);
                    return;
                }
                current->flash_color = color_pack(&orange.x);
                // only these four hit counts trigger a two-sprite banner
                // and the milestone sound
                if (hits == 50 || hits == 100 || hits == 200 || hits == 300) {
                    current->milestone_steps_left =
                        SIXTIETHS_IN_STEPS(COMBO_MILESTONE_TIME);
                    current->milestone_shown = 1;
                    Sprite *sprites = current->sprites;
                    switch (hits) {
                    case 50:
                        sprites[COMBO_SPRITE_MILESTONE_LEFT].image =
                            COMBO_50_LEFT_IMAGE;
                        sprites[COMBO_SPRITE_MILESTONE_RIGHT].image =
                            COMBO_50_RIGHT_IMAGE;
                        break;
                    case 100:
                        sprites[COMBO_SPRITE_MILESTONE_LEFT].image =
                            COMBO_100_LEFT_IMAGE;
                        sprites[COMBO_SPRITE_MILESTONE_RIGHT].image =
                            COMBO_100_RIGHT_IMAGE;
                        break;
                    case 200:
                        sprites[COMBO_SPRITE_MILESTONE_LEFT].image =
                            COMBO_200_LEFT_IMAGE;
                        sprites[COMBO_SPRITE_MILESTONE_RIGHT].image =
                            COMBO_200_RIGHT_IMAGE;
                        break;
                    case 300:
                        sprites[COMBO_SPRITE_MILESTONE_LEFT].image =
                            COMBO_300_LEFT_IMAGE;
                        sprites[COMBO_SPRITE_MILESTONE_RIGHT].image =
                            COMBO_300_RIGHT_IMAGE;
                        break;
                    }
                    bank_sound_start(COMBO_MILESTONE_SOUND, SOUND_NO_UNIT);
                }
            } else {
                current->count = saved_game.combo_hits;
                current->state = COMBO_STARTED;
                current->glow = COMBO_GLOW_STARTED;
                current->steps_left = SIXTIETHS_IN_STEPS(COMBO_FADE_TIME);
                current->count_dx = 0;
                current->count_dy = 0;
                current->mark_dx = 0;
                current->mark_dy = 0;
                current->flash_color = color_pack(&orange.x);
                current->flashing = 1;
                if (other->state == COMBO_ENDED) {
                    other->state = COMBO_FADING;
                    other->glow = COMBO_GLOW_NONE;
                    other->steps_left = COMBO_FADE_TIME;
                }
            }
        } else if ((current->state == COMBO_STARTED ||
                    current->state == COMBO_BUMPED) &&
                   current->steps_left <= 0) {
            current->state = COMBO_COUNTING;
            current->flash_color = color_pack(&orange.x);
        }
    } else {
        combo_counter_reset(current);
    }
}

void combo_counters_step(void)
{
    combo_count_take();
    ComboCounter *counter = combo_counters;
    for (int i = 0; i < COMBO_COUNTERS; i++, counter++) {
        Sprite *sprites = counter->sprites;
        unsigned short state = counter->state;
        switch (state) {
        case COMBO_STARTED: {
            float alpha = 1.0F - counter->steps_left * (1.0F / COMBO_FADE_TIME);
            sprites[COMBO_SPRITE_COUNT].alpha = alpha;
            counter->count_alpha = alpha;
            sprites[COMBO_SPRITE_MARK].alpha = alpha;
            counter->mark_alpha = alpha;
            break;
        }
        case COMBO_BUMPED: {
            float t = counter->steps_left * (1.0F / COMBO_FADE_TIME);
            float alpha = 1.0F - t;
            float size = t * 0.5F + 1.0F;
            sprites[COMBO_SPRITE_COUNT].alpha = alpha;
            counter->count_alpha = alpha;
            sprites[COMBO_SPRITE_COUNT].scale_x = size;
            sprites[COMBO_SPRITE_COUNT].scale_y = size;
            break;
        }
        // @bug logic: between hits only the mark returns to full opacity. the
        // digits stay at 0.9 alpha until the combo ends. after COMBO_BUMPED
        // they also stay at 1.05 scale until reset
        case COMBO_COUNTING:
            sprites[COMBO_SPRITE_MARK].alpha = 1.0F;
            counter->mark_alpha = 1.0F;
            break;
        case COMBO_ENDED: {
            short since = COMBO_ENDED_TIME - counter->steps_left;
            if (since <= GLOW_IN_TIME) {
                float t = since * (1.0F / GLOW_IN_TIME);
                float size = (1.0F - t) * 2.0F + 1.0F;
                sprites[COMBO_SPRITE_WIDE_GLOW].alpha = 0.0F;
                sprites[COMBO_SPRITE_COUNT_GLOW].alpha = t;
                sprites[COMBO_SPRITE_COUNT_GLOW].scale_x = size;
                sprites[COMBO_SPRITE_COUNT_GLOW].scale_y = size;
                sprites[COMBO_SPRITE_MARK_GLOW].alpha = t;
                sprites[COMBO_SPRITE_MARK_GLOW].scale_x = size;
                sprites[COMBO_SPRITE_MARK_GLOW].scale_y = size;
            } else if (since <= GLOW_OUT_TIME) {
                short fading = since - GLOW_IN_TIME;
                float alpha =
                    1.0F - fading * (1.0F / (GLOW_OUT_TIME - GLOW_IN_TIME));
                sprites[COMBO_SPRITE_COUNT_GLOW].alpha = alpha;
                sprites[COMBO_SPRITE_MARK_GLOW].alpha = alpha;
                sprites[COMBO_SPRITE_WIDE_GLOW].alpha = alpha;
            } else {
                counter->glow = COMBO_GLOW_NONE;
            }
            break;
        }
        case COMBO_FADING: {
            float alpha = counter->steps_left * (1.0F / COMBO_FADE_TIME);
            sprites[COMBO_SPRITE_COUNT].alpha = alpha;
            counter->count_alpha = alpha;
            sprites[COMBO_SPRITE_MARK].alpha = alpha;
            counter->mark_alpha = alpha;
            break;
        }
        case COMBO_GLOWS_ONLY: {
            float t = counter->steps_left * (1.0F / COMBO_FADE_TIME);
            sprites[COMBO_SPRITE_COUNT].alpha = 0.0F;
            counter->count_alpha = 0.0F;
            sprites[COMBO_SPRITE_MARK].alpha = 0.0F;
            counter->mark_alpha = 0.0F;
            float size = (1.0F - t) * 0.1F + 1.0F;
            sprites[COMBO_SPRITE_COUNT_GLOW].alpha = t;
            sprites[COMBO_SPRITE_COUNT_GLOW].scale_x = size;
            sprites[COMBO_SPRITE_COUNT_GLOW].scale_y = size;
            sprites[COMBO_SPRITE_MARK_GLOW].alpha = t;
            sprites[COMBO_SPRITE_MARK_GLOW].scale_x = size;
            sprites[COMBO_SPRITE_MARK_GLOW].scale_y = size;
            break;
        }
        }
        if (counter->steps_left > 0) {
            if (--counter->steps_left <= 0) {
                if (state == COMBO_ENDED) {
                    counter->state = COMBO_FADING;
                    counter->steps_left = SIXTIETHS_IN_STEPS(COMBO_FADE_TIME);
                } else if (state == COMBO_FADING) {
                    combo_counter_reset(counter);
                }
            }
        }
        if (counter->milestone_shown) {
            unsigned int steps = SIXTIETHS_IN_STEPS(COMBO_MILESTONE_TIME) -
                                 counter->milestone_steps_left;
            if (steps < COMBO_MILESTONE_SETTLED) {
                float t = steps * 0.2F;
                float size = (1.0F - t) * 2.0F + 3.0F;
                float alpha = (t * 0.4F) + 0.4F;
                sprites[COMBO_SPRITE_MILESTONE_LEFT].scale_y = size;
                sprites[COMBO_SPRITE_MILESTONE_LEFT].scale_x = size;
                sprites[COMBO_SPRITE_MILESTONE_LEFT].alpha = alpha;
                sprites[COMBO_SPRITE_MILESTONE_RIGHT].scale_y = size;
                sprites[COMBO_SPRITE_MILESTONE_RIGHT].scale_x = size;
                sprites[COMBO_SPRITE_MILESTONE_RIGHT].alpha = alpha;
            } else if (steps > COMBO_MILESTONE_PARTS) {
                float t = (steps - COMBO_MILESTONE_PARTS) * 0.1F;
                float alpha = (1.0F - t) * 0.8F;
                sprites[COMBO_SPRITE_MILESTONE_LEFT].alpha = alpha;
                sprites[COMBO_SPRITE_MILESTONE_RIGHT].alpha = alpha;
                short apart = float_to_int(t * 150.0F);
                sprites[COMBO_SPRITE_MILESTONE_LEFT].x +=
                    float_to_int(-apart * t);
                sprites[COMBO_SPRITE_MILESTONE_RIGHT].x +=
                    float_to_int(apart * t);
            }
            if (steps > COMBO_FLASH_FIRST_FROM &&
                steps < COMBO_MILESTONE_PARTS) {
                sprites[COMBO_SPRITE_FLASH_FIRST].scale_x = 3.0F;
                sprites[COMBO_SPRITE_FLASH_FIRST].scale_y = 3.0F;
                if (steps < COMBO_FLASH_FIRST_TO) {
                    sprites[COMBO_SPRITE_FLASH_FIRST].image =
                        (steps - (COMBO_FLASH_FIRST_FROM + 1)) / 2 +
                        COMBO_FLASH_FIRST_IMAGE;
                }
                // @hack redundant: COMBO_MILESTONE_PARTS already cuts off the
                // second flash before COMBO_FLASH_SECOND_TO
                if (steps > COMBO_FLASH_SECOND_FROM &&
                    steps < COMBO_FLASH_SECOND_TO) {
                    sprites[COMBO_SPRITE_FLASH_SECOND].alpha =
                        1.0F - (steps - COMBO_FLASH_SECOND_FROM) * 0.125F;
                }
            }
        }
        if (counter->milestone_steps_left > 0) {
            if (--counter->milestone_steps_left <= 0) {
                counter->milestone_steps_left = 0;
                counter->milestone_shown = 0;
                sprites[COMBO_SPRITE_MILESTONE_LEFT].x = COMBO_MILESTONE_X;
                sprites[COMBO_SPRITE_MILESTONE_RIGHT].x = COMBO_MILESTONE_X;
                sprites[COMBO_SPRITE_FLASH_SECOND].alpha = 1.0F;
            }
        }
    }
}
