#include "character/actions.h"
#include "ai/decision.h"
#include "character/action.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/defeat.h"
#include "character/facing.h"
#include "character/file.h"
#include "character/ground_fit.h"
#include "character/hand.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/input.h"
#include "character/keyed_record.h"
#include "character/links.h"
#include "character/move.h"
#include "character/passes.h"
#include "character/query.h"
#include "character/rule.h"
#include "character/sense.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/surroundings.h"
#include "character/take_over.h"
#include "character/touch.h"
#include "character/vitals.h"
#include "collision/column_rest.h"
#include "contact/strike.h"
#include "game/mode.h"
#include "game/world.h"
#include "item/drop.h"
#include "item/state.h"
#include "item/unit.h"
#include "item/use.h"
#include "map/map.h"
#include "map/play.h"
#include "math/float.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "motion/motion.h"
#include "save/saved_game.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/fade.h"
#include "unit/routine.h"
#include "unit/unit.h"

void current_snapshot_take(void);
void current_links_check(void);
int current_defeat_may_advance(void);
void current_defeat_advance(void);

// damage multiplier for the partner's hold
static inline float current_loss_scale(unsigned short partner)
{
    float scale = 0.0F;
    UnitStateScale *state_scale = unit_state_scale(current_index, STATE_BEFORE);
    if (state_scale) {
        scale = unit_hold_scale(partner) * state_scale->scale;
    }
    return scale;
}

// @hack link: inline a copy of character_in_range for byte indices. calling the
// original changes unit_item_clash_settle
static __forceinline Unit *character_in_range_byte(unsigned char index)
{
    if (index >= UNITS) {
        return 0;
    }
    if (units[index].family != UNIT_CHARACTER ||
        units[index].record >= CHARACTERS) {
        return 0;
    }
    return &units[index];
}

// duration of struck_ahead in steps
#define STRUCK_AHEAD_STEPS 25
// cumulative charge thresholds in steps before applying ITEM_USE_CHARGE_RATE
#define CHARGE_FIRST_STEPS 100.0F
#define CHARGE_SECOND_STEPS 220.0F

void unit_sense(unsigned short index)
{
    Unit *unit = current_unit_set(index);
    if (!unit) {
        return;
    }
    current_index = index;
    current_info = &character_infos[unit->record];
    CharacterState *state = &character_states[unit->record];
    current_state = state;
    if ((unit == &units[0] && !player_control) ||
        !character_states[unit->record].enabled || state->move_restart) {
        state->input_on = 0;
    } else {
        state->input_on = 1;
    }
    current_snapshot_take();
    if (!state->blow.pending) {
        state->blow.taken = 0;
    }
    if (state->blow.hit_cooldown) {
        state->blow.hit_cooldown--;
    }
    if (state->struck_ahead) {
        if (--state->struck_ahead_steps == 0) {
            state->struck_ahead = 0;
            state->struck_ahead_steps = 0;
        }
        if (state->blow_steps == 1) {
            state->struck_ahead_steps = STRUCK_AHEAD_STEPS;
        }
    }
    if (held_point.on) {
        // @bug logic: all characters share the timer. any action except
        // ACTION_DROP clears it. a later character in ACTION_DROP can restart
        // it in the same step
        if (--held_point.left == 0 || state->action != ACTION_DROP) {
            held_point.on = 0;
            held_point.left = 0;
        }
    } else if (state->action == ACTION_DROP) {
        held_point.on = 1;
        held_point.left = HELD_POINT_COUNT;
        vector_copy3(&held_point.point, &current_unit->positions[0]);
    }
    if (!state->enabled) {
        state->enabled_steps = 0;
    }
    if (menu_done) {
        state->menu_done_steps = 0;
    }
    unit_move_update(unit);
    current_links_check();
    current_linked_collect();
    current_hit_by_find();
    current_contact_find();
    current_chain_counts_update();
    unit_column_edges_keep(current_unit);
    state = current_state;
    if (state->contact.kind == CONTACT_SELF &&
        !character_info_is_invulnerable(current_index)) {
        float scale = 1.0F;
        float loss_scale = current_loss_scale(state->partner);
        float amount = unit_loss_rate(state->partner) * loss_scale;
        if (0.0F == amount) {
            amount = state->loss_carried;
        }
        state->loss_carried = 0.0F;
        if (current_index != 0) {
            scale = player_items_rate(ITEM_USE_SELF_CONTACT_LOSS);
        }
        amount *= scale;
        if (amount > 0.0F && state->contact.word < HEALTH_WORDS) {
            unit_health_lose_and_revive(current_unit, state->contact.word,
                                        float_to_int(amount));
            Unit *partner = character_in_range(state->partner);
            if (partner) {
                unit_blow_streak_add(partner);
            }
        } else if (amount < 0.0F && state->contact.word < HEALTH_WORDS &&
                   !state->defeat) {
            if (current_unit->kind != CHAR_RYU || map_state != MAP_STATE_OVER) {
                if (current_unit->kind == CHAR_RYU) {
                    amount *= player_items_amount(ITEM_USE_SELF_CONTACT_GAIN);
                }
                unit_health_add_and_revive(current_unit, state->contact.word,
                                           float_to_int(-amount));
            }
        }
    }
    if (current_index == 0) {
        float scale = 1.0F / player_items_rate(ITEM_USE_CHARGE_RATE);
        saved_game.charge_first_steps = FLOAT_WORD(scale * CHARGE_FIRST_STEPS);
        saved_game.charge_second_steps =
            FLOAT_WORD(scale * CHARGE_SECOND_STEPS);
    }
}

