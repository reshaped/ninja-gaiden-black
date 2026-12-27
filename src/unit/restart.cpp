#include "character/links.h"
#include "character/move.h"
#include "character/reset.h"
#include "character/state.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/place.h"
#include "unit/unit.h"

void unit_restart_at(unsigned short index, unsigned short move,
                     const float *point, const Matrix *matrix)
{
    Unit *unit = &units[index];
    if (point) {
        floats3_copy(unit->position, point);
    }
    if (matrix) {
        matrix_copy(&unit->matrices[0], matrix);
    }
    unit_state_restart(index);
    unit_states_forget(index);
    // @hack spelling: expand unit_move_start(index, move) here
    Unit *moved = character_in_range_early(index);
    if (moved) {
        unit_move_set(moved, move);
        unit_motion_start(moved, MOTION_REQUEST_START);
        unit_move_update(moved);
    }
    if (unit->kind == CHAR_TAN_K) {
        tank_attach(unit);
    }
}

void unit_hang_from(unsigned short index, unsigned short carrier,
                    unsigned char part, const Matrix *matrix)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return;
    }
    Hang *hang = &character_states[unit->record].hang;
    hang->hung = 0;
    hang->released = 0;
    hang->part = UNIT_WHOLE;
    hang->index = UNITS;
    matrix_base_get(&hang->matrix);
    hang->unit = 0;
    if (carrier >= UNITS) {
        return;
    }
    unit->carrier_part = part;
    hang->part = part;
    unit->carrier = carrier;
    hang->hung = 1;
    // @hack redundant: released cleared a second time
    hang->released = 0;
    hang->index = carrier;
    if (matrix) {
        matrix_copy(&hang->matrix, matrix);
    }
    hang->unit = &units[carrier];
}

void unit_restart_keeping_hang(unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    unsigned char pad = state->pad;
    bool enabled = state->enabled;
    Vector hang_point;
    vector_copy3(&hang_point, &state->hang_point);
    // @hack spelling: use matrix_copy and an aligned temporary instead of
    // assigning the matrix directly
    __declspec(align(16)) Matrix hang_matrix;
    matrix_copy(&hang_matrix, &state->hang_matrix);
    Hang hang = state->hang;
    unit_state_restart(index);
    unit_states_forget(index);
    state->pad = pad;
    state->enabled = enabled;
    vector_copy3(&state->hang_point, &hang_point);
    matrix_copy(&state->hang_matrix, &hang_matrix);
    state->hang = hang;
}
