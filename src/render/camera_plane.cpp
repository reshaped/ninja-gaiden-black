#include <math.h>
#include "camera/view.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/billboard.h"

void matrix_camera_plane(Matrix *to, float scale_x, float scale_y, float x,
                         float y, float distance)
{
    Vector position;
    vector_subtract(&position, &camera.target, &camera.position);
    vector_normalize(&position, &position);
    Vector ahead;
    ahead.x = position.x * distance;
    ahead.y = position.y * distance;
    ahead.z = position.z * distance;
    vector_add(&position, &camera.position, &ahead);
    position.w = 1.0F;
    matrix_push_base();
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    float tangent = tan((float)(camera.view_angle * 0.5F));
    float across = tangent * scale_x;
    float up = tangent * scale_y;
    floats3_copy(&matrix_current.m[12], &position.x);
    matrix_translate_xyz(x, y, 0.0F);
    matrix_scale(across, up, 1.0F);
    matrix_copy_inline(to, &matrix_current);
    matrix_pop(1);
}
