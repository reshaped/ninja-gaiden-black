#include <math.h>
#include "character/actions.h"
#include "character/blow.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/input.h"
#include "character/links.h"
#include "character/move.h"
#include "character/move_rules.h"
#include "character/query.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/strike.h"
#include "contact/mark.h"
#include "effect/skinned.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "input/pad.h"
#include "item/hand.h"
#include "item/table.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "motion/motion.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

#define MARK_POINTS 24 // maximum mark points per character

// capacity before filtering
Vector others_marks_scratch[MARK_POINTS];

int unit_others_marks_gather(Unit *unit);

unsigned short unit_partner_index(unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return UNITS;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->partner_set) {
        return state->partner;
    }
    unsigned short move = unit->move;
    Move *record = unit_move(unit, move);
    int partner_kind = MOVE_PARTNER_NONE;
    if (record) {
        partner_kind = record->partner;
    }
    return unit_index_of_kind(partner_kind);
}

int unit_move_steps_at(unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    return character_states[unit->record].move_steps;
}

int unit_ground_normals_get(float *ground, float *rest, unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    // @hack link: copy the normals one float at a time instead of using
    // floats3_copy. this keeps effect_boku_burst_draw in place
    if (ground) {
        ground[0] = state->decision.ground_normal.x;
        ground[1] = state->decision.ground_normal.y;
        ground[2] = state->decision.ground_normal.z;
    }
    if (rest) {
        rest[0] = state->decision.rest_normal.x;
        rest[1] = state->decision.rest_normal.y;
        rest[2] = state->decision.rest_normal.z;
    }
    return 0;
}

int unit_slot_item(Unit *unit, int *number, unsigned short slot)
{
    int item = ITEM_NONE;
    int item_number = HAND_NUMBER_ANY;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return ITEM_NONE;
    }
    CharacterInfo *info = &character_infos[unit->record];
    CharacterState *state = &character_states[unit->record];
    if (slot < CHARACTER_SLOTS) {
        item = info->slot_items[slot];
        item_number = info->slot_numbers[slot];
    } else {
        int link = slot / CHARACTER_SLOTS - 1;
        int linked_slot = slot % CHARACTER_SLOTS;
        if (state->linked.count > link) {
            Unit *linked = state->linked.units[link];
            CharacterInfo *linked_info = &character_infos[linked->record];
            item = linked_info->slot_items[linked_slot];
            item_number = linked_info->slot_numbers[linked_slot];
        }
    }
    if (number) {
        *number = item_number;
    }
    return item;
}

int unit_action_open(Unit *unit)
{
    int result = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->hold.state || state->blow.pending) {
        return 0;
    }
    switch (unit->move_class) {
    case MOVE_CLASS_GROUND:
        switch (state->action_next) {
        case ACTION_IDLE:
        case ACTION_STEER:
        case ACTION_STEER_08:
        case ACTION_STEER_09:
        case ACTION_FOLLOW_DIRECTION:
        case ACTION_LEAN_STEER_OPEN:
        case ACTION_LEAN_STEER_CAMERA_BEHIND:
        case ACTION_FACE_POINT_OPEN:
        case ACTION_LEAN_STEER_START_ON_SURFACE:
        case ACTION_GROUND_OPEN:
            result = 1;
            break;
        default:
            if (state->position_mode != POSITION_APPLY_OFFSETS &&
                unit->move_subclass == MOVE_SUBCLASS_STRIKE) {
                if ((state->chain.started &&
                     state->chain.started == state->chain.ended &&
                     !unit_strike_goes_on(unit_index(unit))) ||
                    (state->decision.snapshot.unit_motion_request ==
                         MOTION_REQUEST_BLEND &&
                     !unit_is_charging(unit))) {
                    result = 1;
                }
            }
            break;
        }
        break;
    case MOVE_CLASS_AFLOAT:
        if (state->action_next >= ACTION_AFLOAT_TURN &&
            state->action_next <= ACTION_AFLOAT_PULL) {
            result = 1;
        }
        break;
    case MOVE_CLASS_UNDERWATER:
        switch (state->action_next) {
        case ACTION_SWIM_PULL:
        case ACTION_SWIM_PULL_UPRIGHT:
        case ACTION_SWIM_PROPEL:
        case ACTION_RISE_OR_SINK:
            result = 1;
            break;
        }
        break;
    }
    return result;
}

