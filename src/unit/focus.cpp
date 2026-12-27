#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "unit/part.h"
#include "unit/unit.h"

// @hack spelling: expand unit_focus_entry(&units[index]) here
static inline PartTreeEntry *unit_focus_entry_at(unsigned char index)
{
    if (units[index].family == UNIT_NO_FAMILY || units[index].model == 0) {
        return 0;
    }
    return model_tree_entry(units[index].model, PART_TREE_FOCUS);
}

unsigned short unit_focus_part(unsigned char index)
{
    PartTreeEntry *entry = unit_focus_entry_at(index);
    if (entry) {
        return entry->first_child;
    }
    return 0;
}

void unit_focus_point(Vector *to, int index)
{
    unsigned short part = unit_focus_part(index);
    if (units[index].family == UNIT_OBJECT) {
        floats3_copy(&to->x, units[index].position);
        to->w = 1.0F;
        return;
    }
    vector_copy(to, &units[index].points[part]);
}
