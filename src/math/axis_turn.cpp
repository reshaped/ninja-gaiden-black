#include <math.h>
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"

void matrix_rotate_axis_radians_to(Matrix *to, const Matrix *from,
                                   const Vector *axis, float radians)
{
    if (0.0F == radians) {
        matrix_copy(to, from);
        return;
    }
    Vector unit;
    vector_normalize(&unit, axis);
    matrix_push(from);
    matrix_rotate_axis_in(&matrix_current, &unit.x, sin(radians), cos(radians));
    matrix_current_get(to);
    matrix_pop(1);
}
