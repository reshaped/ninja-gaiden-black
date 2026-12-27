// local rotations take y toward z about x, z toward x about y and x toward y
// about z
#ifndef MATH_ROTATE_H
#define MATH_ROTATE_H
#include "math/angle.h"
#include "math/matrix.h"
#include "math/vector.h"

// where each row starts in m
#define MATRIX_ROW_X 0
#define MATRIX_ROW_Y 4
#define MATRIX_ROW_Z 8

// one component of the second row after rotation
//
// @hack spelling: these variants differ in how they group the products and
// update the second row. see the callers in stack_rotate.cpp
inline float turned_back(float row, float other, float s, float c)
{
    float negative = -s;
    return negative * row + other * c;
}

// rotate two three-component rows by sine s and cosine c. the first becomes row
// * c + other * s and the second becomes other * c - row * s
inline void rows_rotate(float *row, float *other, float s, float c)
{
    float x = row[0];
    float y = row[1];
    float z = row[2];
    row[0] = other[0] * s + x * c;
    row[1] = other[1] * s + y * c;
    row[2] = other[2] * s + z * c;
    float negative = -s;
    x = negative * x;
    y = negative * y;
    z = negative * z;
    other[0] = x + other[0] * c;
    other[1] = y + other[1] * c;
    other[2] = z + other[2] * c;
}
inline void rows_rotate_compound(float *row, float *other, float s, float c)
{
    float x = row[0];
    float y = row[1];
    float z = row[2];
    row[0] = other[0] * s + x * c;
    row[1] = other[1] * s + y * c;
    row[2] = other[2] * s + z * c;
    float negative = -s;
    other[0] *= c;
    other[0] += negative * x;
    other[1] *= c;
    other[1] += negative * y;
    other[2] *= c;
    other[2] += negative * z;
}
inline void rows_rotate_by_element(float *row, float *other, float s, float c)
{
    float x = row[0];
    float y = row[1];
    float z = row[2];
    row[0] = other[0] * s + x * c;
    row[1] = other[1] * s + y * c;
    row[2] = other[2] * s + z * c;
    other[0] = turned_back(x, other[0], s, c);
    other[1] = turned_back(y, other[1], s, c);
    other[2] = turned_back(z, other[2], s, c);
}
inline void rows_rotate_parenthesized(float *row, float *other, float s,
                                      float c)
{
    float x = row[0];
    float y = row[1];
    float z = row[2];
    row[0] = (other[0] * s) + (x * c);
    row[1] = (other[1] * s) + (y * c);
    row[2] = (other[2] * s) + (z * c);
    other[0] = ((-s) * x) + (other[0] * c);
    other[1] = ((-s) * y) + (other[1] * c);
    other[2] = ((-s) * z) + (other[2] * c);
}
inline void rows_rotate_bare(float *row, float *other, float s, float c)
{
    float x = row[0];
    float y = row[1];
    float z = row[2];
    row[0] = other[0] * s + x * c;
    row[1] = other[1] * s + y * c;
    row[2] = other[2] * s + z * c;
    float negative = -s;
    other[0] = negative * x + other[0] * c;
    other[1] = negative * y + other[1] * c;
    other[2] = negative * z + other[2] * c;
}
// select two matrix rows by MATRIX_ROW_ offset
inline void matrix_rows_rotate(Matrix *matrix, int row, int other, float s,
                               float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = matrix->m[other] * s + x * c;
    matrix->m[row + 1] = matrix->m[other + 1] * s + y * c;
    matrix->m[row + 2] = matrix->m[other + 2] * s + z * c;
    float negative = -s;
    x = negative * x;
    y = negative * y;
    z = negative * z;
    matrix->m[other] = x + matrix->m[other] * c;
    matrix->m[other + 1] = y + matrix->m[other + 1] * c;
    matrix->m[other + 2] = z + matrix->m[other + 2] * c;
}
inline void matrix_rows_rotate_radians(Matrix *matrix, int row, int other,
                                       float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    rows_rotate_by_element(&matrix->m[row], &matrix->m[other], s, c);
}

inline void matrix_rows_rotate_by_address(Matrix *matrix, int row, float *other,
                                          float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = other[0] * s + x * c;
    matrix->m[row + 1] = other[1] * s + y * c;
    matrix->m[row + 2] = other[2] * s + z * c;
    other[0] = turned_back(x, other[0], s, c);
    other[1] = turned_back(y, other[1], s, c);
    other[2] = turned_back(z, other[2], s, c);
}

