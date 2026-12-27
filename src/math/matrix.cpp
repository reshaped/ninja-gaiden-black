#include <math.h>
#include "math/angle.h"
#include "math/float_step.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"

Matrix matrix_work;

// scratch for matrix_rotate_axis_in
Matrix matrix_axis_turn;

float acos_clamped(float cosine)
{
    if (cosine >= 1.0F) {
        return 0.0F;
    }
    if (cosine <= -1.0F) {
        return HALF_TURN_RADIANS;
    }
    return acos(cosine);
}

void __fastcall matrix_copy(Matrix *to, const Matrix *from)
{
    matrix_copy_inline(to, from);
}

void __stdcall matrix_copy_rotation(float *to, const float *from)
{
    float *t = to;
    const float *f = from;
    for (int row = 0; row < 3; row++) {
        *t++ = *f++;
        *t++ = *f++;
        *t++ = *f++;
        t++;
        f++;
    }
}

// @asm operand: from, matrix and to are each loaded from the stack into eax,
// one after another
void floats4_transform(float *to, const float *from, const Matrix *matrix)
{
#ifdef NGB_ARM64
    Vector input = {from[0], from[1], from[2], from[3]};
    Vector output;
    vector_transform_inline(&output, &input, matrix);
    floats4_set(to, output.x, output.y, output.z, output.w);
#else
    // clang-format off
    __asm {
        mov eax, from
        movups xmm2, [eax]
        mov eax, matrix
        movaps xmm1, xmm2
        shufps xmm2, xmm2, 0
        mulps xmm2, [eax]
        movaps xmm3, xmm1
        shufps xmm1, xmm1, 0x55
        mulps xmm1, [eax + 0x10]
        movaps xmm4, xmm3
        shufps xmm3, xmm3, 0xaa
        mulps xmm3, [eax + 0x20]
        shufps xmm4, xmm4, 0xff
        mulps xmm4, [eax + 0x30]
        mov eax, to
        addps xmm2, xmm1
        addps xmm2, xmm3
        addps xmm2, xmm4
        movups [eax], xmm2
    }
    // clang-format on
#endif
}

void __stdcall matrix_inverse_rigid(Matrix *to, const Matrix *from)
{
    Vector back;
    back.x = -from->m[12];
    back.y = -from->m[13];
    back.z = -from->m[14];
    matrix_copy_inline(to, from);
    float held = from->m[1];
    to->m[1] = from->m[4];
    to->m[4] = held;
    held = to->m[2];
    to->m[2] = from->m[8];
    to->m[8] = held;
    held = to->m[6];
    to->m[6] = from->m[9];
    to->m[9] = held;
    floats4_set(&to->m[12], 0.0F, 0.0F, 0.0F, 1.0F);
    point_transform(&to->m[12], &back.x, to);
}

void matrix_multiply_rotation(float *to, const float *a, const float *b)
{
    float *out = to == a || to == b ? matrix_work.m : to;
    float *p = out;
    const float *x = a;
    const float *y = x + 4;
    const float *z = y + 4;
    for (int i = 0; i < 3; i++) {
        const float *row = &b[i * 4];
        for (int j = 0; j < 2; j++) {
            *p++ = (x[j] * row[0]) + (y[j] * row[1]) + (z[j] * row[2]);
        }
        *p++ = (x[2] * row[0]) + (y[2] * row[1]) + (z[2] * row[2]);
        p++;
    }
    if (to != out) {
        matrix_copy_rotation(to, out);
    }
}

void matrix_angle_units_xyz(int *angles, const Matrix *matrix)
{
    if (!matrix) {
        matrix = &matrix_current;
    }
    // @hack type: square each component in double precision
    float length =
        sqrt(FLOAT_STEP(FLOAT_STEP((double)matrix->m[6] * matrix->m[6]) +
                        FLOAT_STEP((double)matrix->m[10] * matrix->m[10])));
    angles[0] = (int)(atan2(matrix->m[6], matrix->m[10]) * RADIANS_TO_ANGLE);
    angles[1] = (int)(-atan2(matrix->m[2], length) * RADIANS_TO_ANGLE);
    angles[2] = (int)(atan2(matrix->m[1], matrix->m[0]) * RADIANS_TO_ANGLE);
}

void matrix_angle_radians_xyz(float *angles, const Matrix *matrix)
{
    if (!matrix) {
        matrix = &matrix_current;
    }
    // @hack type: take the square root in double precision
    //
    // @hack link: keep the parentheses on each square for
    // effect_hit_debris_start
    float length = sqrt((double)((matrix->m[6] * matrix->m[6]) +
                                 (matrix->m[10] * matrix->m[10])));
    angles[0] = atan2f(matrix->m[6], matrix->m[10]);
    angles[1] = -atan2f(matrix->m[2], length);
    angles[2] = atan2f(matrix->m[1], matrix->m[0]);
}

