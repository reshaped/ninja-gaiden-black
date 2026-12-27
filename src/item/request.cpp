#include <math.h>

#include "item/aim.h"
#include "item/request.h"
#include "item/state.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "motion/pose.h"
#include "unit/unit.h"

static inline void matrix_translate_xyz_z_held(float x, float y, float z)
{
    float *m = matrix_current.m;
    float dz = m[8] * z;
    m[12] = dz + m[0] * x + m[4] * y + m[12];
    dz = m[9] * z;
    m[13] = dz + m[1] * x + m[5] * y + m[13];
    dz = m[10] * z;
    m[14] = dz + m[2] * x + m[6] * y + m[14];
}

// @asm operand: from and to are each stored to the stack and loaded from it
// into the register the block names
static inline void matrix_copy_from_first(const Matrix *from, Matrix *to)
{
#ifdef NGB_ARM64
    matrix_copy_inline(to, from);
#else
    // clang-format off
    __asm {
        mov ecx, to
        mov eax, from
        movaps xmm0, [eax]
        movaps xmm1, [eax + 0x10]
        movaps xmm2, [eax + 0x20]
        movaps xmm3, [eax + 0x30]
        movaps [ecx], xmm0
        movaps [ecx + 0x10], xmm1
        movaps [ecx + 0x20], xmm2
        movaps [ecx + 0x30], xmm3
    }
    // clang-format on
#endif
}

