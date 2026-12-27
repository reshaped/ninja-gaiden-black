#include <stdlib.h>
#include "character/info.h"
#include "contact/contact.h"
#include "effect/afterimage.h"
#include "item/current.h"
#include "item/hand.h"
#include "item/script/hang.h"
#include "item/script/move.h"
#include "item/script/script.h"
#include "item/script/show.h"
#include "item/script/turn.h"
#include "item/script/velocity.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "save/watched_totals.h"
#include "unit/unit.h"

static inline bool item_current_unit_in_use(void)
{
    return item_current_unit->family != UNIT_NO_FAMILY;
}

#define SPREAD_TENTHS_PER_DEGREE 10.0F
#define SPREAD_AHEAD 50.0F // how far off the target is put

void item_command_spread(ItemSpreadCommand **at)
{
    Vector direction;
    __declspec(align(16)) Matrix turn;
    ItemSpreadCommand *command = *at;
    if (item_current_unit_in_use()) {
        vector_copy3(&direction, &item_current_state->velocity);
        direction.w = 1.0F;
        if (command->mode != ITEM_SPREAD_ALONG) {
            direction.x = -direction.x;
            direction.y = -direction.y;
            direction.z = -direction.z;
        }
        matrix_rotation_toward(&turn, &direction);
        matrix_stack_push();
        matrix_load(&turn);
        item_current_unit->positions[0].w = 1.0F;
        matrix_current.m[12] = item_current_unit->position[0];
        matrix_current.m[13] = item_current_unit->position[1];
        matrix_current.m[14] = item_current_unit->position[2];
        int low = (int)(command->from * SPREAD_TENTHS_PER_DEGREE);
        int span =
            (int)((command->to - command->from) * SPREAD_TENTHS_PER_DEGREE);
        if (span > 0) {
            float about_y =
                (rand() % span + low) * (1.0F / SPREAD_TENTHS_PER_DEGREE);
            if (rand() & 1) {
                about_y = -about_y;
            }
            matrix_rotate_y_radians(DEGREES_RADIANS(about_y));
            unsigned short mode = command->mode;
            float about_x =
                (rand() % span + low) * (1.0F / SPREAD_TENTHS_PER_DEGREE);
            if ((rand() & 1) || mode == ITEM_SPREAD_AWAY_X_NEGATED) {
                about_x = -about_x;
            }
            matrix_rotate_x_radians(DEGREES_RADIANS(about_x));
        }
        ItemState *state = item_current_state;
        Unit *unit = item_current_unit;
        matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
        vector_set(&direction, 0.0F, 0.0F, SPREAD_AHEAD, 1.0F);
        matrix_translate(&direction.x);
        floats3_copy(&state->target.x, &matrix_current.m[12]);
        direction_between_inline(&direction, &state->target,
                                 &unit->positions[0]);
        state->snap = 0;
        vector_scale(&direction, &direction, state->speed / command->steps);
        vector_copy3(&state->velocity, &direction);
        matrix_pop(1);
    }
    *at = command + 1;
}

void item_command_spin_first_part(ItemPartSpinCommand **at)
{
    ItemPartSpinCommand *command = *at;
    matrix_push_base();
    ItemState *state = item_current_state;
    Unit *unit = item_current_unit;
    matrix_load_at(&state->parts[0].matrix, unit->position);
    matrix_rotate_y(angle_from_degrees_by_reciprocal(state->part_degrees[0]));
    matrix_rotate_x(angle_from_degrees_by_reciprocal(state->part_degrees[1]));
    matrix_rotate_z(angle_from_degrees_by_reciprocal(state->part_degrees[2]));
    matrix_copy_rotation(state->parts[0].matrix.m, matrix_current.m);
    unit->matrices[UNIT_OWN_MATRICES] = state->parts[0].matrix;
    matrix_pop(1);
    for (int i = 0; i < 3; i++) {
        float next = state->part_degrees[i] + state->part_rates[i];
        if (state->part_rates[i] < 0.0F) {
            if (next < state->part_degrees_least) {
                next = state->part_degrees_least;
            }
        } else if (next > state->part_degrees_most) {
            next = state->part_degrees_most;
        }
        state->part_degrees[i] = next;
    }
    *at = command + 1;
}

void item_command_set_part_spin(ItemPartSpinSetCommand **at)
{
    ItemPartSpinSetCommand *command = *at;
    if (command->degrees[0] < TURN_DEGREES) {
        item_current_state->part_degrees[0] = command->degrees[0];
    }
    if (command->degrees[1] < TURN_DEGREES) {
        item_current_state->part_degrees[1] = command->degrees[1];
    }
    if (command->degrees[2] < TURN_DEGREES) {
        item_current_state->part_degrees[2] = command->degrees[2];
    }
    item_current_state->part_rates[0] = command->rates[0];
    item_current_state->part_rates[1] = command->rates[1];
    item_current_state->part_rates[2] = command->rates[2];
    item_current_state->part_degrees_most = command->degrees_most;
    item_current_state->part_degrees_least = command->degrees_least;
    *at = command + 1;
}

void item_command_afterimage(ItemAfterimageCommand **at)
{
    ItemAfterimageCommand *command = *at;
    if (command->command == AFTERIMAGE_POSED_START) {
        afterimage_command(item_current_index, AFTERIMAGE_POSED_START,
                           command->value, command->a, command->b);
    } else {
        afterimage_command(item_current_index, AFTERIMAGE_POSED_FADE,
                           command->value, command->a, command->b);
    }
    *at = command + 1;
}

// for a short bounce, scale random_degrees by step length / short_step. at or
// below this length, use the full angle range
#define BOUNCE_SHORTEST 0.01F

