// the part of an object nearest a point

#include "math/matrix_stack.h"
#include "math/vector.h"
#include "object/object.h"
#include "unit/unit.h"

#define NEAREST_REACH 10000.0F

unsigned char object_part_nearest(unsigned char index, const Vector *point)
{
    unsigned char result = 0;
    Unit *unit = &units[index];
    if (unit->family == UNIT_OBJECT) {
        matrix_push(0);
        float best_squared = NEAREST_REACH * NEAREST_REACH;
        unsigned char nearest = UNIT_PARTS; // none found
        matrix_load_at(unit->matrices, unit->position);
        for (unsigned int i = 0; i < UNIT_PARTS; i++) {
            if (unit->part_used[i]) {
                Vector at;
                matrix_current_transform_point(&at.x, &unit->points[i].x);
                float distance_squared =
                    vector_distance_squared_inline(point, &at);
                if (distance_squared < best_squared) {
                    best_squared = distance_squared;
                    nearest = i;
                }
            }
        }
        if (nearest != UNIT_PARTS) {
            result = nearest;
        }
        matrix_pop(1);
    }
    return result;
}
