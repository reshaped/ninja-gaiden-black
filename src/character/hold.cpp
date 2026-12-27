#include "character/actions.h"
#include "character/current.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/move.h"
#include "character/reset.h"
#include "character/state.h"
#include "unit/unit.h"

void current_hold_renew(void)
{
    CharacterState *state = current_state;
    switch (state->action) {
    case ACTION_HOLD_APPROACH:
    case ACTION_MATCH_PARTNER:
    case ACTION_HOLD_ALIGN:
        if (state->hold.state) {
            hold_take(&state->hold, current_unit, state->hold.partner);
            return;
        }
        if (state->hit_by.found) {
            hold_take(&state->hold, current_unit, state->hit_by.index);
            return;
        }
        if (state->decision.snapshot.dealt) {
            hold_take(&state->hold, current_unit,
                      state->decision.snapshot.dealt_index);
            return;
        }
        if (state->blow.taken) {
            hold_take(&state->hold, current_unit, state->blow.owner);
            return;
        }
        break;
    case ACTION_HOLD_HIT_OWNER:
        if (state->blow.taken) {
            hold_take(&state->hold, current_unit, state->blow.owner);
            return;
        }
        if (state->hold.state) {
            hold_take(&state->hold, current_unit, state->hold.partner);
            return;
        }
        break;
    case ACTION_SILENT_PARRY:
    case ACTION_PARRY:
    case ACTION_FULL_PARRY_TURN:
    case ACTION_FULL_PARRY_NO_TURN:
    case ACTION_HIT_67:
    case ACTION_HIT_68:
    case ACTION_HIT_6A:
    case ACTION_FATAL_HIT:
    case ACTION_HIT:
    case ACTION_HIT_REST_RUMBLE:
    case ACTION_TALLIED_PARRY_BY_MOVE:
    case ACTION_TALLIED_PARRY_BY_COMPONENT:
        if (!state->blow.taken) {
            break;
        }
        if (!hold_take(&state->hold, current_unit, state->blow.owner)) {
            break;
        }
        return;
    default:
        if (state->hold.state == HOLD_MIRROR &&
            state->hold.held_move == MOVE_NONE) {
            return;
        }
        break;
    }
    hold_reset(&state->hold);
}

void hold_take_in_move(unsigned short move, Hold *hold, int index)
{
    Unit *unit = current_unit;
    unsigned short kept = unit->move;
    unit->move = move;
    hold_take(hold, unit, index);
    unit->move = kept;
}

int hold_take(Hold *to, Unit *unit, unsigned short index)
{
    int result = 0;
    Unit *other = character_in_range(index);
    if (!other) {
        return 0;
    }
    Hold hold;
    hold_reset(&hold);
    if (hold_find(&hold, unit, other)) {
        result = 1;
        hold.state = HOLD_TAKEN;
        hold.fresh = HOLD_FRESH_TAKEN;
        hold.partner = index;
        hold.unit = other;
        hold_place_set(&hold);
    }
    *to = hold;
    return result;
}

void hold_mirror(unsigned short index, Hold *hold)
{
    hold_reset(hold);
    Unit *taker = character_in_range(index);
    if (!taker) {
        return;
    }
    CharacterState *state = &character_states[taker->record];
    hold->state = HOLD_MIRROR;
    hold->fresh = HOLD_FRESH_MIRRORED;
    // @bug memory: kind >= HOLD_KINDS reads past hold_kind_partners. hold_reset
    // sets kind to HOLD_KINDS and a hold rule can set it as high as 15
    hold->kind = hold_kind_partners[state->hold.kind];
    hold->takes_matrix = state->hold.takes_matrix;
    hold->lapses = state->hold.lapses;
    hold->part = state->hold.part;
    hold->held_move = state->hold.held_move;
    hold->partner = index;
    hold->matrix = state->hold.matrix;
    hold->unit = taker;
}

void current_hold_lapse(void)
{
    CharacterState *state = current_state;
    if (!state->hold.state) {
        return;
    }
    state->hold.fresh = 0;
    if (state->hold.lapses) {
        unsigned char kind = state->hold.kind;
        if (HOLD_KIND_MAKES_NO_CARRIER(kind)) {
            state->hold.state = HOLD_NONE;
        }
        return;
    }
    Unit *partner = character_in_range(state->hold.partner);
    if (partner && !character_states[partner->record].hold.state) {
        state->hold.state = HOLD_NONE;
    }
}
