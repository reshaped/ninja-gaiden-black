// the STG_SUIRO_ stages' water, dock and zone sound, and the shadows of
// STG_SUIRO_10 and STG_RM_TLA02

#include <stddef.h>
#include "camera/view.h"
#include "effect/water.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/mirror.h"
#include "render/reflector.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "sound/play.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/dock.h"
#include "stage/set/casters.h"
#include "stage/set/suiro.h"
#include "stage/stage.h"
#include "stage/zone.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/suiro/values.inc"

#define SUIRO_02_ZONE_SOUND                                                    \
    (BANK_SOUND_NUMBER(SOUND_BANK_OBJECT, SOBJ_SU_TENBIN, 0) | SOUND_KEPT)

// over these steps of this scene CHAR_YOKU casts no shadow, and suiro_10_step
// holds the focus buffer's receivers back
#define RECEIVERS_HELD_SCENE 0x12
#define RECEIVERS_HELD_AFTER 240
#define RECEIVERS_HELD_LAST 1375

int suiro_10_shadow_want(void *argument);
int suiro_10_shadow_list(void *argument);
int suiro_10_shadow_draw(void *argument);
int rm_tailon_a_02_shadow_want(void *argument);
int rm_tailon_a_02_shadow_list(void *argument);
int rm_tailon_a_02_shadow_draw(void *argument);
void suiro_02_sound_reset(void);
void suiro_02_sound_step(void);

ShadowProjector suiro_10_shadow = {NULL,
                                   SUIRO_10_SHADOW_IMAGE,
                                   (ProjectorTest)suiro_10_shadow_want,
                                   (ProjectorTest)suiro_10_shadow_list,
                                   (ProjectorTest)suiro_10_shadow_draw,
                                   NULL};

// its texture is in a SOBJ_GL_SDW01's model
ShadowProjector rm_tailon_a_02_shadow = {
    NULL,
    RM_TAILON_A_02_SHADOW_IMAGE,
    (ProjectorTest)rm_tailon_a_02_shadow_want,
    (ProjectorTest)rm_tailon_a_02_shadow_list,
    (ProjectorTest)rm_tailon_a_02_shadow_draw,
    NULL};

ReflectorDesc suiro_00_reflector_first = {
#include "stage/set/suiro/suiro_00_reflector_first.inc"
};

WaterSurfaceDesc suiro_00_water_first = {
#include "stage/set/suiro/suiro_00_water_first.inc"
};

ReflectorDesc suiro_00_reflector_second = {
#include "stage/set/suiro/suiro_00_reflector_second.inc"
};

WaterSurfaceDesc suiro_00_water_second = {
#include "stage/set/suiro/suiro_00_water_second.inc"
};

ReflectorDesc suiro_00_reflector_third = {
#include "stage/set/suiro/suiro_00_reflector_third.inc"
};

WaterSurfaceDesc suiro_00_water_third = {
#include "stage/set/suiro/suiro_00_water_third.inc"
};

MirrorDesc suiro_05_mirror_first = {
#include "stage/set/suiro/suiro_05_mirror_first.inc"
};

MirrorDesc suiro_05_mirror_second = {
#include "stage/set/suiro/suiro_05_mirror_second.inc"
};

RippleGridSetup suiro_05_ripple_grid = {
#include "stage/set/suiro/suiro_05_ripple_grid.inc"
};

MirrorDesc suiro_05_mirror_third = {
#include "stage/set/suiro/suiro_05_mirror_third.inc"
};

MirrorDesc suiro_05_mirror_fourth = {
#include "stage/set/suiro/suiro_05_mirror_fourth.inc"
};

MirrorDesc suiro_05_mirror_fifth = {
#include "stage/set/suiro/suiro_05_mirror_fifth.inc"
};

MirrorDesc suiro_05_mirror_sixth = {
#include "stage/set/suiro/suiro_05_mirror_sixth.inc"
};

int unread_43f1b0 = UNREAD_NUMBER_INITIAL;

ReflectorDesc suiro_01_reflector_first = {
#include "stage/set/suiro/suiro_01_reflector_first.inc"
};

WaterSurfaceDesc suiro_01_water_first = {
#include "stage/set/suiro/suiro_01_water_first.inc"
};

ReflectorDesc suiro_01_reflector_second = {
#include "stage/set/suiro/suiro_01_reflector_second.inc"
};

