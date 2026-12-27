#include "effect/unit.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "scene/scene.h"
#include "unit/fade.h"
#include "unit/remove.h"
#include "unit/saved.h"
#include "unit/unit.h"

void unit_ties_release(Unit *unit)
{
    int index = unit - units;
    if (index < 0 || index >= UNITS) {
        return;
    }
    unit_saved_place_keep(unit);
    unit_effects_and_routines_end(unit);
    unit_fades_stop_all(index);
    if (scene_current == SCENE_NONE) {
        rumble_requests_cancel(player_pads[0], index);
        left_item_make(unit);
    }
}
