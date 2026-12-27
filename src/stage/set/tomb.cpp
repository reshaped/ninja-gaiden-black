// the tomb stages' handlers, and the receiver rules of their shadows

#include <d3d8types.h>
#include <stddef.h>
#include "collision/probe.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node_slot.h"
#include "scene/scene.h"
#include "screen/shade.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "stage/dispatch.h"
#include "stage/dock.h"
#include "stage/ids.h"
#include "stage/set/church.h"
#include "stage/set/screen.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/tomb/values.inc"

unsigned short tomb_02_rules[3] = {
#include "stage/set/tomb/tomb_02_rules.inc"
};

unsigned short tomb_05_rules[3] = {
#include "stage/set/tomb/tomb_05_rules.inc"
};

unsigned short tomb_12_rules[3] = {
#include "stage/set/tomb/tomb_12_rules.inc"
};

unsigned short tomb_12_hyudo_room_rules[3] = {
#include "stage/set/tomb/tomb_12_hyudo_room_rules.inc"
};

ShadowProjector tomb_kasek_shadow = {NULL,
                                     TOMB_KASEK_SHADOW_IMAGE,
                                     (ProjectorTest)tomb_kasek_shadow_want,
                                     (ProjectorTest)tomb_kasek_shadow_list,
                                     (ProjectorTest)tomb_kasek_shadow_draw,
                                     NULL};

ShadowProjector tomb_12_shadow = {NULL,
                                  TOMB_12_SHADOW_IMAGE,
                                  (ProjectorTest)tomb_12_shadow_want,
                                  (ProjectorTest)tomb_12_shadow_list,
                                  (ProjectorTest)tomb_12_shadow_draw,
                                  tomb_12_shadow_end};

ShadowProjector tomb_hyudo_shadow = {NULL,
                                     TOMB_HYUDO_SHADOW_IMAGE,
                                     (ProjectorTest)tomb_hyudo_shadow_want,
                                     (ProjectorTest)tomb_hyudo_shadow_list,
                                     (ProjectorTest)tomb_hyudo_shadow_draw,
                                     NULL};

unsigned char tomb_player_had_ground = TOMB_PLAYER_HAD_GROUND_INITIAL;

// the screen's shade in SHADE_SCENE
Vector tomb_12_shade_tint = {
#include "stage/set/tomb/tomb_12_shade_tint.inc"
};

Vector tomb_12_shade_constant = {
#include "stage/set/tomb/tomb_12_shade_constant.inc"
};

Vector tomb_01_tip_previous;

D3DVECTOR tomb_12_door_first_offset;

ModelNode *tomb_12_door_second_node;

D3DVECTOR tomb_12_door_second_offset;

float tomb_12_shadow_floor;

int tomb_12_door_first_opened;

int tomb_12_door_second_opened;

ModelNode *tomb_12_door_first_node;

// the player's room as tomb_start or tomb_12_shadows_step last read it
unsigned char tomb_12_player_room_before;

int tomb_gl_event_glow_changed = 0;

int tomb_gl_event_glow_on = 0;

int tomb_gl_event_glow_steps = 0;

int tomb_gl_event_flicker_left = 0;

int tomb_gl_event_flicker_length = 0;

float tomb_12_door_first_swing = 0;

float tomb_12_door_second_swing = 0;

Unit *tomb_01_tm_stone = NULL;

unsigned char tomb_12_shadow_floor_to_ground = 0;

unsigned char tomb_12_shadow_floor_steps = 0;

void tomb_12_shadows_step(Stage *stage);

int tomb_reset(StageMessage *message)
{
    tomb_12_door_first_offset.x = tomb_12_door_first_offset.y =
        tomb_12_door_first_offset.z = 0.0F;
    tomb_12_door_first_swing = 0.0F;
    tomb_12_door_second_offset.x = tomb_12_door_second_offset.y =
        tomb_12_door_second_offset.z = 0.0F;
    tomb_12_door_second_swing = 0.0F;
    tomb_12_door_second_opened = 0;
    tomb_12_door_first_opened = 0;
    church_node_slots_reset();
    tomb_12_shadow_floor = TOMB_12_SHADOW_FLOOR_RESET;
    tomb_player_had_ground = PROBE_STAGE;
    tomb_12_shadow_floor_to_ground = 0;
    tomb_12_shadow_floor_steps = 0;
    focus_pixel_floor = SHADOW_PIXEL_LEVEL_RESET;
    return 0;
}

// in the first UNSHADED_STEPS of this scene, the focus buffer's shadow darkens
// nothing on STG_TOMB_02 and _05
#define UNSHADED_SCENE 0xd
#define UNSHADED_STEPS 150
#define TM_STONE_THROWING_MOVE 8
// STG_TOMB_12 shades the screen through the first SOBJ_GL_HBLR2's textures
#define SHADE_SCENE 0x4d

