#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/frame.h"
#include "hud/combo.h"
#include "hud/hud.h"
#include "ui/sprite.h"

void combo_milestones_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    ComboCounter *counter = combo_counters;
    for (int i = COMBO_COUNTERS; i != 0; i--, counter++) {
        if (counter->state != COMBO_OFF && counter->milestone_shown) {
            // combo_counters_step already decremented milestone_steps_left, so
            // the draw sees a step count one higher
            unsigned int steps = SIXTIETHS_IN_STEPS(COMBO_MILESTONE_TIME) -
                                 counter->milestone_steps_left;
            // @bug logic: each draw multiplies the stored alphas by hud_level.
            // below 1 the sprites keep fading while paused. the two halves also
            // fade during play from steps 7 through 19. only a reset restores
            // the first flash
            counter->sprites[COMBO_SPRITE_MILESTONE_LEFT].alpha *= hud_level;
            counter->sprites[COMBO_SPRITE_MILESTONE_LEFT].order = 0x1e0;
            sprite_queue(&counter->sprites[COMBO_SPRITE_MILESTONE_LEFT]);
            counter->sprites[COMBO_SPRITE_MILESTONE_RIGHT].order = 0x1e0;
            counter->sprites[COMBO_SPRITE_MILESTONE_RIGHT].alpha *= hud_level;
            sprite_queue(&counter->sprites[COMBO_SPRITE_MILESTONE_RIGHT]);
            // @bug logic: the first flash appears on step 4, one step before
            // its image updates. later milestones in the same combo briefly
            // show the last frame of the previous flash
            if (steps > COMBO_FLASH_FIRST_FROM &&
                steps < COMBO_FLASH_FIRST_TO) {
                counter->sprites[COMBO_SPRITE_FLASH_FIRST].order = 0x1e2;
                counter->sprites[COMBO_SPRITE_FLASH_FIRST].alpha *= hud_level;
                sprite_queue(&counter->sprites[COMBO_SPRITE_FLASH_FIRST]);
            }
            if (steps > COMBO_FLASH_SECOND_FROM &&
                steps < COMBO_FLASH_SECOND_TO) {
                counter->sprites[COMBO_SPRITE_FLASH_SECOND].order = 0x1e1;
                counter->sprites[COMBO_SPRITE_FLASH_SECOND].alpha *= hud_level;
                sprite_queue(&counter->sprites[COMBO_SPRITE_FLASH_SECOND]);
            }
        }
    }
}
