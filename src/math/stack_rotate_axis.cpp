#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"

void matrix_rotate_axis(const float *axis, int angle)
{
    matrix_rotate_axis_inline(axis, angle);
}

void matrix_rotate_axis_radians(const float *axis, float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    matrix_rotate_axis_in(&matrix_current, axis, s, c);
}
