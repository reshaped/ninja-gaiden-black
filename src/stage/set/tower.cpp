// STG_TOWER_01's and STG_TOWER_06's handlers, but for tower_end

#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/stage_mesh.h"
#include "shadow/receiver.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/tower.h"
#include "stage/stage.h"

int tower_step(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    // @hack redundant: a case for STG_BOFF_03, whose tilt boff_step runs
    case STG_BOFF_03:
    case STG_TOWER_01:
        tower_tilt_step();
        tower_01_pulse_step(message);
        break;
    case STG_TOWER_06:
        tower_06_spawns_step(stage, message);
        break;
    }
    return 0;
}

int tower_draw(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    // @hack redundant: a case for STG_TOWER_01, which draws nothing
    case STG_TOWER_01:
        return 0;
    case STG_TOWER_06:
        tower_06_parts_shown_update(stage);
        break;
    }
    return 0;
}

int tower_start(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_TOWER_01:
        tower_01_receivers_start(stage, message);
        break;
    case STG_TOWER_06:
        tower_06_spawns_start(stage);
        stage_mesh_stencil_set(stage, 0, STENCIL_RECEIVES_SHADOW);
        break;
    }
    return 0;
}
