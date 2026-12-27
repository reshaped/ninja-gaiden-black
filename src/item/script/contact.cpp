#include <stdlib.h>
#include "character/info.h"
#include "character/query.h"
#include "collision/mesh.h"
#include "contact/contact.h"
#include "item/current.h"
#include "item/rule.h"
#include "item/script/contact.h"
#include "item/script/script.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "unit/unit.h"

// a deflection takes this share of the turn and the tilt toward the surface
#define DEFLECT_SHARE 0.05F
// multiply the larger deflection component by this factor for its angular rate.
// a tie selects turn
#define DEFLECT_RATE_SHARES 3.0F
// exclusive swing limit in half-degrees
#define DEFLECT_SWING_HALVES 20

// in degrees
static inline float deflect_swing(void)
{
    float swing = rand() % DEFLECT_SWING_HALVES * 0.5F;
    if (rand() & 1) {
        swing = -swing;
    }
    return swing;
}

void item_state_take_nearest_part(int contact, const Vector *point, int other)
{
    unsigned char part = item_current_unit->contacts[0].points[contact].part;
    if (units[other].part_used[part]) {
        item_current_state->hang_part = part;
        return;
    }
    float distances[UNIT_PARTS];
    int order[UNIT_PARTS];
    for (int i = 0; i < UNIT_PARTS; i++) {
        distances[i] = ITEM_PART_FAR;
        order[i] = i;
    }
    Unit *unit = &units[other];
    matrix_stack_push();
    for (int i = 0; i < UNIT_PARTS; i++) {
        if (unit->part_used[i]) {
            matrix_load_at(&unit->matrices[0], unit->position);
            matrix_product(&matrix_current,
                           &unit->matrices[UNIT_OWN_MATRICES + i],
                           &matrix_current);
            Vector position;
            position.x = matrix_current.m[12];
            position.y = matrix_current.m[13];
            position.z = matrix_current.m[14];
            distances[i] = vector_distance_inline(&position, point);
        }
    }
    matrix_stack_pop();
    // exchange sort. the code reads only the nearest result, which is part 0 if
    // no part was measured
    for (int i = 0; i < UNIT_PARTS; i++) {
        int j = i + 1;
        if (j < UNIT_PARTS) {
            do {
                if (distances[i] > distances[j]) {
                    float distance = distances[i];
                    int index = order[i];
                    distances[i] = distances[j];
                    distances[j] = distance;
                    order[i] = order[j];
                    order[j] = index;
                }
                j++;
            } while (j < UNIT_PARTS);
        }
    }
    item_current_state->hang_part = order[0];
}

int item_target_answer(unsigned char index)
{
    int answer = ITEM_ANSWER_NONE;
    if (item_current_state->category == ITEM_CATEGORY_PART_ATTACH ||
        item_current_state->category == ITEM_CATEGORY_ARW ||
        item_current_state->category == ITEM_CATEGORY_SINGLE_ATTACH) {
        if (character_infos[units[index].record].invulnerable) {
            return ITEM_ANSWER_NOT_STRUCK;
        }
        switch (unit_item_answer(&units[index], item_current_unit)) {
        case ITEM_ANSWER_ATTACH_1:
            answer = ITEM_ANSWER_ATTACH_1;
            break;
        case ITEM_ANSWER_ATTACH_2:
            answer = ITEM_ANSWER_ATTACH_2;
            break;
        case ITEM_ANSWER_NOT_STRUCK:
            answer = ITEM_ANSWER_NOT_STRUCK;
            break;
        case ITEM_ANSWER_ATTACH_7:
            answer = ITEM_ANSWER_ATTACH_7;
            break;
        }
        if (item_current_state->category == ITEM_CATEGORY_SINGLE_ATTACH &&
            answer == ITEM_ANSWER_ATTACH_2) {
            return ITEM_ANSWER_ATTACH_1;
        }
    }
    return answer;
}

