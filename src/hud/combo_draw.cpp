#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "hud/combo.h"
#include "hud/hud.h"
#include "math/float.h"
#include "math/vector.h"
#include "render/color.h"
#include "ui/sprite.h"

void combo_counters_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    // draw right to left, starting with the ones. widths are in unscaled pixels
    int widths[10] = {25, 21, 25, 25, 25, 25, 25, 25, 25, 25};
    // pixel offsets from COMBO_WIDE_GLOW_X for one, two or three digits
    short wide_glow_dx[3] = {5, -10, -30};
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    const float &combo_level_ref = combo_level;
    ComboCounter *counter = combo_counters;
    for (int i = COMBO_COUNTERS; i; --i, ++counter) {
        if (counter->state == COMBO_OFF) {
            continue;
        }
        int count = counter->count;
        int digits[3];
        digits[2] = count / 100;
        digits[1] = (count - digits[2] * 100) / 10;
        digits[0] = count - (digits[2] * 10 + digits[1]) * 10;
        int dx = 0;
        int places = digits[2] > 0 ? 3 : digits[1] > 0 ? 2 : 1;
        for (int j = 0; j < places; ++j) {
            int digit = digits[j];
            const float &hud_level_ref = hud_level;
            counter->sprites[COMBO_SPRITE_COUNT].image =
                COMBO_DIGIT_IMAGE + digit;
            counter->sprites[COMBO_SPRITE_COUNT].color = color_pack(&white.x);
            counter->sprites[COMBO_SPRITE_COUNT].order = 0x1e0;
            counter->sprites[COMBO_SPRITE_COUNT].x =
                counter->count_dx + dx + COMBO_COUNT_X;
            counter->sprites[COMBO_SPRITE_COUNT].y =
                counter->count_dy + COMBO_COUNT_Y;
            counter->sprites[COMBO_SPRITE_COUNT].alpha =
                combo_level_ref * hud_level_ref * counter->count_alpha;
            sprite_queue(&counter->sprites[COMBO_SPRITE_COUNT]);
            if (counter->flashing) {
                counter->sprites[COMBO_SPRITE_COUNT].image =
                    COMBO_DIGIT_GLOW_IMAGE + digit;
                counter->sprites[COMBO_SPRITE_COUNT].color =
                    counter->flash_color;
                counter->sprites[COMBO_SPRITE_COUNT].order = 0x1df;
                counter->sprites[COMBO_SPRITE_COUNT].alpha =
                    combo_level_ref * hud_level_ref * counter->count_alpha;
                sprite_queue(&counter->sprites[COMBO_SPRITE_COUNT]);
            }
            // @bug logic: each digit multiplies the same alpha by combo_level.
            // below 1 the glow gets dimmer from right to left. pausing stops
            // combo_counters_step from resetting alpha, so the glow keeps
            // fading on every draw
            switch (counter->glow) {
            case COMBO_GLOW_UNDER: {
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].order = 0x1dd;
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].image =
                    COMBO_DIGIT_GLOW_IMAGE + digit;
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].x =
                    counter->count_dx + dx + COMBO_COUNT_X;
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].y =
                    counter->count_dy + COMBO_COUNT_Y;
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].alpha *= combo_level;
                sprite_queue(&counter->sprites[COMBO_SPRITE_COUNT_GLOW]);
                break;
            }
            case COMBO_GLOW_OVER: {
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].order = 0x1e1;
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].image =
                    COMBO_DIGIT_GLOW_IMAGE + digit;
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].x =
                    counter->count_dx + dx + COMBO_COUNT_X;
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].y =
                    counter->count_dy + COMBO_COUNT_Y;
                counter->sprites[COMBO_SPRITE_COUNT_GLOW].alpha *= combo_level;
                sprite_queue(&counter->sprites[COMBO_SPRITE_COUNT_GLOW]);
                break;
            }
            }
            dx -= float_to_int(widths[digits[j]] *
                               counter->sprites[COMBO_SPRITE_COUNT].scale_x);
        }
        counter->sprites[COMBO_SPRITE_MARK].image = COMBO_MARK_IMAGE;
        counter->sprites[COMBO_SPRITE_MARK].color = color_pack(&white.x);
        counter->sprites[COMBO_SPRITE_MARK].order = 0x1e0;
        counter->sprites[COMBO_SPRITE_MARK].x = counter->mark_dx + COMBO_MARK_X;
        counter->sprites[COMBO_SPRITE_MARK].y = counter->mark_dy + COMBO_MARK_Y;
        counter->sprites[COMBO_SPRITE_MARK].alpha =
            counter->mark_alpha * hud_level * combo_level;
        sprite_queue(&counter->sprites[COMBO_SPRITE_MARK]);
        if (counter->flashing) {
            counter->sprites[COMBO_SPRITE_MARK].image = COMBO_MARK_GLOW_IMAGE;
            counter->sprites[COMBO_SPRITE_MARK].color = counter->flash_color;
            counter->sprites[COMBO_SPRITE_MARK].order = 0x1df;
            counter->sprites[COMBO_SPRITE_MARK].alpha =
                counter->mark_alpha * hud_level * combo_level;
            sprite_queue(&counter->sprites[COMBO_SPRITE_MARK]);
        }
        // @bug logic: the mark's glow also fades on each paused draw when
        // combo_level is below 1
        switch (counter->glow) {
        case COMBO_GLOW_UNDER: {
            counter->sprites[COMBO_SPRITE_MARK_GLOW].image =
                COMBO_MARK_GLOW_IMAGE;
            counter->sprites[COMBO_SPRITE_MARK_GLOW].anchor =
                ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            counter->sprites[COMBO_SPRITE_MARK_GLOW].x =
                counter->mark_dx + COMBO_MARK_X;
            counter->sprites[COMBO_SPRITE_MARK_GLOW].y =
                counter->mark_dy + COMBO_MARK_Y;
            counter->sprites[COMBO_SPRITE_MARK_GLOW].order = 0x1dd;
            counter->sprites[COMBO_SPRITE_MARK_GLOW].alpha *= combo_level_ref;
            sprite_queue(&counter->sprites[COMBO_SPRITE_MARK_GLOW]);
            break;
        }
        case COMBO_GLOW_OVER: {
            counter->sprites[COMBO_SPRITE_MARK_GLOW].image =
                COMBO_MARK_GLOW_IMAGE;
            counter->sprites[COMBO_SPRITE_MARK_GLOW].anchor =
                ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            counter->sprites[COMBO_SPRITE_MARK_GLOW].x =
                counter->mark_dx + COMBO_MARK_X;
            counter->sprites[COMBO_SPRITE_MARK_GLOW].y =
                counter->mark_dy + COMBO_MARK_Y;
            counter->sprites[COMBO_SPRITE_MARK_GLOW].order = 0x1e1;
            counter->sprites[COMBO_SPRITE_MARK_GLOW].alpha *= combo_level_ref;
            sprite_queue(&counter->sprites[COMBO_SPRITE_MARK_GLOW]);
            counter->sprites[COMBO_SPRITE_WIDE_GLOW].x =
                wide_glow_dx[places - 1] + counter->mark_dx + COMBO_WIDE_GLOW_X;
            counter->sprites[COMBO_SPRITE_WIDE_GLOW].scale_x =
                (places * 20.0F + 120.0F) * 0.03125F;
            counter->sprites[COMBO_SPRITE_WIDE_GLOW].scale_y = 2.0F;
            counter->sprites[COMBO_SPRITE_WIDE_GLOW].y =
                counter->mark_dy + COMBO_COUNT_Y;
            counter->sprites[COMBO_SPRITE_WIDE_GLOW].order = 0x1e2;
            break;
        }
        }
    }
}
