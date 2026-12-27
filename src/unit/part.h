#ifndef UNIT_PART_H
#define UNIT_PART_H

#include "model/model.h"
#include "model/node.h"
#include "unit/unit.h"

struct UnitPartId {
    unsigned char unit; // UNIT_NONE for no unit
    unsigned char part; // UNIT_WHOLE for the whole unit
};

// return 0 for hidden units, unused slots and models without nodes
int unit_part_count(Unit *unit);
// for each active part with part_used set, visit it and then the first node of
// each child mesh outside the part range. stop when visit returns 0
void unit_parts_visit(Unit *unit, NodeVisitor visit, void *context);

// first_child of the focus entry selects the part other units aim at. return
// null if the unit is free or lacks a model or focus entry
//
// @hack link: force inlining in unit_look_target_choose and motion_turn_aim
// instead of relying on plain inline
__forceinline PartTreeEntry *unit_focus_entry(Unit *unit)
{
    if (unit->family == UNIT_NO_FAMILY || unit->model == 0) {
        return 0;
    }
    return model_tree_entry(unit->model, PART_TREE_FOCUS);
}

// focus part index, default 0
unsigned short unit_focus_part(unsigned char index);
// objects use their position instead of a focus part
void unit_focus_point(Vector *to, int index);

#endif
