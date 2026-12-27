#include "character/current.h"
#include "character/move.h"
#include "character/move_rules.h"
#include "character/state.h"
#include "unit/unit.h"

void current_move_start(unsigned short move)
{
    unit_move_start(current_index, move);
    CharacterState *state = current_state;
    state->move_started = 1;
    state->move_timed = 1;
    current_move_begin();
    Unit *unit = current_unit;
    unit_body_matrix_restore(unit);
    unit_move_shift(unit, MOVE_RULES_START);
    unit_move_turn(unit, MOVE_RULES_START);
}

void current_move_start_next(void)
{
    unit_move_start_next(current_index);
    CharacterState *state = current_state;
    state->move_continued = 1;
    state->move_timed = 1;
    current_move_begin();
    Unit *unit = current_unit;
    unit_body_matrix_restore(unit);
    unit_move_shift(unit, MOVE_RULES_BEFORE);
    unit_move_turn(unit, MOVE_RULES_BEFORE);
}