void item_request_hang(ItemHangRequest *request)
{
    unsigned char item_unit;
    for (item_unit = 0; item_unit < UNITS; item_unit++) {
        if (units[item_unit].family == UNIT_ITEM &&
            request->item == units[item_unit].kind &&
            request->number == units[item_unit].number) {
            break;
        }
    }
    if (item_unit >= UNITS) {
        return;
    }
    unsigned char carrier;
    for (carrier = 0; carrier < UNITS; carrier++) {
        if (request->carrier_family == units[carrier].family &&
            request->carrier_kind == units[carrier].kind &&
            request->carrier_number == units[carrier].number) {
            break;
        }
    }
    if (carrier >= UNITS) {
        return;
    }
    ItemState *state = &item_states[units[item_unit].record];
    if (request->in_place) {
        // preserve the item's world pose by expressing it relative to the
        // carrier. characters and objects use part 0 as the attachment point
        matrix_stack_push();
        matrix_load_at(&units[carrier].matrices[0], units[carrier].position);
        if (units[carrier].family == UNIT_CHARACTER) {
            matrix_product(&matrix_current,
                           &units[carrier].matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
        }
        if (units[carrier].family == UNIT_OBJECT) {
            matrix_product(&matrix_current,
                           &units[carrier].matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
        }
        matrix_invert_rigid();
        matrix_translate(units[item_unit].position);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 units[item_unit].matrices[0].m);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        int angles[3];
        float length =
            sqrt(matrix.m[6] * matrix.m[6] + matrix.m[10] * matrix.m[10]);
        angles[0] =
            (int)((atan2(matrix.m[6], matrix.m[10])) * RADIANS_TO_ANGLE);
        angles[1] = (int)((atan2(matrix.m[2], length)) * -RADIANS_TO_ANGLE);
        angles[2] = (int)((atan2(matrix.m[1], matrix.m[0])) * RADIANS_TO_ANGLE);
        Vector position;
        position.x = matrix_current.m[12];
        position.y = matrix_current.m[13];
        position.z = matrix_current.m[14];
        state->hang_degrees[0] = (short)angles[0] * (TURN_DEGREES / ANGLE_TURN);
        state->hang_degrees[1] = (short)angles[1] * (TURN_DEGREES / ANGLE_TURN);
        state->hang_degrees[2] = (short)angles[2] * (TURN_DEGREES / ANGLE_TURN);
        state->hang_position[0] = position.x;
        state->hang_position[1] = position.y;
        state->hang_position[2] = position.z;
        matrix_stack_pop();
    } else {
        floats3_copy(state->hang_degrees, request->degrees);
        floats3_copy(state->hang_position, &request->position.x);
    }
    units[item_unit].carrier = carrier;
}

void item_request_place(ItemPlaceRequest *request)
{
    unsigned char item_unit;
    for (item_unit = 0; item_unit < UNITS; item_unit++) {
        if (units[item_unit].family == UNIT_ITEM &&
            request->item == units[item_unit].kind &&
            request->number == units[item_unit].number) {
            break;
        }
    }
    if (item_unit >= UNITS) {
        return;
    }
    unsigned char space_unit = UNITS;
    if (request->mode == ITEM_PLACE_ORIGIN_IN_SPACE ||
        request->mode == ITEM_PLACE_STAND_IN_SPACE ||
        request->mode == ITEM_PLACE_TARGET_IN_SPACE) {
        for (space_unit = 0; space_unit < UNITS; space_unit++) {
            if (request->space_family == units[space_unit].family &&
                request->space_kind == units[space_unit].kind &&
                request->space_number == units[space_unit].number) {
                break;
            }
        }
        if (space_unit >= UNITS) {
            return;
        }
    }
    Vector position;
    Matrix rotation;
    // @hack type: angles is an Angles read as three ints through &angles.x,
    // instead of int angles[3]
    Angles angles;
    matrix_push_base_inline();
    if (space_unit != UNITS) {
        matrix_translate(units[space_unit].position);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 units[space_unit].matrices[0].m);
        matrix_product(&matrix_current,
                       &units[space_unit]
                            .matrices[UNIT_OWN_MATRICES + request->space_part],
                       &matrix_current);
        matrix_translate_xyz_z_held(request->position.x, request->position.y,
                                    request->position.z);
        floats3_copy(&position.x, &matrix_current.m[12]);
        angles.x = angle_from_degrees_by_reciprocal(request->degrees[0]);
        angles.y = angle_from_degrees_by_reciprocal(request->degrees[1]);
        angles.z = angle_from_degrees_by_reciprocal(request->degrees[2]);
        matrix_from_angles(&rotation, &angles.x);
        matrix_product(&matrix_current, &rotation, &matrix_current);
        matrix_copy_inline(&rotation, &matrix_current);
    } else {
        vector_copy3(&position, &request->position);
        angles.x = angle_from_degrees_by_reciprocal(request->degrees[0]);
        angles.y = angle_from_degrees_by_reciprocal(request->degrees[1]);
        angles.z = angle_from_degrees_by_reciprocal(request->degrees[2]);
        matrix_from_angles(&rotation, &angles.x);
    }
    matrix_stack_pop();
    ItemState *state = &item_states[units[item_unit].record];
    switch (request->mode) {
    case ITEM_PLACE_ORIGIN:
    case ITEM_PLACE_ORIGIN_IN_SPACE:
        vector_copy3(&state->origin, &position);
        floats3_copy(units[item_unit].position, &position.x);
        vector_copy3(&state->next_point, &position);
        matrix_copy_from_first(&rotation, &units[item_unit].matrices[0]);
        if (request->mode == ITEM_PLACE_ORIGIN_IN_SPACE) {
            matrix_copy(&state->origin_turn, &units[space_unit].matrices[0]);
        }
        break;
    case ITEM_PLACE_STAND:
    case ITEM_PLACE_STAND_IN_SPACE:
        floats3_copy(units[item_unit].position, &position.x);
        matrix_copy_from_first(&rotation, &units[item_unit].matrices[0]);
        break;
    case ITEM_PLACE_TARGET:
    case ITEM_PLACE_TARGET_IN_SPACE: {
        Vector forward = {0.0F, 0.0F, 1.0F, 1.0F};
        float tilt;
        float turn;
        vector_copy3(&state->target, &position);
        Vector way;
        vector_subtract(&way, &state->target, &state->origin);
        way.w = 1.0F;
        matrix_push_base();
        // the base transform leaves the direction vector unchanged
        matrix_current_transform_direction_in_place(&way.x);
        if (way.x == 0.0F && way.y == 0.0F && way.z == 0.0F) {
            vector_set(&way, 0.0F, 0.0F, 1.0F, 1.0F);
        }
        vector_normalize(&way, &way);
        vector_turn_and_tilt(&forward, &way, &tilt, &turn);
        matrix_rotate_y_radians(turn);
        matrix_rotate_x_radians(tilt);
        matrix_copy_rotation(units[item_unit].matrices[0].m, matrix_current.m);
        matrix_pop(1);
        state->snap = 0;
        vector_scale(&way, &way, request->speed);
        vector_copy3(&state->velocity, &way);
        state->speed = request->speed;
        vector_set(&state->limit, 0.0F, 0.0F, 0.0F, 1.0F);
        vector_set(&state->acceleration, 0.0F, 0.0F, 0.0F, 1.0F);
        break;
    }
    }
}

void item_request_turn(unsigned short item, unsigned short number,
                       const float *degrees)
{
    unsigned char item_unit;
    for (item_unit = 0; item_unit < UNITS; item_unit++) {
        if (units[item_unit].family == UNIT_ITEM &&
            item == units[item_unit].kind &&
            number == units[item_unit].number) {
            break;
        }
    }
    if (item_unit >= UNITS) {
        return;
    }
    matrix_push_base_inline();
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             units[item_unit].matrices[0].m);
    matrix_rotate_y(angle_from_degrees_by_reciprocal(degrees[1]));
    matrix_rotate_x(angle_from_degrees_by_reciprocal(degrees[0]));
    matrix_rotate_z(angle_from_degrees_by_reciprocal(degrees[2]));
    matrix_copy_rotation(units[item_unit].matrices[0].m, matrix_current.m);
    matrix_stack_pop();
}
