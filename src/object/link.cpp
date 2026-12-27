// hang objects from new items or other objects, and let them go. also handle
// what other units ask of an object, and look up a state's points by key

#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "item/placement.h"
#include "item/unit.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/command.h"
#include "object/feature.h"
#include "object/info.h"
#include "object/object.h"
#include "object/state.h"
#include "stage/ids.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// each kind defines moves for picking up, carrying and releasing the object.
// use a _FALLBACK_MOVE candidate only if no other object qualifies
#define BENCH_PICK_MOVE 1
#define BENCH_HUNG_MOVE 2
#define BENCH_LET_GO_MOVE 3
#define POLE2_PICK_MOVE 1
#define POLE2_HUNG_MOVE 2
#define POLE2_FALLBACK_MOVE 3
#define POLE2_FALLBACK_HUNG_MOVE 6
#define POLE2_LET_GO_MOVE 4
#define GAREK_FIRST_PICK_MOVE 6
#define GAREK_FIRST_HUNG_MOVE 7
#define GAREK_FIRST_LET_GO_MOVE 0x14
#define GAREK_SECOND_PICK_MOVE 0xc
#define GAREK_SECOND_HUNG_MOVE 0xd
#define GAREK_SECOND_LET_GO_MOVE 0x15
#define GAREK_THIRD_PICK_MOVE 0x12
#define GAREK_THIRD_HUNG_MOVE 0x13
#define GAREK_THIRD_LET_GO_MOVE 0x16
#define ARSKL_PICK_MOVE 1
#define ARSKL_HUNG_MOVE 2
#define ARSKL_LET_GO_MOVE 3
#define ARMA1_PICK_MOVE 1
#define ARMA1_HUNG_MOVE 2
#define ARMA1_FALLBACK_MOVE 3
#define ARMA1_FALLBACK_HUNG_MOVE 6

char object_pick_for_sa_th(unsigned char *picked);
char object_pick_for_ab_th(unsigned char *picked);

#define HANG_ITEM_MOVE 2
#define HANG_ITEM_SIDE 1

// create an item of the requested kind at unit's position and assign it to
// owner. return the item's unit index or UNITS on failure
//
// @hack link: __forceinline preserves the layout of object_hang_on_new_item,
// which inlines this helper, and its caller motion_commands_run in
// motion/commands.cpp
static __forceinline unsigned char hang_item_make(ItemPlacement *placement,
                                                  Unit *unit,
                                                  unsigned short item,
                                                  unsigned char owner)
{
    item_placement_reset(placement);
    vector_copy(&placement->position, &unit->positions[0]);
    matrix_copy_inline(&placement->matrix, &unit->matrices[0]);
    placement->item = item;
    placement->move = HANG_ITEM_MOVE;
    placement->side = HANG_ITEM_SIDE;
    placement->owner = owner;
    return item_placement_bring(placement);
}

// object_pick_for_ functions write the unit index to *picked and return
// Unit.number or -1. numbers at or above 0x80 also return negative and count as
// failure
//
// skip SOBJ_CH_POLE2 and SOBJ_PY_ARMA1 pending their attached moves. skip
// SOBJ_HE_ARSKL pending ARSKL_LET_GO_MOVE

