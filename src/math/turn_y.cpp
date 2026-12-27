#include "math/matrix.h"
#include "math/rotate.h"
#include "math/vector.h"

void matrix_rotate_y_to_direction(Matrix *to, const Matrix *matrix,
                                  const Vector *direction)
{
    Vector axis;
    float angle;
    axis_rotation_to_direction(&axis, &angle, direction, AXIS_Y, matrix, 0);
    matrix_rotate_axis_radians_to(to, matrix, &axis, angle);
}
