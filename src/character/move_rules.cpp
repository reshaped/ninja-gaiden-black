#include "character/actions.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/spaces.h"
#include "character/move.h"
#include "character/move_rules.h"
#include "character/moving.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/surface.h"
#include "collision/probe.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

// rotate matrix about an AXIS_ or TURN_AXIS_ by angle. both matrices require
// 16-byte alignment and may alias
void matrix_rotated_about_axis(Matrix *to, const Matrix *matrix, int axis,
                               int angle);

// unit_rule in UNIT_RULE_NOW_MARKED mode
//
// @hack link: duplicate the logic and force it inline in unit_move_turn instead
// of calling unit_rule
static __forceinline UnitRule *unit_rule_now_marked(Unit *unit, int kind)
{
    UnitRule *last = 0;
    int found = 0;
    UnitRule *rule = (UnitRule *)unit_section(unit, UNIT_RULES);
    if (rule) {
        UnitRuleRange *ranges =
            (UnitRuleRange *)unit_section(unit, UNIT_RULE_RANGES);
        if (ranges) {
            rule = ranges[kind].first;
            if (rule) {
                last = ranges[kind].last;
            }
        }
        if (rule) {
            for (; rule->kind; rule++) {
                if (rule->kind != kind ||
                    !(rule->condition & UNIT_CONDITION_MARK)) {
                    continue;
                }
                found = unit_rule_applies_now(rule, unit, 0, 0);
                if (found) {
                    break;
                }
                if (last == rule) {
                    break;
                }
            }
        }
    }
    if (!found) {
        rule = 0;
    }
    return rule;
}

// unit_rule in UNIT_RULE_BEFORE_UNMARKED mode
//
// @hack link: duplicate the logic and force it inline in unit_move_turn instead
// of calling unit_rule
static __forceinline UnitRule *unit_rule_before_unmarked(Unit *unit, int kind)
{
    UnitRule *last = 0;
    int found = 0;
    UnitRule *rule = (UnitRule *)unit_section(unit, UNIT_RULES);
    if (rule) {
        UnitRuleRange *ranges =
            (UnitRuleRange *)unit_section(unit, UNIT_RULE_RANGES);
        if (ranges) {
            rule = ranges[kind].first;
            if (rule) {
                last = ranges[kind].last;
            }
        }
        if (rule) {
            for (; rule->kind; rule++) {
                if (rule->kind != kind ||
                    (rule->condition & UNIT_CONDITION_MARK)) {
                    continue;
                }
                found = unit_rule_applied_before(rule, unit, 0, 0);
                if (found) {
                    break;
                }
                if (last == rule) {
                    break;
                }
            }
        }
    }
    if (!found) {
        rule = 0;
    }
    return rule;
}