int tomb_step(Stage *stage, StageMessage *message)
{
    if (message->id == STG_TOMB_02 || message->id == STG_TOMB_05) {
        tomb_gl_event_glow_step(stage);
        tomb_gl_event_rules_set(message->id);
        focus_pixel_floor =
            scene_current == UNSHADED_SCENE && scene_clock < UNSHADED_STEPS
                ? 1.0F
                : SHADOW_PIXEL_LEVEL_RESET;
    } else if (message->id == STG_TOMB_01) {
        tomb_01_tm_stone = tomb_tm_stone_find();
        if (tomb_01_tm_stone) {
            if (tomb_01_tm_stone->move == TM_STONE_THROWING_MOVE) {
                tomb_01_shards_step(stage);
            } else {
                vector_copy3(&tomb_01_tip_previous,
                             &tomb_01_tm_stone->points[0]);
            }
        }
        tomb_01_camera_waves_step();
        tomb_01_areas_emit();
    } else if (message->id == STG_TOMB_12) {
        Unit *unit = units;
        for (unsigned int i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_HBLR2) {
                if (scene_current == SHADE_SCENE) {
                    ModelFile *file = unit->model->file;
                    screen_shade_set(
                        &tomb_12_shade_tint, &tomb_12_shade_constant,
                        model_file_texture(file, HBLR2_BLUR_TEXTURE),
                        model_file_texture(file, HBLR2_BLUR_TEXTURE + 1),
                        model_file_texture(file, HBLR2_BLUR_TEXTURE + 2));
                }
                break;
            }
        }
        tomb_12_shadow_floor_step();
        dock_step(stage, 0);
        tomb_12_areas_emit();
        tomb_tm_brdge_parts_start();
    } else if (message->id == STG_TOMB_14) {
        // without textures the dock pass draws nothing
        if (map_current != MAP_TOMB_11) {
            dock_pass_set_inline(stage, NULL, NULL);
        }
        dock_step(stage, 0);
    } else if (message->id == STG_TOMB_11) {
        dock_step(stage, 0);
        tomb_11_meshes_b_c_place(stage);
    } else if (message->id == STG_TOMB_13) {
        dock_step(stage, 0);
        // @hack redundant: this branch repeats the final return
        return 0;
    } else if (message->id == STG_TOMB_98) {
        dock_step(stage, 0);
    } else if (message->id == STG_TOMB_04) {
        // never taken: stage/dispatch.cpp gives STG_TOMB_04 no handlers
        tomb_01_areas_emit();
    }
    return 0;
}

// the section of tomb_02_rules and tomb_05_rules for the caster buffer
#define TOMB_02_CASTER_KEY 6
#define TOMB_14_DOCK_UNK_1C 0x44
#define TOMB_14_PASS_SCROLLED_TEXTURE 79
#define TOMB_14_PASS_TEXTURE 80
#define TOMB_98_DOCK_UNK_1C 4
#define TOMB_98_PASS_SCROLLED_TEXTURE 0
#define TOMB_98_PASS_TEXTURE 1

int tomb_start(Stage *stage, StageMessage *message)
{
    if (message->id == STG_TOMB_02 || message->id == STG_TOMB_05) {
        tomb_spores_start(stage->model);
        int index = stage - stages;
        shadow_mode = SHADOW_MODE_IDLE;
        unsigned short *rules =
            message->id == STG_TOMB_02 ? tomb_02_rules : tomb_05_rules;
        stage_shadow_rules_set(stage, rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, rules, SHADOW_BUFFER_CASTER);
        shadow_rule_slot_stages[SHADOW_BUFFER_CASTER] = index;
        shadow_rule_slot_keys[SHADOW_BUFFER_CASTER] = TOMB_02_CASTER_KEY;
        tomb_room_nodes_start(stage);
        tomb_gl_event_glow_changed = 1;
        tomb_gl_event_glow_on = 0;
        tomb_gl_event_glow_steps = 0;
        tomb_gl_event_flicker_left = 0;
        tomb_gl_event_flicker_length = 0;
    } else if (message->id == STG_TOMB_12) {
        tomb_12_sparks_start(stage->model);
        Model *model = stage->model;
        // @bug memory: a failed take leaves a null node, which
        // tomb_12_doors_draw writes through
        node_slot_take(model, &tomb_12_door_first_node, 0xd);
        node_slot_take(model, &tomb_12_door_second_node, 0xe);
        shadow_mode = SHADOW_MODE_IDLE;
        tomb_12_player_room_before = units[0].room;
        dock_take(stage, message->index);
    } else if (message->id == STG_TOMB_01) {
        tomb_01_shards_start(stage->model);
    } else if (message->id == STG_TOMB_14) {
        dock_take(stage, message->index);
        dock_particles_set(stage, 0x3f, 0x40, 0x41, TOMB_14_DOCK_UNK_1C);
        dock_pass_set(
            stage,
            model_file_texture(stage->model->file,
                               TOMB_14_PASS_SCROLLED_TEXTURE),
            model_file_texture(stage->model->file, TOMB_14_PASS_TEXTURE));
        tomb_wisps_start(stage->model, message);
        tomb_14_water_start(stage, message);
    } else if (message->id == STG_RM_TMB02) {
        tomb_wisps_start(stage->model, message);
    } else if (message->id == STG_RM_TMB01) {
        tomb_wisps_start(stage->model, message);
    } else if (message->id == STG_TOMB_11) {
        dock_take(stage, message->index);
        tomb_11_water_start(stage, message);
    } else if (message->id == STG_TOMB_13) {
        dock_take(stage, message->index);
    } else if (message->id == STG_TOMB_98) {
        dock_take(stage, message->index);
        dock_particles_set(stage, 1, 2, 3, TOMB_98_DOCK_UNK_1C);
        dock_pass_set(
            stage,
            model_file_texture(stage->model->file,
                               TOMB_98_PASS_SCROLLED_TEXTURE),
            model_file_texture(stage->model->file, TOMB_98_PASS_TEXTURE));
    }
    return 0;
}