void current_snapshot_take(void)
{
    CharacterState *state = current_state;
    CharacterSnapshot *snapshot = &state->decision.snapshot;
    snapshot->action = state->action;
    snapshot->action_next = state->action_next;
    snapshot->blow_stance_rule = state->blow_stance_rule;
    snapshot->position_mode = state->position_mode;
    snapshot->blow_pending = state->blow.pending;
    snapshot->unit_held_end_state = current_unit->held_end_state;
    snapshot->dealt = state->dealt;
    snapshot->dealt_index = state->dealt_index;
    snapshot->move_repeats = state->move_repeats;
    snapshot->move_part = state->move_part;
    snapshot->surroundings_found = state->surroundings.found;
    snapshot->hold_state = state->hold.state;
    snapshot->chain_started = state->chain.started;
    snapshot->chain_ended = state->chain.ended;
    snapshot->chain_chained = state->chain.chained;
    snapshot->chain_contacts = state->chain.contacts;
    snapshot->move_steps = state->move_steps;
    snapshot->class_steps = state->class_steps;
    snapshot->surface_tilt = state->surroundings.tilt;
    vector_copy3(&snapshot->action_travel, &state->action_travel);
    vector_copy3(&snapshot->smoothed_travel, &state->smoothed_travel);
    vector_copy3(&snapshot->rule_part_point, &state->rule_part_point);
    vector_copy3(&snapshot->heading_up, &state->heading_up);
    vector_copy3(&snapshot->rest_point, &state->surroundings.rest_point);
    vector_copy3(&snapshot->ground_normal, &state->decision.ground_normal);
    vector_copy3(&snapshot->unit_point, &current_unit->positions[0]);
    matrix_copy(&snapshot->unit_matrix, &current_unit->matrices[0]);
    snapshot->stick = state->stick;
    snapshot->goal_set[1] = snapshot->goal_set[0];
    snapshot->goal_set[0] = state->goal_set;
}

void current_links_check(void)
{
    CharacterState *state = current_state;
    if (state->partner_set && !character_in_range(state->partner)) {
        state->partner_set = 0;
    }
    if (state->touch.state) {
        Unit *unit = &units[state->touch.unit];
        if (unit->family == UNIT_NO_FAMILY || unit->fresh ||
            unit_in_defeat(unit)) {
            state->touch.state = TOUCH_NONE;
        }
    }
    if (state->hold.state && !character_in_range(state->hold.partner)) {
        state->hold.state = HOLD_NONE;
        Unit *unit = current_unit;
        if (unit->motion >= MOTION_PARTNER_FIRST &&
            unit->start_move == MOVE_NONE) {
            unit->start_move = 0;
        }
    }
}

void unit_item_clash_settle(unsigned short index)
{
    Unit *unit = current_unit_set(index);
    if (!unit) {
        return;
    }
    current_index = index;
    current_info = &character_infos[unit->record];
    CharacterState *state = &character_states[unit->record];
    current_state = state;
    if (unit->kind == CHAR_RYU && state->contact.kind == CONTACT_STRUCK) {
        Unit *carrier = character_in_range_byte(state->contact.unit->carrier);
        if (carrier) {
            CharacterState *carrier_state = &character_states[carrier->record];
            if (carrier->kind != CHAR_RYU &&
                carrier_state->contact.kind == CONTACT_STRUCK &&
                index == carrier_state->contact.unit->carrier) {
                state->contact.kind = CONTACT_NONE;
            }
        }
    }
}