// unit_rule for the three modes unit_move_shift uses
//
// @hack link: duplicate the logic and force it inline in unit_move_shift
// instead of calling unit_rule. this keeps the callers in move_start.cpp and
// step.cpp in place
static __forceinline UnitRule *unit_rule_in_mode(Unit *unit, int kind, int mode)
{
    UnitRule *last = 0;
    int found = 0;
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
    switch (mode) {
    case UNIT_RULE_NOW_MARKED:
        for (; rule->kind; rule++) {
            if (rule->kind != kind ||
                !(rule->condition & UNIT_CONDITION_MARK)) {
                continue;
            }
            found = unit_rule_applies_now(rule, unit, 0, 0);
            if (found) {
                break;
            }
            if (last == rule) {
                break;
            }
        }
        break;
    case UNIT_RULE_BEFORE_UNMARKED:
        for (; rule->kind; rule++) {
            if (rule->kind != kind || (rule->condition & UNIT_CONDITION_MARK)) {
                continue;
            }
            found = unit_rule_applied_before(rule, unit, 0, 0);
            if (found) {
                break;
            }
            if (last == rule) {
                break;
            }
        }
        break;
    case UNIT_RULE_BY_MARK:
        for (; rule->kind; rule++) {
            if (rule->kind != kind) {
                continue;
            }
            if (rule->condition & UNIT_CONDITION_MARK) {
                found = unit_rule_applies_now(rule, unit, 0, 0);
            } else {
                found = unit_rule_applied_before(rule, unit, 0, 0);
            }
            if (found) {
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

// position of the class origin in the unit's local coordinates
void unit_class_offset(Unit *unit, Vector *offset, unsigned short move_class)
{
    UnitRule *rule =
        unit_rule_for_class(unit, RULE_KIND_CLASS_OFFSET, move_class);
    if (rule) {
        point_set(offset, rule->float_a, rule->float_b, rule->float_c);
    } else {
        point_set(offset, 0.0F, 0.0F, 0.0F);
    }
}

void unit_class_point(float *to, Unit *unit, const float *offset,
                      unsigned short move_class)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    unsigned char class_before = unit->move_class_before;
    Vector point;
    if (move_class == class_before) {
        vector_set(&point, 0.0F, 0.0F, 0.0F, 0.0F);
    } else {
        Vector now;
        UnitRule *rule =
            unit_rule_for_class(unit, RULE_KIND_CLASS_OFFSET, move_class);
        if (rule) {
            point_set(&now, rule->float_a, rule->float_b, rule->float_c);
        } else {
            point_set(&now, 0.0F, 0.0F, 0.0F);
        }
        Vector before;
        rule = unit_rule_for_class(unit, RULE_KIND_CLASS_OFFSET, class_before);
        if (rule) {
            point_set(&before, rule->float_a, rule->float_b, rule->float_c);
        } else {
            point_set(&before, 0.0F, 0.0F, 0.0F);
        }
        point.x = now.x - before.x;
        point.y = now.y - before.y;
        point.z = now.z - before.z;
    }
    if (offset) {
        point.x += offset[0];
        point.y += offset[1];
        point.z += offset[2];
    }
    __declspec(align(16)) Matrix space;
    unit_surface_matrix(unit, &space, UNIT_RULE_BEFORE);
    matrix_push(0);
    matrix_load_at(&space, &state->decision.snapshot.unit_point.x);
    matrix_current_transform_point(to, &point.x);
    matrix_pop(1);
}

int unit_keeps_root_offset(Unit *unit)
{
    int found = 0;
    if (unit_rule(unit,
                  UNIT_RULE_KEY(RULE_KIND_KEEPS_ROOT_OFFSET, UNIT_RULE_NOW))) {
        found = 1;
    }
    return found;
}

int unit_keeps_matrix(Unit *unit)
{
    int found = 0;
    if (unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_KEEPS_MATRIX, UNIT_RULE_NOW))) {
        found = 1;
    }
    return found;
}

void unit_move_shift(Unit *unit, int when)
{
    int moved = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    Vector shift;
    shift.x = 0.0F;
    vector_set(&shift, shift.x, shift.x, shift.x, shift.x);
    Vector place;
    vector_set(&place, 0.0F, 0.0F, 0.0F, 0.0F);
    if (!unit->motion_request) {
        return;
    }
    // @hack redundant: assign picked ? picked : 0 to rule each time instead of
    // assigning picked directly
    UnitRule *rule = 0;
    switch (when) {
    case MOVE_RULES_BEFORE: {
        UnitRule *picked = unit_rule_in_mode(unit, RULE_KIND_START_SHIFT,
                                             UNIT_RULE_BEFORE_UNMARKED);
        rule = picked ? picked : 0;
        break;
    }
    case MOVE_RULES_START: {
        UnitRule *picked = unit_rule_in_mode(unit, RULE_KIND_START_SHIFT,
                                             UNIT_RULE_NOW_MARKED);
        rule = picked ? picked : 0;
        break;
    }
    case MOVE_RULES_STEP:
    case MOVE_RULES_CLASS_CHANGE:
        if (state->move_continued) {
            UnitRule *picked = unit_rule_in_mode(unit, RULE_KIND_STEP_SHIFT,
                                                 UNIT_RULE_BY_MARK);
            rule = picked ? picked : 0;
        } else {
            UnitRule *picked = unit_rule_in_mode(unit, RULE_KIND_STEP_SHIFT,
                                                 UNIT_RULE_NOW_MARKED);
            rule = picked ? picked : 0;
        }
        break;
    }
    if (when == MOVE_RULES_CLASS_CHANGE) {
        if (!rule && !state->part_shifted &&
            unit->move_class != unit->move_class_before) {
            Vector now;
            Vector before;
            unit_class_offset(unit, &now, unit->move_class);
            unit_class_offset(unit, &before, unit->move_class_before);
            Vector between;
            between.x = now.x - before.x;
            between.y = now.y - before.y;
            between.z = now.z - before.z;
            __declspec(align(16)) Matrix turn;
            matrix_face_to_face(&turn,
                                unit_surface_face(UNIT_RULE_BEFORE, unit),
                                unit_surface_face(UNIT_RULE_NOW, unit));
            point_transform(&shift.x, &between.x, &turn);
            goto place_from_shift;
        }
    } else if (rule) {
        point_set(&shift, rule->float_a, rule->float_b, rule->float_c);
    place_from_shift:
        matrix_push(0);
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_current_transform_point(&place.x, &shift.x);
        matrix_pop(1);
        moved = 1;
    }
    // @hack redundant: assign picked ? picked : 0 to rule each time instead of
    // assigning picked directly
    switch (when) {
    case MOVE_RULES_BEFORE: {
        UnitRule *picked = unit_rule_in_mode(unit, RULE_KIND_SHIFT_TO_PART,
                                             UNIT_RULE_BEFORE_UNMARKED);
        rule = picked ? picked : 0;
        break;
    }
    case MOVE_RULES_START: {
        UnitRule *picked = unit_rule_in_mode(unit, RULE_KIND_SHIFT_TO_PART,
                                             UNIT_RULE_NOW_MARKED);
        rule = picked ? picked : 0;
        break;
    }
    default:
        rule = 0;
        break;
    }
    if (rule && rule->byte_a != MOVE_PART_NONE) {
        Vector part;
        float *translation =
            &unit->matrices[UNIT_OWN_MATRICES + rule->byte_a]._41;
        Vector source;
        vector_set_xyz(&source, translation[0], translation[1], translation[2]);
        vector_copy3(&part, &source);
        if (unit->move_class != MOVE_CLASS_ALOFT &&
            unit->move_class != MOVE_CLASS_UNDERWATER) {
            part.y = 0.0F;
        }
        vector_add(&shift, &part, &shift);
        state->part_shifted = 1;
        matrix_push(0);
        matrix_load_at(&state->decision.snapshot.unit_matrix,
                       &state->decision.snapshot.unit_point.x);
        matrix_current_transform_point_in_place(&part.x);
        matrix_pop(1);
        // @bug arithmetic: applying both rules adds two absolute positions, the
        // shifted position and the part's world position
        vector_add(&place, &part, &place);
    } else if (!moved) {
        return;
    }
    step_shift[0] += shift.x;
    step_shift[1] += shift.y;
    step_shift[2] += shift.z;
    if (unit->move_class_before != MOVE_CLASS_GROUND &&
        unit->move_class_before != MOVE_CLASS_KEPT_ON_REST &&
        unit->move_class_before != MOVE_CLASS_HOLD_TARGET &&
        state->action != ACTION_SNAP_TO_GOAL &&
        state->action != ACTION_SKIP_POSITION_PROBE) {
        Vector met;
        if (probe_segment(unit, unit->position, &place.x, &met, 0, 0, 0)) {
            float *position = unit->position;
            position[0] = met.x;
            position[1] = met.y;
            position[2] = met.z;
            return;
        }
    }
    vector_copy3(&unit->positions[0], &place);
}

void unit_move_turn(Unit *unit, int when)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS ||
        !unit->motion_request) {
        return;
    }
    UnitRule *rule;
    switch (when) {
    case MOVE_RULES_BEFORE:
        rule = unit_rule_before_unmarked(unit, RULE_KIND_START_TURN);
        break;
    case MOVE_RULES_START:
        rule = unit_rule_now_marked(unit, RULE_KIND_START_TURN);
        break;
    case MOVE_RULES_STEP:
        rule =
            unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_STEP_TURN, UNIT_RULE_NOW));
        break;
    default:
        return;
    }
    if (!rule) {
        return;
    }
    matrix_rotated_about_axis(&unit->matrices[0], &unit->matrices[0],
                              rule->byte_a, rule->word_a);
    if (rule->byte_a >= TURN_AXIS_X_UP && rule->byte_a <= TURN_AXIS_Z_UP) {
        CharacterState *state = &character_states[unit->record];
        unit_surface_up(unit, &state->heading_up.x);
        vector_copy3(&state->decision.ground_normal, &state->heading_up);
        vector_copy3(&state->decision.rest_normal, &state->heading_up);
    }
    unit_spaces_update(unit);
}

