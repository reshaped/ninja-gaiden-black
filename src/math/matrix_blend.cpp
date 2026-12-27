#include <math.h>
#include "math/angle.h"
#include "math/float_cast.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"

void matrix_blend(Matrix *out, const Matrix *from, const Matrix *to, float t)
{
    matrix_stack_push();
    matrix_load(from);
    matrix_transpose(&matrix_current, &matrix_current);
    matrix_product(&matrix_current, to, &matrix_current);
    // a turn's diagonal sums to 1 + 2 cos(angle). the differences of the
    // elements mirrored across it are its axis times 2 sin(angle)
    float cosine = (matrix_current.m[10] + matrix_current.m[5] +
                    matrix_current.m[0] - 1.0F) *
                   0.5F;
    Vector axis;
    // @bug logic: a half turn makes the differences vanish, leaving rounding
    // error to select the axis. even t = 1 can miss the target. if the axis is
    // shorter than 0.00000001, the result is roughly the starting rotation
    // scaled by cos(pi * t)
    axis.x = matrix_current.m[6] - matrix_current.m[9];
    axis.y = matrix_current.m[8] - matrix_current.m[2];
    axis.z = matrix_current.m[1] - matrix_current.m[4];
    float length_squared = vector_dot_inline(&axis, &axis);
    vector_normalize(&axis, &axis);
    float angle = atan2(sqrt(length_squared) * 0.5F, cosine) * t;
    matrix_load(from);
    matrix_rotate_axis_in(&matrix_current, &axis.x, sin(angle), cos(angle));
    matrix_current.m[12] = lerp_weighted(from->m[12], to->m[12], t);
    matrix_current.m[13] = lerp_weighted(from->m[13], to->m[13], t);
    matrix_current.m[14] = lerp_weighted(from->m[14], to->m[14], t);
    matrix_current.m[15] = 1.0F;
    matrix_current_get(out);
    matrix_pop(1);
}

void matrix_turn_and_tilt(float *tilt_out, float *turn_out, const Vector *a,
                          const Vector *b, const Matrix *matrix)
{
    Matrix space;
    Vector local_a;
    Vector origin;
    Vector local_b;
    float angles[3];
    matrix_inverse_rigid(&space, matrix);
    floats4_set(&space.m[12], 0.0F, 0.0F, 0.0F, 1.0F);
    point_transform_inline(&local_a.x, &a->x, &space);
    point_transform_inline(&local_b.x, &b->x, &space);
    matrix_angle_radians_xyz(angles, matrix);
    matrix_base_get(&space);
    matrix_rotate_y_radians_in(&space, angles[1]);
    space.m[12] = matrix->m[12];
    space.m[13] = matrix->m[13];
    space.m[14] = matrix->m[14];
    point_transform_inline(&local_b.x, &local_b.x, &space);
    point_transform_inline(&local_a.x, &local_a.x, &space);
    point_transform_inline(&origin.x, &vector_zero.x, &space);
    vector_subtract(&local_b, &local_b, &origin);
    vector_subtract(&local_a, &local_a, &origin);
    // @hack type: evaluate the first three atan2 calls and both square roots in
    // double precision before narrowing to float
    float turn = FLOAT_UNROUNDED(atan2((double)local_a.z, (double)local_a.x)) -
                 FLOAT_UNROUNDED(atan2((double)local_b.z, (double)local_b.x));
    // the xbox compiler stores the first arc tangent here, so its cast rounds
    float tilt =
        (float)atan2((double)local_a.y,
                     (double)(float)sqrt((double)(local_a.z * local_a.z +
                                                  local_a.x * local_a.x))) -
        atan2(local_b.y, (float)sqrt((double)(local_b.z * local_b.z +
                                              local_b.x * local_b.x)));
    if (turn > HALF_TURN_RADIANS) {
        turn -= TURN_RADIANS;
    } else if (turn < -HALF_TURN_RADIANS) {
        turn += TURN_RADIANS;
    }
    if (tilt > HALF_TURN_RADIANS) {
        tilt -= TURN_RADIANS;
    } else if (tilt < -HALF_TURN_RADIANS) {
        tilt += TURN_RADIANS;
    }
    *turn_out = turn;
    *tilt_out = tilt;
}