// pick for an ITEM_AR_TH: one at random of the four kinds below in their
// _PICK_MOVEs. with none, pick the SOBJ_CH_POLE2 in POLE2_FALLBACK_MOVE
// farthest in angle from the camera's line of sight
char object_pick_for_ar_th(unsigned char *picked)
{
    char number;
    unsigned char indices[OBJECTS];
    unsigned char numbers[OBJECTS];
    int count = 0;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        ObjectState *state = &object_states[unit->record];
        if (unit->family == UNIT_OBJECT) {
            if (unit->kind == SOBJ_CH_BENCH && unit->move == BENCH_PICK_MOVE) {
                indices[count] = i;
                numbers[count] = unit->number;
                count++;
            } else if (unit->kind == SOBJ_CH_POLE2 &&
                       unit->move == POLE2_PICK_MOVE &&
                       state->next_move != POLE2_HUNG_MOVE) {
                indices[count] = i;
                numbers[count] = unit->number;
                count++;
            } else if (unit->kind == SOBJ_CH_GAREK &&
                       (unit->move == GAREK_FIRST_PICK_MOVE ||
                        unit->move == GAREK_SECOND_PICK_MOVE ||
                        unit->move == GAREK_THIRD_PICK_MOVE)) {
                indices[count] = i;
                numbers[count] = unit->number;
                count++;
            } else if (unit->kind == SOBJ_HE_ARSKL &&
                       unit->move == ARSKL_PICK_MOVE &&
                       state->next_move != ARSKL_LET_GO_MOVE) {
                indices[count] = i;
                numbers[count] = unit->number;
                count++;
            }
        }
    }
    if (!count) {
        unit = units;
        for (unsigned int i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_CH_POLE2 &&
                unit->move == POLE2_FALLBACK_MOVE &&
                object_states[unit->record].next_move !=
                    POLE2_FALLBACK_HUNG_MOVE) {
                indices[count] = i;
                numbers[count] = unit->number;
                count++;
            }
        }
        if (!count) {
            number = -1;
        } else {
            int furthest = 0;
            Vector sight;
            vector_subtract(&sight, &camera.target, &camera.position);
            // @hack type: i is unsigned and the loop casts count, though an int
            // i needs no cast
            for (unsigned int i = 0; i < (unsigned int)count; i++) {
                unsigned char index = indices[i];
                Vector to;
                vector_subtract(&to, &units[index].positions[0],
                                &camera.position);
                int angle = vector_angle_units(&sight, &to);
                // @bug uninitialized: zero-angle candidates are skipped. if all
                // candidates lie straight ahead, object_hang_on_new_item can
                // proceed without a value for number or *picked
                if (angle > furthest) {
                    furthest = angle;
                    number = numbers[i];
                    *picked = index;
                }
            }
        }
    } else {
        int at = rand() % count;
        number = numbers[at];
        *picked = indices[at];
    }
    return number;
}

void object_hang_on_new_item(unsigned char how, unsigned char owner)
{
    // @hack link: matrix_base_get is called through the local pointer get_base.
    // with a direct call, the link would inline it here, but the game calls it
    void (*get_base)(Matrix *) = matrix_base_get;
    unsigned char picked;
    unsigned char made;
    ObjectPlacement restart;
    ItemPlacement placement;
    switch (how) {
    case OBJECT_HANG_ON_AR_TH: {
        char number = object_pick_for_ar_th(&picked);
        if (number < 0) {
            return;
        }
        Unit *unit = &units[picked];
        made = hang_item_make(&placement, unit, ITEM_AR_TH, owner);
        if (made == UNITS) {
            return;
        }
        // @hack spelling: each case stores its constant in restart.kind, though
        // one store of unit->kind before the switch gives the same value
        switch (unit->kind) {
        case SOBJ_CH_BENCH:
            restart.kind = SOBJ_CH_BENCH;
            restart.move = BENCH_HUNG_MOVE;
            break;
        case SOBJ_CH_POLE2:
            restart.kind = SOBJ_CH_POLE2;
            if (unit->move == POLE2_PICK_MOVE) {
                restart.move = POLE2_HUNG_MOVE;
            } else if (unit->move == POLE2_FALLBACK_MOVE) {
                restart.move = POLE2_FALLBACK_HUNG_MOVE;
            }
            break;
        case SOBJ_CH_GAREK:
            restart.kind = SOBJ_CH_GAREK;
            if (unit->move == GAREK_FIRST_PICK_MOVE) {
                restart.move = GAREK_FIRST_HUNG_MOVE;
            } else if (unit->move == GAREK_SECOND_PICK_MOVE) {
                restart.move = GAREK_SECOND_HUNG_MOVE;
            } else {
                restart.move = GAREK_THIRD_HUNG_MOVE;
            }
            break;
        case SOBJ_HE_ARSKL:
            restart.kind = SOBJ_HE_ARSKL;
            restart.move = ARSKL_HUNG_MOVE;
            break;
        }
        restart.number = number;
        break;
    }
    case OBJECT_HANG_ON_SA_TH: {
        if (object_pick_for_sa_th(&picked) < 0) {
            return;
        }
        Unit *unit = &units[picked];
        made = hang_item_make(&placement, unit, ITEM_SA_TH, owner);
        if (made == UNITS) {
            return;
        }
        restart.kind = unit->kind;
        // @hack spelling: restart.number is stored from the local number before
        // each break, though one store of unit->number before the test would
        // cover them all
        unsigned char number = unit->number;
        if (unit->move == ARMA1_PICK_MOVE) {
            restart.number = number;
            restart.move = ARMA1_HUNG_MOVE;
            break;
        }
        restart.number = number;
        if (unit->move == ARMA1_FALLBACK_MOVE) {
            restart.move = ARMA1_FALLBACK_HUNG_MOVE;
        }
        break;
    }
    case OBJECT_HANG_ON_AB_TH: {
        if (object_pick_for_ab_th(&picked) < 0) {
            return;
        }
        Unit *unit = &units[picked];
        made = hang_item_make(&placement, unit, ITEM_AB_TH, owner);
        if (made == UNITS) {
            return;
        }
        restart.kind = unit->kind;
        restart.move = ARSKL_HUNG_MOVE;
        restart.number = unit->number;
        // @hack spelling: the restart and the hang are written again here,
        // though a break would reach the ones after the switch
        object_move_restart(&restart);
        {
            ObjectPlacement hang;
            floats4_clear(hang.position_floats);
            get_base(&hang.matrix);
            hang.unit = picked;
            hang.part = 0;
            hang.carrier = made;
            hang.kind = 1;
            object_attach(&hang);
        }
        return;
    }
    default:
        return;
    }

    object_move_restart(&restart);
    {
        ObjectPlacement hang;
        floats4_clear(hang.position_floats);
        get_base(&hang.matrix);
        // @hack spelling: fill hang out of declaration order, assigning unit,
        // part, carrier and kind in that order
        hang.unit = picked;
        hang.part = 0;
        hang.carrier = made;
        // @hack redundant: a kind object_attach never reads
        hang.kind = 1;
        object_attach(&hang);
    }
}