WaterSurfaceDesc suiro_01_water_second = {
#include "stage/set/suiro/suiro_01_water_second.inc"
};

ReflectorDesc suiro_02_reflector_first = {
#include "stage/set/suiro/suiro_02_reflector_first.inc"
};

WaterSurfaceDesc suiro_02_water_first = {
#include "stage/set/suiro/suiro_02_water_first.inc"
};

ReflectorDesc suiro_02_reflector_second = {
#include "stage/set/suiro/suiro_02_reflector_second.inc"
};

WaterSurfaceDesc suiro_02_water_second = {
#include "stage/set/suiro/suiro_02_water_second.inc"
};

ReflectorDesc suiro_02_reflector_third = {
#include "stage/set/suiro/suiro_02_reflector_third.inc"
};

WaterSurfaceDesc suiro_02_water_third = {
#include "stage/set/suiro/suiro_02_water_third.inc"
};

ReflectorDesc suiro_03_reflector = {
#include "stage/set/suiro/suiro_03_reflector.inc"
};

RippleGridSetup suiro_03_ripple_grid = {
#include "stage/set/suiro/suiro_03_ripple_grid.inc"
};

WaterSurfaceDesc suiro_03_water = {
#include "stage/set/suiro/suiro_03_water.inc"
};

ReflectorDesc suiro_04_reflector = {
#include "stage/set/suiro/suiro_04_reflector.inc"
};

WaterSurfaceDesc suiro_04_water = {
#include "stage/set/suiro/suiro_04_water.inc"
};

ReflectorDesc suiro_21_reflector_first = {
#include "stage/set/suiro/suiro_21_reflector_first.inc"
};

RippleGridSetup suiro_21_ripple_grid_first = {
#include "stage/set/suiro/suiro_21_ripple_grid_first.inc"
};

WaterSurfaceDesc suiro_21_water_first = {
#include "stage/set/suiro/suiro_21_water_first.inc"
};

ReflectorDesc suiro_21_reflector_second = {
#include "stage/set/suiro/suiro_21_reflector_second.inc"
};

RippleGridSetup suiro_21_ripple_grid_second = {
#include "stage/set/suiro/suiro_21_ripple_grid_second.inc"
};

WaterSurfaceDesc suiro_21_water_second = {
#include "stage/set/suiro/suiro_21_water_second.inc"
};

// sound position in the current MapFrame
Vector suiro_02_sound_local = {
#include "stage/set/suiro/suiro_02_sound_local.inc"
};

// the same in the world, as suiro_02_sound_reset works it out
Vector suiro_02_sound_point = {
#include "stage/set/suiro/suiro_02_sound_point.inc"
};

ZoneBox suiro_02_camera_zone_boxes[2] = {
#include "stage/set/suiro/suiro_02_camera_zone_boxes.inc"
};

BoxZone suiro_02_camera_zone = {
    SUIRO_02_CAMERA_ZONE_STEPS, SUIRO_02_CAMERA_ZONE_BOX_COUNT,
    suiro_02_camera_zone_boxes, SUIRO_02_CAMERA_ZONE_TIMER_INITIAL,
    SUIRO_02_CAMERA_ZONE_STATE_INITIAL};

ZoneBox suiro_02_player_zone_boxes[2] = {
#include "stage/set/suiro/suiro_02_player_zone_boxes.inc"
};

BoxZone suiro_02_player_zone = {
    SUIRO_02_PLAYER_ZONE_STEPS, SUIRO_02_PLAYER_ZONE_BOX_COUNT,
    suiro_02_player_zone_boxes, SUIRO_02_PLAYER_ZONE_TIMER_INITIAL,
    SUIRO_02_PLAYER_ZONE_STATE_INITIAL};

Unit *suiro_10_shadow_unit;

Unit *rm_tailon_a_02_shadow_gamof;

Unit *rm_tailon_a_02_shadow_taike;

// suiro_02_step draws them by the player's room, and never mesh 0x16
ModelNode *suiro_02_mesh_2_node = 0;

ModelNode *suiro_02_mesh_3_node = 0;

ModelNode *suiro_02_mesh_0_node = 0;

ModelNode *suiro_02_mesh_1_node = 0;

ModelNode *suiro_02_mesh_17_node = 0;

ModelNode *suiro_02_mesh_16_node = 0;

