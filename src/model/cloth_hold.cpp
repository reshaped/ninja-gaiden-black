#include "model/cloth.h"
#include "model/node.h"
#include "unit/part.h"
#include "unit/unit.h"

void unit_cloths_hold_set(Unit *unit, int hold);

void units_cloths_hold_set(int index, int hold)
{
    if (index < UNITS) {
        unit_cloths_hold_set(&units[index], hold);
        return;
    }
    for (int i = 0; i < UNITS; i++) {
        unit_cloths_hold_set(&units[i], hold);
    }
}

void unit_cloths_hold_set(Unit *unit, int hold)
{
    int count = unit_part_count(unit);
    for (int i = 0; i < count; i++) {
        if (unit->part_used[i]) {
            ClothSet *set = unit->part_nodes[i]->cloths;
            if (set) {
                set->hold = hold;
            }
        }
    }
}