void unit_act(unsigned short index)
{
    Unit *unit = current_unit_set(index);
    if (!unit) {
        return;
    }
    current_index = index;
    current_info = &character_infos[unit->record];
    current_state = &character_states[unit->record];
    if (unit->move == MOVE_NONE) {
        current_step_reset();
        return;
    }
    if (!current_info->solid) {
        current_step_reset();
        decision_update();
        return;
    }
    current_step_begin();
    current_action_step();
    if (current_unit->kind == CHAR_TANK) {
        ground_fit_measure_current();
    }
    current_axes_set();
    current_stick_view_update();
    current_face_by_action();
    current_touch_update();
    current_aim_start();
    current_items_put();
}

void unit_fresh_hold_mirror(unsigned short index)
{
    Unit *unit = 0;
    if (index < UNITS) {
        if (units[index].family == UNIT_CHARACTER &&
            units[index].record < CHARACTERS) {
            unit = &units[index];
            current_unit = unit;
        } else {
            current_unit = 0;
        }
    } else {
        current_unit = 0;
    }
    if (!unit) {
        return;
    }
    current_index = index;
    current_info = &character_infos[unit->record];
    current_state = &character_states[unit->record];
    for (int i = 0; i < UNITS; i++) {
        if (index == i) {
            continue;
        }
        if (current_state->hold.state && i != current_state->hold.partner) {
            continue;
        }
        Unit *taker = character_in_range_signed(i);
        if (!taker) {
            continue;
        }
        CharacterState *taker_state = &character_states[taker->record];
        if (taker_state->hold.state == HOLD_TAKEN &&
            taker_state->hold.fresh == HOLD_FRESH_TAKEN &&
            index == taker_state->hold.partner) {
            if (taker_state->hold.held_move != MOVE_NONE) {
                current_move_start(taker_state->hold.held_move);
            }
            hold_mirror(i, &current_state->hold);
            current_state->blow.pending = 0;
            return;
        }
    }
}

void unit_hung_rule_apply(unsigned short index)
{
    Unit *unit = current_unit_set(index);
    if (!unit) {
        return;
    }
    current_index = index;
    current_info = &character_infos[unit->record];
    CharacterState *state = &character_states[unit->record];
    current_state = state;
    if (!state->hang.hung) {
        return;
    }
    Unit *from = state->hang.unit;
    if (!from->motion_request) {
        return;
    }
    unsigned char how;
    unsigned short move;
    if (!unit_rule_hung_move(&how, &move, from, unit_taken_kind(unit))) {
        return;
    }
    switch (how) {
    case LINK_MOVE_START:
        current_move_start(move);
        current_items_take_from(from);
        break;
    case LINK_MOVE_TAKE_OVER:
        current_take_over(from, move);
        current_items_take_from(from);
        break;
    }
}

void unit_released_rule_apply(unsigned short index)
{
    Unit *unit = current_unit_set(index);
    if (!unit) {
        return;
    }
    current_index = index;
    current_info = &character_infos[unit->record];
    CharacterState *state = &character_states[unit->record];
    current_state = state;
    if (state->hang.hung || !state->hang.released) {
        return;
    }
    Unit *from = state->hang.unit;
    if (!from->motion_request) {
        return;
    }
    unsigned char how;
    unsigned short move;
    if (!unit_rule_released_move(&how, &move, from, unit_taken_kind(unit))) {
        return;
    }
    switch (how) {
    case LINK_MOVE_START:
        current_move_start(move);
        current_items_take_from(from);
        break;
    case LINK_MOVE_TAKE_OVER:
        current_link_restore();
        current_take_over(from, move);
        current_items_take_from(from);
        break;
    }
}