void object_let_go(unsigned char how, unsigned char carrier)
{
    ObjectPlacement placement;
    unsigned char i;
    Unit *unit;
    switch (how) {
    case OBJECT_LET_GO_BY_KIND:
        unit = units;
        for (i = 0;; i++, unit++) {
            if (i >= UNITS) {
                return;
            }
            if (unit->family == UNIT_OBJECT && unit->carrier == carrier) {
                break;
            }
        }
        {
            unsigned short kind = unit->kind;
            // @hack spelling: every case sets placement.kind and
            // placement.number, though one pair of stores before the switch
            // would cover all cases
            switch (kind) {
            case SOBJ_CH_BENCH:
                placement.kind = SOBJ_CH_BENCH;
                placement.number = unit->number;
                placement.move = BENCH_LET_GO_MOVE;
                object_move_restart(&placement);
                break;
            case SOBJ_CH_POLE2:
                placement.kind = SOBJ_CH_POLE2;
                placement.number = unit->number;
                placement.move = POLE2_LET_GO_MOVE;
                object_move_restart(&placement);
                break;
            case SOBJ_CH_GAREK:
                placement.kind = SOBJ_CH_GAREK;
                placement.number = unit->number;
                if (unit->move == GAREK_FIRST_HUNG_MOVE) {
                    placement.move = GAREK_FIRST_LET_GO_MOVE;
                } else if (unit->move == GAREK_SECOND_HUNG_MOVE) {
                    placement.move = GAREK_SECOND_LET_GO_MOVE;
                } else {
                    placement.move = GAREK_THIRD_LET_GO_MOVE;
                }
                object_move_restart(&placement);
                break;
            case SOBJ_HE_ARSKL:
                placement.kind = kind;
                placement.number = unit->number;
                placement.move = ARSKL_LET_GO_MOVE;
                object_move_restart(&placement);
                break;
            }
        }
        // @hack spelling: each case zeroes the position and calls
        // matrix_base_get. both operations could follow the switch on how
        placement.position_floats[3] = 0.0F;
        placement.position_floats[2] = 0.0F;
        placement.position_floats[1] = 0.0F;
        placement.position_floats[0] = 0.0F;
        matrix_base_get(&placement.matrix);
        break;
    case OBJECT_LET_GO_KHORM_MOVE_2:
        unit = units;
        for (i = 0;; i++, unit++) {
            if (i >= UNITS) {
                return;
            }
            if (unit->family == UNIT_OBJECT && unit->carrier == carrier &&
                unit->kind == SOBJ_TM_KHORM) {
                break;
            }
        }
        placement.kind = SOBJ_TM_KHORM;
        placement.number = unit->number;
        placement.move = 2;
        object_move_restart(&placement);
        placement.position_floats[3] = 0.0F;
        placement.position_floats[2] = 0.0F;
        placement.position_floats[1] = 0.0F;
        placement.position_floats[0] = 0.0F;
        matrix_base_get(&placement.matrix);
        break;
    case OBJECT_LET_GO_KHORM_MOVE_8:
        unit = units;
        for (i = 0;; i++, unit++) {
            if (i >= UNITS) {
                return;
            }
            if (unit->family == UNIT_OBJECT && unit->carrier == carrier &&
                unit->kind == SOBJ_TM_KHORM) {
                break;
            }
        }
        placement.kind = SOBJ_TM_KHORM;
        placement.number = unit->number;
        placement.move = 8;
        object_move_restart(&placement);
        placement.position_floats[3] = 0.0F;
        placement.position_floats[2] = 0.0F;
        placement.position_floats[1] = 0.0F;
        placement.position_floats[0] = 0.0F;
        matrix_base_get(&placement.matrix);
        break;
    case OBJECT_LET_GO_MOVE_4:
        unit = units;
        for (i = 0;; i++, unit++) {
            if (i >= UNITS) {
                return;
            }
            if (unit->family == UNIT_OBJECT && unit->carrier == carrier) {
                break;
            }
        }
        placement.kind = unit->kind;
        placement.number = unit->number;
        placement.move = 4;
        object_move_restart(&placement);
        placement.position_floats[3] = 0.0F;
        placement.position_floats[2] = 0.0F;
        placement.position_floats[1] = 0.0F;
        placement.position_floats[0] = 0.0F;
        matrix_base_get(&placement.matrix);
        break;
    case OBJECT_LET_GO_MOVE_3:
        unit = units;
        for (i = 0;; i++, unit++) {
            if (i >= UNITS) {
                return;
            }
            if (unit->family == UNIT_OBJECT && unit->carrier == carrier) {
                break;
            }
        }
        placement.kind = unit->kind;
        placement.number = unit->number;
        placement.move = 3;
        object_move_restart(&placement);
        placement.position_floats[3] = 0.0F;
        placement.position_floats[2] = 0.0F;
        placement.position_floats[1] = 0.0F;
        placement.position_floats[0] = 0.0F;
        matrix_base_get(&placement.matrix);
        break;
    default:
        return;
    }
    // @hack redundant: a kind object_attach never reads
    placement.kind = 0;
    placement.unit = i;
    placement.carrier = UNIT_NONE;
    placement.part = UNIT_WHOLE;
    object_attach(&placement);
}