int suiro_00_step(void)
{
    if (map_current == MAP_MISSION_36) {
        fog_clear_asked = 1;
        fog_clear_wanted = 1;
    }
    return 0;
}

int suiro_00_start(Stage *stage, StageMessage *message)
{
    reflector_start(stage->model->file, &suiro_00_reflector_first);
    water_surface_take(stage, &suiro_00_water_first, message->index);
    reflector_start(stage->model->file, &suiro_00_reflector_second);
    water_surface_take(stage, &suiro_00_water_second, message->index);
    reflector_start(stage->model->file, &suiro_00_reflector_third);
    water_surface_take(stage, &suiro_00_water_third, message->index);
    return 0;
}

int suiro_00_end(Stage *stage)
{
    reflector_block_stop(stage, &suiro_00_reflector_first);
    water_surface_drop(stage->model->file, suiro_00_water_first.key);
    reflector_block_stop(stage, &suiro_00_reflector_second);
    water_surface_drop(stage->model->file, suiro_00_water_second.key);
    reflector_block_stop(stage, &suiro_00_reflector_third);
    water_surface_drop(stage->model->file, suiro_00_water_third.key);
    return 0;
}

int suiro_10_step(void)
{
    shadow_projector_step(&suiro_10_shadow, 0);
    if (scene_current == RECEIVERS_HELD_SCENE &&
        scene_clock > RECEIVERS_HELD_AFTER &&
        scene_clock <= RECEIVERS_HELD_LAST) {
        focus_receivers_enabled = 0;
    }
    return 0;
}

int suiro_10_end(void)
{
    shadow_projector_end(&suiro_10_shadow, 0);
    return 0;
}

int suiro_05_start(Stage *stage)
{
    ripple_grid_add(stage->model->file, &suiro_05_ripple_grid);
    mirror_add(stage->model->file, &suiro_05_mirror_first);
    mirror_add(stage->model->file, &suiro_05_mirror_second);
    mirror_add(stage->model->file, &suiro_05_mirror_third);
    mirror_add(stage->model->file, &suiro_05_mirror_fourth);
    mirror_add(stage->model->file, &suiro_05_mirror_fifth);
    mirror_add(stage->model->file, &suiro_05_mirror_sixth);
    return 0;
}

int suiro_05_end(Stage *stage)
{
    ripple_grid_drop(suiro_05_ripple_grid.key);
    mirror_block_stop(stage, &suiro_05_mirror_first);
    mirror_block_stop(stage, &suiro_05_mirror_second);
    mirror_block_stop(stage, &suiro_05_mirror_third);
    mirror_block_stop(stage, &suiro_05_mirror_fourth);
    mirror_block_stop(stage, &suiro_05_mirror_fifth);
    mirror_block_stop(stage, &suiro_05_mirror_sixth);
    return 0;
}

int suiro_01_start(Stage *stage, StageMessage *message)
{
    reflector_start(stage->model->file, &suiro_01_reflector_first);
    water_surface_take(stage, &suiro_01_water_first, message->index);
    reflector_start(stage->model->file, &suiro_01_reflector_second);
    water_surface_take(stage, &suiro_01_water_second, message->index);
    return 0;
}

int suiro_01_end(Stage *stage)
{
    reflector_block_stop(stage, &suiro_01_reflector_first);
    water_surface_drop(stage->model->file, suiro_01_water_first.key);
    reflector_block_stop(stage, &suiro_01_reflector_second);
    water_surface_drop(stage->model->file, suiro_01_water_second.key);
    return 0;
}

int suiro_02_start(Stage *stage, StageMessage *message)
{
    suiro_02_sound_reset();
    reflector_start(stage->model->file, &suiro_02_reflector_first);
    water_surface_take(stage, &suiro_02_water_first, message->index);
    reflector_start(stage->model->file, &suiro_02_reflector_second);
    water_surface_take(stage, &suiro_02_water_second, message->index);
    reflector_start(stage->model->file, &suiro_02_reflector_third);
    water_surface_take(stage, &suiro_02_water_third, message->index);
    node_slot_take_in_frame(stage->model, &suiro_02_mesh_2_node, 2);
    node_slot_take_in_frame(stage->model, &suiro_02_mesh_3_node, 3);
    node_slot_take_in_frame(stage->model, &suiro_02_mesh_0_node, 0);
    node_slot_take_in_frame(stage->model, &suiro_02_mesh_1_node, 1);
    node_slot_take_in_frame(stage->model, &suiro_02_mesh_17_node, 0x17);
    node_slot_take_in_frame(stage->model, &suiro_02_mesh_16_node, 0x16);
    return 0;
}