void unit_counts_step(unsigned short index)
{
    if (!current_unit_set(index)) {
        return;
    }
    current_index = index;
    current_info = &character_infos[current_unit->record];
    current_state = &character_states[current_unit->record];
    current_hold_lapse();
    current_links_and_tallies_update();
    CharacterState *state = current_state;
    count_step(&state->move_steps);
    count_step(&state->class_steps);
    count_step(&state->action_steps);
    count_step(&state->blow_steps);
    UnitRule *rule = unit_rule(
        current_unit, UNIT_RULE_KEY(RULE_KIND_DROP_STEP, UNIT_RULE_NOW));
    if (rule) {
        const unsigned short &limit = +rule->word_a;
        if (limit == state->move_steps) {
            unit_drop(current_unit);
        }
    }
    if (!current_info->health_total) {
        if (current_info->health_total_before[0] || current_unit->fresh) {
            int sound = unit_defeat_sound(current_index);
            if (sound != -1) {
                sound_start(sound, current_index, 0,
                            &current_unit->positions[0]);
            }
            if (current_unit->kind == CHAR_E_RYU) {
                Unit *other = units;
                for (int i = 0; i < UNITS; i++, other++) {
                    if (other->kind == ITEM_E_ONIBI &&
                        current_index == item_states[other->record].owner) {
                        // @hack redundant: the enclosing if already
                        // tested other->kind, so item_unit_finish can
                        // take other directly
                        item_unit_finish(other->kind == ITEM_E_ONIBI ? other
                                                                     : 0);
                    }
                }
            }
        }
        if (current_defeat_may_advance()) {
            current_defeat_advance();
            count_step(&current_state->defeat_ready_steps);
        } else {
            current_state->defeat_ready_steps = 0;
            if (current_unit->move_class == MOVE_CLASS_ALOFT &&
                current_unit->move_class_before != MOVE_CLASS_ALOFT) {
                ++current_state->defeat_aloft_entries;
            }
        }
    }
    state = current_state;
    if (state->defeat) {
        if (state->defeat == DEFEAT_TIMED &&
            state->defeat_deadline <= state->defeat_steps) {
            state->defeat = DEFEAT_OVER;
            if (!current_info->health_total) {
                unit_drop(current_unit);
            }
        }
        count_step(&current_state->defeat_steps);
    } else {
        state->defeat_steps = 0;
    }
    state = current_state;
    if (state->enabled) {
        count_step(&state->enabled_steps);
    }
    count_step(&state->menu_done_steps);
    if (state->move_timed) {
        count_step(&state->move_timed_steps);
    }
    count_step(&state->start_steps);
    count_step(&state->decision.recent_moves[0].steps);
    state->decision.snapshot.unit_motion_request = current_unit->motion_request;
    state->decision.snapshot.hold_target_kept = state->hold_target.kept;
    vector_copy3(&state->decision.snapshot.hold_target_point,
                 &state->hold_target.point);
}

int current_defeat_may_advance(void)
{
    CharacterState *state = current_state;
    int result = 0;
    if (state->defeat) {
        result = 1;
    } else if (!state->hold.state) {
        Unit *unit = current_unit;
        if (unit->move_class != MOVE_CLASS_ALOFT ||
            state->action == ACTION_EMPTY_HEALTH_97 ||
            state->action == ACTION_FATAL_HIT ||
            state->action == ACTION_EMPTY_HEALTH_A8 ||
            state->action == ACTION_EMPTY_HEALTH_B2 ||
            state->action == ACTION_ALIGN_OVER_STEPS) {
            if ((unit->move_subclass == MOVE_SUBCLASS_STRUCK ||
                 state->blow.pending) &&
                unit_has_trait(unit, TRAIT_WAIT_FOR_HIT)) {
                if (!unit_of_kind_move_listed(
                        character_in_range(state->decision.struck_owner),
                        CHAR_RYU, state->decision.struck_move,
                        RYU_DELAYED_DEFEAT_MOVES)) {
                    result = 1;
                }
            } else {
                result = 1;
            }
        }
    }
    return result;
}

#define DEFEAT_FADE_FROM 20 // start fading at this defeat step
#define DEFEAT_FADE_STEPS 30 // fade duration before DEFEAT_OVER

void current_defeat_advance(void)
{
    Unit *unit = current_unit;
    if (unit_has_trait(unit, TRAIT_NO_DEFEAT)) {
        return;
    }
    CharacterState *state = current_state;
    if (!state->defeat) {
        if (state->defeat_ready_steps >= DEFEAT_READY_STEPS ||
            state->defeat_aloft_entries >= DEFEAT_ALOFT_LIMIT ||
            (unit_has_trait(unit, TRAIT_WAIT_FOR_HIT) &&
             unit_of_kind_move_listed(
                 character_in_range(state->decision.struck_owner), CHAR_RYU,
                 state->decision.struck_move, RYU_DELAYED_DEFEAT_MOVES))) {
            state->defeat = DEFEAT_BEGUN;
            unit_routine_start(current_index, UNIT_ROUTINE_DEFEAT_EFFECT,
                               DEFEAT_EFFECT_VARIANT, DEFEAT_EFFECT_STEPS, 0);
        }
    }
    // @hack spelling: reread current_state after unit_routine_start instead of
    // using state
    state = current_state;
    if (state->defeat == DEFEAT_BEGUN &&
        state->defeat_steps >= DEFEAT_FADE_FROM) {
        state->defeat_deadline = state->defeat_steps + DEFEAT_FADE_STEPS;
        state->defeat = DEFEAT_TIMED;
        unit_routine_start(current_index, UNIT_ROUTINE_FADE_OUT, UNIT_FADE_HOLD,
                           DEFEAT_FADE_STEPS, 0);
    }
}
