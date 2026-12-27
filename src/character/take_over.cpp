#include "character/current.h"
#include "character/decision_block.h"
#include "character/move.h"
#include "character/state.h"
#include "character/take_over.h"
#include "item/hand.h"
#include "unit/unit.h"

void current_take_over(Unit *from, unsigned short move)
{
    Unit *unit = current_unit;
    CharacterState *from_state = &character_states[from->record];
    unit->move = move;
    unit->move_class = from->move_class;
    unit->move_subclass = MOVE_SUBCLASS_HUNG;
    CharacterState *state = current_state;
    state->action = from_state->action;
    state->action_next = from_state->action_next;
    state->move_part = MOVE_PART_NONE;
    unit->motion = from->motion;
    unit->motion_rate = from->motion_rate;
    unit->motion_request = from->motion_request;
    state->move_steps = from_state->move_steps;
    state->chain_open_steps = from_state->chain_open_steps;
    state->chain_closed_steps = from_state->chain_closed_steps;
    chain_counts_reset(&state->chain);
    for (int i = RECENT_MOVES - 1; i > 0; i--) {
        state->decision.recent_moves[i] = state->decision.recent_moves[i - 1];
    }
    state->decision.recent_moves[0].move = unit->move;
    state->decision.recent_moves[0].steps = 0;
}

void current_items_take_from(Unit *unit)
{
    CharacterState *state = &character_states[unit->record];
    for (int i = 0; i < state->items.count; i++) {
        character_hand_set_numbered(state->items.items[i],
                                    state->items.numbers[i], current_index, i);
    }
}
