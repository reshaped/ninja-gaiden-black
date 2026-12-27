// the same conditions also apply to records outside the rule table

#include "character/blow.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/hand.h"
#include "character/input.h"
#include "character/move.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "item/table.h"
#include "math/vector.h"
#include "save/saved_game.h"
#include "unit/unit.h"

// @hack spelling: unit_rule_move goes through this helper instead of calling
// unit_rule_unmarked directly
static __forceinline UnitRule *unit_rule_by_mode(Unit *unit, int kind, int mode)
{
    if (mode == UNIT_RULE_NOW_UNMARKED) {
        return unit_rule_unmarked(unit, kind);
    }
    return unit_rule(unit, UNIT_RULE_KEY(kind, mode));
}

int unit_state_meets(Unit *unit, int previous, int condition, int value)
{
    CharacterState *state = &character_states[unit->record];
    int result = 0;
    switch (previous) {
    case STATE_NOW:
        switch (condition & UNIT_CONDITION_MASK) {
        case UNIT_CONDITION_ALWAYS:
            result = 1;
            break;
        case UNIT_CONDITION_MOVE_CLASS:
            if (value == unit->move_class) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_MOVE_SUBCLASS:
            if (value == unit->move_subclass) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_MOVE:
        case UNIT_CONDITION_MOVE_NOW:
            if (value == unit->move) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_ACTION:
            if (value == state->action) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_MOVE_LISTED:
            if (unit_move_listed(unit, unit->move, value)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_NEXT_MOVE:
            if (value == unit_move_next(unit, unit->move)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_PART_USED:
            if (unit->part_count > value && unit->part_used[value]) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_MOVE_COUNT:
            if ((value >> 8) < MOVE_COUNTS &&
                state->decision.move_counts[value >> 8] ==
                    (unsigned char)value) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_SLOT_ITEM_CLASS:
            if (unit_slot_item_with_class(unit, value) != ITEM_NONE) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_SLOT_ITEM_COMPONENT:
            if (unit_slot_item_with_component(unit, value) != ITEM_NONE) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_PRESSED:
            if (unit_pressed(unit, value)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_SLOT_PRESSED:
            if (unit_slot_pressed(unit, value)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_HELD:
            if (unit_held(unit, value, 1)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_SLOT_HELD:
            if (unit_slot_held(unit, value, 1)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_STRIKER_CARRIER_GONE:
            if (unit_striker_carrier_gone(unit)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_STRIKER_CARRIER_THERE:
            if (!unit_striker_carrier_gone(unit)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_KIND:
            if (value == unit->kind) {
                result = 1;
            }
            break;
        }
        break;
    case STATE_BEFORE:
        switch (condition & UNIT_CONDITION_MASK) {
        case UNIT_CONDITION_ALWAYS:
            result = 1;
            break;
        case UNIT_CONDITION_MOVE_CLASS:
            if (value == unit->move_class_before) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_MOVE_SUBCLASS:
            if (value == unit->move_subclass_before) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_MOVE:
            if (value == unit->move_before) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_ACTION:
            if (value == state->decision.snapshot.action) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_MOVE_LISTED:
            if (unit_move_listed(unit, unit->move_before, value)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_NEXT_MOVE:
            if (value == unit_move_next(unit, unit->move_before)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_PART_USED:
            if (unit->part_count > value && unit->part_used[value]) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_MOVE_COUNT:
            if ((value >> 8) < MOVE_COUNTS &&
                state->decision.move_counts[value >> 8] ==
                    (unsigned char)value) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_SLOT_ITEM_CLASS:
            if (unit_slot_item_with_class(unit, value) != ITEM_NONE) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_SLOT_ITEM_COMPONENT:
            if (unit_slot_item_with_component(unit, value) != ITEM_NONE) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_PRESSED:
            if (unit_pressed(unit, value)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_SLOT_PRESSED:
            if (unit_slot_pressed(unit, value)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_HELD:
            if (unit_held(unit, value, 1)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_SLOT_HELD:
            if (unit_slot_held(unit, value, 1)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_STRIKER_CARRIER_GONE:
            if (unit_striker_carrier_gone(unit)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_STRIKER_CARRIER_THERE:
            if (!unit_striker_carrier_gone(unit)) {
                result = 1;
            }
            break;
        case UNIT_CONDITION_KIND:
            if (value == unit->kind) {
                result = 1;
            }
            break;
        }
        break;
    }
    return result;
}

int reaction_group_applies(Blow *blow, ReactionGroup *group, Unit *unit)
{
    // @hack spelling: assign 1 instead of returning the condition directly
    int result = 0;
    if ((group->part_key == REACTION_PART_KEY_ANY ||
         blow->part_key == group->part_key) &&
        (!group->side || blow->side == group->side) &&
        (!group->stance || blow->stance == group->stance) &&
        (!group->unit_class || blow->unit_class == group->unit_class) &&
        unit_state_meets(unit, STATE_NOW, group->condition, group->value)) {
        result = 1;
    }
    return result;
}

UnitRule *unit_rule(Unit *unit, UnitRuleKey key, int argument, Unit *other)
{
    int kind = (int)key;
    UnitRule *last = 0;
    UnitRule *rule = (UnitRule *)unit_section(unit, UNIT_RULES);
    if (!rule) {
        return 0;
    }
    UnitRuleRange *ranges =
        (UnitRuleRange *)unit_section(unit, UNIT_RULE_RANGES);
    if (ranges) {
        rule = ranges[kind].first;
        if (!rule) {
            return 0;
        }
        last = ranges[kind].last;
    }
    int mode = (int)(key >> 32);
    // @hack spelling: search separately for each mode instead of using one loop
    int found = 0;
    switch (mode) {
    case UNIT_RULE_NOW:
        for (; rule->kind; rule++) {
            if (kind != rule->kind) {
                continue;
            }
            if (unit_rule_applies_now(rule, unit, other, argument)) {
                found = 1;
                break;
            }
            if (last == rule) {
                break;
            }
        }
        break;
    case UNIT_RULE_BEFORE:
        for (; rule->kind; rule++) {
            if (kind != rule->kind) {
                continue;
            }
            if (unit_rule_applied_before(rule, unit, other, argument)) {
                found = 1;
                break;
            }
            if (last == rule) {
                break;
            }
        }
        break;
    case UNIT_RULE_NOW_UNMARKED:
        for (; rule->kind; rule++) {
            if (kind != rule->kind || (rule->condition & UNIT_CONDITION_MARK)) {
                continue;
            }
            if (unit_rule_applies_now(rule, unit, other, argument)) {
                found = 1;
                break;
            }
            if (last == rule) {
                break;
            }
        }
        break;
    case UNIT_RULE_NOW_MARKED:
        for (; rule->kind; rule++) {
            if (kind != rule->kind ||
                !(rule->condition & UNIT_CONDITION_MARK)) {
                continue;
            }
            if (unit_rule_applies_now(rule, unit, other, argument)) {
                found = 1;
                break;
            }
            if (last == rule) {
                break;
            }
        }
        break;
    case UNIT_RULE_BEFORE_UNMARKED:
        for (; rule->kind; rule++) {
            if (kind != rule->kind || (rule->condition & UNIT_CONDITION_MARK)) {
                continue;
            }
            if (unit_rule_applied_before(rule, unit, other, argument)) {
                found = 1;
                break;
            }
            if (last == rule) {
                break;
            }
        }
        break;
    case UNIT_RULE_BY_MARK:
        for (; rule->kind; rule++) {
            if (kind != rule->kind) {
                continue;
            }
            int applies;
            if (rule->condition & UNIT_CONDITION_MARK) {
                applies = unit_rule_applies_now(rule, unit, other, argument);
            } else {
                applies = unit_rule_applied_before(rule, unit, other, argument);
            }
            if (applies) {
                found = 1;
                break;
            }
            if (last == rule) {
                break;
            }
        }
        break;
    }
    if (!found) {
        rule = 0;
    }
    return rule;
}

int unit_rule_applies_now(UnitRule *rule, Unit *unit, Unit *other, int argument)
{
    int result = 0;
    CharacterState *state = &character_states[unit->record];
    if (unit_state_meets(unit, STATE_NOW, rule->condition, rule->value)) {
        result = 1;
        switch (rule->condition & UNIT_TEST_MASK) {
        case UNIT_TEST_STEPS_REACHED:
            if (rule->test_a > state->move_steps) {
                result = 0;
            }
            break;
        case UNIT_TEST_STEPS:
            if (rule->test_a != state->move_steps) {
                result = 0;
            }
            break;
        case UNIT_TEST_ARGUMENT:
            if (rule->test_a != argument) {
                result = 0;
            }
            break;
        case UNIT_TEST_ARGUMENT_BETWEEN:
            if ((rule->test_a & 0xff) > argument ||
                (rule->test_a >> 8) < argument) {
                result = 0;
            }
            break;
        case UNIT_TEST_ITEM_CLASS:
            if (rule->test_b != item_class_id(argument)) {
                result = 0;
            }
            break;
        case UNIT_TEST_ITEM_COMPONENT:
            if (rule->test_b != item_component(argument)) {
                result = 0;
            }
            break;
        case UNIT_TEST_STEPS_ITEM_CLASS:
            if (rule->test_a > state->move_steps ||
                rule->test_b != item_class_id(argument)) {
                result = 0;
            }
            break;
        case UNIT_TEST_STEPS_ITEM_COMPONENT:
            if (rule->test_a > state->move_steps ||
                rule->test_b != item_component(argument)) {
                result = 0;
            }
            break;
        case UNIT_TEST_RULE_ARGUMENT:
            if (rule->test_a != argument) {
                result = 0;
            }
            break;
        case UNIT_TEST_OTHER_MOVE:
            if (!other || rule->test_a != other->kind ||
                rule->test_b != other->move) {
                result = 0;
            }
            break;
        case UNIT_TEST_OTHER_MOVE_LISTED:
            if (!other || rule->test_a != argument ||
                !unit_move_listed(other, other->move, rule->test_b)) {
                result = 0;
            }
            break;
        case UNIT_TEST_DIFFICULTY:
            if (saved_game.difficulty != rule->test_b) {
                result = 0;
            }
            break;
        }
    }
    return result;
}

int unit_rule_applied_before(UnitRule *rule, Unit *unit, Unit *other,
                             int argument)
{
    int result = 0;
    CharacterState *state = &character_states[unit->record];
    if (unit_state_meets(unit, STATE_BEFORE, rule->condition, rule->value)) {
        result = 1;
        switch (rule->condition & UNIT_TEST_MASK) {
        case UNIT_TEST_STEPS_REACHED:
            if (rule->test_a > state->decision.snapshot.move_steps) {
                result = 0;
            }
            break;
        case UNIT_TEST_STEPS:
            if (rule->test_a != state->decision.snapshot.move_steps) {
                result = 0;
            }
            break;
        case UNIT_TEST_ARGUMENT:
            if (rule->test_a != argument) {
                result = 0;
            }
            break;
        case UNIT_TEST_ARGUMENT_BETWEEN:
            if ((rule->test_a & 0xff) > argument ||
                (rule->test_a >> 8) < argument) {
                result = 0;
            }
            break;
        case UNIT_TEST_ITEM_CLASS:
            if (rule->test_b != item_class_id(argument)) {
                result = 0;
            }
            break;
        case UNIT_TEST_ITEM_COMPONENT:
            if (rule->test_b != item_component(argument)) {
                result = 0;
            }
            break;
        case UNIT_TEST_STEPS_ITEM_CLASS:
            if (rule->test_a > state->decision.snapshot.move_steps ||
                rule->test_b != item_class_id(argument)) {
                result = 0;
            }
            break;
        case UNIT_TEST_STEPS_ITEM_COMPONENT:
            if (rule->test_a > state->decision.snapshot.move_steps ||
                rule->test_b != item_component(argument)) {
                result = 0;
            }
            break;
        case UNIT_TEST_RULE_ARGUMENT:
            if (rule->test_a != argument) {
                result = 0;
            }
            break;
        case UNIT_TEST_OTHER_MOVE:
            if (!other || rule->test_a != other->kind ||
                rule->test_b != other->move_before) {
                result = 0;
            }
            break;
        case UNIT_TEST_OTHER_MOVE_LISTED:
            if (!other || rule->test_a != argument ||
                !unit_move_listed(other, other->move_before, rule->test_b)) {
                result = 0;
            }
            break;
        case UNIT_TEST_DIFFICULTY:
            if (saved_game.difficulty != rule->test_b) {
                result = 0;
            }
            break;
        }
    }
    return result;
}

UnitRule *unit_rule_first(Unit *unit, int kind)
{
    UnitRule *rule = (UnitRule *)unit_section(unit, UNIT_RULES);
    if (!rule) {
        return 0;
    }
    UnitRuleRange *ranges =
        (UnitRuleRange *)unit_section(unit, UNIT_RULE_RANGES);
    if (ranges) {
        rule = ranges[kind].first;
        if (!rule) {
            return 0;
        }
    }
    for (; rule->kind; rule++) {
        if (kind == rule->kind) {
            return rule;
        }
    }
    return 0;
}

UnitRule *unit_rule_for_class(Unit *unit, int kind, unsigned short move_class)
{
    UnitRule *last = 0;
    UnitRule *rule = (UnitRule *)unit_section(unit, UNIT_RULES);
    if (!rule) {
        return 0;
    }
    UnitRuleRange *ranges =
        (UnitRuleRange *)unit_section(unit, UNIT_RULE_RANGES);
    if (ranges) {
        rule = ranges[kind].first;
        if (!rule) {
            return 0;
        }
        last = ranges[kind].last;
    }
    // @hack spelling: jump to found instead of returning from each case
    for (; rule->kind; rule++) {
        if (kind == rule->kind) {
            switch (rule->condition & UNIT_CONDITION_MASK) {
            case UNIT_CONDITION_ALWAYS:
                goto found;
            case UNIT_CONDITION_MOVE_CLASS:
                if (rule->value == move_class) {
                    goto found;
                }
                break;
            }
            if (last == rule) {
                break;
            }
        }
    }
    rule = 0;
found:
    return rule;
}

int unit_taken_kind(Unit *unit)
{
    if (!unit) {
        return MOVE_PARTNER_NONE;
    }
    int kind;
    UnitRule *rule = unit_rule_first(unit, RULE_KIND_TAKEN_KIND);
    if (rule) {
        kind = rule->word_a;
    } else {
        kind = unit->kind;
    }
    return kind;
}

int unit_rule_heading(int *heading, Unit *unit)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_HEADING, UNIT_RULE_NOW));
    if (rule) {
        if (heading) {
            *heading = rule->word_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_turn_rate(int *rate, Unit *unit)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_TURN_RATE, UNIT_RULE_NOW));
    if (rule) {
        if (rate) {
            *rate = rule->word_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_goal_steps(unsigned short *steps, Unit *unit)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_GOAL_STEPS, UNIT_RULE_NOW));
    if (rule) {
        if (steps) {
            *steps = rule->word_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_action_steps(unsigned short *steps, Unit *unit)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_ACTION_STEPS, UNIT_RULE_NOW));
    if (rule) {
        if (steps) {
            *steps = rule->word_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_move(Unit *unit, unsigned short *move)
{
    int result = 0;
    UnitRule *rule =
        unit_rule_by_mode(unit, RULE_KIND_MOVE, UNIT_RULE_NOW_UNMARKED);
    if (rule) {
        if (move) {
            *move = rule->word_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_jump(float *height, float *distance, Unit *unit)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_JUMP, UNIT_RULE_NOW));
    if (rule) {
        if (height) {
            *height = rule->float_a;
        }
        if (distance) {
            *distance = rule->float_b;
        }
        result = 1;
    }
    return result;
}

int unit_rule_surface_reach(float *depth, float *reach, Unit *unit)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_SURFACE_REACH, UNIT_RULE_NOW));
    if (rule) {
        if (depth) {
            *depth = rule->float_a;
        }
        if (reach) {
            *reach = rule->float_b;
        }
        result = 1;
    }
    return result;
}

int unit_rule_velocity(Vector *velocity, Unit *unit)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_VELOCITY, UNIT_RULE_NOW));
    if (rule) {
        if (velocity) {
            point_set(velocity, rule->float_a, rule->float_b, rule->float_c);
        }
        result = 1;
    }
    return result;
}

int unit_rule_speeds(float *fastest, float *gain, float *slowing, Unit *unit)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_SPEEDS, UNIT_RULE_NOW));
    if (rule) {
        if (fastest) {
            *fastest = rule->float_a;
        }
        if (gain) {
            *gain = rule->float_b;
        }
        if (slowing) {
            *slowing = rule->float_c;
        }
        result = 1;
    }
    return result;
}

int unit_rule_loss_scale(Unit *unit, float *scale)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_LOSS_SCALE, UNIT_RULE_BEFORE));
    if (rule) {
        if (scale) {
            *scale = rule->float_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_part_health(unsigned char *part_key, unsigned char *word,
                          Unit *unit, unsigned short part)
{
    int result = 0;
    UnitRule *rule = unit_rule(
        unit, UNIT_RULE_KEY(RULE_KIND_PART_HEALTH, UNIT_RULE_NOW), part);
    if (rule) {
        if (part_key) {
            *part_key = rule->byte_a;
        }
        if (word) {
            *word = rule->byte_b;
        }
        result = 1;
    }
    return result;
}

int unit_rule_loss(unsigned char *part_key, Unit *unit,
                   unsigned short *taker_kind, unsigned char *word, float *kept,
                   float *taken)
{
    int result = 0;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_LOSS_SHARE, UNIT_RULE_BEFORE));
    if (rule) {
        if (part_key) {
            *part_key = rule->byte_a;
        }
        if (taker_kind) {
            *taker_kind = rule->word_a;
        }
        if (word) {
            *word = rule->byte_b;
        }
        if (kept) {
            *kept = rule->float_a;
        }
        if (taken) {
            *taken = rule->float_b;
        }
        result = 1;
    }
    return result;
}

int unit_rule_pull_steps(unsigned short *first, unsigned short *last,
                         Unit *unit, unsigned short argument)
{
    int result = 0;
    UnitRule *rule = unit_rule(
        unit, UNIT_RULE_KEY(RULE_KIND_PULL_STEPS, UNIT_RULE_NOW), argument);
    if (rule) {
        if (first) {
            *first = rule->word_a;
        }
        if (last) {
            *last = rule->word_b;
        }
        result = 1;
    }
    return result;
}

int unit_rule_stance_and_offset(unsigned char *stance_rule,
                                unsigned char *position_mode, Unit *unit)
{
    int result = 0;
    UnitRule *rule = unit_rule(
        unit, UNIT_RULE_KEY(RULE_KIND_STANCE_AND_OFFSET, UNIT_RULE_NOW));
    if (rule) {
        if (stance_rule) {
            *stance_rule = rule->byte_a;
        }
        if (position_mode) {
            *position_mode = rule->byte_b;
        }
        result = 1;
    }
    return result;
}

int unit_rule_item_answer(unsigned char *answer, Unit *unit,
                          unsigned short item_kind)
{
    int result = 0;
    UnitRule *rule = unit_rule(
        unit, UNIT_RULE_KEY(RULE_KIND_ITEM_ANSWER, UNIT_RULE_NOW), item_kind);
    if (rule) {
        if (answer) {
            *answer = rule->byte_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_parry_item_answer(unsigned char *answer, Unit *unit,
                                unsigned short item_kind)
{
    int result = 0;
    UnitRule *rule = unit_rule(
        unit, UNIT_RULE_KEY(RULE_KIND_PARRY_ITEM_ANSWER, UNIT_RULE_NOW),
        item_kind);
    if (rule) {
        if (answer) {
            *answer = rule->byte_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_unstruck_item_answer(unsigned char *answer, Unit *unit,
                                   unsigned short item_kind)
{
    int result = 0;
    UnitRule *rule = unit_rule(
        unit, UNIT_RULE_KEY(RULE_KIND_UNSTRUCK_ITEM_ANSWER, UNIT_RULE_NOW),
        item_kind);
    if (rule) {
        if (answer) {
            *answer = rule->byte_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_hung_move(unsigned char *how, unsigned short *move, Unit *unit,
                        int kind)
{
    int result = 0;
    UnitRule *rule = unit_rule(
        unit, UNIT_RULE_KEY(RULE_KIND_HUNG_MOVE, UNIT_RULE_NOW), kind);
    if (rule) {
        if (how) {
            *how = rule->byte_a;
        }
        if (move) {
            *move = rule->word_a;
        }
        result = 1;
    }
    return result;
}

int unit_rule_released_move(unsigned char *how, unsigned short *move,
                            Unit *unit, int kind)
{
    int result = 0;
    UnitRule *rule = unit_rule(
        unit, UNIT_RULE_KEY(RULE_KIND_RELEASED_MOVE, UNIT_RULE_NOW), kind);
    if (rule) {
        if (how) {
            *how = rule->byte_a;
        }
        if (move) {
            *move = rule->word_a;
        }
        result = 1;
    }
    return result;
}