int suiro_02_end(Stage *stage)
{
    // @bug mismatched-call: no unit has the sound's number. channels_stop_unit
    // leaves the sound playing
    channels_stop_unit(SUIRO_02_ZONE_SOUND);
    reflector_block_stop(stage, &suiro_02_reflector_first);
    water_surface_drop(stage->model->file, suiro_02_water_first.key);
    reflector_block_stop(stage, &suiro_02_reflector_second);
    water_surface_drop(stage->model->file, suiro_02_water_second.key);
    reflector_block_stop(stage, &suiro_02_reflector_third);
    water_surface_drop(stage->model->file, suiro_02_water_third.key);
    node_slots_release(stage->model);
    return 0;
}

int suiro_02_step(Stage *stage, StageMessage *message)
{
    suiro_02_sound_step();
    if (scene_current == SCENE_NONE) {
        switch (units[0].room) {
        case 10:
            suiro_node_queue(stage, suiro_02_mesh_0_node);
            suiro_node_queue(stage, suiro_02_mesh_1_node);
            break;
        case 27:
            suiro_node_queue(stage, suiro_02_mesh_2_node);
            suiro_node_queue(stage, suiro_02_mesh_3_node);
            break;
        case 31:
            suiro_node_queue(stage, suiro_02_mesh_2_node);
            suiro_node_queue(stage, suiro_02_mesh_3_node);
            suiro_node_queue(stage, suiro_02_mesh_0_node);
            suiro_node_queue(stage, suiro_02_mesh_1_node);
            break;
        case 68:
            suiro_node_queue(stage, suiro_02_mesh_1_node);
            break;
        case 9:
            suiro_node_queue(stage, suiro_02_mesh_0_node);
            suiro_node_queue(stage, suiro_02_mesh_1_node);
            suiro_node_queue(stage, suiro_02_mesh_17_node);
            break;
        }
    }
    return 0;
}

int suiro_03_start(Stage *stage, StageMessage *message)
{
    ripple_grid_add(stage->model->file, &suiro_03_ripple_grid);
    reflector_start(stage->model->file, &suiro_03_reflector);
    water_surface_take(stage, &suiro_03_water, message->index);
    return 0;
}

int suiro_03_end(Stage *stage)
{
    ripple_grid_drop(suiro_03_ripple_grid.key);
    reflector_block_stop(stage, &suiro_03_reflector);
    water_surface_drop(stage->model->file, suiro_03_water.key);
    return 0;
}

// neither specks nor puffs use kind 2
#define SUIRO_04_DOCK_KIND_2_MESH 10
#define SUIRO_04_DOCK_KIND_1_MESH 11
#define SUIRO_04_DOCK_KIND_0_MESH 12
// nothing reads the dock's unk_1c
#define SUIRO_04_DOCK_UNK_1C 13
// the textures of the dock's pass (stage/dock.h)
#define SUIRO_04_PASS_SCROLLED_TEXTURE 100
#define SUIRO_04_PASS_TEXTURE 101

int suiro_04_start(Stage *stage, StageMessage *message)
{
    int index = message->index;
    reflector_start(stage->model->file, &suiro_04_reflector);
    water_surface_take(stage, &suiro_04_water, message->index);
    dock_take(stage, index);
    dock_particles_set_inline(stage, SUIRO_04_DOCK_KIND_2_MESH,
                              SUIRO_04_DOCK_KIND_1_MESH,
                              SUIRO_04_DOCK_KIND_0_MESH, SUIRO_04_DOCK_UNK_1C);
    dock_pass_set_inline(
        stage, model_texture(stage->model, SUIRO_04_PASS_SCROLLED_TEXTURE),
        model_texture(stage->model, SUIRO_04_PASS_TEXTURE));
    return 0;
}

int suiro_04_end(Stage *stage)
{
    dock_release(stage);
    reflector_block_stop(stage, &suiro_04_reflector);
    water_surface_drop(stage->model->file, suiro_04_water.key);
    return 0;
}

