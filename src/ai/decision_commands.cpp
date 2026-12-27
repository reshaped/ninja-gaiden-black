#include <math.h>
#include "ai/aim.h"
#include "ai/decision.h"
#include "ai/decision_codes.h"
#include "ai/group.h"
#include "ai/route.h"
#include "camera/fade.h"
#include "camera/view.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/hand.h"
#include "character/info.h"
#include "character/input.h"
#include "character/links.h"
#include "character/move.h"
#include "character/query.h"
#include "character/reset.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/touch.h"
#include "character/vitals.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "effect/skinned.h"
#include "game/difficulty.h"
#include "game/play.h"
#include "game/requests.h"
#include "game/world.h"
#include "item/table.h"
#include "item/unit.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// probabilities and health fractions use percentages
#define PERCENT 100
// visible distance in hundredths of the screen center-to-edge distance
#define SCREEN_HUNDREDTH 0.01F
// radius of the sphere used for visibility tests
#define SIGHT_RADIUS 0.1F
// either motion blocks the condition while any CHAR_YONIN plays it
#define YONIN_BLOCKING_MOTION_A 0x19a
#define YONIN_BLOCKING_MOTION_B 0x19b
// see EFFECT_HITODAMA_FADE_MOVE in effect/kind_records.h
#define HITODAMA_FADE_MOVE 5

// out-of-range difficulty selects the second operand
// @hack spelling: force inlining instead of using static inline
static __forceinline int difficulty_operand_index(void)
{
    return saved_game.difficulty < DIFFICULTIES ? saved_game.difficulty : 1;
}

// @hack spelling: use a local helper instead of abs
static inline int magnitude(int value)
{
    return ABS(value);
}

// @hack spelling: force inlining instead of using static inline
static __forceinline void decision_value_set_point(DecisionValue *value,
                                                   const Vector *point)
{
    decision_value_stand_on(value, DECISION_CODE_KEPT);
    floats3_copy(value->point, &point->x);
}

// adding zero recalculates health_total only if word 0 is in use
// @hack spelling: force inlining instead of using static inline
static __forceinline void unit_health_word_fill(Unit *unit, int word)
{
    // @hack redundant: the only caller already checked word
    if (word < HEALTH_WORDS) {
        CharacterInfo *info = &character_infos[unit->record];
        info->health[word] = info->health_max[word];
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
        // @hack redundant: adding zero always returns 0, so the branch is
        // unreachable
        if (unit_health_add(unit, 0, 0)) {
            unit_down_unless_revived(unit);
        }
    }
}

// only WITHIN modes check limit
// @hack spelling: force inlining instead of using static inline
// @hack spelling: return false on each failure instead of returning a single
// condition
static __forceinline bool camera_sees_sphere(int mode, Vector *sphere,
                                             float limit)
{
    switch (mode) {
    case DECISION_VISIBLE_SCREEN_CLEAR:
        if (!camera_sphere_visible(sphere)) {
            return false;
        }
        if (probe_segment_pass_8_to_13(&camera.position.x, &sphere->x, 0, 0, 0,
                                       0)) {
            return false;
        }
        return true;
    case DECISION_VISIBLE_WITHIN_CLEAR:
        if (!camera_sphere_visible_within(sphere, limit)) {
            return false;
        }
        if (probe_segment_pass_8_to_13(&camera.position.x, &sphere->x, 0, 0, 0,
                                       0)) {
            return false;
        }
        return true;
    case DECISION_VISIBLE_SCREEN:
        if (!camera_sphere_visible(sphere)) {
            return false;
        }
        return true;
    case DECISION_VISIBLE_WITHIN:
        if (!camera_sphere_visible_within(sphere, limit)) {
            return false;
        }
        return true;
    }
    return false;
}

