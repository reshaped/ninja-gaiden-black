// separate overlapping units in proportion to their weights

#include "character/actions.h"
#include "character/defeat.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "contact/mark.h"
#include "contact/push.h"
#include "contact/task.h"
#include "map/volume.h"
#include "math/float_word.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "unit/unit.h"

void contact_push_list(unsigned char *list, unsigned char *count,
                       unsigned char *others, unsigned char *other_count,
                       bool pushed_only);
void push_totals_clear(void);
void contact_push_pairs(unsigned char *firsts, unsigned char *first_count,
                        unsigned char *seconds, unsigned char *second_count);
void unit_pair_moves(Unit *first, Unit *second, const Vector *direction,
                     Vector *first_move, Vector *second_move);
void unit_weight_shares(Unit *first, float *first_share, Unit *second,
                        float *second_share);
void push_total_add(int index, const Vector *move);
void push_totals_apply(bool halve);
void contact_shifts_note_push(void);
void push_onto_z_axis(Unit *a, Unit *b, unsigned char a_index,
                      unsigned char b_index, Vector *push);
unsigned short unit_weight_override(Unit *unit, unsigned short weight,
                                    const int *ops);

// total displacement per unit this step
Vector push_totals[UNITS];

// squared length of each unit's largest individual push
float push_longest_squared[UNITS];

// set once a unit is in an overlapping pair this step, even with a share of 0
unsigned char push_totals_used[UNITS];

void contact_push_pass(void)
{
    unsigned char list[UNITS];
    unsigned char others[UNITS];
    unsigned char count = 0;
    unsigned char other_count = 0;
    contact_push_list(list, &count, others, &other_count, false);
    push_totals_clear();
    contact_push_pairs(list, &count, others, &other_count);
    push_totals_apply(false);
    contact_shifts_note_push();
}

// both lists get the same units. pushed_only keeps only those flagged in
// push_totals_used. the only caller passes false
void contact_push_list(unsigned char *list, unsigned char *count,
                       unsigned char *others, unsigned char *other_count,
                       bool pushed_only)
{
    *count = 0;
    *other_count = 0;
    for (unsigned char i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        const unsigned char &record = unit->record;
        if (unit_in_defeat(unit) == 1) {
            continue;
        }
        if (contact_off[i] & CONTACT_OFF_PUSH) {
            continue;
        }
        if (unit->family == UNIT_CHARACTER && !character_infos[record].solid) {
            continue;
        }
        if (pushed_only && !push_totals_used[i]) {
            continue;
        }
        if (unit_contact_ops(unit, CONTACT_LIST_PUSH)) {
            list[(*count)++] = i;
        }
        if (unit_contact_ops(unit, CONTACT_LIST_PUSH)) {
            others[(*other_count)++] = i;
        }
    }
}

void push_totals_clear(void)
{
    for (int i = 0; i < UNITS; i++) {
        point_set(&push_totals[i], 0.0F, 0.0F, 0.0F);
        push_totals_used[i] = 0;
        push_longest_squared[i] = 0.0F;
    }
}

// test each pair once, higher index first. skip carriers paired with their
// passengers
void contact_push_pairs(unsigned char *firsts, unsigned char *first_count,
                        unsigned char *seconds, unsigned char *second_count)
{
    unsigned char first_part = UNIT_WHOLE;
    unsigned char second_part = UNIT_WHOLE;
    for (unsigned char i = 0; i < *second_count; i++) {
        unsigned char second = seconds[i];
        Unit *second_unit = &units[second];
        int *second_ops = unit_contact_ops(second_unit, CONTACT_LIST_PUSH);
        for (unsigned char j = 0; j < *first_count; j++) {
            unsigned char first = firsts[j];
            Unit *first_unit = &units[first];
            if (second >= first) {
                continue;
            }
            // @hack redundant: neither index can equal UNIT_NONE
            if (second_unit->carrier != UNIT_NONE &&
                first == second_unit->carrier) {
                continue;
            }
            if (first_unit->carrier != UNIT_NONE &&
                second == first_unit->carrier) {
                continue;
            }
            int *first_ops = unit_contact_ops(first_unit, CONTACT_LIST_PUSH);
            Vector push;
            if (!contact_marks_meet(CONTACT_LIST_PUSH, first, first_unit,
                                    first_ops, &first_part, CONTACT_LIST_PUSH,
                                    second, second_unit, second_ops,
                                    &second_part, 0, &push)) {
                continue;
            }
            push_onto_z_axis(first_unit, second_unit, first, second, &push);
            contact_pairs_add(first_unit, first, first_part, second,
                              second_unit, second_part, &push);
            Vector first_move;
            Vector second_move;
            unit_pair_moves(first_unit, second_unit, &push, &first_move,
                            &second_move);
            push_total_add(first, &first_move);
            push_total_add(second, &second_move);
        }
    }
}