int ryu_skips_area_triggers(Unit *unit)
{
    int result = 0;
    unsigned short move = unit->move;
    if (unit->family == UNIT_CHARACTER && unit->record < CHARACTERS &&
        unit->kind == CHAR_RYU) {
        if (unit_move_listed(unit, move, RYU_UNCOUNTED_PAD_DROP_MOVES)) {
            result = 1;
        }
    }
    return result;
}

int unit_is_charging(Unit *unit)
{
    int result = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    if (character_states[unit->record].action == ACTION_CHARGE) {
        result = 1;
    }
    return result;
}

int unit_open_pressed(Unit *unit)
{
    int result = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->pad < PAD_PORTS) {
        if (unit_action_open(unit) && (pads[state->pad].pressed & PAD_X) &&
            !unit_others_mark_within(unit, OTHERS_MARK_RADIUS)) {
            result = 1;
        }
        return result;
    }
    return 0;
}

// minimum time underwater before opening a menu
#define READY_UNDERWATER_STEPS 10

int unit_move_ready(Unit *unit)
{
    int result = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (unit_enabled(unit) &&
        (unit->move_subclass == MOVE_SUBCLASS_DEFAULT ||
         unit->move_subclass == MOVE_SUBCLASS_STRUCK ||
         state->action_next == ACTION_IDLE) &&
        state->action_next != ACTION_FULL_PARRY_TURN &&
        state->action_next != ACTION_FULL_PARRY_NO_TURN &&
        state->action_next != ACTION_TURN_TO_PUSH &&
        state->action_next != ACTION_MATCH_LEDGE_HEIGHT && !state->hold.state &&
        !state->blow.pending && pad_control.action != PAD_CONTROL_MOVE &&
        (unit->move_class != MOVE_CLASS_UNDERWATER ||
         state->class_steps >= READY_UNDERWATER_STEPS)) {
        if (unit_class_first_move_allowed(unit) != MOVE_NONE) {
            result = 1;
        } else {
            int source = motion_key_set_source(unit_index(unit));
            if (source == MOTION_SOURCE_OWN || source == MOTION_SOURCE_COMMON ||
                source == MOTION_SOURCE_PARTNER) {
                result = 1;
            }
        }
    }
    return result;
}

unsigned short unit_class_first_move_allowed(Unit *unit)
{
    unsigned short move = MOVE_NONE;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return MOVE_NONE;
    }
    CharacterState *state = &character_states[unit->record];
    if (unit->move_class == MOVE_CLASS_GROUND ||
        unit->move_class == MOVE_CLASS_AFLOAT ||
        unit->move_class == MOVE_CLASS_UNDERWATER) {
        if (unit->move_subclass != MOVE_SUBCLASS_STRUCK) {
            if (!ACTION_COLUMN_ALONG_HEADING_UP(state->action) &&
                state->action != ACTION_REVERSE_PROBE_63 &&
                state->action != ACTION_REVERSE_PROBE_64) {
                move = unit_class_first_move(unit, unit->move_class);
            }
        }
    }
    return move;
}

int unit_others_mark_within(Unit *unit, float radius)
{
    int found = 0;
    int marks = unit_others_marks_gather(unit);
    if (!marks) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    Vector point;
    unit_class_point(&point.x, unit, 0, MOVE_CLASS_ALOFT);
    for (int i = 0; i < marks; i++) {
        Vector offset;
        vector_subtract(&offset, &others_marks[i], &point);
        vector_scale_along(&offset, &offset, &state->heading_up, 2.0F);
        float squared = vector_length_squared(&offset);
        // NaN also passes the distance test
        if (0.0F == radius || !(sqrt(squared) - others_marks[i].w >= radius)) {
            found = 1;
            break;
        }
    }
    return found;
}

