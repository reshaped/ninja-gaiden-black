// operations use the current matrix by default. callers must align matrices and
// check for stack overflow and underflow
#ifndef MATH_MATRIX_STACK_H
#define MATH_MATRIX_STACK_H
#ifdef __cplusplus
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#else
#include "math/matrix.h"
#endif

#define MATRIX_STACK_DEPTH 8

#ifdef __cplusplus
// identity after matrix_stack_reset
extern Matrix matrix_base;

extern Matrix matrix_current;
extern "C" {
#endif
// pushes descend from matrix_stack_end (empty) to matrix_stack_first
extern struct Matrix *matrix_top;
extern struct Matrix *matrix_stack_end;
extern struct Matrix *matrix_stack_first;
#ifdef __cplusplus
}

// transform a three-component direction in place
inline void matrix_current_transform_direction_in_place(float *direction)
{
    matrix_transform_direction(&matrix_current, direction, direction);
}
inline void matrix_current_transform_direction(float *to, const float *from)
{
    matrix_transform_direction(&matrix_current, to, from);
}
inline void matrix_current_get(Matrix *to)
{
    matrix_copy_inline(to, &matrix_current);
}
inline void matrix_base_get(Matrix *to)
{
    matrix_copy_inline(to, &matrix_base);
}
// transform a point in place. reads three floats and writes four
//
// @hack link: moving this out of line changes unit_mark_points
inline void matrix_current_transform_point_in_place(float *point)
{
    matrix_transform_point(&matrix_current, point, point);
}
// transform a three-component point and write all four components
//
// @hack link: moving this out of line changes unit_marks_hit_by_segment
inline void matrix_current_transform_point(float *to, const float *from)
{
    matrix_transform_point(&matrix_current, to, from);
}
// write the point at distance along the current matrix's local z axis
inline void matrix_current_point_ahead(Vector *to, float distance)
{
    vector_set(to, 0.0F, 0.0F, distance, 1.0F);
    matrix_transform_point(&matrix_current, &to->x, &to->x);
}
inline void matrix_load(const Matrix *matrix)
{
    matrix_copy_inline(&matrix_current, matrix);
}
inline void matrix_load_base(void)
{
    matrix_copy_inline(&matrix_current, &matrix_base);
}

// clear the stack and reset both base and current matrices to identity
void matrix_stack_reset(void);
// save the current matrix, then load matrix unless null
void __stdcall matrix_push(const Matrix *matrix);
// save the current matrix, then load the base matrix
void __stdcall matrix_push_base(void);
// restore the saved matrix. even a nonpositive count pops one entry
void __stdcall matrix_pop(int count);

// save the current matrix
//
// @hack link: keep this inline in unit_hang_matrix
__forceinline void matrix_stack_push(void)
{
    Matrix *top = --matrix_top;
    matrix_copy_inline(top, &matrix_current);
}
// pop one matrix
inline void matrix_stack_pop(void)
{
    Matrix *top = matrix_top++;
    matrix_copy_inline(&matrix_current, top);
}
// @hack link: keep this inline in matrix_screen_point
__forceinline void matrix_push_base_inline(void)
{
    matrix_stack_push();
    matrix_load_base();
}
// like matrix_push, but a null argument loads the base matrix
inline void matrix_push_or_base(const Matrix *matrix)
{
    matrix_push(matrix);
    if (0 == matrix) {
        matrix_load_base();
    }
}

// load matrix with its translation replaced by position. set position[3] to 1
void __fastcall matrix_load_at(const Matrix *matrix, float *position);
// load the inverse. input may alias the current matrix. a singular input leaves
// the current matrix unusable
void __stdcall matrix_load_inverse(const Matrix *from);
// invert the current rigid transform
void __stdcall matrix_invert_rigid(void);
// apply matrix first, followed by the current transform
void matrix_multiply(const Matrix *matrix);
// compose rotations only, preserving the current translation. rotation does not
// require alignment
void matrix_rotate_by(const float *rotation);