int suiro_21_start(Stage *stage, StageMessage *message)
{
    // both grids share their heights, so a kick or a push on one moves both
    ripple_grid_add(stage->model->file, &suiro_21_ripple_grid_first);
    reflector_start(stage->model->file, &suiro_21_reflector_first);
    water_surface_take(stage, &suiro_21_water_first, message->index);
    ripple_grid_add(stage->model->file, &suiro_21_ripple_grid_second);
    reflector_start(stage->model->file, &suiro_21_reflector_second);
    water_surface_take(stage, &suiro_21_water_second, message->index);
    return 0;
}

int suiro_21_end(Stage *stage)
{
    ripple_grid_drop(suiro_21_ripple_grid_first.key);
    reflector_block_stop(stage, &suiro_21_reflector_first);
    water_surface_drop(stage->model->file, suiro_21_water_first.key);
    ripple_grid_drop(suiro_21_ripple_grid_second.key);
    reflector_block_stop(stage, &suiro_21_reflector_second);
    water_surface_drop(stage->model->file, suiro_21_water_second.key);
    return 0;
}

int rm_tailon_a_02_draw(void)
{
    shadow_projector_step(&rm_tailon_a_02_shadow, 0);
    return 0;
}

int suiro_10_start(void)
{
    shadow_mode = SHADOW_MODE_IDLE;
    return 0;
}

int rm_tailon_a_02_end(void)
{
    shadow_projector_end(&rm_tailon_a_02_shadow, 0);
    return 0;
}

// the first CHAR_YOKU with a model casts, in a scene that lets it
int suiro_10_shadow_want(void *argument)
{
    int found = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_YOKU &&
            units[i].model) {
            if (scene_current == RECEIVERS_HELD_SCENE) {
                if (scene_clock > RECEIVERS_HELD_AFTER &&
                    scene_clock <= RECEIVERS_HELD_LAST) {
                    break;
                }
            } else if (scene_current == SCENE_SUIRO_YOKU ||
                       scene_current == SCENE_NONE) {
                break;
            }
            found = PROJECTOR_START;
            suiro_10_shadow_unit = &units[i];
            suiro_10_shadow.model = suiro_10_shadow_unit->model->file;
            break;
        }
    }
    return found;
}

// the run of CHAR_YOKU's meshes whose first nodes cast
#define YOKU_FIRST_MESH 25
#define YOKU_MESHES 25

int suiro_10_shadow_list(void *argument)
{
    ShadowCaster list[YOKU_MESHES + 1];
    for (unsigned int i = 0; i < YOKU_MESHES; i++) {
        list[i].model = suiro_10_shadow_unit->model;
        list[i].node =
            model_node_first(suiro_10_shadow_unit->model, YOKU_FIRST_MESH + i);
    }
    list[YOKU_MESHES].model = 0;
    list[YOKU_MESHES].node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

#define YOKU_TARGET_PART 0
#define YOKU_EYE_DISTANCE 35.0F // in lengths of shadow_direction

int suiro_10_shadow_draw(void *argument)
{
    shadow_light_place(&shadow_target, &shadow_eye,
                       &suiro_10_shadow_unit->points[YOKU_TARGET_PART],
                       &shadow_direction, YOKU_EYE_DISTANCE,
                       SHADOW_TARGET_CASTERS);
    shadow_casters_update();
    return 1;
}

// the shadow runs while a CHAR_TAIKE, a CHAR_GAMOF and a SOBJ_GL_SDW01 each
// have a model. the last of each found counts
int rm_tailon_a_02_shadow_want(void *argument)
{
    int found = 0;
    rm_tailon_a_02_shadow_taike = 0;
    rm_tailon_a_02_shadow_gamof = 0;
    rm_tailon_a_02_shadow.model = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_TAIKE &&
            unit->model) {
            rm_tailon_a_02_shadow_taike = unit;
        }
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_GAMOF &&
            unit->model) {
            rm_tailon_a_02_shadow_gamof = unit;
        }
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_SDW01 &&
            unit->model) {
            rm_tailon_a_02_shadow.model = unit->model->file;
        }
    }
    if (rm_tailon_a_02_shadow_taike && rm_tailon_a_02_shadow_gamof &&
        rm_tailon_a_02_shadow.model) {
        found = PROJECTOR_START;
    }
    return found;
}

// the runs of meshes whose first nodes cast
#define TAIKE_FIRST_MESH 17
#define TAIKE_MESHES 8

