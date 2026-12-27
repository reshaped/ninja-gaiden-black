// unit_fade_for_one_step: a fade of a unit's alpha that lasts one step

#include "effect/unit.h"
#include "game/play.h"
#include "unit/fade.h"

void unit_fade_for_one_step(Unit *unit, float to, unsigned char channel)
{
    if (!world_paused) {
        unit_fade_start(unit, UNIT_FADE_ONCE, to, channel, 0);
    }
}
