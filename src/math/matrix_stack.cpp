#include <xmmintrin.h>
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/vector.h"

Matrix matrix_base;

Matrix matrix_current;

Matrix matrix_stack[MATRIX_STACK_DEPTH];

void matrix_stack_reset(void)
{
    matrix_stack_first = &matrix_stack[0];
    matrix_top = matrix_stack_end = &matrix_stack[MATRIX_STACK_DEPTH];
    matrix_identity(&matrix_base);
    matrix_load_base();
}

void __stdcall matrix_push(const Matrix *matrix)
{
    matrix_stack_push();
    if (matrix) {
        // @hack link: calling matrix_load here changes tailon_a_swings_draw
        matrix_copy_inline(&matrix_current, matrix);
    }
}

void __stdcall matrix_push_base(void)
{
    matrix_push_base_inline();
}

void __stdcall matrix_pop(int count)
{
    count--;
    if (count > 0) {
        matrix_top += count;
    }
    matrix_stack_pop();
}

void __fastcall matrix_load_at(const Matrix *matrix, float *position)
{
    // @hack link: calling matrix_load here changes effect_da_stamp_draw
    matrix_copy_inline(&matrix_current, matrix);
    position[3] = 1.0F;
    matrix_current.m[12] = position[0];
    matrix_current.m[13] = position[1];
    matrix_current.m[14] = position[2];
}

void matrix_translate_xyz(float x, float y, float z)
{
    // @hack link: calling matrix_translate_xyz_in here changes
    // spread_feature_queue
    float *m = matrix_current.m;
    float along_x, along_y, along_z;
    along_x = m[0] * x;
    along_y = m[4] * y;
    along_z = m[8] * z;
    m[12] = along_x + along_y + along_z + m[12];
    m++;
    along_x = m[0] * x;
    along_y = m[4] * y;
    along_z = m[8] * z;
    m[12] = along_x + along_y + along_z + m[12];
    m++;
    along_x = m[0] * x;
    along_y = m[4] * y;
    along_z = m[8] * z;
    m[12] = along_x + along_y + along_z + m[12];
}

void matrix_translate(const float *offset)
{
    matrix_translate_xyz(offset[0], offset[1], offset[2]);
}

void __stdcall matrix_move(const float *offset)
{
    // @hack link: indexing the translation row changes
    // effect_doku_burst_dragn_draw
    float *m = matrix_current.m;
    m[12] += offset[0];
    m++;
    m[12] += offset[1];
    m++;
    m[12] += offset[2];
}

void matrix_scale(float x, float y, float z)
{
    // @hack link: indexing the rows changes effect_gun_blast_draw
    float *m = matrix_current.m;
    for (int i = 0; i < 3; i++, m++) {
        m[0] *= x;
        m[4] *= y;
        m[8] *= z;
    }
}

void __stdcall matrix_scale_by(const float *scale)
{
    float *m = matrix_current.m;
    for (int i = 0; i < 3; i++, m++) {
        m[0] *= scale[0];
        m[4] *= scale[1];
        m[8] *= scale[2];
    }
}

void __stdcall matrix_apply_points(Vector *to, const Vector *from, int count)
{
    for (int i = 0; i < count; i++) {
        matrix_current_transform_point(&(to++)->x, &(from++)->x);
    }
}

