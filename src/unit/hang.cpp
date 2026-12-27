#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/place.h"
#include "unit/unit.h"

int unit_hang_matrix(Unit *unit, Matrix *to, float *position)
{
    unsigned char index = unit->carrier;
    // @hack redundant: index >= UNITS includes UNIT_NONE
    if (index == UNIT_NONE || index >= UNITS) {
        return 0;
    }
    Unit *carrier = &units[index];
    if (carrier->family == UNIT_NO_FAMILY) {
        return 0;
    }
    // Vector rows let vector_normalize work in place and guarantee the 16-byte
    // alignment matrix_copy_inline needs. Matrix alone has no such guarantee
    Vector rows[4];
    matrix_base_get((Matrix *)rows);
    matrix_stack_push();
    matrix_load_at(&carrier->matrices[0], carrier->position);
    unsigned char part = unit->carrier_part;
    if (part < UNIT_PARTS) {
        matrix_product(&matrix_current,
                       &carrier->matrices[UNIT_OWN_MATRICES + part],
                       &matrix_current);
    }
    position[0] = matrix_current.m[12];
    position[1] = matrix_current.m[13];
    position[2] = matrix_current.m[14];
    matrix_copy_rotation(&rows[0].x, matrix_current.m);
    matrix_pop(1);
    vector_normalize(&rows[0], &rows[0]);
    vector_normalize(&rows[1], &rows[1]);
    vector_normalize(&rows[2], &rows[2]);
    matrix_copy_inline(to, (Matrix *)rows);
    return 1;
}
