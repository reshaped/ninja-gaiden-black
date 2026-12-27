#include "character/actions.h"
#include "ai/staged_program.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/links.h"
#include "character/move.h"
#include "character/query.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "game/mode.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/score.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/drop.h"
#include "item/level.h"
#include "item/table.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "motion/motion.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "sound/table.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/place.h"
#include "unit/unit.h"

static inline int unit_move_partner_kind(Unit *unit)
{
    unsigned short number = unit->move;
    Move *move = unit_move(unit, number);
    if (!move) {
        return MOVE_PARTNER_NONE;
    }
    return move->partner;
}

// minimum distance to a new goal for MARUB_GOAL_SOUND
#define GOAL_SOUND_LEAST 3.0F
#define MARUB_GOAL_SOUND                                                       \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_MARUB, 0x17) |               \
     SOUND_CUT_BY_HIT)
#define TANK_RUMBLE_SLOT 1
#define TANK_MOVE_RUMBLE 0xec

// @hack link: put the test in a __forceinline helper instead of writing it in
// place. this preserves the code for unit_rule and its callers
static __forceinline bool marub_goal_sound_due(void)
{
    if (current_unit->kind == CHAR_MARUB &&
        current_state->action == ACTION_CIRCLE_GOAL &&
        current_state->goal_set &&
        current_state->decision.snapshot.goal_set[0] &&
        !current_state->decision.snapshot.goal_set[1]) {
        Vector offset;
        vector_subtract(&offset, &current_state->goal,
                        &current_unit->positions[0]);
        if (vector_length_squared(&offset) >=
            GOAL_SOUND_LEAST * GOAL_SOUND_LEAST) {
            return true;
        }
    }
    return false;
}

static inline bool unit_action_is_not(Unit *unit, unsigned char action)
{
    return unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS ||
           character_states[unit->record].action != action;
}

#define PARTNER_NONE 0xffff

