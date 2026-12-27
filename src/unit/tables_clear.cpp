#include "contact/settle.h"
#include "effect/unit.h"
#include "model/cloth.h"
#include "unit/remove.h"

void unit_trail_cloths_and_effects_reset(unsigned char index)
{
    mark_trail_clear(index);
    units_cloths_reset(index);
    unit_kind_effects_restart(index);
}
