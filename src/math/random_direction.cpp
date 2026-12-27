// generate points around the y axis, then rotate that axis to the requested
// direction

#include <math.h>
#include <stdlib.h>
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"

void vector_random_hemisphere(Vector *to, const Vector *direction, float radius)
{
    float turn = random_fraction() * TURN_RADIANS;
    float climb = random_fraction() * HALF_TURN_RADIANS;
    to->x = cos(turn) * cos(climb) * radius;
    to->y = sin(climb) * radius;
    to->z = sin(turn) * cos(climb) * radius;
    Vector unit;
    vector_normalize(&unit, direction);
    Vector pivot;
    vector_cross_inline(&pivot, &axis_y, &unit);
    vector_normalize(&pivot, &pivot);
    Matrix matrix;
    matrix_base_get(&matrix);
    matrix_rotate_axis_angle_in_inline(&matrix, &pivot.x,
                                       vector_angle_units(&axis_y, &unit));
    matrix_transform_point(&matrix, &to->x, &to->x);
}

void vector_random_cone(Vector *to, const Vector *direction, float radius,
                        float climb_least)
{
    float turn = RANDOM_FRACTION() * TURN_RADIANS;
    float climb = RANDOM_FRACTION() * (HALF_TURN_RADIANS - climb_least * 2.0F) +
                  climb_least;
    float turn_sine = sin(turn);
    float turn_cosine = cos(turn);
    float climb_sine = sin(climb);
    float climb_cosine = cos(climb);
    to->x = (turn_cosine * climb_cosine * radius);
    to->y = (climb_sine * radius);
    to->z = (turn_sine * climb_cosine * radius);
    Vector unit;
    vector_normalize(&unit, direction);
    Vector pivot;
    vector_cross_inline(&pivot, &axis_y, &unit);
    vector_normalize(&pivot, &pivot);
    Matrix matrix;
    matrix_base_get(&matrix);
    matrix_rotate_axis_angle_in_inline(&matrix, &pivot.x,
                                       vector_angle_units(&axis_y, &unit));
    matrix_transform_point(&matrix, &to->x, &to->x);
}

float vector_random_circle(Vector *to, const Vector *direction, float radius)
{
    float turn = random_fraction() * TURN_RADIANS;
    // @hack type: promote the turn to double
    to->x = cos((double)turn) * radius;
    to->y = 0.0F;
    to->z = sin((double)turn) * radius;
    Vector unit;
    vector_normalize(&unit, direction);
    Vector pivot;
    vector_cross_inline(&pivot, &axis_y, &unit);
    vector_normalize(&pivot, &pivot);
    Matrix matrix;
    matrix_base_get(&matrix);
    matrix_rotate_axis_angle_in_inline(&matrix, &pivot.x,
                                       vector_angle_units(&axis_y, &unit));
    matrix_transform_point(&matrix, &to->x, &to->x);
    return turn;
}