void object_attach_doors_and_mirror(unsigned char index)
{
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT &&
            (unit->kind == SOBJ_PY_DR001 || unit->kind == SOBJ_PY_DREXT ||
             unit->kind == SOBJ_PY_DRENT || unit->kind == SOBJ_PY_MIROR) &&
            unit->stage == STG_PYRMD_01) {
            ObjectPlacement hang;
            // @hack redundant: a kind object_attach never reads
            hang.kind = 1;
            hang.unit = i;
            hang.carrier = index;
            // @bug logic: the offset uses the carrier's origin. attachment
            // applies it relative to part 0, so a translated or rotated part
            // can move the object on attachment
            hang.part = 0;
            matrix_stack_push();
            {
                Unit *carrier = &units[hang.carrier];
                Unit *hung = &units[hang.unit];
                __declspec(align(16)) Matrix current_copy;
                matrix_base_get(&hang.matrix);
                matrix_load_inverse(&carrier->matrices[0]);
                matrix_current_get(&current_copy);
                matrix_load(&hung->matrices[0]);
                // @bug logic: this forms the inverse carrier turn times the
                // object turn, but object_place_on_carrier needs the object
                // turn times the inverse carrier turn. an object turns as it
                // hangs if its turn and the carrier turn don't commute
                matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                         current_copy.m);
                matrix_copy_rotation(hang.matrix.m, matrix_current.m);
                matrix_load_at(&carrier->matrices[0], carrier->position);
                matrix_current_get(&current_copy);
                matrix_load_inverse(&current_copy);
                matrix_current_transform_point(hang.position_floats,
                                               hung->position);
            }
            matrix_pop(1);
            object_attach(&hang);
        }
    }
}

