#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"

// rows_rotate_parenthesized of two rows of matrix, each a MATRIX_ROW_
//
// @hack link: replacing these rotations with rows_rotate changes
// motion_blend_start for integer angles and effect_da_rail_draw for x and z in
// radians. factoring the y rotation below into rows_rotate_parenthesized
// changes effect_sohei_magic_flare_draw
static inline void matrix_rows_rotate_parenthesized(Matrix *matrix, int row,
                                                    int other, float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + (x * c);
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + (y * c);
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + (z * c);
    matrix->m[other] = ((-s) * x) + (matrix->m[other] * c);
    matrix->m[other + 1] = ((-s) * y) + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = ((-s) * z) + (matrix->m[other + 2] * c);
}

void matrix_rotate_x(int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    matrix_rows_rotate_by_element(&matrix_current, MATRIX_ROW_Y, MATRIX_ROW_Z,
                                  s, c);
}

void matrix_rotate_x_radians(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    matrix_rows_rotate_by_element(&matrix_current, MATRIX_ROW_Y, MATRIX_ROW_Z,
                                  s, c);
}

void matrix_rotate_y(int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    matrix_rows_rotate_by_address(&matrix_current, MATRIX_ROW_Z,
                                  &matrix_current.m[MATRIX_ROW_X], s, c);
}

void matrix_rotate_y_radians(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    matrix_rows_rotate_parenthesized(&matrix_current, MATRIX_ROW_Z,
                                     MATRIX_ROW_X, s, c);
}

void matrix_rotate_z(int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    matrix_rows_rotate_by_element(&matrix_current, MATRIX_ROW_X, MATRIX_ROW_Y,
                                  s, c);
}

void matrix_rotate_z_radians(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    matrix_rows_rotate_by_element(&matrix_current, MATRIX_ROW_X, MATRIX_ROW_Y,
                                  s, c);
}