void unit_body_matrix(Matrix *to, Unit *unit)
{
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_BODY_TURN, UNIT_RULE_NOW));
    if (rule) {
        matrix_rotated_about_axis(to, &unit->matrices[0], rule->byte_a,
                                  rule->word_a);
    } else {
        matrix_copy(to, &unit->matrices[0]);
    }
}

void unit_body_matrix_restore(Unit *unit)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    if (matrices_differ(&unit->matrices[0], &state->body_space) &&
        !unit_keeps_matrix(unit) && !unit_keeps_root_offset(unit)) {
        matrix_copy(&unit->matrices[0], &state->body_space);
        unit_spaces_update(unit);
    }
}

void matrix_rotated_about_axis(Matrix *to, const Matrix *matrix, int axis,
                               int angle)
{
    if (angle == 0) {
        matrix_copy(to, matrix);
        return;
    }
    matrix_push(matrix);
    switch (axis) {
    case AXIS_X:
    case TURN_AXIS_X_UP:
        matrix_rotate_x(angle);
        break;
    case AXIS_Y:
    case TURN_AXIS_Y_UP:
        matrix_rotate_y(angle);
        break;
    case AXIS_Z:
    case TURN_AXIS_Z_UP:
        matrix_rotate_z(angle);
        break;
    }
    matrix_current_get(to);
    matrix_pop(1);
}
