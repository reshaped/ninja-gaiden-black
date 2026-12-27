#include <math.h>
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"

// squared tolerance for zero length and alignment with the axis
#define SHORTEST_LENGTH_SQUARED 0.0001F
#define AXES 3

void axis_rotation_to_direction(Vector *about, float *radians,
                                const Vector *direction, int axis,
                                const Matrix *matrix, int away)
{
    Vector pivot;
    vector_set(&pivot, 0.0F, 0.0F, 0.0F, 0.0F);
    if (axis < AXIS_X || axis >= AXES ||
        vector_dot_inline(direction, direction) <= SHORTEST_LENGTH_SQUARED) {
        vector_set(about, 0.0F, 0.0F, 0.0F, 0.0F);
        *radians = 0.0F;
        return;
    }
    (&pivot.x)[axis] = 1.0F;
    Vector local;
    if (away) {
        vector_scale(&local, direction, -1.0F);
    } else {
        // @bug uninitialized: local's w is never set, and the cross product
        // below reads it. about's w is then 0, or a NaN where that stack word
        // holds an infinity or a NaN
        vector_copy3(&local, direction);
    }
    matrix_push(matrix);
    matrix_invert_rigid();
    matrix_current_transform_direction_in_place(&local.x);
    matrix_pop(1);
    vector_cross_inline(&pivot, &pivot, &local);
    if (vector_dot_inline(&pivot, &pivot) <= SHORTEST_LENGTH_SQUARED) {
        if ((&local.x)[axis] < 0.0F) {
            switch (axis) {
            case AXIS_Y:
                vector_set(about, 0.0F, 0.0F, 1.0F, 0.0F);
                break;
            default:
                vector_set(about, 0.0F, 1.0F, 0.0F, 0.0F);
                break;
            }
            *radians = HALF_TURN_RADIANS;
        } else {
            vector_set(about, 0.0F, 0.0F, 0.0F, 0.0F);
            *radians = 0.0F;
        }
    } else {
        vector_normalize(about, &pivot);
        switch (axis) {
        case AXIS_X:
            *radians =
                atan2(sqrt(local.z * local.z + local.y * local.y), local.x);
            break;
        case AXIS_Y:
            *radians =
                atan2(sqrt(local.z * local.z + local.x * local.x), local.y);
            break;
        case AXIS_Z:
            *radians =
                atan2(sqrt(local.y * local.y + local.x * local.x), local.z);
            break;
        }
    }
}