// @hack link: reading the volume in this wrapper preserves the code in
// volume_segment_cross
static inline bool unit_volume_cross(const Unit *unit, const Vector *end,
                                     Vector *hit, Vector *outer, Vector *normal)
{
    unsigned char volume = unit->volume;
    return volume_segment_cross(volume, &unit->positions[0], end, hit, outer,
                                normal);
}

// split the horizontal push. if it would push a floating unit out of the water,
// shift both units back together, even vertically
void unit_pair_moves(Unit *first, Unit *second, const Vector *direction,
                     Vector *first_move, Vector *second_move)
{
    // @hack redundant: unit_weight_shares overwrites both values
    float first_share = -0.5F, second_share = 0.5F;
    unit_weight_shares(first, &first_share, second, &second_share);
    Vector first_delta, second_delta, first_end, second_end;
    float direction_x = direction->x;
    point_set(&first_delta, direction_x * first_share, 0.0F,
              direction->z * first_share);
    vector_add_all(&first_end, &first->positions[0], &first_delta);
    point_set(&second_delta, direction->x * second_share, 0.0F,
              direction->z * second_share);
    vector_add_all(&second_end, &second->positions[0], &second_delta);
    if (second->move_class == MOVE_CLASS_AFLOAT &&
        volumes_kind_at_up_y(&second_end.x, 0, 0) != VOLUME_WATER) {
        // @hack redundant: both probes discard hit and normal
        Vector hit, outer, normal, shift;
        if (unit_volume_cross(second, &second_end, &hit, &outer, &normal)) {
            vector_subtract_all(&shift, &outer, &second_end);
            vector_add_all(&first_delta, &first_delta, &shift);
            vector_add_all(&second_delta, &second_delta, &shift);
            vector_add_all(&first_end, &first->positions[0], &first_delta);
            vector_add_all(&second_end, &second->positions[0], &second_delta);
        }
    }
    if (first->move_class == MOVE_CLASS_AFLOAT &&
        volumes_kind_at_up_y(&first_end.x, 0, 0) != VOLUME_WATER) {
        Vector hit, outer, normal, shift;
        if (unit_volume_cross(first, &first_end, &hit, &outer, &normal)) {
            vector_subtract_all(&shift, &outer, &first_end);
            vector_add_all(&first_delta, &first_delta, &shift);
            vector_add_all(&second_delta, &second_delta, &shift);
            vector_add_all(&first_end, &first->positions[0], &first_delta);
            vector_add_all(&second_end, &second->positions[0], &second_delta);
        }
    }
    vector_copy(first_move, &first_delta);
    vector_copy(second_move, &second_delta);
}

// first moves against the push, hence the negative share
void unit_weight_shares(Unit *first, float *first_share, Unit *second,
                        float *second_share)
{
    unsigned short first_weight = unit_weight(first);
    unsigned short second_weight = unit_weight(second);
    float share;
    if (first_weight == WEIGHT_FIXED) {
        share = 0.0F;
    } else if (first_weight == 0) {
        share = 1.0F;
    } else {
        // @bug logic: treating a fixed second unit as weight 65535 gives first
        // less than the full push. the units still overlap
        share = second_weight / (float)(first_weight + second_weight);
    }
    float rest;
    if (second_weight == WEIGHT_FIXED) {
        rest = 0.0F;
    } else if (second_weight == 0) {
        rest = 1.0F;
    } else {
        rest = 1.0F - share;
    }
    *first_share = -share;
    *second_share = rest;
}

