#include "character/info.h"
#include "character/links.h"
#include "character/state.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/place.h"
#include "unit/unit.h"

// attachment point for CHAR_TAN_K in part 0 of CHAR_TAN_H
Vector tank_hang_offset = {
#include "character/tank_attach/tank_hang_offset.inc"
};

int tank_attach(Unit *unit)
{
    for (int i = 0; i < UNITS; i++) {
        // @hack redundant: the loop keeps i below UNITS, so character_at can
        // replace character_in_range_signed and its range test
        Unit *other = character_in_range_signed(i);
        if (!other) {
            continue;
        }
        if (other->kind == CHAR_TANK) {
            character_infos[unit->record].group =
                character_infos[other->record].group;
        }
        if (other->kind == CHAR_TAN_H) {
            int index = unit_index(unit);
            __declspec(align(16)) Matrix matrix;
            matrix_push_base();
            matrix_translate(&tank_hang_offset.x);
            matrix_copy_inline(&matrix, &matrix_current);
            matrix_stack_pop();
            unit_hang_from(index, i, 0, &matrix);
        }
    }
    return 1;
}
