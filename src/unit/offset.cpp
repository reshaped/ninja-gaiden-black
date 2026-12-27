#include "character/decision_block.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/place.h"
#include "unit/unit.h"

void unit_offset_point(float *to, Unit *unit)
{
    Vector offset;
    if (unit_state_offset(&offset.x, unit, STATE_NOW)) {
        floats3_add(to, unit->position, &offset.x);
    } else {
        floats3_copy(to, unit->position);
    }
}

int unit_state_offset(float *to, Unit *unit, int previous)
{
    int result = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    int position_mode = POSITION_NO_OFFSET;
    switch (previous) {
    case STATE_NOW:
        position_mode = state->position_mode;
        break;
    case STATE_BEFORE:
        position_mode = state->decision.snapshot.position_mode;
        break;
    }
    if (position_mode == POSITION_APPLY_OFFSETS) {
        Vector offset;
        floats3_add(&offset.x, &state->axes_offset.x, &state->drop_offset.x);
        point_transform(to, &offset.x, &unit->matrices[0]);
        result = 1;
    }
    return result;
}
