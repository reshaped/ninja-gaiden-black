#include "camera/view.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/billboard.h"

int matrix_axis_billboard(Matrix *to, const float *position, const Vector *axis,
                          float width, float height)
{
    Vector axes[3];
    Vector toward;
    axes[2] = *axis;
    floats3_subtract(&toward.x, &camera.position.x, position);
    vector_cross_inline(&axes[0], &toward, &axes[2]);
    vector_cross_inline(&axes[1], &axes[2], &axes[0]);
    vector_set_length(&axes[0], &axes[0], width);
    vector_set_length(&axes[1], &axes[1], width);
    vector_set_length(&axes[2], &axes[2], height);
    matrix_base_get(to);
    matrix_set_axes(to, &axes[0], &axes[1], &axes[2]);
    floats3_copy(&to->m[12], position);
    return 0;
}

#define BILLBOARD_SCALE_DEFAULT 3.0F // for a scale of 0

int matrix_billboard(Matrix *to, const Vector *point, float scale,
                     float distance)
{
    matrix_load_base();
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    if (0.0F == scale) {
        matrix_scale(BILLBOARD_SCALE_DEFAULT, BILLBOARD_SCALE_DEFAULT,
                     BILLBOARD_SCALE_DEFAULT);
    } else {
        matrix_scale(scale, scale, scale);
    }
    Vector offset;
    vector_subtract(&offset, &camera.position, point);
    vector_set_length(&offset, &offset, distance);
    vector_add(&offset, &offset, point);
    matrix_move(&offset.x);
    matrix_current_get(to);
    return 0;
}