void object_attach_switch(unsigned char index)
{
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_TM_ELVSW) {
            ObjectPlacement hang;
            // @hack redundant: a kind object_attach never reads
            hang.kind = 1;
            hang.unit = i;
            hang.carrier = index;
            // @bug logic: as in object_attach_doors_and_mirror, the object
            // hangs from part 0 by a place found in the carrier's own space
            hang.part = 0;
            matrix_stack_push();
            Unit *carrier = &units[hang.carrier];
            Unit *hung = &units[hang.unit];
            matrix_base_get(&hang.matrix);
            matrix_load_inverse(&carrier->matrices[0]);
            {
                __declspec(align(16)) Matrix inverse;
                matrix_current_get(&inverse);
                matrix_load(&hung->matrices[0]);
                // @bug logic: as in object_attach_doors_and_mirror, the
                // product is the wrong way round for object_place_on_carrier
                matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                         inverse.m);
            }
            matrix_copy_rotation(hang.matrix.m, matrix_current.m);
            matrix_load_at(&carrier->matrices[0], carrier->position);
            {
                __declspec(align(16)) Matrix placed;
                matrix_current_get(&placed);
                matrix_load_inverse(&placed);
            }
            matrix_current_transform_point(hang.position_floats,
                                           hung->position);
            matrix_pop(1);
            object_attach(&hang);
            return;
        }
    }
}

int object_is_look_target(int index)
{
    Unit *unit = &units[index];
    int answer = 0;
    if (unit->family == UNIT_OBJECT) {
        ObjectRulesHead *rules = object_states[unit->record].rules;
        if (rules) {
            object_rules_answer(RULE_LOOK_TARGET, &answer, rules, unit);
        }
    }
    return answer;
}

int object_is_touch_preferred(int index)
{
    Unit *unit = &units[index];
    int answer = 0;
    if (unit->family == UNIT_OBJECT) {
        ObjectRulesHead *rules = object_states[unit->record].rules;
        if (rules) {
            object_rules_answer(RULE_TOUCH_PREFERRED, &answer, rules, unit);
        }
    }
    return answer;
}

int object_hit_mode(int index)
{
    Unit *unit = &units[index];
    int mode = -1;
    if (unit->family == UNIT_OBJECT) {
        for (ObjectCommand *command = object_states[unit->record].transitions;
             command->op != TRANSITIONS_END; command++) {
            switch (command->op) {
            case TRANSITION_ON_HIT:
                mode = command->words[0];
                break;
            case TRANSITION_ON_DOWNWARD_STRIKE:
                mode = TRANSITION_HIT_STRIKE;
                break;
            }
        }
    }
    return mode;
}

#define PYRMD_DEBRIS_MOVE 9

int object_features_have_debris_without_clear(int index)
{
    Unit *unit = &units[index];
    int found = 0;
    if (unit->family == UNIT_OBJECT) {
        int *features = object_states[unit->record].features;
        if (features[0] == FEATURES_LIST) {
            char *section = model_file_section_1(unit->file);
            int *feature;
            if (section) {
                feature = (int *)(section + features[1]);
            } else {
                feature = WORD_AS_POINTER(int *, features[1]);
            }
            for (; *feature != COMMANDS_END; feature += FEATURE_WORDS) {
                // @hack spelling: a switch on *feature leaves the loop with
                // goto done at FEATURE_DEBRIS_CLEAR, though an if chain could
                // break the loop there
                switch (*feature) {
                case FEATURE_DEBRIS_CLEAR:
                    found = 0;
                    goto done;
                case FEATURE_DEBRIS:
                    found = 1;
                    break;
                }
            }
        }
    done:
        if (unit->kind == SOBJ_PY_PYRMD && found &&
            unit->move != PYRMD_DEBRIS_MOVE) {
            found = 0;
        }
    }
    return found;
}

ObjectPoint *object_point_take_for_key(ObjectState *state, unsigned char key)
{
    ObjectPoint *result = 0;
    ObjectPoint *point = object_points;
    for (ObjectPoint *kept = state->points; kept; kept = kept->next) {
        if (key == kept->key) {
            return kept;
        }
    }
    for (unsigned int i = 0; i < OBJECT_POINTS; i++, point++) {
        if (!point->used) {
            if (!state->points) {
                state->points = point;
                point->next = 0;
                point->index = i;
                point->used = 1;
                point->key = key;
                result = point;
            } else {
                ObjectPoint *last = state->points;
                while (last->next) {
                    last = last->next;
                }
                // @bug logic: the new point gets no key or used flag. this
                // returns null, and a later miss can reuse the same point and
                // link it to itself. object_state_step then loops forever
                last->next = point;
            }
            break;
        }
    }
    return result;
}

