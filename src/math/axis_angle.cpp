#include "math/matrix.h"
#include "math/rotate.h"

void matrix_rotate_axis_angle_in(Matrix *matrix, const float *axis, int angle)
{
    matrix_rotate_axis_angle_in_inline(matrix, axis, angle);
}
