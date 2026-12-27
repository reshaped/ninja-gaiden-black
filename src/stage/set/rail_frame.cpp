// the step and the draw of the STG_RAIL_ stages and STG_E3RA00 to _02

#include "shadow/buffer.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/rail.h"

int rail_step(Stage *stage, StageMessage *message)
{
    rail_mounts_step(message);
    if (message->id == STG_RAIL_13) {
        rail_13_step(stage);
    }
    return 0;
}

int rail_draw(Stage *stage, StageMessage *message)
{
    rail_glares_draw(stage, message);
    rail_crossfades_draw(stage, message);
    rail_mounts_draw(stage, message);
    if (message->id == STG_RAIL_99) {
        if (stage_signal_find(STG_RAIL_99, RAIL_99_RECEIVERS_HELD_SIGNAL)) {
            focus_receivers_enabled = 0;
        }
        if (stage_signal_find(STG_RAIL_99, RAIL_99_SHADOW_LOAD_SIGNAL)) {
            shadow_load_force = 1;
        }
    }
    return 0;
}