void current_links_and_tallies_update(void)
{
    int old_carrier = current_unit->carrier;
    int old_part = current_unit->carrier_part;
    current_unit->carrier = UNIT_NONE;
    current_unit->carrier_part = UNIT_WHOLE;
    if (current_state->hang.hung) {
        current_unit->carrier = current_state->hang.index;
        current_unit->carrier_part = current_state->hang.part;
    } else if (current_state->hold.state &&
               !HOLD_KIND_MAKES_NO_CARRIER(current_state->hold.kind)) {
        current_unit->carrier = current_state->hold.partner;
        current_unit->carrier_part = current_state->hold.part;
    } else {
        switch (current_unit->move_class) {
        case MOVE_CLASS_GROUND:
        case MOVE_CLASS_KEPT_ON_REST:
            if (current_state->surroundings.found) {
                current_unit->carrier = current_state->surroundings.rest_unit;
                current_unit->carrier_part =
                    current_state->surroundings.rest_part;
            }
            break;
        case MOVE_CLASS_HOLD_TARGET:
            if (current_state->hold_target.found) {
                current_unit->carrier = current_state->hold_target.unit;
                current_unit->carrier_part = current_state->hold_target.part;
            }
            break;
        }
    }
    if (current_unit->carrier == UNIT_NONE) {
        matrix_base_get(&current_state->hang_matrix);
        vector_set(&current_state->hang_point, 0.0F, 0.0F, 0.0F, 0.0F);
    } else if (old_carrier != current_unit->carrier ||
               old_part != current_unit->carrier_part) {
        Matrix matrix;
        float position[4];
        if (unit_hang_matrix(current_unit, &matrix, position)) {
            matrix_copy(&current_state->hang_matrix, &matrix);
            floats3_copy(&current_state->hang_point.x, position);
        } else {
            matrix_base_get(&current_state->hang_matrix);
            vector_set(&current_state->hang_point, 0.0F, 0.0F, 0.0F, 0.0F);
        }
    }
    current_state->hang_carried = 0;
    matrix_base_get(&current_state->hang_carry);

    UnitRule *rule = unit_rule(
        current_unit, UNIT_RULE_KEY(RULE_KIND_CAMERA_SCRIPT, UNIT_RULE_NOW));
    if (rule) {
        unsigned char guarded = rule->byte_a;
        unsigned short script = rule->word_a;
        // @hack spelling: test for CHAR_RYU twice instead of using one
        // conditional to choose the script flag
        //
        // @hack redundant: scene_is_playing() is called again in the second arm
        if (((current_unit->kind != CHAR_RYU &&
              current_info->request_script_allowed) ||
             (current_unit->kind == CHAR_RYU && ryu_request_script_allowed)) &&
            (!scene_is_playing() ||
             (scene_is_playing() &&
              current_state->decision.staged.scene_camera_allowed)) &&
            (!guarded || (pad_control.action != PAD_CONTROL_STICK &&
                          pad_control.action != PAD_CONTROL_STICK_ALT &&
                          pad_control.action != PAD_CONTROL_KEEP_ORBIT &&
                          pad_control.action != PAD_CONTROL_MOVE))) {
            camera_rig_run_request_script(camera_system.current, current_unit,
                                          script);
            sequence_started = 1;
        }
    }

    unsigned short partner = PARTNER_NONE;
    if (current_state->hang.hung) {
        partner = current_state->hang.index;
    } else if (current_state->hold.state) {
        partner = current_state->hold.partner;
    } else if (current_state->blow.taken) {
        partner = current_state->blow.owner;
    }
    if (partner < UNITS) {
        current_state->partner_set = 1;
        current_state->partner = partner;
    }

    if (current_unit->motion_request &&
        current_unit->motion >= MOTION_PARTNER_FIRST) {
        if (current_state->partner_set) {
            int kind = unit_taken_kind(
                character_in_range_early(current_state->partner));
            if (kind != unit_move_partner_kind(current_unit)) {
                current_unit->motion = 0;
            }
        } else {
            int index =
                unit_index_of_kind(unit_move_partner_kind(current_unit));
            // @bug logic: unit_index_of_kind returns UNITS on failure. this
            // test misses it and leaves the motion set even without a partner
            // of the right kind
            if (index < 0 || index >= 0xffff) {
                current_unit->motion = 0;
            }
        }
    }

    if (marub_goal_sound_due()) {
        sound_start(sound_pick_variant(MARUB_GOAL_SOUND), current_index, 0,
                    &current_unit->positions[0]);
    }
    if (current_unit->kind == CHAR_TANK && current_unit->motion_request &&
        unit_move_for_slot(current_unit, TANK_RUMBLE_SLOT) ==
            current_unit->move) {
        rumble_request_set(player_pads[0], TANK_MOVE_RUMBLE, RUMBLE_BACKGROUND,
                           current_index, current_unit->position);
    }
    current_streak_step();
    if (current_index != 0) {
        return;
    }

    saved_game.streak_on = current_state->streak_on;
    saved_game.combo_hits = current_state->streak;
    // each threshold adds one charge level up to the weapon's limit in slot 0.
    // if already at the limit, charge_steps stays at the threshold
    // @hack redundant: unit_action_is_not checks the family and record too.
    // current_state->action != ACTION_CHARGE is enough here
    if (unit_action_is_not(current_unit, ACTION_CHARGE)) {
        saved_game.charge = 0;
        saved_game.charge_steps = 0;
    } else if (saved_game.charge_first_steps == saved_game.charge_steps ||
               saved_game.charge_second_steps == saved_game.charge_steps) {
        int level = item_level_word(current_info->slot_items[0]);
        if (level > saved_game.charge) {
            if (level <= saved_game.charge + 1) {
                saved_game.charge = level;
                effect_request(EFFECT_CHARGE_RISING, current_unit, 0, 0);
                effect_request(EFFECT_CHARGE_FULL, current_unit, 0, 1);
                player_charge_filled = 1;
            } else {
                saved_game.charge++;
                effect_request(EFFECT_CHARGE_RISING, current_unit, 0, 1);
            }
            saved_game.charge_steps++;
        }
    } else if (saved_game.charge_second_steps > saved_game.charge_steps) {
        saved_game.charge_steps++;
    }
    if (saved_game.chapter_counts.streak_best < current_state->streak) {
        saved_game.chapter_counts.streak_best = current_state->streak;
        watched_changed[WATCHED_CHAPTER_COUNTS] = 1;
    }

    if (current_state->decision.snapshot.pad_drop_to_count) {
        if (!current_unit->motion_request ||
            (current_state->action != ACTION_SEEK_TARGET_SKIP_PRIOR_TALLY &&
             !unit_of_kind_move_listed(current_unit, CHAR_RYU,
                                       current_unit->move,
                                       RYU_UNCOUNTED_PAD_DROP_MOVES))) {
            if (saved_game.chapter_counts.pad_drops < 0xffff) {
                saved_game.chapter_counts.pad_drops++;
                watched_changed[WATCHED_CHAPTER_COUNTS] = 1;
            }
        }
    }
    current_state->decision.snapshot.pad_drop_to_count = 0;
    if (current_unit->motion_request &&
        current_unit->move_subclass == MOVE_SUBCLASS_STRIKE) {
        unsigned char action = current_state->action;
        if ((action != ACTION_TRACK_TOUCH &&
             action != ACTION_SLOPE_SKIP_DROP_TALLY &&
             action != ACTION_AIM_TOUCH_STRAIGHT &&
             action != ACTION_LEAN_STEER_AIM &&
             action != ACTION_TURN_KEEP_AIM && action != ACTION_TURN_TO_TOUCH &&
             action != ACTION_AIM_TOUCH) ||
            (current_state->items.count &&
             item_class_id(current_state->items.items[0]) == ITEM_SGUN)) {
            if (current_state->pad < PAD_PORTS) {
                PlayPad *pad = &play_pads[current_state->pad];
                if (pad->queue_restart || pad->drop_steps || pad->drop_step) {
                    current_state->decision.snapshot.pad_drop_to_count = 1;
                }
            }
        }
    }

    // a fresh character that never had health counts as defeated
    for (int i = 0; i < UNITS; i++) {
        // @hack redundant: character_in_range_signed(i) repeats the loop's
        // range check. the loop can call character_at(i) directly
        Unit *unit = character_in_range_signed(i);
        if (!unit || unit_has_trait(unit, TRAIT_DEFEAT_IGNORED)) {
            continue;
        }
        CharacterInfo *info = &character_infos[unit->record];
        CharacterState *state = &character_states[unit->record];
        if ((!info->health_total_before[0] && !unit->fresh) ||
            info->health_total) {
            continue;
        }
        if (unit_has_trait(state->blow.owner_unit, TRAIT_VICTIMS_UNCOUNTED) &&
            game_mode_running == MODE_MISSION_PLAY) {
            info->defeat_uncounted = 1;
            continue;
        }
        if (!unit_has_trait(unit, TRAIT_DEFEAT_COUNTED) &&
            (state->hang.hung || state->hang.released ||
             unit_has_trait(unit, TRAIT_DEFEAT_UNCOUNTED))) {
            continue;
        }
        if (saved_game.chapter_counts.defeats < 0xffff) {
            tally_defeat_kind_keep(unit->kind);
            saved_game.chapter_counts.defeats++;
            watched_changed[WATCHED_CHAPTER_COUNTS] = 1;
        }
    }

    if (!current_state->decision.snapshot.unit_motion_request &&
        current_unit->motion_request &&
        unit_of_kind_move_listed(current_unit, CHAR_RYU, current_unit->move,
                                 RYU_RESTART_COUNTDOWN_MOVES)) {
        countdown_restart_least();
    }
    for (int i = 0; i < COUNTDOWNS; i++) {
        if (countdowns[i]) {
            countdowns[i]--;
        }
    }
}