int rm_tailon_a_02_shadow_list(void *argument)
{
    ShadowCaster list[TAIKE_MESHES + GAMOF_MESHES + 1];
    ShadowCaster *end = shadow_casters_from_unit(
        list, rm_tailon_a_02_shadow_taike, TAIKE_FIRST_MESH, TAIKE_MESHES);
    end = shadow_casters_from_unit(end, rm_tailon_a_02_shadow_gamof,
                                   GAMOF_FIRST_MESH, GAMOF_MESHES);
    end->model = 0;
    end->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

#define TAIKE_TARGET_PART 2

int rm_tailon_a_02_shadow_draw(void *argument)
{
    shadow_light_place(&shadow_target, &shadow_eye,
                       &rm_tailon_a_02_shadow_taike->points[TAIKE_TARGET_PART],
                       &light_view_direction, SHADOW_EYE_DISTANCE,
                       SHADOW_TARGET_CASTERS);
    shadow_casters_update();
    return 1;
}

// both zones start off, so that their first step fades nothing
void suiro_02_sound_reset(void)
{
    point_transform_inline(&suiro_02_sound_point.x, &suiro_02_sound_local.x,
                           &map_frames[map_frame_current].to_world);
    suiro_02_camera_zone.state = ZONE_OFF;
    suiro_02_camera_zone.timer = 0;
    suiro_02_player_zone.state = ZONE_OFF;
    suiro_02_player_zone.timer = 0;
}

#define CAMERA_FADE_IN_FRAMES 16

// either zone starts the sound. each can fade it only when the other is
// ZONE_OUT or ZONE_LEAVING. with a zero camera timer, the next step inside
// goes straight to ZONE_IN
void suiro_02_sound_step(void)
{
    if (world_paused) {
        return;
    }
    int camera_state = box_zone_step(&camera.position.x, &suiro_02_camera_zone);
    int player_state = box_zone_step(units[0].position, &suiro_02_player_zone);
    if (units[0].room == 8 || units[0].room == 9) {
        camera_state = ZONE_OUT;
        suiro_02_camera_zone.state = ZONE_OUT;
        suiro_02_camera_zone.timer = 0;
    }
    if ((camera_state == ZONE_OUT || camera_state == ZONE_OFF) &&
        (player_state == ZONE_OUT || player_state == ZONE_OFF)) {
        // @bug mismatched-call: no unit has the sound's number. a scene turns
        // the zones off but leaves the sound playing
        channels_stop_unit(SUIRO_02_ZONE_SOUND);
        return;
    }
    if (!sound_is_playing(SUIRO_02_ZONE_SOUND, SOUND_NO_UNIT)) {
        bank_sound_start_at(SUIRO_02_ZONE_SOUND, SOUND_NO_UNIT, 0,
                            &suiro_02_sound_point);
    }
    // @bug logic: simultaneous exits skip both fades. neither zone is
    // ZONE_LEAVING yet, so the sound keeps its volume
    if (player_state == ZONE_LEAVING || player_state == ZONE_OUT) {
        if (camera_state == ZONE_ENTER) {
            channels_fade(SUIRO_02_ZONE_SOUND, 100, 0, CAMERA_FADE_IN_FRAMES);
            suiro_02_camera_zone.timer = 0;
        } else if (camera_state == ZONE_LEAVE) {
            channels_fade(SUIRO_02_ZONE_SOUND, 0, FADE_FROM_CURRENT,
                          suiro_02_camera_zone.timer);
        }
    }
    if (camera_state == ZONE_LEAVING || camera_state == ZONE_OUT) {
        // a full count of steps means the player came in from outside, so the
        // fade starts at silence. a shorter one takes over a fade out
        int timer = suiro_02_player_zone.timer;
        if (player_state == ZONE_ENTER) {
            if (timer == suiro_02_player_zone.steps) {
                channels_fade(SUIRO_02_ZONE_SOUND, 100, 0, timer);
            } else {
                channels_fade(SUIRO_02_ZONE_SOUND, 100, FADE_FROM_CURRENT,
                              timer);
            }
        } else if (player_state == ZONE_LEAVE) {
            channels_fade(SUIRO_02_ZONE_SOUND, 0, FADE_FROM_CURRENT, timer);
        }
    }
}

void suiro_node_queue(Stage *stage, ModelNode *node)
{
    if (!node) {
        return;
    }
    if (!world_paused) {
        stage_node_light(stage, node);
    }
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
}
