#include "character/actions.h"
#include "ai/decision.h"
#include "character/action.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/hand.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/input.h"
#include "character/links.h"
#include "character/move.h"
#include "character/reaction.h"
#include "character/state.h"
#include "character/surroundings.h"
#include "character/transition.h"
#include "contact/strike.h"
#include "effect/request.h"
#include "game/pads.h"
#include "input/rumble.h"
#include "unit/place.h"
#include "unit/unit.h"

void current_next_move_start(void);
void move_event_run(MoveEvent *event);

// player port or PAD_STAND_IN
// @hack spelling: bind a reference instead of reading
// character_states[units[0].record].pad directly
static inline unsigned char player_pad(void)
{
    CharacterState *const &player = &character_states[units[0].record];
    return player->pad;
}

// lower numbers take priority
#define EVENT_RUMBLE_PRIORITY 6
#define STRUCK_RUMBLE_PRIORITY 3
#define AFTER_TALLIED_PARRY_STEPS 30 // minimum invulnerability in steps

void current_action_step(void)
{
    Unit *unit = current_unit;
    current_state->move_continued = 0;
    current_state->move_started = 0;
    if (unit->start_move != MOVE_NONE) {
        unit_restart_keeping_hang(current_index);
        current_move_start(unit->start_move);
        current_unit->start_move = MOVE_NONE;
        current_state->move_timed = 0;
        current_state->move_timed_steps = 0;
        current_state->move_restart = 1;
        current_state->start_steps = 0;
        current_next_move_start();
        current_state->move_restart = 0;
        return;
    }
    if (current_state->move_restart) {
        current_move_start(unit->move);
        current_next_move_start();
    } else if (unit->motion_state == UNIT_MOTION_ENDED) {
        current_move_start_next();
        current_next_move_start();
    }
    current_actions_keep();
    decision_update();
    current_stick_view_update();
    unsigned short move = transition_choose(TRANSITION_CHOOSE_BY_CLASS);
    if (move != MOVE_NONE) {
        current_move_start(move);
        if (transition_search_forward) {
            current_unit->motion_request = MOTION_REQUEST_BLEND;
        }
        CharacterState *state = current_state;
        if (transition_key_taken && state->pad < PAD_PORTS) {
            if (transition_search_forward) {
                play_pads[state->pad].drop_step = 1;
            } else {
                play_pads[state->pad].queue_restart = 1;
            }
        }
        if (transition_drop_steps && state->pad < PAD_PORTS) {
            play_pads[state->pad].drop_steps = transition_drop_steps;
        }
        if (transition_history_restart && state->pad < PAD_PORTS) {
            play_pads[state->pad].history_restart = 1;
        }
        state->items = move_items;
        hold_partner_mirror();
        if (move_event.effect != MOVE_EVENT_NONE) {
            move_event_run(&move_event);
        }
        if (move_event.rumble != RUMBLE_NONE) {
            unsigned char pad = player_pad();
            if (pad < PAD_PORTS) {
                rumble_request_set(pad, move_event.rumble,
                                   EVENT_RUMBLE_PRIORITY, RUMBLE_NO_OWNER, 0);
            }
        }
        Unit *current = current_unit;
        if (current_index == 0 &&
            current->move_subclass != MOVE_SUBCLASS_STRUCK) {
            unsigned char action = current_state->action;
            if (!ACTION_IS_PARRY(action) &&
                ACTION_IS_TALLIED_PARRY(
                    unit_move_action(current, current_state->previous_move))) {
                player_invulnerable_steps_raise(AFTER_TALLIED_PARRY_STEPS);
            }
        }
    }
    if (move_event_pending != MOVE_EVENT_NONE &&
        move_event.effect != move_event_pending) {
#ifdef NGB_ARM64
        // nothing places the three globals side by side here
        MoveEvent pending = {move_event_pending, move_event_pending_unit,
                             move_event_pending_part, RUMBLE_NONE};
        move_event_run(&pending);
#else
        // @hack type: read the pending fields as a MoveEvent instead of a
        // three-int record
        move_event_run((MoveEvent *)&move_event_pending);
#endif
    }
    if (move_event_rumble != RUMBLE_NONE &&
        move_event.rumble != move_event_rumble) {
        unsigned char pad = player_pad();
        if (pad < PAD_PORTS) {
            rumble_request_set(pad, move_event_rumble, EVENT_RUMBLE_PRIORITY,
                               RUMBLE_NO_OWNER, 0);
        }
    }
    if (reaction_rumble != RUMBLE_NONE) {
        unsigned char pad = player_pad();
        if (pad < PAD_PORTS) {
            rumble_request_set(pad, reaction_rumble, STRUCK_RUMBLE_PRIORITY,
                               RUMBLE_NO_OWNER, 0);
        }
    }
    if (current_state->blow.pending) {
        if (!current_state->blow.wait_steps) {
            if (current_info->health_total == 0 &&
                current_state->blow.stance != BLOW_STANCE_HOLD &&
                current_state->blow.stance != BLOW_STANCE_NO_HEALTH) {
                current_state->blow.stance = BLOW_STANCE_NO_HEALTH;
            }
            current_state->blow.unit_class = current_blow_class();
            Reaction *reaction = unit_reaction_for_blow(
                &current_state->blow, current_unit, &current_state->blow);
            current_state->blow.reaction = reaction;
            if (reaction) {
                unsigned short next = reaction->move;
                if (next != REACTION_NONE && next != REACTION_STAY &&
                    next != REACTION_PARRY_IN_PLACE &&
                    unit_move_action(current_unit, next) !=
                        ACTION_HOLD_HIT_OWNER) {
                    current_state->loss_carried = 0.0F;
                    current_move_start(next);
                    current_items_from_blow();
                }
            }
            current_state->blow.pending = 0;
            current_state->blow_steps = 0;
        } else {
            current_state->blow.wait_steps--;
        }
    }
    current_state->move_restart = 0;
}

