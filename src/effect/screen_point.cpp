// matrix_screen_point: a matrix at a pixel, some way ahead of the camera

#include <d3d8types.h>
#include <math.h>
#include <xbox.h>
#include "camera/view.h"
#include "effect/matrix.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/graphics.h"
#include "system/main.h"

// screen extents from the centre in multiples of tan(view_angle / 2).
// widescreen extends the horizontal reach
#define REACH_UP 0.373F
#define REACH_RIGHT 0.53F
#define REACH_RIGHT_WIDE 0.701F

// @hack spelling: matrix_translate_xyz_inline could replace this function, with
// its float cast on the x product and its y and z locals
static inline void matrix_translate_x_cast(const Vector *offset)
{
    float *m = matrix_current.m;
    float y = offset->y;
    float z = offset->z;
    m[12] = (float)(m[0] * offset->x) + m[4] * y + m[8] * z + m[12];
    m[13] = (float)(m[1] * offset->x) + m[5] * y + m[9] * z + m[13];
    m[14] = (float)(m[2] * offset->x) + m[6] * y + m[10] * z + m[14];
}

// @hack spelling: matrix_translate_xyz_inline could replace this function and
// its float cast on the y term
static inline void matrix_translate_y_cast(const Vector *offset)
{
    float *m = matrix_current.m;
    m[12] =
        m[0] * offset->x + (float)(m[4] * offset->y) + m[8] * offset->z + m[12];
    m[13] =
        m[1] * offset->x + (float)(m[5] * offset->y) + m[9] * offset->z + m[13];
    m[14] = m[2] * offset->x + (float)(m[6] * offset->y) + m[10] * offset->z +
            m[14];
}

void matrix_screen_point(Matrix *to, float distance, float scale, int x, int y)
{
    Vector up;
    Vector ahead;
    Vector right;
    float tangent = tan(camera.view_angle * 0.5F);
    float half_width = present_parameters.BackBufferWidth * 0.5F;
    float half_height = present_parameters.BackBufferHeight * 0.5F;
    // normalized offset from screen centre in [-1, 1], positive right and up
    float point_x = (x - half_width) / half_width;
    float point_y = (y - half_height) * (-1.0F / half_height);
    matrix_push(0);
    matrix_load(&camera_matrices.matrices[2]);
    matrix_current_transform_direction(&up.x, &axis_y.x);
    matrix_current_transform_direction(&right.x, &axis_x.x);
    if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        vector_scale(&up, &up, tangent * REACH_UP);
        vector_scale(&right, &right, tangent * REACH_RIGHT_WIDE);
    } else {
        vector_scale(&up, &up, tangent * REACH_UP);
        vector_scale(&right, &right, tangent * REACH_RIGHT);
    }
    matrix_pop(1);
    vector_subtract(&ahead, &camera.target, &camera.position);
    vector_set_length(&ahead, &ahead, distance);
    vector_scale(&up, &up, point_y);
    vector_scale(&right, &right, point_x);
    matrix_push_base_inline();
    matrix_translate_x_cast(&camera.position);
    matrix_translate_y_cast(&ahead);
    matrix_translate_y_cast(&up);
    matrix_translate_y_cast(&right);
    matrix_multiply(&camera_matrices.matrices[2]);
    float size = tangent * scale;
    float *m = matrix_current.m;
    m[0] *= size;
    m[4] *= size;
    m[8] *= size;
    m[1] *= size;
    m[5] *= size;
    m[9] *= size;
    m[2] *= size;
    m[6] *= size;
    m[10] *= size;
    matrix_current_get(to);
    matrix_pop(1);
}
