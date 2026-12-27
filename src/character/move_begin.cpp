#include "character/actions.h"
#include "ai/aim.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/keyed_record.h"
#include "character/links.h"
#include "character/move.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/surroundings.h"
#include "character/vitals.h"
#include "game/pads.h"
#include "unit/unit.h"

void current_actions_keep(void)
{
    CharacterState *state = current_state;
    state->decision.snapshot.previous_action[1] =
        state->decision.snapshot.previous_action[0];
    state->decision.snapshot.previous_action[0] = state->action;
    state->decision.snapshot.previous_action_next[1] =
        state->decision.snapshot.previous_action_next[0];
    state->decision.snapshot.previous_action_next[0] = state->action_next;
    state->decision.snapshot.previous_class_steps[1] =
        state->decision.snapshot.previous_class_steps[0];
    state->decision.snapshot.previous_class_steps[0] = state->class_steps;
}

void current_move_begin(void)
{
    CharacterState *state = current_state;
    state->previous_move = current_unit->move_before;
    unsigned char slope_or_jump = state->slope_or_jump;
    unsigned short countdown = state->action_countdown;
    unsigned short moves = state->carried_moves;
    unsigned short angled_jumps = state->angled_jump_moves;
    int heading = state->carried_heading;
    int stick_angle = state->carried_stick_angle;
    if (state->move_started) {
        state->dealt = 0;
        state->dealt_action = ACTION_NONE;
        state->dealt_unit = 0;
    }
    state->action_countdown = 0;
    state->carried_moves = 0;
    state->angled_jump_moves = 0;
    state->carried_heading = 0;
    state->carried_stick_angle = 0;
    state->action_countdown_over = 0;
    state->slope_or_jump = 0;
    switch (state->action) {
    case ACTION_FATAL_HIT:
    case ACTION_EMPTY_HEALTH_97:
    case ACTION_EMPTY_HEALTH_A8:
    case ACTION_EMPTY_HEALTH_B2:
        unit_health_set_all(current_unit, HEALTH_SET_EMPTY);
        break;
    case ACTION_REVIVE_LINKS:
        current_link_restore();
        unit_health_set_all(current_unit, HEALTH_SET_FULL);
        break;
    case ACTION_START_AIM:
        state->action_countdown = state->aim.period;
        break;
    case ACTION_COUNT_DOWN_AIM:
        if (!countdown) {
            state->action_countdown_over = 1;
        } else {
            state->action_countdown = countdown - 1;
        }
        break;
    case ACTION_SURFACE_FACE_UP:
    case ACTION_SLOPE_KEEP_JUMP:
    case ACTION_TURN_TO_TRAVEL:
        state->carried_moves = moves;
        state->angled_jump_moves = angled_jumps;
        state->carried_heading = heading;
        state->carried_stick_angle = stick_angle;
        break;
    case ACTION_SLOPE:
    case ACTION_SLOPE_SKIP_DROP_TALLY:
    case ACTION_ALIGN_SURFACE:
        state->carried_moves = moves;
        state->angled_jump_moves = angled_jumps;
        state->carried_heading = heading;
        state->carried_stick_angle = stick_angle;
        // fall through
    case ACTION_JUMP_TRAVEL:
    case ACTION_JUMP_FACE_UP:
    case ACTION_JUMP_FORWARD:
    case ACTION_JUMP_NORMAL:
    case ACTION_JUMP_STRAIGHT:
        state->slope_or_jump = 1;
        break;
    case ACTION_AIR_FACE_CONE:
    case ACTION_JUMP_FACE_NORMAL:
        state->carried_moves = moves + 1;
        break;
    case ACTION_SURFACE_AHEAD:
    case ACTION_SLOPE_HEADING:
    case ACTION_JUMP_NORMAL_KEEP_COUNT:
        state->carried_moves = moves;
        break;
    case ACTION_ANGLED_JUMP: {
        state->carried_moves = moves + 1;
        state->angled_jump_moves = angled_jumps + 1;
        int rule_heading;
        if (unit_rule_heading(&rule_heading, current_unit)) {
            state->carried_heading = rule_heading;
        }
        // @bug memory: PAD_STAND_IN indexes past play_pads when
        // ACTION_ANGLED_JUMP saves the stick angle
        state->carried_stick_angle = play_pads[state->pad].stick_angle;
        break;
    }
    case ACTION_CARRY_JUMP:
        state->slope_or_jump = slope_or_jump;
        break;
    case ACTION_HIT_67:
    case ACTION_HIT_68:
    case ACTION_ALIGN_OVER_STEPS:
    case ACTION_HIT_6A:
    case ACTION_HIT:
    case ACTION_HOLD_HIT_OWNER:
    case ACTION_HIT_LAUNCH:
    case ACTION_HIT_LAUNCH_NO_GRAVITY: {
        unsigned short steps;
        if (unit_rule_action_steps(&steps, current_unit)) {
            state->rule_action_steps = steps;
        } else {
            state->rule_action_steps = 0;
        }
        break;
    }
    }
    current_hold_renew();
    current_move_parts_set();
    if (state->previous_move == current_unit->move) {
        state->move_repeats = state->decision.snapshot.move_repeats;
        if (state->move_repeats < 0xff) {
            state->move_repeats++;
        }
    } else {
        state->move_repeats = 0;
    }
    Unit *unit = current_unit;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_MOVE_COUNT, UNIT_RULE_NOW));
    if (rule) {
        unsigned char index = rule->byte_a;
        if (index < MOVE_COUNTS && state->decision.move_counts[index] < 0xff) {
            state->decision.move_counts[index]++;
        }
    }
    if (unit->move_subclass_before == MOVE_SUBCLASS_STRUCK) {
        // @hack spelling: cache partner for the first call only instead of
        // reading state->partner twice
        unsigned short partner = state->partner;
        float scale = 0.0F;
        UnitStateScale *state_scale =
            unit_state_scale(current_index, STATE_BEFORE);
        if (state_scale) {
            scale = unit_hold_scale(partner) * state_scale->scale;
        }
        float loss = unit_loss_rate(state->partner) * scale;
        if (loss > 0.0F) {
            state->loss_carried = loss;
        }
    } else {
        state->loss_carried = 0.0F;
    }
    if (unit->move_subclass == MOVE_SUBCLASS_STRUCK) {
        unsigned short move;
        if (unit_rule_move(unit, &move)) {
            state->rule_move = move;
        } else if (state->blow.taken ||
                   state->action == ACTION_ALIGN_OVER_STEPS) {
            state->rule_move = MOVE_NONE;
        }
    } else {
        state->rule_move = MOVE_NONE;
    }
    // @hack redundant: the unit is already a character and state->action is
    // available
    if (unit->family == UNIT_CHARACTER && unit->record < CHARACTERS &&
        character_states[unit->record].action == ACTION_CHARGE) {
        state->decision.streak_bonus = 1;
    }
}
