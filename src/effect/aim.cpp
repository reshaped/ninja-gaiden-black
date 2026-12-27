// matrices that aim one axis along a direction, and turn another toward a
// second direction or the camera

#include <math.h>
#include "camera/view.h"
#include "effect/matrix.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"

void matrix_aim(Matrix *to, int axis, const Vector *direction, int other,
                const Vector *other_direction)
{
    Vector turned;
    Vector normal;
    Vector about;
    Vector aim;
    Vector other_aim;
    const Vector *axes[3] = {&axis_x, &axis_y, &axis_z};
    if (axis > AXIS_Z || other > AXIS_Z) {
        return;
    }
    const Vector *first = axes[axis];
    const Vector *second = axes[other];
    vector_normalize(&aim, direction);
    vector_normalize(&other_aim, other_direction);
    vector_cross_inline(&about, first, &aim);
    vector_normalize(&about, &about);
    // @bug logic: the second turn uses the axis before the first rotation for
    // its sign and the axis after rotation for its angle. crossing the plane of
    // aim and other_aim reverses that sign. aiming z along (1, 0, -1) and x
    // toward (0, 1, 0) leaves x along -y
    vector_cross_inline(&normal, second, &other_aim);
    vector_normalize(&normal, &normal);
    float turn = vector_dot_inline(&normal, &aim) < 0.0F ? -1.0F : 1.0F;
    matrix_push_base();
    float angle = vector_angle_radians(first, &aim);
    matrix_rotate_axis_in(&matrix_current, &about.x, sin(angle), cos(angle));
    matrix_current_transform_direction(&turned.x, &second->x);
    vector_normalize(&turned, &turned);
    turn *= vector_angle_radians(&turned, &other_aim);
    // the first axis lies along aim now, so this turns about aim
    switch (axis) {
    case AXIS_X:
        matrix_rotate_x_radians(turn);
        break;
    case AXIS_Y:
        matrix_rotate_y_radians(turn);
        break;
    case AXIS_Z:
        matrix_rotate_z_radians(turn);
        break;
    }
    matrix_current_get(to);
    matrix_pop(1);
}

void matrix_along_facing_camera(const float *from, const float *to,
                                Matrix *matrix, int axis)
{
    Vector along;
    along.x = to[0] - from[0];
    along.y = to[1] - from[1];
    along.z = to[2] - from[2];
    Vector view;
    view.x = camera.position.x - from[0];
    view.y = camera.position.y - from[1];
    view.z = camera.position.z - from[2];
    Vector side;
    vector_cross_inline(&side, &along, &view);
    vector_normalize(&side, &side);
    Vector toward_camera;
    vector_cross_inline(&toward_camera, &side, &along);
    vector_normalize(&toward_camera, &toward_camera);
    vector_normalize(&along, &along);
    matrix_base_get(matrix);
    switch (axis) {
    case AXIS_Y:
        matrix->m[0] = toward_camera.x;
        matrix->m[1] = toward_camera.y;
        matrix->m[2] = toward_camera.z;
        matrix->m[4] = along.x;
        matrix->m[5] = along.y;
        matrix->m[6] = along.z;
        matrix->m[8] = side.x;
        matrix->m[9] = side.y;
        matrix->m[10] = side.z;
        break;
    case AXIS_Z:
        matrix->m[0] = side.x;
        matrix->m[1] = side.y;
        matrix->m[2] = side.z;
        matrix->m[4] = toward_camera.x;
        matrix->m[5] = toward_camera.y;
        matrix->m[6] = toward_camera.z;
        matrix->m[8] = along.x;
        matrix->m[9] = along.y;
        matrix->m[10] = along.z;
        break;
    default:
        matrix->m[0] = along.x;
        matrix->m[1] = along.y;
        matrix->m[2] = along.z;
        matrix->m[4] = side.x;
        matrix->m[5] = side.y;
        matrix->m[6] = side.z;
        matrix->m[8] = toward_camera.x;
        matrix->m[9] = toward_camera.y;
        matrix->m[10] = toward_camera.z;
        break;
    }
}
