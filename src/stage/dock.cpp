// the docks: taking, finding, stepping and freeing them

#include "camera/water.h"
#include "character/move.h"
#include "game/play.h"
#include "map/map.h"
#include "model/model.h"
#include "shadow/buffer.h"
#include "stage/dock.h"
#include "stage/stage.h"
#include "unit/unit.h"

Dock docks[DOCKS];

Dock *dock_find(Stage *stage)
{
    Dock *dock = docks;
    if (!stage) {
        for (unsigned int i = 0; i < DOCKS; i++, dock++) {
            if (dock->used && dock->map == map_current) {
                return dock;
            }
        }
    } else {
        ModelFile *file = stage->model->file;
        for (unsigned int i = 0; i < DOCKS; i++, dock++) {
            if (dock->used && dock->file == file) {
                return dock;
            }
        }
    }
    return 0;
}

void docks_reset(void)
{
    water_fogs_frame = 0;
    water_fog_indices[WATER_ABOVE][WATER_FOG_ABOVE] = WATER_NONE;
    water_fog_indices[WATER_ABOVE][WATER_FOG_UNDER] = WATER_NONE;
    water_fog_indices[WATER_ABOVE][WATER_FOG_SURFACE] = WATER_NONE;
    water_fog_indices[WATER_UNDER][WATER_FOG_ABOVE] = WATER_NONE;
    water_fog_indices[WATER_UNDER][WATER_FOG_UNDER] = WATER_NONE;
    water_fog_indices[WATER_UNDER][WATER_FOG_SURFACE] = WATER_NONE;
    water_fogs_blending = 0;
    water_fogs_blend_frame = 0;
    water_fogs_blend_frames = 0;
    water_lighting_frame = 0;
    water_lighting_above = WATER_NONE;
    water_lighting_under = WATER_NONE;
    Dock *dock = docks;
    for (unsigned int i = 0; i < DOCKS; i++, dock++) {
        dock->used = 0;
        dock->file = 0;
        dock->map = 0;
        dock_particles_reset(dock);
        dock->pass.on = 0;
        dock->pass.scrolled = 0;
        dock->pass.texture = 0;
        dock->grid_started = 0;
    }
}

void dock_step(Stage *stage, int index)
{
    if (!stage->used) {
        return;
    }
    // a frame's first call works out the bits that the steps below read
    camera_water_state();
    Dock *dock = dock_find(stage);
    if (!dock) {
        return;
    }
    camera_water_fogs_step();
    camera_water_lighting_step();
    camera_water_sound_step();
    if (dock->map == map_current) {
        dock_pass_step(dock);
        if (units[0].move_class == MOVE_CLASS_AFLOAT ||
            units[0].move_class == MOVE_CLASS_UNDERWATER) {
            focus_receivers_enabled = 0;
        }
    }
    if (!dock->particles_on) {
        return;
    }
    if (!world_paused) {
        dock_specks_emit();
        dock_specks_step();
        dock_puffs_step();
    }
    dock_specks_queue(dock, stage);
    dock_puffs_queue(dock, stage);
}

void dock_take(Stage *stage, int index)
{
    Dock *dock = docks;
    for (unsigned int i = 0; i < DOCKS; i++, dock++) {
        if (!dock->used) {
            dock->used = 1;
            dock->file = stage->model->file;
            dock->map = stage->map;
            dock->particles_on = 0;
            dock->kind_2_mesh = 0;
            dock->kind_1_mesh = 0;
            dock->kind_0_mesh = 0;
            dock->unk_1c = 0;
            dock->pass.on = 0;
            dock->pass.scrolled = 0;
            dock->pass.texture = 0;
            dock->grid_started = 0;
            return;
        }
    }
}

void dock_release(Stage *stage)
{
    Dock *dock = dock_find(stage);
    if (!dock) {
        return;
    }
    dock_pass_clear(dock);
    dock->particles_on = 0;
    dock->kind_2_mesh = 0;
    dock->kind_1_mesh = 0;
    dock->kind_0_mesh = 0;
    dock->unk_1c = 0;
    dock->map = 0;
    dock->file = 0;
    dock->used = 0;
}