int object_receives_shadows(int index)
{
    Unit *unit = &units[index];
    int answer = 1;
    if (unit->family == UNIT_OBJECT) {
        ObjectRulesHead *rules = object_states[unit->record].rules;
        if (rules) {
            object_rules_answer(RULE_RECEIVES_NO_SHADOWS, &answer, rules, unit);
        }
    }
    return answer;
}

void item_request_on_hit(int index)
{
    unsigned short kind = units[index].kind;
    if (kind == ITEM_ARW02) {
        item_unit_request_for_mode(index, ITEM_REQUEST_MODE_GONE);
        return;
    }
    int mode = ITEM_REQUEST_MODE_MOVE_2;
    if (kind != ITEM_ARW03) {
        mode = ITEM_REQUEST_MODE_NONE;
    }
    item_unit_request_for_mode(index, mode);
}

// pick for an ITEM_SA_TH: a SOBJ_PY_ARMA1, as object_pick_for_ar_th picks
char object_pick_for_sa_th(unsigned char *picked)
{
    char number;
    unsigned char indices[OBJECTS];
    unsigned char numbers[OBJECTS];
    int count = 0;
    unsigned int i;
    Unit *unit = units;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_PY_ARMA1 &&
            unit->move == ARMA1_PICK_MOVE &&
            object_states[unit->record].next_move != ARMA1_HUNG_MOVE) {
            indices[count] = i;
            numbers[count] = unit->number;
            count++;
        }
    }
    if (!count) {
        unit = units;
        for (i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_PY_ARMA1 &&
                unit->move == ARMA1_FALLBACK_MOVE &&
                object_states[unit->record].next_move !=
                    ARMA1_FALLBACK_HUNG_MOVE) {
                indices[count] = i;
                numbers[count] = unit->number;
                count++;
            }
        }
        if (!count) {
            number = -1;
        } else {
            int furthest = 0;
            Vector sight;
            vector_subtract(&sight, &camera.target, &camera.position);
            // @hack type: i is unsigned and the loop casts count, though an int
            // i needs no cast
            for (i = 0; i < (unsigned int)count; i++) {
                unsigned char index = indices[i];
                Vector to;
                vector_subtract(&to, &units[index].positions[0],
                                &camera.position);
                int angle = vector_angle_units(&sight, &to);
                // @bug uninitialized: as in object_pick_for_ar_th, where
                // every angle is 0, neither number nor *picked is set before
                // the return
                if (angle > furthest) {
                    furthest = angle;
                    number = numbers[i];
                    *picked = index;
                }
            }
        }
    } else {
        int at = rand() % count;
        number = numbers[at];
        *picked = indices[at];
    }
    return number;
}

// pick for an ITEM_AB_TH: the SOBJ_HE_ARSKL in ARSKL_PICK_MOVE farthest in
// angle from the camera's line of sight
char object_pick_for_ab_th(unsigned char *picked)
{
    char number;
    unsigned char indices[OBJECTS];
    unsigned char numbers[OBJECTS];
    unsigned int count = 0;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_HE_ARSKL &&
            unit->move == ARSKL_PICK_MOVE &&
            object_states[unit->record].next_move != ARSKL_LET_GO_MOVE) {
            indices[count] = i;
            numbers[count] = unit->number;
            count++;
        }
    }
    if (count == 0) {
        number = -1;
    } else {
        Vector sight;
        vector_subtract(&sight, &camera.target, &camera.position);
        int furthest = 0;
        for (unsigned int i = 0; i < count; i++) {
            unsigned char index = indices[i];
            Vector to;
            vector_subtract(&to, &units[index].positions[0], &camera.position);
            int angle = vector_angle_units(&sight, &to);
            // @bug uninitialized: as in object_pick_for_ar_th, where every
            // angle is 0, neither number nor *picked is set before the
            // return
            if (angle > furthest) {
                furthest = angle;
                number = numbers[i];
                *picked = index;
            }
        }
    }
    return number;
}
