#include "math/matrix.h"
#include "math/vector.h"

void matrix_orthonormalize(Matrix *matrix)
{
    vector_cross_inline((Vector *)&matrix->_31, (Vector *)&matrix->_11,
                        (Vector *)&matrix->_21);
    vector_cross_inline((Vector *)&matrix->_21, (Vector *)&matrix->_31,
                        (Vector *)&matrix->_11);
    vector_normalize((Vector *)&matrix->_11, (Vector *)&matrix->_11);
    vector_normalize((Vector *)&matrix->_21, (Vector *)&matrix->_21);
    vector_normalize((Vector *)&matrix->_31, (Vector *)&matrix->_31);
}