void item_command_bounce(ItemBounceCommand **at)
{
    ItemBounceCommand *command = *at;
    UnitContacts *contacts = &item_current_unit->contacts[0];
    Vector *point;
    int i;
    for (i = 0; i < CONTACT_POINTS; i++) {
        if (item_contact_is_target(contacts, i, ITEM_TARGET_STAGE_POINT)) {
            point = &contacts->points[i].point;
            // @hack redundant: both hit paths reload the same contacts pointer
            contacts = &item_current_unit->contacts[0];
            goto found;
        }
    }
    for (i = 0; i < CONTACT_POINTS; i++) {
        if (item_contact_is_target(contacts, i, ITEM_TARGET_UNIT_POINT)) {
            point = &contacts->points[i].point;
            contacts = &item_current_unit->contacts[0];
            goto found;
        }
    }
    goto next;
found:
    Vector from;
    // the three reorderings together copy *point
    vector_set_xyz(&from, point->z, point->y, point->x);
    vector_set_xyz(&from, from.x, from.z, from.y);
    vector_set_xyz(&from, from.y, from.z, from.x);
    Vector normal;
    vector_copy3(&normal, &contacts->points[i].normal);
    item_current_state->bounces++;
    float length;
    length = vector_distance_inline(&item_current_unit->positions[1],
                                    &item_current_unit->positions[2]);
    Vector way;
    if (length <= command->still_step) {
        vector_copy3(&item_current_unit->positions[0],
                     &item_current_unit->positions[2]);
        if (command->move != ITEM_BOUNCE_NO_MOVE) {
            item_unit_request(item_current_index, command->move);
        }
    } else {
        matrix_push_base_inline();
        Vector apart;
        vector_subtract(&apart, &item_current_unit->positions[2], &from);
        // @hack redundant: the square root used for length cannot be negative
        if (length < 0.0F) {
            length = -length;
        }
        float degrees;
        if (command->short_step > BOUNCE_SHORTEST &&
            length < command->short_step) {
            int bound;
            if (length > BOUNCE_SHORTEST) {
                bound = (int)((length / command->short_step) *
                              command->random_degrees);
            } else {
                bound = command->random_degrees;
            }
            if (bound == 0) {
                bound = 1;
            }
            degrees = rand() % bound;
            if (rand() & 1) {
                degrees = -degrees;
            }
            degrees += TURN_DEGREES / 2;
        } else {
            degrees = TURN_DEGREES / 2;
        }
        // reflect the incoming direction by rotating the reverse path 180
        // degrees around the normal
        float sine, cosine;
        sin_cos(DEGREES_RADIANS(degrees), &sine, &cosine);
        matrix_rotate_axis_in(&matrix_current, &normal.x, sine, cosine);
        // starting from identity leaves the rotated offset in the translation
        // row
        {
            const Vector *v = &apart;
            float xa = matrix_current._11 * v->x;
            float za = matrix_current._31 * v->z;
            float ya = matrix_current._21 * v->y;
            matrix_current._41 = xa + ya + za + matrix_current._41;
            float xb = matrix_current._12 * v->x;
            float zb = matrix_current._32 * v->z;
            float yb = matrix_current._22 * v->y;
            matrix_current._42 = xb + yb + zb + matrix_current._42;
            Matrix *m = &matrix_current;
            float xc = m->_13 * v->x;
            float yc = m->_23 * v->y;
            float zc = m->_33 * v->z;
            m->_43 = xc + yc + zc + m->_43;
        }
        floats3_copy(&way.x, &matrix_current.m[12]);
        if (way.x == 0.0F && way.y == 0.0F && way.z == 0.0F) {
            vector_set(&way, 0.0F, 0.0F, 1.0F, 1.0F);
        }
        vector_normalize(&way, &way);
        vector_scale(&way, &way, command->speed_scale * length);
        vector_copy3(&item_current_state->velocity, &way);
        matrix_stack_pop();
        vector_copy3(&item_current_unit->positions[0],
                     &item_current_unit->positions[2]);
    }
next:
    *at = command + 1;
}

void item_command_uncarry(ItemBareCommand **at)
{
    ItemBareCommand *command = *at;
    if (item_current_state->first_owner < UNITS) {
        unsigned char record = units[item_current_state->first_owner].record;
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            if (item_current_unit->kind ==
                character_infos[record].slot_items[i]) {
                character_infos[record].slot_items[i] = ITEM_NONE;
                character_infos[record].slot_numbers[i] = HAND_NUMBER_ANY;
                break;
            }
        }
    }
    watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
    *at = command + 1;
}

void item_command_spin_part(ItemPartSpinCommand **at)
{
    ItemPartSpinCommand *command = *at;
    matrix_push_base();
    matrix_load_at(&item_current_state->parts[command->part].matrix,
                   item_current_unit->position);
    ItemState *state = item_current_state;
    const float *degrees = state->part_degrees;
    matrix_rotate_y(angle_from_degrees_by_reciprocal(degrees[0]));
    matrix_rotate_x(angle_from_degrees_by_reciprocal(degrees[1]));
    matrix_rotate_z(angle_from_degrees_by_reciprocal(degrees[2]));
    matrix_copy_rotation(state->parts[command->part].matrix.m,
                         matrix_current.m);
    item_current_unit->matrices[UNIT_OWN_MATRICES + command->part] =
        state->parts[command->part].matrix;
    matrix_pop(1);
    for (int i = 0; i < 3; i++) {
        float next = state->part_degrees[i] + state->part_rates[i];
        if (state->part_rates[i] < 0.0F) {
            if (next < state->part_degrees_least) {
                next = state->part_degrees_least;
            }
        } else if (next > state->part_degrees_most) {
            next = state->part_degrees_most;
        }
        state->part_degrees[i] = next;
    }
    *at = command + 1;
}
