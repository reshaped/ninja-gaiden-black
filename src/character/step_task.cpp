#include "character/moving.h"
#include "system/task.h"
#include "unit/unit.h"

void units_step_task(void)
{
    for (;;) {
        task_leave(1);
        for (int index = 0; index < UNITS; index++) {
            unit_movement_step(index);
        }
        for (int index = 0; index < UNITS; index++) {
            unit_follow_holders(index);
        }
    }
}