// matrix_load_inverse by elimination, with scaled partial pivoting, on a copy
// of from in matrix_work. a row here is a column of from: row r is
// m[r], m[r + 4], m[r + 8] and m[r + 12]. row k of the inverse is the solution
// for the identity's column k
void __stdcall matrix_load_inverse_lu(const Matrix *from)
{
    int order[4]; // the row taken for each pivot
    float scale[4]; // 1 over the largest magnitude in each row
    Matrix *work = &matrix_work;
    matrix_copy_inline(work, from);
    float largest;
    float magnitude;
    int i;
    int j;
    for (i = 0; i < 4; i++) {
        largest = 0.0F;
        for (j = 0; j < 4; j++) {
            magnitude = work->m[j * 4 + i];
            magnitude = ABS(magnitude);
            if (magnitude > largest) {
                largest = magnitude;
            }
        }
        if (largest == 0.0F) {
            return;
        }
        order[i] = i;
        scale[i] = 1.0F / largest;
    }
    // a pivot of 0 below returns with only these written. the substitutions
    // overwrite them otherwise
    matrix_current._14 = 0.0F;
    matrix_current._24 = 0.0F;
    matrix_current._34 = 0.0F;
    matrix_current._41 = 0.0F;
    matrix_current._42 = 0.0F;
    matrix_current._43 = 0.0F;
    matrix_current._44 = 1.0F;
    float *column;
    int k;
    int row;
    for (k = 0; k < 4; k++) {
        // column[r] is row r's float in column k
        column = &work->m[k * 4];
        largest = -1.0F;
        int best = 0;
        for (i = k; i < 4; i++) {
            int candidate = order[i];
            magnitude = column[candidate];
            magnitude = 0.0F < magnitude ? magnitude : -magnitude;
            magnitude = scale[candidate] * magnitude;
            if (magnitude > largest) {
                largest = magnitude;
                best = i;
            }
        }
        row = order[best];
        if (best != k) {
            order[best] = order[k];
            order[k] = row;
        }
        float pivot = column[row];
        if (pivot == 0.0F) {
            return;
        }
        // each row not yet taken subtracts its multiple of the pivot's row, and
        // keeps the multiple in column k
        for (i = k + 1; i < 4; i++) {
            int below = order[i];
            float inverse = 1.0F / pivot;
            float factor = inverse * column[below];
            column[below] = factor;
            for (j = k + 1; j < 4; j++) {
                work->m[j * 4 + below] -= work->m[j * 4 + row] * factor;
            }
        }
    }
    for (k = 0; k < 4; k++) {
        // solve for row k of the current matrix: forward through the multiples,
        // then back through the pivots
        column = &matrix_current.m[k * 4];
        for (i = 0; 4 > i; i++) {
            row = order[i];
            float sum = row == k ? 1.0F : 0.0F;
            for (j = 0; j < i; j++) {
                sum -= work->m[j * 4 + row] * column[j];
            }
            column[i] = sum;
        }
        for (i = 3; i >= 0; i--) {
            row = order[i];
            float sum = column[i];
            for (j = i + 1; j < 4; j++) {
                sum -= column[j] * work->m[j * 4 + row];
            }
            column[i] = sum / work->m[i * 4 + row];
        }
    }
}

