#include "character/current.h"
#include "character/file.h"
#include "character/state.h"
#include "character/surroundings.h"
#include "map/volume.h"
#include "math/vector.h"
#include "unit/unit.h"

// probe below rule_part or the unit. airborne units also check 4.5 units below
// the unit. require WATER_DEPTH except for the near probe after an underwater
// step
#define WATER_TRY_BELOW 1.0F
#define WATER_TRY_FAR_BELOW 4.5F
#define WATER_DEPTH 2.5F

void current_water_below_find(void)
{
    Unit *unit = current_unit;
    if (!unit_has_trait(unit, TRAIT_WATER_PROBE)) {
        return;
    }
    CharacterState *state = current_state;
    state->water_below = 0;
    state->water_below_copy = 0;
    state->water_far_below = 0;
    state->stick_quarter = STICK_QUARTER_REST;
    state->water_distance = 0.0F;
    vector_set(&state->water_up, 0.0F, 0.0F, 0.0F, 0.0F);
    Vector point;
    if (unit->move_class == MOVE_CLASS_ALOFT) {
        Vector top;
        vector_copy3(&point, &unit->positions[0]);
        point.y -= WATER_TRY_FAR_BELOW;
        if (volumes_kind_at_up_y(&point.x, 0, &top) == VOLUME_WATER) {
            point.y -= WATER_DEPTH - top.y;
            if (volumes_kind_at_up_y(&point.x, 0, 0) == VOLUME_WATER) {
                state->water_far_below = 1;
            }
        }
    }
    {
        Vector up;
        Vector top;
        if (unit->move_class_before == MOVE_CLASS_ALOFT ||
            unit->move_class_before == MOVE_CLASS_UNDERWATER) {
            vector_copy3(&point, &unit->points[state->rule_part]);
        } else {
            vector_copy3(&point, &unit->positions[0]);
        }
        point.y -= WATER_TRY_BELOW;
        if (volumes_kind_at_up_y(&point.x, &up, &top) != VOLUME_WATER) {
            return;
        }
        // @hack redundant: current_unit read again for this test, where unit
        // holds it
        if (current_unit->move_class_before != MOVE_CLASS_UNDERWATER) {
            point.y -= WATER_DEPTH - top.y;
            if (volumes_kind_at_up_y(&point.x, 0, 0) != VOLUME_WATER) {
                return;
            }
        }
        top.y -= WATER_TRY_BELOW; // undo the probe offset
        state->water_below = 1;
        state->water_below_copy = 1;
        state->water_distance = vector_dot_inline(&up, &top);
        vector_copy3(&state->water_up, &up);
    }
}