// translate along local axes. offset has three components
void matrix_translate_xyz(float x, float y, float z);
void matrix_translate(const float *offset);
inline void matrix_translate_xyz_inline(float x, float y, float z)
{
    matrix_current.m[12] = matrix_current.m[0] * x + matrix_current.m[4] * y +
                           matrix_current.m[8] * z + matrix_current.m[12];
    matrix_current.m[13] = matrix_current.m[1] * x + matrix_current.m[5] * y +
                           matrix_current.m[9] * z + matrix_current.m[13];
    matrix_current.m[14] = matrix_current.m[2] * x + matrix_current.m[6] * y +
                           matrix_current.m[10] * z + matrix_current.m[14];
}
// @hack spelling: the translation variants below differ in product order and
// grouping
inline void matrix_translate_xyz_paired(float x, float y, float z)
{
    float *m = matrix_current.m;
    m[12] = (m[0] * x + m[4] * y) + m[8] * z + m[12];
    m++;
    m[12] = (m[0] * x + m[4] * y) + m[8] * z + m[12];
    m++;
    m[12] = (m[0] * x + m[4] * y) + m[8] * z + m[12];
}
inline void matrix_translate_xyz_z_first(float x, float y, float z)
{
    matrix_current.m[12] = (matrix_current.m[8] * z + matrix_current.m[0] * x) +
                           matrix_current.m[4] * y + matrix_current.m[12];
    matrix_current.m[13] = (matrix_current.m[9] * z + matrix_current.m[1] * x) +
                           matrix_current.m[5] * y + matrix_current.m[13];
    matrix_current.m[14] =
        (matrix_current.m[10] * z + matrix_current.m[2] * x) +
        matrix_current.m[6] * y + matrix_current.m[14];
}
inline void matrix_translate_xyz_products(float x, float y, float z)
{
    float a, b, c;
    a = matrix_current._11 * x;
    b = matrix_current._21 * y;
    c = matrix_current._31 * z;
    matrix_current._41 = a + b + c + matrix_current._41;
    a = matrix_current._12 * x;
    b = matrix_current._22 * y;
    c = matrix_current._32 * z;
    matrix_current._42 = a + b + c + matrix_current._42;
    a = matrix_current._13 * x;
    b = matrix_current._23 * y;
    c = matrix_current._33 * z;
    matrix_current._43 = a + b + c + matrix_current._43;
}
inline void matrix_translate_inline(const float *offset)
{
    matrix_translate_xyz_products(offset[0], offset[1], offset[2]);
}
// translate along world axes. offset has three components
void __stdcall matrix_move(const float *offset);

// scale along local axes. scale has three components
void matrix_scale(float x, float y, float z);
void __stdcall matrix_scale_by(const float *scale);
inline void matrix_scale_inline(float x, float y, float z)
{
    matrix_current.m[0] *= x;
    matrix_current.m[4] *= y;
    matrix_current.m[8] *= z;
    matrix_current.m[1] *= x;
    matrix_current.m[5] *= y;
    matrix_current.m[9] *= z;
    matrix_current.m[2] *= x;
    matrix_current.m[6] *= y;
    matrix_current.m[10] *= z;
}

// rotate about a local axis. see math/rotate.h
void matrix_rotate_x(int angle);
void matrix_rotate_x_radians(float radians);
void matrix_rotate_y(int angle);
void matrix_rotate_y_radians(float radians);
void matrix_rotate_z(int angle);
void matrix_rotate_z_radians(float radians);
// rotate about a unit axis in local space
void matrix_rotate_axis(const float *axis, int angle);
void matrix_rotate_axis_radians(const float *axis, float radians);

// @hack link: motion_pose_fit_limbs relies on forced inlining of the next three
// rotations
__forceinline void matrix_rotate_x_inline(int angle)
{
    float s, c;
    angle_sin_cos(angle, &s, &c);
    rows_rotate(&matrix_current.m[MATRIX_ROW_Y],
                &matrix_current.m[MATRIX_ROW_Z], s, c);
}
__forceinline void matrix_rotate_y_inline(int angle)
{
    float radians = ANGLE_RADIANS(angle);
    float c = (cos(radians));
    float s = sin(radians);
    rows_rotate(&matrix_current.m[MATRIX_ROW_Z],
                &matrix_current.m[MATRIX_ROW_X], s, c);
}
__forceinline void matrix_rotate_z_inline(int angle)
{
    float radians = ANGLE_RADIANS(angle);
    float c = cosf(radians);
    float s = sinf(radians);
    rows_rotate(&matrix_current.m[MATRIX_ROW_X],
                &matrix_current.m[MATRIX_ROW_Y], s, c);
}
inline void matrix_rotate_x_radians_inline(float radians)
{
    float c = cosf(radians);
    float s = sinf(radians);
    rows_rotate_by_element(&matrix_current.m[MATRIX_ROW_Y],
                           &matrix_current.m[MATRIX_ROW_Z], s, c);
}
inline void matrix_rotate_z_radians_inline(float radians)
{
    float c = cosf(radians);
    float s = sinf(radians);
    rows_rotate(&matrix_current.m[MATRIX_ROW_X],
                &matrix_current.m[MATRIX_ROW_Y], s, c);
}
// @hack redundant: unused read of matrix_current
inline void matrix_rotate_y_degrees(float degrees)
{
    (void)matrix_current.m[0];
    float radians = degrees * TURN_RADIANS;
    radians = ((FLOAT_QUOTIENT(radians, TURN_DEGREES)));
    matrix_rotate_y_radians(radians);
}
// @hack link: keep this inline in motion_turn_aim
__forceinline void matrix_rotate_axis_inline(const float *axis, int angle)
{
    float s, c;
    angle_sin_cos(angle, &s, &c);
    matrix_rotate_axis_in(&matrix_current, axis, s, c);
}

// transform count points. input and output may alias
void __stdcall matrix_apply_points(Vector *to, const Vector *from, int count);
#endif

#endif
