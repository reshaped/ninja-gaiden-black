#include "character/links.h"
#include "character/state.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/place.h"
#include "unit/unit.h"

// @hack spelling: pass a pointer through a helper instead of passing three
// floats to matrix_translate_xyz_inline
static inline void matrix_translate_xyz_by(const float *offset)
{
    matrix_translate_xyz_inline(offset[0], offset[1], offset[2]);
}

void unit_place_on(int mode, Unit *carrier, Unit *unit, unsigned char part,
                   Matrix *matrix)
{
    if (mode == UNIT_PLACE_MOVING) {
        return;
    }
    Unit *base = carrier;
    if (part >= LINKED_PART) {
        CharacterState *state = &character_states[carrier->record];
        int linked = part / LINKED_PART - 1;
        if (state->linked.count > linked) {
            base = state->linked.units[linked];
        }
        part %= LINKED_PART;
    }
    matrix_stack_push();
    matrix_load_at(&base->matrices[0], base->position);
    if (part != UNIT_WHOLE && base->part_count > part) {
        Matrix scaled;
        matrix_copy_inline(&scaled, &base->matrices[UNIT_OWN_MATRICES + part]);
        vector_scale((Vector *)&scaled.m[12], (Vector *)&scaled.m[12],
                     base->scale);
        scaled.m[15] = 1.0F;
        matrix_product(&matrix_current, &scaled, &matrix_current);
    } else {
        Vector back;
        vector_scale(&back, &base->vectors[0], -1.0F);
        matrix_translate_xyz_by(&back.x);
    }
    // @hack spelling: give scaled its own scope despite the distinct
    // declarations
    {
        Matrix scaled;
        matrix_copy_inline(&scaled, matrix);
        vector_scale((Vector *)&scaled.m[12], (Vector *)&scaled.m[12],
                     base->scale);
        scaled.m[15] = 1.0F;
        matrix_product(&matrix_current, &scaled, &matrix_current);
    }
    if (part == UNIT_WHOLE) {
        matrix_translate(unit->root_offset);
    }
    Matrix placed;
    matrix_copy_inline(&placed, &matrix_current);
    matrix_pop(1);
    matrix_copy_rotation(unit->matrices[0].m, placed.m);
    floats3_copy(unit->position, &placed.m[12]);
    if (unit->kind == CHAR_HYU_R || unit->kind == CHAR_HYU_L) {
        matrix_copy_rotation(unit->matrices[0].m, base->matrices[0].m);
    }
    matrix_push_base();
    matrix_load_at(&unit->matrices[0], unit->position);
    for (int i = 0; i < unit->part_count; i++) {
        matrix_stack_push();
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + i],
                       &matrix_current);
        floats3_copy(&unit->points[i].x, &matrix_current.m[12]);
        matrix_stack_pop();
    }
    matrix_stack_pop();
}