inline void matrix_rows_rotate_by_element(Matrix *matrix, int row, int other,
                                          float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = matrix->m[other] * s + x * c;
    matrix->m[row + 1] = matrix->m[other + 1] * s + y * c;
    matrix->m[row + 2] = matrix->m[other + 2] * s + z * c;
    matrix->m[other] = turned_back(x, matrix->m[other], s, c);
    matrix->m[other + 1] = turned_back(y, matrix->m[other + 1], s, c);
    matrix->m[other + 2] = turned_back(z, matrix->m[other + 2], s, c);
}

// turn matrix about one of its own axes
void matrix_rotate_x_angle_in(Matrix *matrix, int angle);
void matrix_rotate_x_radians_in(Matrix *matrix, float radians);
void matrix_rotate_y_angle_in(Matrix *matrix, int angle);
void matrix_rotate_y_radians_in(Matrix *matrix, float radians);
void matrix_rotate_z_angle_in(Matrix *matrix, int angle);
void matrix_rotate_z_radians_in(Matrix *matrix, float radians);

inline void matrix_rotate_y_angle_in_inline(Matrix *matrix, int angle)
{
    float radians = ANGLE_RADIANS(angle);
    float c = cosf(radians);
    float s = sinf(radians);
    float x = matrix->m[8];
    float y = matrix->m[9];
    float z = matrix->m[10];
    matrix->m[8] = (matrix->m[0] * s) + (x * c);
    matrix->m[9] = (matrix->m[1] * s + (y * c));
    matrix->m[10] = (matrix->m[2] * s + (z * c));
    float negative = -s;
    matrix->m[0] = (negative * x + matrix->m[0] * c);
    matrix->m[1] = (negative * y + matrix->m[1] * c);
    matrix->m[2] = (negative * z + matrix->m[2] * c);
}
inline void matrix_rotate_z_angle_in_inline(Matrix *matrix, int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    float x = matrix->m[0];
    float y = matrix->m[1];
    float z = matrix->m[2];
    matrix->m[0] = (matrix->m[4] * s) + (x * c);
    matrix->m[1] = (matrix->m[5] * s) + (y * c);
    matrix->m[2] = (matrix->m[6] * s) + (z * c);
    matrix->m[4] = ((-s) * x) + (matrix->m[4] * c);
    matrix->m[5] = ((-s) * y) + (matrix->m[5] * c);
    matrix->m[6] = ((-s) * z) + (matrix->m[6] * c);
}

// rotate about a unit axis in local space using the supplied sine and cosine
void __stdcall matrix_rotate_axis_in(Matrix *matrix, const float *axis,
                                     float sine, float cosine);
void matrix_rotate_axis_angle_in(Matrix *matrix, const float *axis, int angle);
inline void matrix_rotate_axis_angle_in_inline(Matrix *matrix,
                                               const float *axis, int angle)
{
    float s, c;
    angle_sin_cos(angle, &s, &c);
    matrix_rotate_axis_in(matrix, axis, s, c);
}

// the following functions need one free stack slot and preserve the current
// matrix. align all matrices. input and output may alias. only
// matrix_rotate_axis_radians_to accepts non-rigid transforms

// rotate the input about a nonzero local axis by the given angle in radians
void matrix_rotate_axis_radians_to(Matrix *to, const Matrix *from,
                                   const Vector *axis, float radians);
// align the selected axis with direction, reversing direction if away is set.
// return a local unit axis (w undefined) and an angle in [0, pi]
//
// supply a near-unit direction. ignore perpendicular components of length 0.01
// or less. aligned axes and directions that short give zero outputs
void axis_rotation_to_direction(Vector *about, float *radians,
                                const Vector *direction, int axis,
                                const Matrix *matrix, int away);
// rotate the matrix to align its y axis with direction
void matrix_rotate_y_to_direction(Matrix *to, const Matrix *matrix,
                                  const Vector *direction);
// rotate about local y to align z with the projection of direction onto the xz
// plane. a direction parallel to y leaves the matrix unchanged
void matrix_yaw_toward(Matrix *matrix, const float *direction);

#endif
