#include "character/spaces.h"
#include "character/info.h"
#include "character/move_rules.h"
#include "character/state.h"
#include "math/matrix.h"
#include "math/rotate.h"
#include "unit/unit.h"

void unit_spaces_update(Unit *unit)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return;
    }
    CharacterInfo *info = &character_infos[unit->record];
    CharacterState *state = &character_states[unit->record];
    unit_body_matrix(&state->body_space, unit);
    matrix_inverse_rigid(&state->body_space_inverse, &state->body_space);
    matrix_rotate_y_to_direction(&state->heading_space, &state->body_space,
                                 &state->heading_up);
    matrix_inverse_rigid(&state->heading_space_inverse, &state->heading_space);
    matrix_copy(&info->matrices[0], &state->heading_space);
}