int item_command_target_contact_unit(ItemTargetUnitCommand **at)
{
    ItemTargetUnitCommand *command = *at;
    if (!item_current_state->move_requested) {
        UnitContacts *contacts = &item_current_unit->contacts[0];
        int target_kind;
        unsigned short unit_kind;
        if (command->mode == ITEM_FIND_KIND) {
            target_kind = command->target_kind;
            unit_kind = command->unit_kind;
        } else if (command->mode == ITEM_FIND_PLAYER_ITEM) {
            target_kind = ITEM_TARGET_ITEM;
            unit_kind = character_infos[units[0].record].slot_items[0];
        }
        // @bug uninitialized: a mode past ITEM_FIND_PLAYER_ITEM searches for a
        // target_kind and a unit_kind that nothing set
        int count;
        if (target_kind == ITEM_TARGET_UNIT_POINT) {
            count = CONTACT_POINTS;
        } else {
            count = CONTACT_PAIRS;
        }
        // @hack redundant: surface's first value, which nothing reads
        unsigned char surface = ITEM_SURFACES;
        int i = 0;
        if (i < count) {
            do {
                if (!item_contact_is_target(contacts, i, target_kind)) {
                    continue;
                }
                int unit;
                if (target_kind == ITEM_TARGET_UNIT_POINT) {
                    unit = contacts->points[i].other;
                    surface = SURFACE_MESH_KIND_OF(contacts->points[i].surface);
                } else {
                    // @bug logic: ITEM_TARGET_STAGE_POINT matches points[i] but
                    // reads the unit from pairs[i]. that pair may be unused
                    unit = contacts->pairs[i].other;
                }
                if (unit_kind == units[unit].kind &&
                    (command->needs_subclass == ITEM_TARGET_ANY_SUBCLASS ||
                     (command->needs_subclass == ITEM_TARGET_NONZERO_SUBCLASS &&
                      units[unit].move_subclass))) {
                    item_unit_request(item_current_index, command->move);
                    item_current_state->target_kind = target_kind;
                    item_current_state->target_index = unit;
                    if (target_kind == ITEM_TARGET_UNIT_POINT) {
                        item_current_state->target_surface = surface;
                    } else {
                        item_current_state->target_surface =
                            ITEM_TARGET_SURFACE_UNIT;
                    }
                    break;
                }
            } while (count > ++i);
        }
    }
    *at = command + 1;
    return 1;
}

void item_unit_deflect(int index, int kind)
{
    Vector reverse;
    float tilt;
    float turn;
    Unit *unit = item_current_unit;
    if (unit->carrier == UNIT_NONE) {
        if (kind != ITEM_TARGET_STAGE_POINT) {
            return;
        }
    }
    if (kind == ITEM_TARGET_STAGE_POINT) {
        reverse.x = -unit->contacts[0].points[index].normal.x;
        reverse.y = -unit->contacts[0].points[index].normal.y;
        reverse.z = -unit->contacts[0].points[index].normal.z;
    } else {
        reverse.x = -unit->contacts[0].pairs[index].direction.x;
        reverse.y = -unit->contacts[0].pairs[index].direction.y;
        reverse.z = -unit->contacts[0].pairs[index].direction.z;
    }
    reverse.w = 1.0F;
    ItemState *state = item_current_state;
    matrix_turn_and_tilt(&tilt, &turn, &state->velocity, &reverse,
                         &unit->matrices[0]);
    state->turn_rate_x = 0.0F;
    state->turn_rate_y = 0.0F;
    matrix_push_base();
    float turn_by = turn * DEFLECT_SHARE;
    float turn_swing = deflect_swing();
    float tilt_by = tilt * DEFLECT_SHARE;
    float tilt_swing = deflect_swing();
    if (kind == ITEM_TARGET_STAGE_POINT) {
        unit = item_current_unit;
        matrix_copy_rotation(matrix_current.m, unit->matrices[0].m);
        matrix_rotate_y_radians(turn_by);
        matrix_rotate_y_radians(DEGREES_RADIANS(turn_swing));
        matrix_rotate_x_radians(tilt_by);
        matrix_rotate_x_radians(DEGREES_RADIANS(tilt_swing));
        matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
        state = item_current_state;
        state->degrees_y += degrees_from_radians(turn_by);
        degrees_wrap(&state->degrees_y);
        state->degrees_x += degrees_from_radians(tilt_by);
        degrees_wrap(&state->degrees_x);
    } else {
        __declspec(align(16)) Matrix rotation;
        int angles[3];
        state = item_current_state;
        matrix_rotate_z_radians(DEGREES_RADIANS(state->hang_degrees[2]));
        matrix_rotate_y_radians(DEGREES_RADIANS(state->hang_degrees[1]));
        matrix_rotate_x_radians(DEGREES_RADIANS(state->hang_degrees[0]));
        matrix_rotate_y_radians(turn_by);
        matrix_rotate_y_radians(DEGREES_RADIANS(turn_swing));
        matrix_rotate_x_radians(tilt_by);
        matrix_rotate_x_radians(DEGREES_RADIANS(tilt_swing));
        matrix_copy_rotation(rotation.m, matrix_current.m);
        matrix_angle_units_xyz(angles, &rotation);
        // @hack type: narrow each angle from int to short
        state->hang_degrees[0] = (short)angles[0] * (TURN_DEGREES / ANGLE_TURN);
        state->hang_degrees[1] = (short)angles[1] * (TURN_DEGREES / ANGLE_TURN);
        state->hang_degrees[2] = (short)angles[2] * (TURN_DEGREES / ANGLE_TURN);
        unit = item_current_unit;
        item_unit_place_on_carrier(&units[unit->carrier], unit, state);
    }
    matrix_pop(1);
    float tilt_size = ABS(tilt);
    float turn_size = ABS(turn);
    if (turn_size >= tilt_size) {
        state->turn_rate_y = turn_by * DEFLECT_RATE_SHARES;
    } else {
        state->turn_rate_x = tilt_by * DEFLECT_RATE_SHARES;
    }
}
