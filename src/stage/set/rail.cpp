// receiver rules and stage setup for STG_RAIL_ and STG_E3RA00 to _02

#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/stage_mesh.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/receiver.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/boff.h"
#include "stage/set/rail.h"
#include "stage/stage.h"

unsigned short rail_13_rules[403] = {
#include "stage/set/rail/rail_13_rules.inc"
};

unsigned short rail_12_rules[19] = {
#include "stage/set/rail/rail_12_rules.inc"
};

unsigned short rail_11_rules[33] = {
#include "stage/set/rail/rail_11_rules.inc"
};

int rail_start(Stage *stage, StageMessage *message)
{
    boff_materials_draw_clear(stage);
    rail_glares_start(stage, message);
    rail_crossfades_start(stage, message);
    rail_mounts_start(stage, message);
    if (message->id == STG_RAIL_13) {
        rail_13_lists_start(stage);
    }
    switch (message->id) {
    case STG_RAIL_11:
        stage_shadow_rules_set(stage, rail_11_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, rail_11_rules, SHADOW_BUFFER_CASTER);
        break;
    case STG_RAIL_12: {
        stage_shadow_rules_set(stage, rail_12_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, rail_12_rules, SHADOW_BUFFER_CASTER);
        const unsigned short meshes[] = {9, 10};
        for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            stage_mesh_stencil_set(stage, meshes[i], STENCIL_RECEIVES_SHADOW);
        }
        break;
    }
    case STG_RAIL_13: {
        stage_shadow_rules_set(stage, rail_13_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, rail_13_rules, SHADOW_BUFFER_CASTER);
        const unsigned short meshes[] = {0x20, 0x29, 0x33, 0x3d, 0x32};
        for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            stage_mesh_stencil_set(stage, meshes[i], STENCIL_RECEIVES_SHADOW);
        }
        break;
    }
    }
    return 0;
}