// a transition shared by all move classes can replace a newly started move
// within the same step. carry over its items, but skip the class-specific
// handling of input, move events and rumble
void current_next_move_start(void)
{
    current_rest_find();
    if (current_state->pad < PAD_PORTS) {
        current_stick_view_update();
    }
    unsigned short move = transition_choose(TRANSITION_CHOOSE_COMMON);
    if (move != MOVE_NONE) {
        current_move_start(move);
        current_unit->motion_request = MOTION_REQUEST_BLEND;
        current_state->items = move_items;
        hold_partner_mirror();
    }
}

#define SHOCK_ARCS_STEPS 80 // also grants invulnerability
#define UFO_VARIANT_BEAM_HIT 1
#define UFO_BEAM_HIT_INVULNERABLE_STEPS 60

// a part encoded with LINKED_PART targets the linked unit. EFFECT_UFO uses
// event->unit, which must be an item
void move_event_run(MoveEvent *event)
{
    Unit *unit;
    if (event->part < LINKED_PART) {
        unit = current_unit;
    } else {
        unit = current_state->linked.units[event->part / LINKED_PART - 1];
    }
    switch (event->effect) {
    case EFFECT_SHOCK_ARCS: {
        int steps = SHOCK_ARCS_STEPS;
        effect_request(event->effect, unit, &steps, 1);
        if (current_index == 0) {
            player_invulnerable_steps_raise(steps);
        }
        break;
    }
    case EFFECT_UFO: {
        unit = &units[event->unit];
        if (unit->family == UNIT_ITEM) {
            unsigned short variant = UFO_VARIANT_BEAM_HIT;
            effect_request(event->effect, unit, &variant, 1);
            if (current_index == 0) {
                player_invulnerable_steps_raise(
                    UFO_BEAM_HIT_INVULNERABLE_STEPS);
            }
        }
        break;
    }
    default:
        effect_request(event->effect, unit, 0, 1);
        break;
    }
}