// fill others_marks and return the count, skipping points with NaN coordinates
int unit_others_marks_gather(Unit *unit)
{
    int count = 0;
    int self = unit_index(unit);
    CharacterInfo *info = &character_infos[unit->record];
    for (int i = 0; i < UNITS; i++) {
        if (count >= OTHERS_MARKS) {
            return count;
        }
        if (self == i) {
            continue;
        }
        // @hack redundant: character_in_range_signed(i) repeats the loop's
        // range check. the loop can call character_at(i) directly
        Unit *other = character_in_range_signed(i);
        if (!other) {
            continue;
        }
        CharacterInfo *other_info = &character_infos[other->record];
        if (other_info->side == SIDE_NEUTRAL ||
            info->side == other_info->side) {
            continue;
        }
        CharacterState *other_state = &character_states[other->record];
        if (other_state->defeat || other_state->action == ACTION_INACTIVE) {
            continue;
        }
        if (other_state->hold.state && self == other_state->hold.partner) {
            continue;
        }
        int points = unit_mark_points(CONTACT_LIST_STRUCK, other, MARK_POINTS,
                                      others_marks_scratch, 0);
        if (!points) {
            continue;
        }
        for (int j = 0; j < points; j++) {
            if (count >= OTHERS_MARKS) {
                break;
            }
            if (others_marks_scratch[j].x == others_marks_scratch[j].x &&
                others_marks_scratch[j].y == others_marks_scratch[j].y &&
                others_marks_scratch[j].z == others_marks_scratch[j].z) {
                vector_copy(&others_marks[count], &others_marks_scratch[j]);
                count++;
            }
        }
    }
    return count;
}

int unit_stick_direction(Vector *way, Unit *unit)
{
    int length = 0;
    Vector ahead = {0.0F, 0.0F, 1.0F, 0.0F};
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->stick.band & STICK_REST) {
        return 0;
    }
    matrix_push(&state->heading_space);
    // @hack type: narrow the heading to short instead of passing the int
    // directly to matrix_rotate_y
    matrix_rotate_y((short)state->stick.heading);
    matrix_current_transform_direction(&way->x, &ahead.x);
    matrix_pop(1);
    if (state->pad < PAD_PORTS) {
        length = play_pads[state->pad].stick_length;
    } else {
        switch (state->stick.band) {
        case STICK_TILTED:
            length = PAD_STICK_TILTED;
            break;
        case STICK_PUSHED:
            length = PAD_STICK_PUSHED;
            break;
        }
    }
    return length;
}

int unit_item_answer(Unit *unit, Unit *other)
{
    int answer = ITEM_ANSWER_NONE;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return ITEM_ANSWER_NONE;
    }
    if (other->family != UNIT_ITEM) {
        return ITEM_ANSWER_NONE;
    }
    if (other->carrier < UNITS && character_at(other->carrier)) {
        return ITEM_ANSWER_NONE;
    }
    CharacterInfo *info = &character_infos[unit->record];
    CharacterState *state = &character_states[unit->record];
    if (unit->move_subclass == MOVE_SUBCLASS_HUNG && state->hang.hung) {
        unit = state->hang.unit;
        state = &character_states[unit->record];
    }
    unsigned char rule_answer;
    if (info->invulnerable) {
        answer = ITEM_ANSWER_NOT_STRUCK;
    } else if (state->blow.hit_cooldown) {
        answer = ITEM_ANSWER_NOT_STRUCK;
    } else if (state->blow.taken && state->blow.action == ACTION_SILENT_PARRY) {
        answer = ITEM_ANSWER_NOT_STRUCK;
    } else if (!state->blow.taken && unit_rule_unstruck_item_answer(
                                         &rule_answer, unit, other->kind)) {
        answer = rule_answer;
    } else if (state->blow.taken && ACTION_IS_PARRY(state->blow.action) &&
               unit_rule_parry_item_answer(&rule_answer, unit, other->kind)) {
        answer = rule_answer;
    } else if (unit_rule_item_answer(&rule_answer, unit, other->kind)) {
        answer = rule_answer;
    } else if (unit_has_trait(unit, TRAIT_SKINNED_UNSTRUCK) &&
               unit_has_skinned_pass(unit)) {
        answer = ITEM_ANSWER_NOT_STRUCK;
    }
    return answer;
}

int unit_blow_striker_and_owner(Unit *unit, Unit **striker, Unit **owner)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    // @hack redundant: the range check also excludes UNIT_NONE
    if (state->blow.attacker == UNIT_NONE || state->blow.attacker >= UNITS) {
        return 0;
    }
    Unit *hitter = &units[state->blow.hitter];
    *striker = hitter->family == UNIT_ITEM ? hitter : 0;
    *owner = state->blow.owner_unit;
    return 1;
}