int tomb_end(Stage *stage, StageMessage *message)
{
    node_slots_release(stage->model);
    if (message->id == STG_TOMB_12) {
        // tomb_hyudo_shadow ends either shadow but has no end callback.
        // clear the filter installed by tomb_12_shadow here
        caster_unit_filter = 0;
        dock_release(stage);
        shadow_projector_end(&tomb_hyudo_shadow, NULL);
    } else if (message->id == STG_TOMB_02 || message->id == STG_TOMB_05) {
        shadow_projector_end(&tomb_kasek_shadow, NULL);
    } else if (message->id == STG_TOMB_14) {
        dock_release(stage);
        tomb_14_water_end(stage);
    } else if (message->id == STG_TOMB_11) {
        dock_release(stage);
        tomb_11_water_end(stage);
    } else if (message->id == STG_TOMB_13 || message->id == STG_TOMB_98) {
        dock_release(stage);
    }
    stage_shadow_rules_set(stage, NULL, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, NULL, SHADOW_BUFFER_CASTER);
    return 0;
}

#define RATS_SCENE 0x28
#define RATS_AFTER 510
#define RATS_BEFORE 714
#define FOG_AFTER 900

int tomb_draw(Stage *stage, StageMessage *message)
{
    if (message->id == STG_TOMB_02 || message->id == STG_TOMB_05) {
        tomb_spores_falling_draw(stage);
        tomb_spores_rising_draw(stage);
        shadow_projector_step(&tomb_kasek_shadow, NULL);
        tomb_room_nodes_draw(stage);
    } else if (message->id == STG_TOMB_12) {
        tomb_12_shadows_step(stage);
        tomb_12_sparks_draw(stage);
        tomb_12_doors_draw(stage);
    } else if (message->id == STG_RM_TMB02) {
        tomb_wisps_draw(stage, message);
    } else if (message->id == STG_TOMB_14) {
        tomb_wisps_draw(stage, message);
        if (scene_current == RATS_SCENE) {
            if (scene_clock > RATS_AFTER && scene_clock < RATS_BEFORE) {
                tomb_rats_emit();
            }
            if (scene_clock > FOG_AFTER) {
                tomb_14_fog_apply();
            }
        }
    } else if (message->id == STG_RM_TMB01) {
        tomb_wisps_draw(stage, message);
    } else if (message->id == STG_TOMB_13) {
        tomb_13_units_fade(stage);
    }
    return 0;
}

#define HYUDO_ROOM 7
// the caster buffer's sections of tomb_12_hyudo_room_rules and tomb_12_rules
#define TOMB_12_HYUDO_ROOM_CASTER_KEY 6
#define TOMB_12_CASTER_KEY 0xb

// crossing the HYUDO_ROOM boundary starts a new shadow without ending the old
// one. shadow_casters_on and the tomb_12_shadow filter stay active. receivers
// keep using the old caster buffer until the new shadow starts
void tomb_12_shadows_step(Stage *stage)
{
    unsigned char room = units[0].room;
    if (room == HYUDO_ROOM) {
        if (tomb_12_player_room_before != HYUDO_ROOM) {
            shadow_mode = SHADOW_MODE_IDLE;
        }
        shadow_projector_step(&tomb_hyudo_shadow, NULL);
        stage_shadow_rules_set(stage, tomb_12_hyudo_room_rules,
                               SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, tomb_12_hyudo_room_rules,
                               SHADOW_BUFFER_CASTER);
        shadow_rule_slot_keys[SHADOW_BUFFER_CASTER] =
            TOMB_12_HYUDO_ROOM_CASTER_KEY;
    } else {
        if (tomb_12_player_room_before == HYUDO_ROOM) {
            shadow_mode = SHADOW_MODE_IDLE;
        }
        shadow_projector_step(&tomb_12_shadow, NULL);
        stage_shadow_rules_set(stage, NULL, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, tomb_12_rules, SHADOW_BUFFER_CASTER);
        shadow_rule_slot_keys[SHADOW_BUFFER_CASTER] = TOMB_12_CASTER_KEY;
    }
    tomb_12_player_room_before = room;
    shadow_rule_slot_stages[SHADOW_BUFFER_CASTER] = stage - stages;
}