void push_total_add(int index, const Vector *move)
{
    float squared = vector_length_squared(move);
    push_totals_used[index] = 1;
    vector_add_all(&push_totals[index], &push_totals[index], move);
    if (squared > push_longest_squared[index]) {
        push_longest_squared[index] = squared;
    }
}

void push_totals_apply(bool halve)
{
    for (unsigned char i = 0; i < UNITS; i++) {
        if (!push_totals_used[i]) {
            continue;
        }
        if (halve) {
            vector_scale(&push_totals[i], &push_totals[i], 0.5F);
        }
        vector_add_all(&units[i].positions[0], &units[i].positions[0],
                       &push_totals[i]);
    }
}

void contact_shifts_note_push(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        ContactShift *shift = &contact_shifts[i];
        vector_subtract_all(&shift->pushed, &unit->positions[0], &shift->start);
        vector_copy(&shift->after_push, &unit->positions[0]);
    }
}

// character weight overrides never affect fixed units
#define WEIGHT_PLAYER_LISTED 8000 // ryu_skips_area_triggers
#define WEIGHT_PLAYER_ACTION 2000 // by move action
#define WEIGHT_KEPT_ON_REST 400 // MOVE_CLASS_KEPT_ON_REST
#define WEIGHT_IN_HOLD_TIMES 10.0F

unsigned short unit_weight(Unit *unit)
{
    unsigned short weight = WEIGHT_FIXED;
    int index = unit - units;
    unsigned char family = unit->family;
    if (family == UNIT_NO_FAMILY || index < 0 || index >= UNITS) {
        return WEIGHT_FIXED;
    }
    ModelFile *file = unit->file;
    if (file) {
        ContactSection *section =
            (ContactSection *)pack_entry(&file->pack, UNIT_OWN_FILE_CONTACTS);
        if (section) {
            weight = section->weight;
        }
    }
    const int *ops = unit_contact_ops(unit, CONTACT_LIST_PUSH);
    if (ops) {
        weight = unit_weight_override(unit, weight, ops);
    }
    if (family != UNIT_CHARACTER) {
        return weight;
    }
    unsigned short number = unit->move;
    Move *move = unit_move(unit, number);
    unsigned char action;
    if (!move) {
        action = ACTION_NONE;
    } else {
        action = move->action;
    }
    if (index == 0) {
        if (ryu_skips_area_triggers(unit) == 1) {
            if (weight != WEIGHT_FIXED) {
                weight = WEIGHT_PLAYER_LISTED;
            }
        } else if (action == ACTION_GROUND_OPEN || action == ACTION_PARRY ||
                   action == ACTION_TALLIED_PARRY_BY_MOVE ||
                   action == ACTION_ADVANCE_GUARD_INPUT ||
                   action == ACTION_TALLIED_PARRY_BY_COMPONENT) {
            if (weight != WEIGHT_FIXED) {
                weight = WEIGHT_PLAYER_ACTION;
            }
        }
    }
    if (unit->move_class == MOVE_CLASS_KEPT_ON_REST && weight != WEIGHT_FIXED) {
        weight = WEIGHT_KEPT_ON_REST;
    }
    if (unit_in_hold(index) && weight != WEIGHT_FIXED) {
        // @bug arithmetic: multiplying weights of 6554 or more by 10 overflows
        // 16 bits. a listed player move yields 14464 instead of 80000
        weight = (unsigned short)FLOAT_WORD((weight * WEIGHT_IN_HOLD_TIMES));
    }
    return weight;
}

// minimum push length and threshold for treating a projection as zero
#define PUSH_TURN_LEAST 1e-08