void matrix_angle_units_yxz(int *angles, const Matrix *matrix)
{
    if (!matrix) {
        matrix = &matrix_current;
    }
    float length =
        sqrt(matrix->m[4] * matrix->m[4] + matrix->m[5] * matrix->m[5]);
    angles[0] = (int)(atan2(matrix->m[6], length) * RADIANS_TO_ANGLE);
    angles[1] = (int)(-atan2(matrix->m[2], matrix->m[10]) * RADIANS_TO_ANGLE);
    angles[2] = (int)(-atan2(matrix->m[4], matrix->m[5]) * RADIANS_TO_ANGLE);
}

void __stdcall matrix_rotate_axis_in(Matrix *matrix, const float *axis,
                                     float sine, float cosine)
{
    // Rodrigues' formula: a turn of sine s and cosine c about the unit axis k
    // takes each axis e to c e + (1 - c)(k . e) k + s (k x e)
    float versine = 1.0F - cosine;
    float x = axis[0];
    float y = axis[1];
    float z = axis[2];
    float xs = x * sine;
    float ys = y * sine;
    float zs = z * sine;
    float xv = x * versine;
    float yv = y * versine;
    float zv = z * versine;
    matrix_axis_turn.m[0] = xv * x + cosine;
    matrix_axis_turn.m[1] = xv * y + zs;
    matrix_axis_turn.m[2] = xv * z - ys;
    matrix_axis_turn.m[3] = 0.0F;
    matrix_axis_turn.m[4] = yv * x - zs;
    matrix_axis_turn.m[5] = yv * y + cosine;
    matrix_axis_turn.m[6] = yv * z + xs;
    matrix_axis_turn.m[7] = 0.0F;
    matrix_axis_turn.m[8] = zv * x + ys;
    matrix_axis_turn.m[9] = zv * y - xs;
    matrix_axis_turn.m[10] = zv * z + cosine;
    matrix_axis_turn.m[11] = 0.0F;
    matrix_multiply_rotation(matrix->m, matrix->m, matrix_axis_turn.m);
}

void matrix_rotate_x_angle_in(Matrix *matrix, int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    float x = matrix->m[4];
    float y = matrix->m[5];
    float z = matrix->m[6];
    matrix->m[4] = (matrix->m[8] * s) + (x * c);
    matrix->m[5] = (matrix->m[9] * s) + (y * c);
    matrix->m[6] = (matrix->m[10] * s) + (z * c);
    matrix->m[8] = ((-s) * x) + (matrix->m[8] * c);
    matrix->m[9] = ((-s) * y) + (matrix->m[9] * c);
    matrix->m[10] = ((-s) * z) + (matrix->m[10] * c);
}

void matrix_rotate_x_radians_in(Matrix *matrix, float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    float x = matrix->m[4];
    float y = matrix->m[5];
    float z = matrix->m[6];
    matrix->m[4] = (matrix->m[8] * s) + (x * c);
    matrix->m[5] = (matrix->m[9] * s) + (y * c);
    matrix->m[6] = (matrix->m[10] * s) + (z * c);
    matrix->m[8] = ((-s) * x) + (matrix->m[8] * c);
    matrix->m[9] = ((-s) * y) + (matrix->m[9] * c);
    matrix->m[10] = ((-s) * z) + (matrix->m[10] * c);
}

void matrix_rotate_y_angle_in(Matrix *matrix, int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    // @hack link: calling rows_rotate_parenthesized changes piece_billboard
    float x = matrix->m[8];
    float y = matrix->m[9];
    float z = matrix->m[10];
    matrix->m[8] = (matrix->m[0] * s) + (x * c);
    matrix->m[9] = (matrix->m[1] * s) + (y * c);
    matrix->m[10] = (matrix->m[2] * s) + (z * c);
    matrix->m[0] = ((-s) * x) + (matrix->m[0] * c);
    matrix->m[1] = ((-s) * y) + (matrix->m[1] * c);
    matrix->m[2] = ((-s) * z) + (matrix->m[2] * c);
}

void matrix_rotate_y_radians_in(Matrix *matrix, float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    // @hack link: calling rows_rotate_parenthesized changes
    // matrix_turn_and_tilt
    float x = matrix->m[8];
    float y = matrix->m[9];
    float z = matrix->m[10];
    matrix->m[8] = (matrix->m[0] * s) + (x * c);
    matrix->m[9] = (matrix->m[1] * s) + (y * c);
    matrix->m[10] = (matrix->m[2] * s) + (z * c);
    matrix->m[0] = ((-s) * x) + (matrix->m[0] * c);
    matrix->m[1] = ((-s) * y) + (matrix->m[1] * c);
    matrix->m[2] = ((-s) * z) + (matrix->m[2] * c);
}

void matrix_rotate_z_angle_in(Matrix *matrix, int angle)
{
    // @hack link: calling matrix_rotate_z_angle_in_inline changes
    // piece_flakes_start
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

void matrix_rotate_z_radians_in(Matrix *matrix, float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    // @hack link: calling rows_rotate_parenthesized changes actor_matrix_turn_z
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