int decision_command_run(const unsigned char *command)
{
    int result = DECISION_RUN_NEXT;
    // @hack type: cast command_word's int to unsigned short before comparing
    switch (command[0]) {
    case DECISION_COMMAND_CALL: {
        unsigned char program = command[1];
        decision_block_current->variables[DECISION_VARIABLE_CALLED] = 0;
        result = program;
        break;
    }
    case DECISION_COMMAND_RETURN:
        result = DECISION_RUN_RETURN;
        break;
    case DECISION_COMMAND_LEVEL_WAIT:
        decision_level_waits = 1;
        break;
    case DECISION_COMMAND_RAISE:
        decision_block_current->raised = 1;
        break;
    case DECISION_COMMAND_TAG_SET:
        current_unit->tag = command[1];
        break;
    case DECISION_COMMAND_PROGRAM_MARK_SET:
        current_state->program_mark = command[1];
        break;
    case DECISION_COMMAND_HEALTH_FILL: {
        Unit *unit = decision_code_unit(command[1]);
        if (unit) {
            unit_health_set_all(unit, HEALTH_SET_FULL);
        }
        break;
    }
    case DECISION_COMMAND_HEALTH_WORD_FILL: {
        unsigned char code = command[1];
        unsigned char word = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && word < HEALTH_WORDS) {
            unit_health_word_fill(unit, word);
        }
        break;
    }
    case DECISION_COMMAND_HEALTH_WORD_ADD: {
        unsigned char code = command[1];
        unsigned char word = command[2];
        int amount = (short)command_word(command, 3);
        Unit *unit = decision_code_unit(code);
        if (unit && word < HEALTH_WORDS) {
            unit_health_add_unguarded(unit, word, amount);
        }
        break;
    }
    case DECISION_COMMAND_OTHER_SET: {
        unsigned char mode = command[1];
        // @hack redundant: every switch case here already has mode below
        // DECISION_OTHERS
        if (mode < DECISION_OTHERS) {
            unsigned short kind = command_word(command, 2);
            unsigned char number = command[4];
            Unit *unit;
            switch (mode) {
            case DECISION_OTHER_PLAYER:
                if (kind == KIND_ANY || units[0].kind == kind) {
                    decision_block_current->other = 0;
                }
                break;
            case DECISION_OTHER_SELF:
                if (kind == KIND_ANY || current_unit->kind == kind) {
                    decision_block_current->other = current_index;
                }
                break;
            case DECISION_OTHER_HUNG_FROM:
                if (current_hung_from(&unit, kind)) {
                    decision_block_current->other = unit_index(unit);
                }
                break;
            case DECISION_OTHER_RELEASED_FROM:
                if (current_released_from(&unit, kind)) {
                    decision_block_current->other = unit_index(unit);
                }
                break;
            case DECISION_OTHER_HUNG_FROM_SELF:
                if (unit_hung_from_current(&unit, kind)) {
                    decision_block_current->other = unit_index(unit);
                }
                break;
            case DECISION_OTHER_RELEASED_FROM_SELF:
                if (unit_released_from_current(&unit, kind)) {
                    decision_block_current->other = unit_index(unit);
                }
                break;
            case DECISION_OTHER_KIND_NUMBER: {
                unsigned short index = unit_index_of_kind_number(kind, number);
                if (index < UNITS) {
                    decision_block_current->other = index;
                }
                break;
            }
            }
        }
        break;
    }
    case DECISION_COMMAND_COPY: {
        unsigned char to = command[1];
        unsigned char from = command[2];
        if (to < DECISION_VARIABLES && from < DECISION_VARIABLES) {
            decision_block_current->variables[to] =
                decision_block_current->variables[from];
            if (to == DECISION_VARIABLE_GROUP) {
                decision_block_current->settled = 0;
            }
        }
        break;
    }
    case DECISION_COMMAND_SET: {
        unsigned char to = command[1];
        if (to != DECISION_VARIABLE_GROUP ||
            decision_block_current->variables[DECISION_VARIABLE_GROUP] !=
                DECISION_GROUP_KEEP) {
            decision_block_current->variables[to] = command_word(command, 2);
            if (to == DECISION_VARIABLE_GROUP) {
                decision_block_current->settled = 0;
            }
        }
        break;
    }
    case DECISION_COMMAND_RANDOM: {
        unsigned char to = command[1];
        unsigned short limit = command_word(command, 2);
        decision_block_current->variables[to] = random_below(limit);
        break;
    }
    case DECISION_COMMAND_ADD:
        decision_block_current->variables[command[1]] +=
            command_word(command, 2);
        break;
    case DECISION_COMMAND_SUBTRACT:
        decision_block_current->variables[command[1]] -=
            command_word(command, 2);
        break;
    case DECISION_COMMAND_MULTIPLY:
        decision_block_current->variables[command[1]] *=
            command_word(command, 2);
        break;
    case DECISION_COMMAND_DIVIDE:
        decision_block_current->variables[command[1]] /=
            command_word(command, 2);
        break;
    case DECISION_COMMAND_REMAINDER:
        decision_block_current->variables[command[1]] %=
            command_word(command, 2);
        break;
    case DECISION_COMMAND_CLEAR:
        decision_block_current->variables[command[1]] = 0;
        break;
    case DECISION_COMMAND_SITE_TAKE: {
        SavedVariable *saved = decision_saved_top;
        unsigned char variable = command[1];
        if (saved != &decision_saved[DECISION_STACK_DEPTH]) {
            saved->variable = variable;
            unsigned short *to = &decision_block_current->variables[variable];
            saved->value = *to;
            // @hack spelling: leave each search with goto instead of testing
            // the result after a break
            int i;
            for (i = 0; i < DECISION_SITES; i++) {
                if (command == decision_block_current->sites[i].command) {
                    *to = decision_block_current->sites[i].value;
                    goto taken;
                }
            }
            for (i = 0; i < DECISION_SITES; i++) {
                if (!decision_block_current->sites[i].command) {
                    *to = 0;
                    decision_block_current->sites[i].command = command;
                    goto taken;
                }
            }
            break;
        taken:
            decision_block_current->sites[i].reached = 1;
            decision_block_current->sites[i].variable = variable;
            saved->site = i;
            decision_saved_top = saved + 1;
        }
        break;
    }
    case DECISION_COMMAND_SITE_STORE:
        if (decision_saved_top != decision_saved) {
            decision_saved_top--;
            decision_block_current->sites[decision_saved_top->site].value =
                decision_block_current->variables[decision_saved_top->variable];
            decision_block_current->variables[decision_saved_top->variable] =
                decision_saved_top->value;
        }
        break;
    case DECISION_COMMAND_UNLATCH:
        decision_latch_value = 0;
        decision_latch_before = 0;
        decision_latch_taken = 0;
        break;
    case DECISION_COMMAND_LATCH:
        if (!decision_latch_taken) {
            // @hack spelling: copy the latch and value into locals instead of
            // masking the globals directly
            const unsigned char *latch = decision_latch_before;
            unsigned short value = decision_latch_value;
            decision_latch_taken = 1;
            // @hack spelling: mask the value instead of using latch == command
            // ? value : 0
            decision_block_current->variables[DECISION_VARIABLE_LATCH] =
                value & ((latch != command) - 1);
            decision_block_current->latch = command;
        }
        break;
    case DECISION_COMMAND_MEASURE:
        decision_code_measure(command[1]);
        break;
    case DECISION_COMMAND_STICK_TOWARD: {
        Vector point;
        decision_code_point(&point.x, command[1]);
        // @hack spelling: cache current_unit in a local instead of reading it
        // directly
        Unit *unit = current_unit;
        current_state->stand_in.stick.x = point.x - unit->position[0];
        current_state->stand_in.stick.y = point.y - unit->position[1];
        current_state->stand_in.stick.z = point.z - unit->position[2];
        break;
    }
    case DECISION_COMMAND_STICK_BANDS_SET:
        current_state->stand_in.stick_bands = command[1];
        break;
    case DECISION_COMMAND_GESTURE:
        current_stand_in_gesture(command[1]);
        break;
    case DECISION_COMMAND_PRESS:
        current_stand_in_press(command[1]);
        break;
    case DECISION_COMMAND_SLOT_PRESS_CLASS:
        current_stand_in_slot_press_class(command_word(command, 1));
        break;
    case DECISION_COMMAND_SLOT_PRESS_COMPONENT:
        current_stand_in_slot_press_component(command[1]);
        break;
    case DECISION_COMMAND_HOLD:
        current_stand_in_hold(command[1]);
        break;
    case DECISION_COMMAND_SLOT_HOLD_CLASS:
        current_stand_in_slot_hold_class(command_word(command, 1));
        break;
    case DECISION_COMMAND_SLOT_HOLD_COMPONENT:
        current_stand_in_slot_hold_component(command[1]);
        break;
    case DECISION_COMMAND_ACTION_COUNTDOWN_END:
        current_state->action_countdown_over = 1;
        break;
    case DECISION_COMMAND_VALUE_COPY: {
        DecisionValue *to = decision_code_value(command[1]);
        DecisionValue *from = decision_code_value(command[2]);
        if (to && from) {
            *to = *from;
        }
        break;
    }
    case DECISION_COMMAND_VALUE_FORMATION_POINT: {
        unsigned char index = command[2];
        DecisionValue *value = decision_code_value(command[1]);
        if (value) {
            Vector point;
            if (group_formation_point(&point.x, current_info->group, index)) {
                decision_value_set_point(value, &point);
            }
        }
        break;
    }
    case DECISION_COMMAND_VALUE_FACING_POINT: {
        unsigned char index = command[2];
        DecisionValue *value = decision_code_value(command[1]);
        if (value) {
            Vector point;
            if (group_facing_point(&point.x, current_info->group, index)) {
                decision_value_set_point(value, &point);
            }
        }
        break;
    }
    case DECISION_COMMAND_VALUE_FORMATION_POINT_BY_VARIABLE: {
        unsigned char variable = command[2];
        if (variable < DECISION_VARIABLES) {
            DecisionValue *value = decision_code_value(command[1]);
            if (value) {
                Vector point;
                if (group_formation_point(
                        &point.x, current_info->group,
                        decision_block_current->variables[variable])) {
                    decision_value_set_point(value, &point);
                }
            }
        }
        break;
    }
    case DECISION_COMMAND_FORMATION_BY_VARIABLE_ALT: {
        unsigned char variable = command[2];
        if (variable < DECISION_VARIABLES) {
            DecisionValue *value = decision_code_value(command[1]);
            if (value) {
                Vector point;
                if (group_formation_point(
                        &point.x, current_info->group,
                        decision_block_current->variables[variable])) {
                    decision_value_set_point(value, &point);
                }
            }
        }
        break;
    }
    case DECISION_COMMAND_VALUE_FORMATION_HEIGHT: {
        unsigned char index = command[2];
        DecisionValue *value = decision_code_value(command[1]);
        if (value) {
            Vector point;
            if (group_formation_point(&point.x, current_info->group, index)) {
                Vector at;
                decision_value_point(&at.x, value);
                at.y = point.y;
                decision_value_set_point(value, &at);
            }
        }
        break;
    }
    case DECISION_COMMAND_VALUE_RESET: {
        unsigned char code = command[1];
        decision_value_reset(code, command[2]);
        if (code == DECISION_VALUE_AIM) {
            aim_reset(&current_state->aim);
            decision_block_current->aim_reset = 1;
        }
        break;
    }
    case DECISION_COMMAND_VALUE_MOVE:
        decision_value_set_move(command[1], command[2], command[3],
                                command[4] * COMMAND_TENTH);
        break;
    case DECISION_COMMAND_VALUE_MOVE_RANDOM: {
        unsigned char code = command[1];
        unsigned char space = command[2];
        unsigned char direction = command[3];
        float amount = command[4] * COMMAND_TENTH;
        // @hack spelling: multiply through a pointer instead of using amount *=
        float *scaled = &amount;
        *scaled *= random_fraction();
        decision_value_set_move(code, space, direction, amount);
        break;
    }
    case DECISION_COMMAND_VALUE_OFFSET: {
        Vector offset;
        offset.x = (short)command_word(command, 3) * COMMAND_TENTH;
        offset.y = (short)command_word(command, 5) * COMMAND_TENTH;
        offset.z = (short)command_word(command, 7) * COMMAND_TENTH;
        // @hack redundant: decision_value_set_offset ignores w
        offset.w = 1.0F;
        decision_value_set_offset(command[1], command[2], &offset.x);
        break;
    }
    case DECISION_COMMAND_VALUE_KEEP:
        decision_value_keep_point(command[1]);
        break;
    case DECISION_COMMAND_AIM_TURN:
        current_state->aim.turn = command[1] << COMMAND_ANGLE_SHIFT;
        break;
    case DECISION_COMMAND_AIM_TURN_RANDOM: {
        int a = (short)(command[1] << COMMAND_ANGLE_SHIFT);
        int b = (short)(command[2] << COMMAND_ANGLE_SHIFT);
        current_state->aim.turn = decision_random_between(a, b);
        break;
    }
    case DECISION_COMMAND_AIM_TILT:
        current_state->aim.tilt = command[1] << COMMAND_ANGLE_SHIFT;
        break;
    case DECISION_COMMAND_AIM_TILT_RANDOM: {
        int a = (short)(command[1] << COMMAND_ANGLE_SHIFT);
        int b = (short)(command[2] << COMMAND_ANGLE_SHIFT);
        current_state->aim.tilt = decision_random_between(a, b);
        break;
    }
    case DECISION_COMMAND_AIM_REACH:
        current_state->aim.reach = (signed char)command[1] * COMMAND_TENTH;
        break;
    case DECISION_COMMAND_AIM_REACH_RANDOM: {
        float a = (signed char)command[1] * COMMAND_TENTH;
        float b = (signed char)command[2] * COMMAND_TENTH;
        float low;
        float range;
        if (a <= b) {
            low = a;
            range = b - a;
        } else {
            low = b;
            range = a - b;
        }
        float value = random_fraction();
        value *= range;
        current_state->aim.reach = value + low;
        break;
    }
    case DECISION_COMMAND_AIM_LIFT:
        current_state->aim.lift = (signed char)command[1] * COMMAND_TENTH;
        break;
    case DECISION_COMMAND_AIM_LIFT_RANDOM: {
        float a = (signed char)command[1] * COMMAND_TENTH;
        float b = (signed char)command[2] * COMMAND_TENTH;
        float low;
        float range;
        if (a <= b) {
            low = a;
            range = b - a;
        } else {
            low = b;
            range = a - b;
        }
        float value = random_fraction();
        value *= range;
        current_state->aim.lift = value + low;
        break;
    }
    case DECISION_COMMAND_AIM_PERIOD:
        current_state->aim.period = command[1];
        break;
    case DECISION_COMMAND_AIM_SPREAD_SHIFT:
        current_state->aim.spread_shift = command[1];
        break;
    case DECISION_COMMAND_AIM_SPREAD_SHIFT_RANDOM:
        current_state->aim.spread_shift = random_below(command[1]);
        break;
    case DECISION_COMMAND_AIM_SPREAD_STEP:
        current_state->aim.spread_step = command[1];
        break;
    case DECISION_COMMAND_AIM_SPREAD_STEP_RANDOM: {
        int a = command[1];
        int b = command[2];
        int low;
        int range;
        if (a <= b) {
            low = a;
            range = b - a;
        } else {
            low = b;
            range = a - b;
        }
        // a zero range still consumes one rand() here and in
        // LIFT_STRIDE_RANDOM. decision_random_between would skip it
        current_state->aim.spread_step = random_below(range) + low;
        break;
    }
    case DECISION_COMMAND_AIM_LIFT_FROM:
        current_state->aim.lift_from = command[1];
        break;
    case DECISION_COMMAND_LIFT_SHIFT:
        current_state->aim.lift_shift = command[1];
        break;
    case DECISION_COMMAND_LIFT_SHIFT_RANDOM:
        current_state->aim.lift_shift = random_below(command[1]);
        break;
    case DECISION_COMMAND_LIFT_STRIDE:
        current_state->aim.lift_stride = command[1];
        break;
    case DECISION_COMMAND_LIFT_STRIDE_RANDOM: {
        int a = command[1];
        int b = command[2];
        int low;
        int range;
        if (a <= b) {
            low = a;
            range = b - a;
        } else {
            low = b;
            range = a - b;
        }
        current_state->aim.lift_stride = random_below(range) + low;
        break;
    }
    case DECISION_COMMAND_ROUTE_TOWARD: {
        Vector goal;
        Vector next;
        decision_code_point(&goal.x, command[1]);
        if (group_route_toward(&next.x, current_info->group, 0,
                               current_unit->position, &goal.x)) {
            decision_block_current->route_point.x = next.x;
            decision_block_current->route_point.y = next.y;
            decision_block_current->route_point.z = next.z;
        } else {
            decision_block_current->route_point.x = goal.x;
            decision_block_current->route_point.y = goal.y;
            decision_block_current->route_point.z = goal.z;
        }
        break;
    }
    case DECISION_COMMAND_TEST_NEVER:
        result = DECISION_RUN_FAILED;
        break;
    case DECISION_COMMAND_TEST_NOT_STARTED:
        if (decision_block_current->started) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_NOT_SETTLED:
        if (decision_block_current->settled) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_DECISION_BYTE:
        if (command[1] != current_info->decision_byte) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_KIND: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (!unit || (unsigned short)command_word(command, 2) != unit->kind) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_NUMBER_REMAINDER:
        if (command[1] != current_unit->number % command[2]) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_TAG:
        if (command[1] != current_unit->tag) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_PROGRAM_MARK:
        if (command[1] != current_state->program_mark) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_PROGRAM_MARK_FROM:
        if (command[1] > current_state->program_mark) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_AREA: {
        int code = command[1];
        unsigned char area = command[2];
        if (area != decision_code_area(code)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_IN_AREA: {
        int code = command[1];
        if (decision_code_area(code) == ROUTE_NONE) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_NO_WAYPOINT: {
        int code = command[1];
        Vector goal;
        if (!decision_code_point(&goal.x, code) ||
            group_route_step(current_info->group, 0, current_unit->position,
                             &goal.x)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_HELD: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit && unit->motion_state != UNIT_MOTION_HELD) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_HELD_CHAIN_TURNS: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && (unit->motion_state != UNIT_MOTION_HELD ||
                     value != character_states[unit->record].chain.turns)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_NOT_HELD_CHAIN_TURNED: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit && (unit->motion_state == UNIT_MOTION_HELD ||
                     character_states[unit->record].chain.turns < 1)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_NOT_HELD_CHAIN_TURNS: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && (unit->motion_state == UNIT_MOTION_HELD ||
                     value != character_states[unit->record].chain.turns)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_STEPS: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value != character_states[unit->record].move_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_STEPS_FROM: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value > character_states[unit->record].move_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_CLASS_STEPS_FROM: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value > character_states[unit->record].class_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_ACTION_STEPS_FROM: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value > character_states[unit->record].action_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_BLOW_STEPS_FROM: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value > character_states[unit->record].blow_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_HELD_STEPS_FROM:
        if (command[1] > current_state->motion_held_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_VARIABLE:
        if ((unsigned short)command_word(command, 2) !=
            decision_block_current->variables[command[1]]) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_VARIABLE_FROM:
        if ((unsigned short)command_word(command, 2) >
            decision_block_current->variables[command[1]]) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_SLOT_ITEM_CLASS: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        int value = command_word(command, 2);
        // @bug memory: all four SLOT_ITEM tests read unit->record through null
        // if the code has no unit
        int item = unit_slot_item_with_class(unit, value);
        // @hack redundant: all four tests check for negative item ids. the
        // search can return only a valid id or ITEM_NONE
        if (item < 0 || item >= ITEM_NONE) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_SLOT_ITEM_COMPONENT: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        int item = unit_slot_item_with_component(unit, value);
        if (item < 0 || item >= ITEM_NONE) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_HOLDS_SLOT_ITEM_CLASS: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        int value = command_word(command, 2);
        int item = unit_slot_item_with_class(unit, value);
        if (item < 0 || item >= ITEM_NONE ||
            !item_unit_owner_holds(current_index, item)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_HOLDS_SLOT_ITEM_COMPONENT: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        int item = unit_slot_item_with_component(unit, value);
        if (item < 0 || item >= ITEM_NONE ||
            !item_unit_owner_holds(current_index, item)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_TURN_FROM: {
        int code = command[1];
        int limit = command[2] << COMMAND_ANGLE_SHIFT;
        if (code < DECISION_MEASURES &&
            limit > magnitude(decision_measures[code].turn)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_TILT_FROM: {
        int code = command[1];
        int limit = command[2] << COMMAND_ANGLE_SHIFT;
        if (code < DECISION_MEASURES &&
            limit > magnitude(decision_measures[code].tilt)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_OFF_FACING_FROM: {
        int code = command[1];
        int unit_code = command[2];
        int limit = command[3] << COMMAND_ANGLE_SHIFT;
        Unit *unit = decision_code_unit(unit_code);
        if (unit) {
            CharacterState *state = &character_states[unit->record];
            Vector to;
            decision_code_point(&to.x, code);
            to.x -= unit->position[0];
            to.y -= unit->position[1];
            to.z -= unit->position[2];
            vector_normalize(&to, &to);
            Vector facing;
            // face the contact point if present
            if (state->touch.state != TOUCH_NONE) {
                facing.x = state->touch.point.x - unit->position[0];
                facing.y = state->touch.point.y - unit->position[1];
                facing.z = state->touch.point.z - unit->position[2];
                vector_normalize(&facing, &facing);
            } else {
                facing.x = state->heading_space.m[8];
                facing.z = state->heading_space.m[10];
            }
            int faced = (short)(atan2(facing.x, facing.z) * RADIANS_TO_ANGLE);
            int turn = (short)(atan2(to.x, to.z) * RADIANS_TO_ANGLE);
            // @bug arithmetic: subtracting without wrapping to a short counts a
            // small turn across -z as nearly a full turn
            if (limit > magnitude(turn - faced)) {
                result = DECISION_RUN_FAILED;
            }
        }
        break;
    }
    case DECISION_COMMAND_TEST_TURN_PLUS_X: {
        int code = command[1];
        if (code < DECISION_MEASURES && decision_measures[code].turn < 0) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_DISTANCE_FROM: {
        int code = command[1];
        // !(a >= b) rejects NaN. using a < b here would let it pass. the same
        // applies to AHEAD_DISTANCE_FROM, HEADROOM_FROM, ABOVE_FROM and
        // NOT_BEHIND
        if (code < DECISION_MEASURES &&
            !(decision_measures[code].distance >=
              command_word(command, 2) * COMMAND_TENTH)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_HEALTH_FROM: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit && (unsigned short)command_word(command, 2) >
                        character_infos[unit->record].health_total) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_HEALTH_WORD_FROM: {
        int code = command[1];
        int word = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && word < HEALTH_WORDS &&
            (unsigned short)command_word(command, 3) >
                character_infos[unit->record].health[word]) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_HEALTH_SHARE_FROM: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit && character_infos[unit->record].health_max_total *
                            command[2] / PERCENT >
                        character_infos[unit->record].health_total) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_HEALTH_WORD_SHARE_FROM: {
        int code = command[1];
        int word = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && word < HEALTH_WORDS &&
            character_infos[unit->record].health_max[word] * command[3] /
                    PERCENT >
                character_infos[unit->record].health[word]) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_CLASS: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value != unit->move_class) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_SUBCLASS: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value != unit->move_subclass) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit && (unsigned short)command_word(command, 2) != unit->move) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_ACTION: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value != character_states[unit->record].action) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_LISTED: {
        int code = command[1];
        unsigned char list = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && !unit_move_listed(unit, unit->move, list)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_ACTION_LISTED: {
        int code = command[1];
        unsigned char list = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit) {
            CharacterState *state = &character_states[unit->record];
            if (!unit_action_listed(unit, list, state->action)) {
                result = DECISION_RUN_FAILED;
            }
        }
        break;
    }
    case DECISION_COMMAND_TEST_ACTION_NEXT: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value != character_states[unit->record].action_next) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_CLASS_BEFORE: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value != unit->move_class_before) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_SUBCLASS_BEFORE: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && value != unit->move_subclass_before) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_BEFORE: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit &&
            (unsigned short)command_word(command, 2) != unit->move_before) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_SNAPSHOT_ACTION: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit &&
            value != character_states[unit->record].decision.snapshot.action) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_BEFORE_LISTED: {
        int code = command[1];
        unsigned char list = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit && !unit_move_listed(unit, unit->move_before, list)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_SNAPSHOT_ACTION_LISTED: {
        int code = command[1];
        unsigned char list = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit) {
            CharacterState *state = &character_states[unit->record];
            if (!unit_action_listed(unit, list,
                                    state->decision.snapshot.action)) {
                result = DECISION_RUN_FAILED;
            }
        }
        break;
    }
    case DECISION_COMMAND_TEST_PART_USED: {
        unsigned char part = command[1];
        if (current_unit->part_count <= part ||
            !current_unit->part_used[part]) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_AHEAD_DISTANCE_FROM:
        if (!(current_state->surroundings.ahead_distance >=
              command[1] * COMMAND_TENTH)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_HEADROOM_FROM:
        if (!(current_state->surroundings.headroom >=
              command[1] * COMMAND_TENTH)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_CLEAR_MINUS_X: {
        // @hack type: all four probes cast surface to a byte instead of masking
        // with SURFACE_GROUP_KIND
        Vector point;
        unsigned short surface;
        vector_scale(&point, (const Vector *)&current_unit->matrices[0].m[0],
                     -(command[1] * COMMAND_TENTH));
        vector_add(&point, &current_unit->points[0], &point);
        // @bug uninitialized: a miss leaves surface unset. both CLEAR tests can
        // then reject a clear path
        if (probe_segment(current_unit, &current_unit->points[0].x, &point.x, 0,
                          0, 0, &surface) ||
            (unsigned char)surface == GROUP_KIND_PASSED_OVER) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_BLOCKED_MINUS_X: {
        Vector point;
        unsigned short surface;
        vector_scale(&point, (const Vector *)&current_unit->matrices[0].m[0],
                     -(command[1] * COMMAND_TENTH));
        vector_add(&point, &current_unit->points[0], &point);
        if (!probe_segment(current_unit, &current_unit->points[0].x, &point.x,
                           0, 0, 0, &surface) ||
            (unsigned char)surface == GROUP_KIND_PASSED_OVER) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_CLEAR_PLUS_X: {
        Vector point;
        unsigned short surface;
        vector_scale(&point, (const Vector *)&current_unit->matrices[0].m[0],
                     command[1] * COMMAND_TENTH);
        vector_add(&point, &current_unit->points[0], &point);
        if (probe_segment(current_unit, &current_unit->points[0].x, &point.x, 0,
                          0, 0, &surface) ||
            (unsigned char)surface == GROUP_KIND_PASSED_OVER) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_BLOCKED_PLUS_X: {
        Vector point;
        unsigned short surface;
        vector_scale(&point, (const Vector *)&current_unit->matrices[0].m[0],
                     command[1] * COMMAND_TENTH);
        vector_add(&point, &current_unit->points[0], &point);
        if (!probe_segment(current_unit, &current_unit->points[0].x, &point.x,
                           0, 0, 0, &surface) ||
            (unsigned char)surface == GROUP_KIND_PASSED_OVER) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_CHAIN_OPEN_STEPS_PAST: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        // @hack spelling: compare with value + 1 > instead of value >= in both
        // chain tests
        if (unit &&
            value + 1 > character_states[unit->record].chain_open_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_CHAIN_CLOSED_STEPS_PAST: {
        int code = command[1];
        unsigned char value = command[2];
        Unit *unit = decision_code_unit(code);
        if (unit &&
            value + 1 > character_states[unit->record].chain_closed_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_CLEAR_LINE: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit &&
            probe_segment_pass_8_to_13(&current_unit->points[0].x,
                                       &unit->points[0].x, 0, 0, 0, 0)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_OFF_Z_AXIS_FROM: {
        int first = command[1];
        int second = command[2];
        int limit = command[3] << COMMAND_ANGLE_SHIFT;
        Unit *a = decision_code_unit(first);
        Unit *b = decision_code_unit(second);
        if (a && b) {
            Vector between;
            between.x = a->position[0] - b->position[0];
            between.y = a->position[1] - b->position[1];
            between.z = a->position[2] - b->position[2];
            vector_normalize(&between, &between);
            if (limit > vector_angle_units((const Vector *)&b->matrices[0].m[8],
                                           &between)) {
                result = DECISION_RUN_FAILED;
            }
        }
        break;
    }
    case DECISION_COMMAND_TEST_VISIBLE: {
        int mode = command[1];
        int code = command[2];
        float limit = (signed char)command[3] * SCREEN_HUNDREDTH;
        Unit *unit = decision_code_unit(code);
        Vector sphere;
        if (unit) {
            sphere.x = unit->points[0].x;
            sphere.y = unit->points[0].y;
            sphere.z = unit->points[0].z;
        } else {
            decision_code_point(&sphere.x, code);
        }
        sphere.w = SIGHT_RADIUS;
        if ((unit && unit_is_camera_faded(unit)) ||
            !camera_sees_sphere(mode, &sphere, limit)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_ABOVE_FROM: {
        float limit = (signed char)command[3] * COMMAND_TENTH;
        Vector a;
        Vector b;
        if (decision_code_point(&a.x, command[1]) &&
            decision_code_point(&b.x, command[2]) && !(a.y - b.y >= limit)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_NOT_BEHIND: {
        int from = command[1];
        int code = command[2];
        int direction = command[3];
        Unit *unit = decision_code_unit(code);
        if (unit) {
            Vector a;
            Vector b;
            if (decision_code_point(&a.x, from) &&
                decision_code_point(&b.x, code)) {
                Vector between;
                between.x = a.x - b.x;
                between.y = a.y - b.y;
                between.z = a.z - b.z;
                point_transform(
                    &between.x, &between.x,
                    &character_states[unit->record].body_space_inverse);
                int axis;
                int back;
                decision_direction_axis(&axis, &back, direction);
                float along = (&between.x)[axis];
                if (back) {
                    along = -along;
                }
                if (!(along >= 0.0F)) {
                    result = DECISION_RUN_FAILED;
                }
            }
        }
        break;
    }
    case DECISION_COMMAND_TEST_STRUCK_BY_ITEM_CLASS: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit) {
            CharacterState *state = &character_states[unit->record];
            if (state->contact.kind != CONTACT_STRUCK ||
                state->contact.unit->family != UNIT_ITEM ||
                command_word(command, 2) !=
                    item_class_id(state->contact.unit->kind)) {
                result = DECISION_RUN_FAILED;
            }
        }
        break;
    }
    case DECISION_COMMAND_TEST_STRUCK_BY_ITEM_COMPONENT: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit) {
            CharacterState *state = &character_states[unit->record];
            if (state->contact.kind != CONTACT_STRUCK ||
                state->contact.unit->family != UNIT_ITEM ||
                command[2] != item_component(state->contact.unit->kind)) {
                result = DECISION_RUN_FAILED;
            }
        }
        break;
    }
    case DECISION_COMMAND_TEST_HEALTH_LOST: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit && character_infos[unit->record].health_total >=
                        character_infos[unit->record].health_total_before[1]) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_CONDITION: {
        unsigned char test = command[1];
        int code = command[2];
        Unit *unit = decision_code_unit(code);
        if (!unit) {
            result = DECISION_RUN_FAILED;
            break;
        }
        CharacterState *state = &character_states[unit->record];
        switch (test) {
        case DECISION_CONDITION_FACE_POINT_SET:
            if (!state->face_point_set) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_GOAL_SET:
            if (!state->goal_set) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_COUNTDOWNS_ALL_RUNNING:
            if (!countdowns_all_running()) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_SKINNED_PASS:
            if (!unit_has_skinned_pass(unit)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_NORMAL_MINUS_Z:
            if (!(state->contact_normals[0] & NORMAL_MINUS_Z)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_NORMAL_PLUS_Z:
            if (!(state->contact_normals[0] & NORMAL_PLUS_Z)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_NORMAL_MINUS_X:
            if (!(state->contact_normals[0] & NORMAL_MINUS_X)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_NORMAL_PLUS_X:
            if (!(state->contact_normals[0] & NORMAL_PLUS_X)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_NORMAL_DOWN:
            if (!(state->contact_normals[0] & NORMAL_DOWN)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_NORMAL_UP:
            if (!(state->contact_normals[0] & NORMAL_UP)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_NORMAL_LEVEL:
            if (!(state->contact_normals[0] & NORMAL_LEVEL)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_YONIN_AND_HITODAMA_CLEAR:
            for (int i = 0; i < UNITS; i++) {
                Unit *other = &units[i];
                if (other->family == UNIT_CHARACTER &&
                    other->kind == CHAR_YONIN &&
                    (other->motion == YONIN_BLOCKING_MOTION_A ||
                     other->motion == YONIN_BLOCKING_MOTION_B)) {
                    result = DECISION_RUN_FAILED;
                    break;
                }
                if (other->family == UNIT_ITEM &&
                    other->kind == ITEM_HITODAMA &&
                    other->move != HITODAMA_FADE_MOVE) {
                    result = DECISION_RUN_FAILED;
                    break;
                }
            }
            break;
        case DECISION_CONDITION_CLEAR_LINE:
            if (probe_segment_pass_8_to_13(&unit->points[0].x,
                                           &current_unit->points[0].x, 0, 0, 0,
                                           0)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_SURROUNDINGS_FOUND:
            if (!state->surroundings.found) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_HEADING_IN_RANGE:
            if (!state->surroundings.heading_in_range) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_ENABLED:
            if (!unit_enabled(unit)) {
                result = DECISION_RUN_FAILED;
            }
            break;
        case DECISION_CONDITION_INVULNERABLE:
            if (!character_infos[unit->record].invulnerable_steps) {
                result = DECISION_RUN_FAILED;
            }
            break;
        }
        break;
    }
    case DECISION_COMMAND_TEST_CHANCE_BY_DIFFICULTY: {
        int chance = command[1 + difficulty_operand_index()];
        if (chance <= random_below(PERCENT)) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_STEPS_BY_DIFFICULTY: {
        int code = command[1];
        unsigned char value = command[2 + difficulty_operand_index()];
        Unit *unit = decision_code_unit(code);
        if (unit && value != character_states[unit->record].move_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_MOVE_STEPS_FROM_BY_DIFFICULTY: {
        int code = command[1];
        unsigned char value = command[2 + difficulty_operand_index()];
        Unit *unit = decision_code_unit(code);
        if (unit && value > character_states[unit->record].move_steps) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_VARIABLE_BY_DIFFICULTY: {
        unsigned char variable = command[1];
        int difficulty = difficulty_operand_index();
        if ((unsigned short)command_word(command, 2 + difficulty * 2) !=
            decision_block_current->variables[variable]) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_VARIABLE_FROM_BY_DIFFICULTY: {
        unsigned char variable = command[1];
        int difficulty = difficulty_operand_index();
        if ((unsigned short)command_word(command, 2 + difficulty * 2) >
            decision_block_current->variables[variable]) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    case DECISION_COMMAND_TEST_DIFFICULTY:
        if (command[1] != saved_game.difficulty) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_DIFFICULTY_FROM:
        if (command[1] > saved_game.difficulty) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_MAP:
        if ((unsigned short)command_word(command, 1) != map_current) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_GROUP:
        if ((unsigned short)command_word(command, 1) != current_info->group) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_TEST_STRUCK_AHEAD:
        if (!current_state->struck_ahead) {
            result = DECISION_RUN_FAILED;
        }
        break;
    case DECISION_COMMAND_INVERT:
        decision_invert_next = !decision_invert_next;
        break;
    case DECISION_COMMAND_OR:
        result = DECISION_RUN_PAST_ORS;
        break;
    case DECISION_COMMAND_ELSE_IF:
        result = DECISION_RUN_PAST_ELSE_IF;
        break;
    // @hack spelling: put TEST_AIMING after the control commands instead of
    // grouping it with the other tests
    case DECISION_COMMAND_TEST_AIMING: {
        int code = command[1];
        Unit *unit = decision_code_unit(code);
        if (unit && character_states[unit->record].aim.state == AIM_NONE) {
            result = DECISION_RUN_FAILED;
        }
        break;
    }
    }
    unsigned char op = command[0];
    if (op >= DECISION_COMMAND_AND && op <= DECISION_COMMAND_END) {
        if (--decision_open_count < 0) {
            decision_open_count = 0;
            result = DECISION_RUN_NEXT;
        }
    } else if (op >= DECISION_COMMAND_FIRST_TEST &&
               op < DECISION_COMMAND_INVERT) {
        decision_open_count++;
    }
    // @hack redundant: recheck the opcode range instead of handling inversion
    // when incrementing decision_open_count
    if (decision_invert_next && op >= DECISION_COMMAND_FIRST_TEST &&
        op < DECISION_COMMAND_INVERT) {
        decision_invert_next = 0;
        result = result ? DECISION_RUN_NEXT : DECISION_RUN_FAILED;
    }
    return result;
}

// a failed test still has an open block. OR and ELSE_IF have already closed
// theirs. skip to the next alternative on failure, the body after a successful
// OR, or the end of the chain after ELSE_IF
unsigned char *decision_block_skip(unsigned char *p, int mode)
{
    // @hack spelling: jump to a common exit instead of returning null
    // @hack spelling: check the mode range instead of comparing all three
    // values
    unsigned char *result = 0;
    int found = 0;
    int depth;
    if (mode < DECISION_RUN_PAST_ELSE_IF) {
        goto done;
    }
    if (mode > DECISION_RUN_PAST_ORS) {
        if (mode != DECISION_RUN_FAILED) {
            goto done;
        }
        depth = 1;
    } else {
        depth = 0;
    }
    for (;;) {
        unsigned char op = *p;
        switch (op) {
        case DECISION_COMMAND_STOP:
        case DECISION_COMMAND_RETURN:
            found = 1;
            break;
        case DECISION_COMMAND_INVERT:
            break;
        case DECISION_COMMAND_AND:
            depth--;
            break;
        case DECISION_COMMAND_OR:
        case DECISION_COMMAND_ELSE_IF:
            depth--;
            if (mode == DECISION_RUN_FAILED && depth <= 0) {
                found = 1;
            }
            break;
        case DECISION_COMMAND_END:
            depth--;
            if (depth <= 0) {
                found = 1;
            }
            break;
        default:
            if (op >= DECISION_COMMAND_FIRST_TEST &&
                op < DECISION_COMMAND_INVERT) {
                depth++;
            }
            if (mode == DECISION_RUN_PAST_ORS) {
                found = 1;
            }
            break;
        }
        p += decision_command_lengths[op];
        if (!found) {
            continue;
        }
        if (mode == DECISION_RUN_PAST_ORS) {
            if (*p == DECISION_COMMAND_AND || *p == DECISION_COMMAND_OR) {
                found = 0;
                continue;
            }
            if (depth == 1) {
                result = p;
            }
        } else if (depth == 0) {
            result = p;
        }
        break;
    }
done:
    return result;
}
