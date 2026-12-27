// double-precision inverse DCT for the reference matrix in mpv/idct.c

#include <math.h>
#include "sofdec/dct.h"

#define BLOCK_SIDE 8
// normalize the rows of the cosine basis
#define SCALE_0 0.35355339059327379 // DC, 1 / sqrt(8)
#define SCALE_N 0.5 // AC
// pi / 8
#define SAMPLE_ANGLE 0.39269908169872414

typedef double DctRow[BLOCK_SIDE];

// library and build tool versions
const char dct_version_text[77] = {
#include "sofdec/dct/dct_version_text.inc"
};

const unsigned __int64 unread_3e8350[2] = {
#include "sofdec/dct/unread_3e8350.inc"
};

const char *dct_init_version = 0;

DctRow dct_cosines_transposed[BLOCK_SIDE] = {0};

// cosine basis indexed by frequency, then sample
DctRow dct_cosines[BLOCK_SIDE] = {0};

const char *dct_version = 0;

void dct_init(void)
{
    int i;
    int j;
    dct_init_version = dct_get_version();
    for (i = 0; i < BLOCK_SIDE; i++) {
        double scale = i == 0 ? SCALE_0 : SCALE_N;
        for (j = 0; j < BLOCK_SIDE; j++) {
            dct_cosines_transposed[j][i] = dct_cosines[i][j] =
                cos((j + 0.5) * i * SAMPLE_ANGLE) * scale;
        }
    }
}

// out = transpose(basis) * in * basis
void dct_transform(DctRow *in, DctRow *out, DctRow *basis)
{
    double rows[BLOCK_SIDE][BLOCK_SIDE];
    int i;
    int j;
    int k;
    for (i = 0; i < BLOCK_SIDE; i++) {
        for (j = 0; j < BLOCK_SIDE; j++) {
            double sum = 0.0;
            for (k = 0; k < BLOCK_SIDE; k++) {
                sum += in[i][k] * basis[k][j];
            }
            rows[i][j] = sum;
        }
    }
    for (i = 0; i < BLOCK_SIDE; i++) {
        for (j = 0; j < BLOCK_SIDE; j++) {
            double sum = 0.0;
            for (k = 0; k < BLOCK_SIDE; k++) {
                sum += rows[k][i] * basis[k][j];
            }
            out[j][i] = sum;
        }
    }
}

void dct_inverse(double *in, double *out)
{
    dct_transform((DctRow *)in, (DctRow *)out, dct_cosines);
}

const char *dct_get_version(void)
{
    dct_version = dct_version_text;
    return dct_version;
}

void dct_clear(int *values)
{
    values[0] = 0;
    values[1] = 0;
    values[2] = 0;
    values[3] = 0;
}
