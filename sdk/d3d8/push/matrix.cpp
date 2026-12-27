// a matrix command stores all 16 floats in column-major order

#include <d3d8types.h>
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"

void command_write_matrix(PushWord *to, unsigned int command,
                          const D3DMATRIX *matrix)
{
    to[0] = command;
    // @hack type: pointer casts read the float bits that float_bits
    // already provides
    to[1] = *(const unsigned int *)&matrix->m[0][0];
    to[2] = *(const unsigned int *)&matrix->m[1][0];
    to[3] = *(const unsigned int *)&matrix->m[2][0];
    to[4] = *(const unsigned int *)&matrix->m[3][0];
    to[5] = *(const unsigned int *)&matrix->m[0][1];
    to[6] = *(const unsigned int *)&matrix->m[1][1];
    to[7] = *(const unsigned int *)&matrix->m[2][1];
    to[8] = *(const unsigned int *)&matrix->m[3][1];
    to[9] = *(const unsigned int *)&matrix->m[0][2];
    to[10] = *(const unsigned int *)&matrix->m[1][2];
    to[11] = *(const unsigned int *)&matrix->m[2][2];
    to[12] = *(const unsigned int *)&matrix->m[3][2];
    to[13] = *(const unsigned int *)&matrix->m[0][3];
    to[14] = *(const unsigned int *)&matrix->m[1][3];
    to[15] = *(const unsigned int *)&matrix->m[2][3];
    to[16] = *(const unsigned int *)&matrix->m[3][3];
}