// when the player strikes another character, align the push with the player's
// forward axis. preserve its length and sign
void push_onto_z_axis(Unit *a, Unit *b, unsigned char a_index,
                      unsigned char b_index, Vector *push)
{
    if (a->family != UNIT_CHARACTER || b->family != UNIT_CHARACTER) {
        return;
    }
    Unit *player = 0;
    // the caller always passes the higher index first, so a is never the player
    if (a->move_subclass == MOVE_SUBCLASS_STRIKE && a_index == 0) {
        player = a;
    } else if (b->move_subclass == MOVE_SUBCLASS_STRIKE && b_index == 0) {
        player = b;
    }
    if (!player) {
        return;
    }
    Vector axis;
    vector_set(&axis, 0.0F, 0.0F, 1.0F, 1.0F);
    float length = vector_length(push);
    if (length > PUSH_TURN_LEAST) {
        matrix_load(&player->matrices[0]);
        matrix_current_transform_direction_in_place(&axis.x);
        float along = vector_dot(&axis, push);
        float scale;
        if (PUSH_TURN_LEAST > along && along > -PUSH_TURN_LEAST) {
            scale = 0.0F;
        } else {
            // the projection cannot exceed length
            float squared = length * length;
            scale = squared / along;
            if (scale > length) {
                scale = length;
            } else if (scale < -length) {
                scale = -length;
            }
        }
        vector_scale(push, &axis, scale);
    }
}

// weight overrides follow the same matching rules as mark selection
#define WEIGHT_OP_MOVE 0x92000001
#define WEIGHT_OP_MOVE_CARRIED 0x92000002
#define WEIGHT_OP_CARRIER_MOVE 0x92000003
#define WEIGHT_OP_SUBCLASS 0x92000004
#define WEIGHT_OP_SUBCLASS_CARRIED 0x92000005
#define WEIGHT_OP_CARRIER_SUBCLASS 0x92000006
#define WEIGHT_OP_CLASS 0x92000007
#define WEIGHT_OP_CLASS_CARRIED 0x92000008
#define WEIGHT_OP_CARRIER_CLASS 0x92000009

// keep the base weight if no op matches
unsigned short unit_weight_override(Unit *unit, unsigned short weight,
                                    const int *ops)
{
    unsigned short result = weight;
    bool found = false;
    for (const int *op = ops; *op != CONTACT_OP_END;) {
        switch (*op++) {
        case WEIGHT_OP_MOVE: {
            int key = *op++;
            int value = *op++;
            if (key == unit->move) {
                result = value;
                found = true;
            }
            break;
        }
        case WEIGHT_OP_MOVE_CARRIED: {
            int key = *op++;
            int value = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == unit->move && family == carrier->family &&
                    kind == carrier->kind) {
                    result = value;
                    found = true;
                }
            }
            break;
        }
        case WEIGHT_OP_CARRIER_MOVE: {
            int key = *op++;
            int value = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == carrier->move && family == carrier->family &&
                    kind == carrier->kind) {
                    result = value;
                    found = true;
                }
            }
            break;
        }
        }
    }
    if (found) {
        return result;
    }
    for (const int *op = ops; *op != CONTACT_OP_END;) {
        switch (*op++) {
        case WEIGHT_OP_SUBCLASS: {
            int key = *op++;
            int value = *op++;
            if (key == unit->move_subclass) {
                result = value;
                found = true;
            }
            break;
        }
        case WEIGHT_OP_SUBCLASS_CARRIED: {
            int key = *op++;
            int value = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == unit->move_subclass && family == carrier->family &&
                    kind == carrier->kind) {
                    result = value;
                    found = true;
                }
            }
            break;
        }
        case WEIGHT_OP_CARRIER_SUBCLASS: {
            int key = *op++;
            int value = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == carrier->move_subclass &&
                    family == carrier->family && kind == carrier->kind) {
                    result = value;
                    found = true;
                }
            }
            break;
        }
        }
    }
    if (found) {
        return result;
    }
    for (const int *op = ops; *op != CONTACT_OP_END;) {
        switch (*op++) {
        case WEIGHT_OP_CLASS: {
            int key = *op++;
            int value = *op++;
            if (key == unit->move_class) {
                result = value;
            }
            break;
        }
        case WEIGHT_OP_CLASS_CARRIED: {
            int key = *op++;
            int value = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == unit->move_class && family == carrier->family &&
                    kind == carrier->kind) {
                    result = value;
                }
            }
            break;
        }
        case WEIGHT_OP_CARRIER_CLASS: {
            int key = *op++;
            int value = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == carrier->move_class && family == carrier->family &&
                    kind == carrier->kind) {
                    result = value;
                }
            }
            break;
        }
        }
    }
    return result;
}
