#include <math.h>
#include "character/hold.h"
#include "character/links.h"
#include "character/moving.h"
#include "character/state.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/place.h"
#include "unit/unit.h"

void moving_hold_offset_add(void)
{
    CharacterState *state = moving_state;
    if (state->hold.state == HOLD_NONE) {
        return;
    }
    unsigned char kind = state->hold.kind;
    if (HOLD_KIND_MAKES_NO_CARRIER(kind) || kind == HOLD_FOLLOW_FACING) {
        return;
    }
    Unit *unit = moving_unit;
    if (unit->motion_request && state->hold.part % LINKED_PART == UNIT_WHOLE) {
        Unit *base = state->hold.unit;
        if (state->hold.part >= LINKED_PART) {
            int linked = state->hold.part / LINKED_PART - 1;
            CharacterState *holder_state = &character_states[base->record];
            if (holder_state->linked.count > linked) {
                base = holder_state->linked.units[linked];
            }
        }
        matrix_push(&state->hold.matrix);
        matrix_invert_rigid();
        Vector offset;
        matrix_current_transform_point(&offset.x, base->root_offset);
        matrix_pop(1);
        floats3_add(unit->root_offset, unit->root_offset, &offset.x);
    }
    // @hack redundant: a call that places nothing in UNIT_PLACE_MOVING
    unit_place_on(UNIT_PLACE_MOVING, state->hold.unit, unit, state->hold.part,
                  &state->hold.matrix);
}

void moving_hang_offset_take(void)
{
    CharacterState *state = moving_state;
    if (!state->hang.hung) {
        return;
    }
    Unit *unit = moving_unit;
    if (state->hang.part == UNIT_WHOLE) {
        floats3_copy(unit->root_offset, state->hang.unit->root_offset);
    }
    if (unit->kind == CHAR_HYU_R || unit->kind == CHAR_HYU_L) {
        floats3_copy(&state->hang.matrix._41, unit->root_offset);
    }
    // @hack redundant: a call that places nothing in UNIT_PLACE_MOVING
    unit_place_on(UNIT_PLACE_MOVING, state->hang.unit, unit, state->hang.part,
                  &state->hang.matrix);
}

#define TRAVEL_TURN_SHARE (1.0F / 32.0F)

void moving_turn_to_travel(void)
{
    Vector travel;
    moving_travel_in_space(&travel);
    moving_turn_y_radians(atan2(travel.x, travel.z) * TRAVEL_TURN_SHARE);
}
