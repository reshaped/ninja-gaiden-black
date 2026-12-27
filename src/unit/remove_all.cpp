#include "map/map.h"
#include "model/file.h"
#include "model/model.h"
#include "unit/remove.h"
#include "unit/unit.h"

bool units_remove_all(void)
{
    for (unsigned char i = 0; i < UNITS; i++) {
        unit_remove(i, &units[i]);
    }
    return true;
}

void units_remove_with_model_file(ModelFile *file)
{
    // @hack spelling: advance unit separately instead of using &units[i]
    Unit *unit = units;
    if (map_state != MAP_STATE_STARTED && map_state != MAP_STATE_RUNNING) {
        return;
    }
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->model && unit->model->file == file) {
            // @hack link: expanding unit_remove here preserves the stack frame
            // in mode_play_end_step
            switch (unit->family) {
            case UNIT_CHARACTER:
                unit_remove_character(i, unit);
                break;
            case UNIT_OBJECT:
                unit_remove_object(i, unit);
                break;
            case UNIT_ITEM:
                unit_remove_item(i, unit);
                break;
            }
        }
    }
}
