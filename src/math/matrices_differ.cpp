#include "math/matrix.h"

int matrices_differ(const Matrix *a, const Matrix *b)
{
    int result = 0;
    const float *p = a->m;
    const float *q = b->m;
    for (int i = 0; i < 16; i++) {
        if (*p++ != *q++) {
            result = 1;
            break;
        }
    }
    return result;
}