void __stdcall matrix_load_inverse(const Matrix *from)
{
    const float *src = from->m;
    // set all bits for columns of from with a nonzero entry in the first three
    // rows
    __declspec(align(16)) int nonzero[4];
    // @asm operand: src is stored to the stack and loaded from it into the
    // register the block names
#ifdef NGB_ARM64
    for (int i = 0; i < 4; i++) {
        nonzero[i] =
            (src[i] != 0 || src[i + 4] != 0 || src[i + 8] != 0) ? -1 : 0;
    }
#else
    // clang-format off
    __asm {
        mov eax, src
        movaps xmm1, [eax]
        xorps xmm0, xmm0
        movaps xmm3, [eax + 0x10]
        xorps xmm2, xmm2
        movaps xmm5, [eax + 0x20]
        cmpneqps xmm0, xmm1
        xorps xmm4, xmm4
        cmpneqps xmm2, xmm3
        orps xmm0, xmm2
        cmpneqps xmm4, xmm5
        lea eax, nonzero
        orps xmm0, xmm4
        movaps [eax], xmm0
    }
    // clang-format on
#endif
    // row0 to row3 are from's columns, row1 and row3 with their halves swapped.
    // minor0 to minor3 become the inverse's rows times the determinant
    __m128 minor0, minor1, minor2, minor3;
    __m128 row0, row1, row2, row3;
    __m128 det, tmp1, product;
    // @bug logic: any nonzero entry in the first three rows takes the LU path
    // and returns. the cofactor path runs only on singular matrices with three
    // zero rows, producing NaNs
    if (nonzero[0] || nonzero[1] || nonzero[2] || nonzero[3]) {
        matrix_load_inverse_lu(from);
        return;
    }
    // the inverse by cofactors, in the names and order of Intel's application
    // note on inverting a 4x4 matrix with SSE
#ifdef NGB_ARM64
    tmp1 = row1 = row3 = _mm_set_ss(0);
#endif
    tmp1 = _mm_loadh_pi(_mm_loadl_pi(tmp1, (const __m64 *)src),
                        (const __m64 *)(src + 4));
    row1 = _mm_loadh_pi(_mm_loadl_pi(row1, (const __m64 *)(src + 8)),
                        (const __m64 *)(src + 12));
    row0 = _mm_shuffle_ps(tmp1, row1, _MM_SHUFFLE(2, 0, 2, 0));
    row1 = _mm_shuffle_ps(row1, tmp1, _MM_SHUFFLE(3, 1, 3, 1));
    tmp1 = _mm_loadh_pi(_mm_loadl_pi(tmp1, (const __m64 *)(src + 2)),
                        (const __m64 *)(src + 6));
    row3 = _mm_loadh_pi(_mm_loadl_pi(row3, (const __m64 *)(src + 10)),
                        (const __m64 *)(src + 14));
    row2 = _mm_shuffle_ps(tmp1, row3, _MM_SHUFFLE(2, 0, 2, 0));
    row3 = _mm_shuffle_ps(row3, tmp1, _MM_SHUFFLE(3, 1, 3, 1));

    tmp1 = _mm_mul_ps(row2, row3);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(2, 3, 0, 1));
    minor0 = _mm_mul_ps(row1, tmp1);
    minor1 = _mm_mul_ps(row0, tmp1);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(1, 0, 3, 2));
    product = _mm_mul_ps(row1, tmp1);
    minor0 = _mm_sub_ps(product, minor0);
    product = _mm_mul_ps(row0, tmp1);
    minor1 = _mm_sub_ps(product, minor1);
    minor1 = _mm_shuffle_ps(minor1, minor1, _MM_SHUFFLE(1, 0, 3, 2));

    tmp1 = _mm_mul_ps(row1, row2);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(2, 3, 0, 1));
    product = _mm_mul_ps(row3, tmp1);
    minor0 = _mm_add_ps(product, minor0);
    minor3 = _mm_mul_ps(row0, tmp1);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(1, 0, 3, 2));
    product = _mm_mul_ps(row3, tmp1);
    minor0 = _mm_sub_ps(minor0, product);
    product = _mm_mul_ps(row0, tmp1);
    minor3 = _mm_sub_ps(product, minor3);
    minor3 = _mm_shuffle_ps(minor3, minor3, _MM_SHUFFLE(1, 0, 3, 2));

    tmp1 =
        _mm_mul_ps(_mm_shuffle_ps(row1, row1, _MM_SHUFFLE(1, 0, 3, 2)), row3);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(2, 3, 0, 1));
    row2 = _mm_shuffle_ps(row2, row2, _MM_SHUFFLE(1, 0, 3, 2));
    product = _mm_mul_ps(row2, tmp1);
    minor0 = _mm_add_ps(product, minor0);
    minor2 = _mm_mul_ps(row0, tmp1);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(1, 0, 3, 2));
    product = _mm_mul_ps(row2, tmp1);
    minor0 = _mm_sub_ps(minor0, product);
    product = _mm_mul_ps(row0, tmp1);
    minor2 = _mm_sub_ps(product, minor2);
    minor2 = _mm_shuffle_ps(minor2, minor2, _MM_SHUFFLE(1, 0, 3, 2));

    tmp1 = _mm_mul_ps(row0, row1);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(2, 3, 0, 1));
    product = _mm_mul_ps(row3, tmp1);
    minor2 = _mm_add_ps(product, minor2);
    product = _mm_mul_ps(row2, tmp1);
    minor3 = _mm_sub_ps(product, minor3);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(1, 0, 3, 2));
    product = _mm_mul_ps(row3, tmp1);
    minor2 = _mm_sub_ps(product, minor2);
    product = _mm_mul_ps(row2, tmp1);
    minor3 = _mm_sub_ps(minor3, product);

    tmp1 = _mm_mul_ps(row0, row3);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(2, 3, 0, 1));
    product = _mm_mul_ps(row2, tmp1);
    minor1 = _mm_sub_ps(minor1, product);
    product = _mm_mul_ps(row1, tmp1);
    minor2 = _mm_add_ps(product, minor2);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(1, 0, 3, 2));
    product = _mm_mul_ps(row2, tmp1);
    minor1 = _mm_add_ps(product, minor1);
    product = _mm_mul_ps(row1, tmp1);
    minor2 = _mm_sub_ps(minor2, product);

    tmp1 = _mm_mul_ps(row0, row2);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(2, 3, 0, 1));
    product = _mm_mul_ps(row3, tmp1);
    minor1 = _mm_add_ps(product, minor1);
    product = _mm_mul_ps(row1, tmp1);
    minor3 = _mm_sub_ps(minor3, product);
    tmp1 = _mm_shuffle_ps(tmp1, tmp1, _MM_SHUFFLE(1, 0, 3, 2));
    product = _mm_mul_ps(row3, tmp1);
    minor1 = _mm_sub_ps(minor1, product);
    product = _mm_mul_ps(row1, tmp1);
    minor3 = _mm_add_ps(product, minor3);

    det = _mm_mul_ps(row0, minor0);
    det = _mm_add_ps(_mm_shuffle_ps(det, det, _MM_SHUFFLE(1, 0, 3, 2)), det);
    det = _mm_add_ss(_mm_shuffle_ps(det, det, _MM_SHUFFLE(2, 3, 0, 1)), det);
    // the determinant's reciprocal, estimated, then refined by a Newton step
    tmp1 = _mm_rcp_ss(det);
    det = _mm_sub_ss(_mm_add_ss(tmp1, tmp1),
                     _mm_mul_ss(det, _mm_mul_ss(tmp1, tmp1)));
    det = _mm_shuffle_ps(det, det, _MM_SHUFFLE(0, 0, 0, 0));
    minor0 = _mm_mul_ps(det, minor0);
    _mm_storel_pi((__m64 *)matrix_current.m, minor0);
    _mm_storeh_pi((__m64 *)(matrix_current.m + 2), minor0);
    minor1 = _mm_mul_ps(det, minor1);
    _mm_storel_pi((__m64 *)(matrix_current.m + 4), minor1);
    _mm_storeh_pi((__m64 *)(matrix_current.m + 6), minor1);
    minor2 = _mm_mul_ps(det, minor2);
    _mm_storel_pi((__m64 *)(matrix_current.m + 8), minor2);
    _mm_storeh_pi((__m64 *)(matrix_current.m + 10), minor2);
    minor3 = _mm_mul_ps(det, minor3);
    _mm_storel_pi((__m64 *)(matrix_current.m + 12), minor3);
    _mm_storeh_pi((__m64 *)(matrix_current.m + 14), minor3);
}

void __stdcall matrix_invert_rigid(void)
{
    Vector back;
    back.x = -matrix_current.m[12];
    back.y = -matrix_current.m[13];
    back.z = -matrix_current.m[14];
    matrix_current.m[15] = 1.0F;
    float held = matrix_current.m[1];
    matrix_current.m[1] = matrix_current.m[4];
    matrix_current.m[4] = held;
    held = matrix_current.m[2];
    matrix_current.m[2] = matrix_current.m[8];
    matrix_current.m[8] = held;
    held = matrix_current.m[6];
    matrix_current.m[6] = matrix_current.m[9];
    matrix_current.m[9] = held;
    matrix_current_transform_direction(&matrix_current.m[12], &back.x);
}

void matrix_rotate_by(const float *rotation)
{
    matrix_multiply_rotation(matrix_current.m, matrix_current.m, rotation);
}
