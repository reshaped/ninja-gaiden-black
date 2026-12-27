#include <math.h>
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"

void matrix_yaw_toward(Matrix *matrix, const float *direction)
{
    matrix_push(matrix);
    matrix_invert_rigid();
    Vector local;
    direction_transform(&local.x, direction, &matrix_current);
    matrix_pop(1);
    float heading = atan2(local.x, local.z);
    if (0.0F != heading) {
        matrix_push(matrix);
        matrix_rotate_y_radians(heading);
        matrix_current_get(matrix);
        matrix_pop(1);
    }
}
