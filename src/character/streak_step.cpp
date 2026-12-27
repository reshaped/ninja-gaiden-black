#include "character/actions.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/move.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "unit/unit.h"

void current_streak_step(void)
{
    CharacterState *state = current_state;
    Unit *struck = state->streak_unit;
    if (!state->streak_on) {
        return;
    }
    if (state->streak_steps == 0) {
        state->streak_on = 0;
        return;
    }
    if (current_unit->move_subclass_before == MOVE_SUBCLASS_STRUCK) {
        state->streak_on = 0;
        return;
    }
    unsigned char action = state->decision.snapshot.action;
    if (ACTION_IS_PARRY(action) && !ACTION_IS_TALLIED_PARRY(action)) {
        state->streak_on = 0;
        return;
    }
    if (struck && struck->family != UNIT_NO_FAMILY && !struck->fresh) {
        CharacterState *struck_state = &character_states[struck->record];
        if (struck->move_subclass_before == MOVE_SUBCLASS_STRUCK &&
            !ACTION_IS_PARRY(struck_state->decision.snapshot.action)) {
            return;
        }
        if (current_unit->move_class_before == MOVE_CLASS_GROUND &&
            action == ACTION_ALIGN_SURFACE) {
            return;
        }
    }
    state->streak_steps--;
}
