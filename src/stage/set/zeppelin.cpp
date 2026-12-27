// the handlers of the STG_ZPLN_ stages

#include <d3d8.h>
#include <math.h>
#include <stddef.h>
#include <xbox.h>
#include "camera/rig.h"
#include "effect/wind.h"
#include "game/play.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/file.h"
#include "math/float_word.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "model/stage_mesh.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/vertex_buffer_pool.h"
#include "scene/scene.h"
#include "screen/filter.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/suiro.h"
#include "stage/set/zeppelin.h"
#include "stage/stage.h"
#include "system/compiler.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/zeppelin/values.inc"

// STG_ZPLN_01's scenes with ropes. the CHAR_SWAT of number 0 takes them in the
// first, and the CHAR_M_SWA of number 0 in the second
#define SWAT_SCENE 6
#define M_SWA_SCENE 0x6a
// the last scene_clock at which the character holds the ropes. the first rope
// is gone after it
#define HELD_LAST 0x186
#define ROPE_MESH 0x25
#define ROPE_POINTS 21

// the steps in which a stage may change its vertex colors, counted with the
// signal up or down
#define COLOR_STEPS 16
#define COLOR_LIST 0

#define WAVES_STEPS 360 // the period of STG_ZPLN_99's waves

// source and destination indices in the same LightingFile array
struct LightingSetCopy {
    int to;
    int from;
};

struct RopePoint {
    Vector position; // in the world
    Vector previous; // its position as the last update left it
    Vector velocity; // added to position at each update
};

// a chain of points, the first held at an anchor
struct Rope {
    unsigned int count;
    RopePoint *points;
    ModelNode *node; // draws ROPE_MESH, its vertices moved to the points
    char pad_c[4];
    Vector force; // added to each point's position at each update
};

extern RopePoint zeppelin_01_rope_first_points[ROPE_POINTS];
extern RopePoint zeppelin_01_rope_second_points[ROPE_POINTS];
int zeppelin_05_shadow_want(void *argument);
int zeppelin_05_shadow_list(void *argument);
int zeppelin_05_shadow_draw(void *argument);
void zeppelin_99_camera_waves_step(void);
void zeppelin_01_ropes_step(Stage *stage);
Unit *zeppelin_rope_holder(void);
void rope_reset(Rope *rope, const Vector *anchor);
void rope_update(Rope *rope, const Vector *anchor);
void rope_queue(Model *model, Rope *rope);
void zeppelin_01_rope_scene_shadows_set(void);
void zeppelin_99_lighting_copy(void);

// scene_clock when the ropes first appear
unsigned int zeppelin_01_rope_start_step = ZEPPELIN_01_ROPE_START_STEP_INITIAL;

// each rope's force where no wind blows
Vector zeppelin_01_rope_base_first = {
#include "stage/set/zeppelin/zeppelin_01_rope_base_first.inc"
};

Vector zeppelin_01_rope_base_second = {
#include "stage/set/zeppelin/zeppelin_01_rope_base_second.inc"
};

// both ropes hang from the first anchor until the character takes them. once
// let go, the second rope hangs from the second anchor
Vector zeppelin_01_rope_anchor_first = {
#include "stage/set/zeppelin/zeppelin_01_rope_anchor_first.inc"
};

Vector zeppelin_01_rope_anchor_second = {
#include "stage/set/zeppelin/zeppelin_01_rope_anchor_second.inc"
};

// rope exclusion spheres. rope_update uses one at a time with radius in w
Vector zeppelin_01_rope_spheres[2] = {
#include "stage/set/zeppelin/zeppelin_01_rope_spheres.inc"
};

// the way from each point to the next, as rope_reset lays a rope out
Vector zeppelin_rope_link = {
#include "stage/set/zeppelin/zeppelin_rope_link.inc"
};

ShadowProjector zeppelin_05_shadow = {NULL,
                                      ZEPPELIN_05_SHADOW_IMAGE,
                                      zeppelin_05_shadow_want,
                                      zeppelin_05_shadow_list,
                                      zeppelin_05_shadow_draw,
                                      NULL};

Rope zeppelin_01_rope_second = {
#include "stage/set/zeppelin/zeppelin_01_rope_second.inc"
};

Rope zeppelin_01_rope_first = {
#include "stage/set/zeppelin/zeppelin_01_rope_first.inc"
};

#define ZEPPELIN_02_STENCIL_MESHES 4
int zeppelin_02_stencil_meshes[ZEPPELIN_02_STENCIL_MESHES] = {
#include "stage/set/zeppelin/zeppelin_02_stencil_meshes.inc"
};

#define ZEPPELIN_04_STENCIL_MESHES 3
int zeppelin_04_stencil_meshes[ZEPPELIN_04_STENCIL_MESHES] = {
#include "stage/set/zeppelin/zeppelin_04_stencil_meshes.inc"
};

WindSettings zeppelin_99_wind = {
#include "stage/set/zeppelin/zeppelin_99_wind.inc"
};

Vector unread_442590[2] = {
#include "stage/set/zeppelin/unread_442590.inc"
};

float unread_4425b0 = UNREAD_FLOAT_INITIAL;

int unread_4425b4 = UNREAD_INT_INITIAL;

#define ZEPPELIN_05_STENCIL_MESHES 11
int zeppelin_05_stencil_meshes[ZEPPELIN_05_STENCIL_MESHES] = {
#include "stage/set/zeppelin/zeppelin_05_stencil_meshes.inc"
};

// receiver rules (shadow/light.h)
unsigned short zeppelin_07_rules[197] = {
#include "stage/set/zeppelin/zeppelin_07_rules.inc"
};

#define ZEPPELIN_99_STENCIL_MESHES 44
int zeppelin_99_stencil_meshes[ZEPPELIN_99_STENCIL_MESHES] = {
#include "stage/set/zeppelin/zeppelin_99_stencil_meshes.inc"
};

int unread_442828[3] = {
#include "stage/set/zeppelin/unread_442828.inc"
};

float unread_wave_factors[4] = {
#include "stage/set/zeppelin/unread_wave_factors.inc"
};

// the copies that relight LightingFile's unit_sets, and its sets
#define UNIT_SET_COPIES 27
LightingSetCopy zeppelin_99_unit_set_copies[UNIT_SET_COPIES] = {
#include "stage/set/zeppelin/zeppelin_99_unit_set_copies.inc"
};

#define SET_COPIES 5
LightingSetCopy zeppelin_99_set_copies[SET_COPIES] = {
#include "stage/set/zeppelin/zeppelin_99_set_copies.inc"
};

// the CHAR_DAINA that casts the shadow
Unit *zeppelin_05_shadow_unit;

// the steps since the waves last started or were stilled. a scene and a pause
// hold the count
int zeppelin_99_waves_steps;

ModelNode *zeppelin_04_mesh_8_node;

ModelNode *zeppelin_04_mesh_2_node;

ModelNode *zeppelin_04_mesh_1_node;

ModelNode *zeppelin_04_mesh_b_node;

RopePoint zeppelin_01_rope_first_points[ROPE_POINTS];

RopePoint zeppelin_01_rope_second_points[ROPE_POINTS];

ModelNode *zeppelin_04_mesh_3_node;

ModelNode *zeppelin_04_mesh_6_node;

ModelNode *zeppelin_04_mesh_5_node;

int zeppelin_99_waves_period;

ModelNode *zeppelin_04_mesh_7_node;

unsigned int zeppelin_01_color_steps = 0;

unsigned int zeppelin_02_color_steps = 0;

float zeppelin_05_peak = 0;

// nothing reads it. a new peak and the stage's start clear it
int unread_bce760 = 0;

// 1 once the stage's first step has cleared the stencil of every CHAR_DAINA
int zeppelin_05_daina_stencils_cleared = 0;

unsigned int zeppelin_06_color_steps = 0;

ModelNode *zeppelin_07_mesh_0_node = 0;

int zeppelin_99_sets_copied = 0;

int zeppelin_01_start(Stage *stage)
{
    zeppelin_01_color_steps = 0;
    // rope_queue moves vertices outside the mesh's bounding spheres. a zero
    // sphere scale keeps the mesh visible
    model_file_mesh_sphere_scale(stage->model->file, ROPE_MESH, 0.0F);
    node_slot_take(stage->model, &zeppelin_01_rope_first.node, ROPE_MESH);
    node_slot_take(stage->model, &zeppelin_01_rope_second.node, ROPE_MESH);
    return 1;
}

int zeppelin_01_step(Stage *stage)
{
    if (scene_current == SWAT_SCENE || scene_current == M_SWA_SCENE) {
        zeppelin_01_ropes_step(stage);
    }
    zeppelin_01_rope_scene_shadows_set();
    // @hack link: repeat the colour update here and in two other steps instead
    // of sharing a helper that takes the count's address. this keeps
    // zeppelin_01_start's store to the count in place
    if (zeppelin_01_color_steps < COLOR_STEPS) {
        if (stage_signal_find(STG_ZPLN_99, ZEPPELIN_99_RELIGHT_SIGNAL)) {
            stage_vertex_colors_change(zeppelin_01_color_steps, COLOR_LIST,
                                       stage);
        }
        zeppelin_01_color_steps++;
    }
    return 1;
}

int zeppelin_02_start(Stage *stage)
{
    stage_meshes_stencil_mark(stage, ZEPPELIN_02_STENCIL_MESHES,
                              zeppelin_02_stencil_meshes);
    zeppelin_02_color_steps = 0;
    return 1;
}

int zeppelin_02_step(Stage *stage)
{
    if (zeppelin_02_color_steps < COLOR_STEPS) {
        if (stage_signal_find(STG_ZPLN_99, ZEPPELIN_99_RELIGHT_SIGNAL)) {
            stage_vertex_colors_change(zeppelin_02_color_steps, COLOR_LIST,
                                       stage);
        }
        zeppelin_02_color_steps++;
    }
    return 1;
}

int zeppelin_04_start(Stage *stage)
{
    stage_meshes_stencil_disable(stage, ZEPPELIN_04_STENCIL_MESHES,
                                 zeppelin_04_stencil_meshes);
    node_slot_take_in_frame(stage->model, &zeppelin_04_mesh_5_node, 5);
    node_slot_take_in_frame(stage->model, &zeppelin_04_mesh_6_node, 6);
    node_slot_take_in_frame(stage->model, &zeppelin_04_mesh_b_node, 0xb);
    node_slot_take_in_frame(stage->model, &zeppelin_04_mesh_1_node, 1);
    node_slot_take_in_frame(stage->model, &zeppelin_04_mesh_2_node, 2);
    node_slot_take_in_frame(stage->model, &zeppelin_04_mesh_8_node, 8);
    node_slot_take_in_frame(stage->model, &zeppelin_04_mesh_3_node, 3);
    node_slot_take_in_frame(stage->model, &zeppelin_04_mesh_7_node, 7);
    return 0;
}

int zeppelin_04_step(Stage *stage)
{
    switch (units[0].room) {
    case 32:
    case 33:
        suiro_node_queue(stage, zeppelin_04_mesh_3_node);
        suiro_node_queue(stage, zeppelin_04_mesh_7_node);
        break;
    case 34:
        suiro_node_queue(stage, zeppelin_04_mesh_5_node);
        suiro_node_queue(stage, zeppelin_04_mesh_6_node);
        suiro_node_queue(stage, zeppelin_04_mesh_b_node);
        break;
    case 35:
        suiro_node_queue(stage, zeppelin_04_mesh_5_node);
        suiro_node_queue(stage, zeppelin_04_mesh_6_node);
        suiro_node_queue(stage, zeppelin_04_mesh_b_node);
        suiro_node_queue(stage, zeppelin_04_mesh_1_node);
        break;
    case 36:
        suiro_node_queue(stage, zeppelin_04_mesh_5_node);
        suiro_node_queue(stage, zeppelin_04_mesh_6_node);
        suiro_node_queue(stage, zeppelin_04_mesh_b_node);
        suiro_node_queue(stage, zeppelin_04_mesh_2_node);
        suiro_node_queue(stage, zeppelin_04_mesh_8_node);
        break;
    }
    return 0;
}

void zeppelin_05_peak_raise(float value)
{
    if (value > zeppelin_05_peak) {
        zeppelin_05_peak = value;
        unread_bce760 = 0;
    }
}

int zeppelin_05_step(Stage *stage)
{
    shadow_projector_step(&zeppelin_05_shadow, 0);
    if (!zeppelin_05_daina_stencils_cleared) {
        Unit *unit = units;
        for (int i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_DAINA) {
                for (int j = 0; j < model_file_mesh_count(unit->model->file);
                     j++) {
                    Mesh *mesh = model_file_mesh(unit->model->file, j);
                    for (unsigned int k = 0; k < mesh->part_count; k++) {
                        // @hack redundant: mesh looked up again
                        Material *material =
                            model_file_mesh(unit->model->file, j)
                                ->parts[k]
                                .material;
                        material->stencil_enable = 0;
                        material->stencil_ref = 0;
                    }
                }
            }
        }
        zeppelin_05_daina_stencils_cleared = 1;
    }
    return 1;
}

int zeppelin_05_start(Stage *stage)
{
    shadow_mode = SHADOW_MODE_IDLE;
    zeppelin_05_peak = 0.0F;
    unread_bce760 = 0;
    stage_meshes_stencil_disable(stage, ZEPPELIN_05_STENCIL_MESHES,
                                 zeppelin_05_stencil_meshes);
    Mesh *mesh = model_file_mesh(stage->model->file, 0);
    zeppelin_05_daina_stencils_cleared = 0;
    for (unsigned int i = 0; i < mesh->part_count; i++) {
        // @hack redundant: mesh looked up again
        Material *material =
            model_file_mesh(stage->model->file, 0)->parts[i].material;
        material->stencil_enable = 0;
        material->stencil_ref = MARK_STENCIL_REF;
    }
    return 1;
}

int zeppelin_05_end(Stage *stage)
{
    shadow_projector_end(&zeppelin_05_shadow, 0);
    screen_filter_reset();
    return 1;
}

int zeppelin_06_start(Stage *stage)
{
    zeppelin_06_color_steps = 0;
    return 1;
}

int zeppelin_06_step(Stage *stage)
{
    if (zeppelin_06_color_steps < COLOR_STEPS) {
        if (stage_signal_find(STG_ZPLN_99, ZEPPELIN_99_RELIGHT_SIGNAL)) {
            stage_vertex_colors_change(zeppelin_06_color_steps, COLOR_LIST,
                                       stage);
        }
        zeppelin_06_color_steps++;
    }
    return 1;
}

int zeppelin_07_start(Stage *stage)
{
    node_slot_take_in_frame(stage->model, &zeppelin_07_mesh_0_node, 0);
    stage_shadow_rules_set(stage, zeppelin_07_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, zeppelin_07_rules, SHADOW_BUFFER_CASTER);
    return 0;
}

int zeppelin_rules_nodes_end(Stage *stage)
{
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_CASTER);
    node_slots_release(stage->model);
    return 0;
}

int zeppelin_07_step(Stage *stage)
{
    if (zeppelin_07_mesh_0_node) {
        switch (units[0].room) {
        case 21:
        case 27:
        case 28:
        case 29:
        case 30:
        case 31:
        case 58:
        case 67:
        case 68:
            if (!world_paused) {
                stage_node_light(stage, zeppelin_07_mesh_0_node);
            }
            node_mesh_queue(stage->model, zeppelin_07_mesh_0_node,
                            DRAW_GROUP_FRAME);
            break;
        }
    }
    return 0;
}

int zeppelin_99_step(Stage *stage, StageMessage *message)
{
    zeppelin_99_camera_waves_step();
    zeppelin_99_lighting_copy();
    return 1;
}

int zeppelin_99_start(Stage *stage)
{
    wind_start(&zeppelin_99_wind);
    zeppelin_99_waves_steps = WAVES_STEPS;
    zeppelin_99_waves_period = WAVES_STEPS;
    zeppelin_99_sets_copied = 0;
    stage_meshes_stencil_disable(stage, ZEPPELIN_99_STENCIL_MESHES,
                                 zeppelin_99_stencil_meshes);
    return 1;
}

int zeppelin_05_shadow_want(void *argument)
{
    int found = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_DAINA &&
            units[i].model) {
            found = PROJECTOR_START;
            zeppelin_05_shadow_unit = &units[i];
            zeppelin_05_shadow.model = zeppelin_05_shadow_unit->model->file;
            break;
        }
    }
    return found;
}

// the run of CHAR_DAINA's meshes whose first nodes cast
#define DAINA_FIRST_MESH 16
#define DAINA_MESHES 15

int zeppelin_05_shadow_list(void *argument)
{
    ShadowCaster list[DAINA_MESHES + 1];
    for (unsigned int i = 0; i < DAINA_MESHES; i++) {
        list[i].model = zeppelin_05_shadow_unit->model;
        list[i].node = model_node_first(zeppelin_05_shadow_unit->model,
                                        DAINA_FIRST_MESH + i);
    }
    list[DAINA_MESHES].model = 0;
    list[DAINA_MESHES].node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

int zeppelin_05_shadow_draw(void *argument)
{
    shadow_light_place(&shadow_target, &shadow_eye,
                       &zeppelin_05_shadow_unit->points[0], &shadow_direction,
                       SHADOW_EYE_DISTANCE, SHADOW_TARGET_CASTERS);
    shadow_casters_update();
    return 1;
}

#define WAVES_MASK                                                             \
    (1 << CAMERA_WAVE_TARGET_UP | 1 << CAMERA_WAVE_EYE_UP |                    \
     1 << CAMERA_WAVE_ROLL)
#define WAVES_AMPLITUDE 0.2F
#define WAVES_JITTER 0.4F
#define WAVES_RUMBLE 0x1f5 // rumble_request_set's kind

void zeppelin_99_camera_waves_step(void)
{
    if (world_paused) {
        return;
    }
    if (scene_current != SCENE_NONE) {
        if (scene_clock == 0) {
            zeppelin_99_waves_steps = 0;
            CameraWaveSettings still = {0.0F};
            // @hack redundant: every 0 below, which the initializer stored
            still.origin.w = 0.0F;
            still.mask = WAVES_MASK;
            still.period = 0;
            still.steps = 0;
            still.amplitude = 0.0F;
            still.scale_from = 0.0F;
            still.scale_to = 0.0F;
            still.jitter = 1.0F;
            camera_rig_waves_set(camera_system.current, &still);
        }
        return;
    }
    if (zeppelin_99_waves_steps == zeppelin_99_waves_period) {
        zeppelin_99_waves_steps = 0;
        zeppelin_99_waves_period = WAVES_STEPS;
        CameraWaveSettings waves = {0.0F};
        // @hack redundant: the initializer has stored this 0 already
        waves.origin.w = 0.0F;
        waves.mask = WAVES_MASK;
        waves.period = WAVES_STEPS;
        waves.steps = WAVES_STEPS;
        // @bug logic: the roll takes this in 65536ths of a turn, so it rolls by
        // barely a thousandth of a degree
        waves.amplitude = WAVES_AMPLITUDE;
        waves.scale_from = 1.0F;
        waves.scale_to = 1.0F;
        waves.jitter = WAVES_JITTER;
        camera_rig_waves_set(camera_system.current, &waves);
        rumble_request_set(player_pads[0], WAVES_RUMBLE, RUMBLE_BACKGROUND,
                           RUMBLE_NO_OWNER, 0);
    } else {
        zeppelin_99_waves_steps++;
    }
}

// the character holds both ropes at HOLDER_PART from HELD_FIRST to HELD_LAST
#define HELD_FIRST 0x122
#define HOLDER_PART 11
#define WIND_Z_SCALE 3.0F
// after HELD_LAST through LET_GO_LAST inclusive, replace z wind with LET_GO_Z
#define LET_GO_LAST 0x19a
#define LET_GO_Z (-0.1F)

void zeppelin_01_ropes_step(Stage *stage)
{
    Unit *holder = zeppelin_rope_holder();
    if (!holder) {
        return;
    }
    if (scene_clock < zeppelin_01_rope_start_step) {
        return;
    }
    if (scene_clock == zeppelin_01_rope_start_step) {
        rope_reset(&zeppelin_01_rope_first, &zeppelin_01_rope_anchor_first);
        rope_reset(&zeppelin_01_rope_second, &zeppelin_01_rope_anchor_first);
    }
    if (!world_paused) {
        Vector sample;
        wind_read(&sample, 0);
        float added_z = sample.z * WIND_Z_SCALE;
        if (scene_clock > HELD_LAST && scene_clock <= LET_GO_LAST) {
            added_z = LET_GO_Z;
        }
        zeppelin_01_rope_first.force.x =
            zeppelin_01_rope_base_first.x + sample.x;
        zeppelin_01_rope_first.force.y = zeppelin_01_rope_base_first.y;
        zeppelin_01_rope_first.force.z =
            zeppelin_01_rope_base_first.z + added_z;
        zeppelin_01_rope_second.force.x =
            zeppelin_01_rope_base_second.x + sample.x;
        zeppelin_01_rope_second.force.y = zeppelin_01_rope_base_second.y;
        zeppelin_01_rope_second.force.z =
            zeppelin_01_rope_base_second.z + added_z;
        if (scene_clock < HELD_FIRST) {
            rope_update(&zeppelin_01_rope_first,
                        &zeppelin_01_rope_anchor_first);
            rope_update(&zeppelin_01_rope_second,
                        &zeppelin_01_rope_anchor_first);
        } else if (scene_clock <= HELD_LAST) {
            rope_update(&zeppelin_01_rope_first, &holder->points[HOLDER_PART]);
            rope_update(&zeppelin_01_rope_second, &holder->points[HOLDER_PART]);
        } else {
            rope_update(&zeppelin_01_rope_second,
                        &zeppelin_01_rope_anchor_second);
        }
    }
    if (scene_clock <= HELD_LAST) {
        rope_queue(stage->model, &zeppelin_01_rope_first);
    }
    rope_queue(stage->model, &zeppelin_01_rope_second);
}

Unit *zeppelin_rope_holder(void)
{
    Unit *found = 0;
    if (scene_current == M_SWA_SCENE) {
        for (unsigned int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_CHARACTER &&
                units[i].kind == CHAR_M_SWA && units[i].number == 0) {
                found = &units[i];
                break;
            }
        }
    } else {
        for (unsigned int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_CHARACTER &&
                units[i].kind == CHAR_SWAT && units[i].number == 0) {
                found = &units[i];
                break;
            }
        }
    }
    return found;
}

void rope_reset(Rope *rope, const Vector *anchor)
{
    // @bug logic: the points keep their velocities, so the next update moves a
    // rope that swung before
    vector_copy(&rope->points[0].position, anchor);
    vector_copy(&rope->points[0].previous, &rope->points[0].position);
    for (unsigned int i = 1; i < rope->count; i++) {
        RopePoint *before = &rope->points[i - 1];
        RopePoint *point = &rope->points[i];
        vector_copy(&point->position, &before->position);
        vector_add(&point->position, &point->position, &zeppelin_rope_link);
        vector_copy(&point->previous, &point->position);
    }
}

// the length of a link, before a sphere pushes its point out
#define ROPE_LINK_LENGTH 0.2F
// fraction of a point's displacement retained as velocity for the next update
#define ROPE_VELOCITY_KEPT 0.65F
// the last scene_clock at which the points are kept out of the first sphere.
// after it, they are kept out of the second
#define FIRST_SPHERE_LAST 360

void rope_update(Rope *rope, const Vector *anchor)
{
    unsigned int i;
    RopePoint *point;
    for (i = 0; i < rope->count; i++) {
        point = &rope->points[i];
        vector_add(&point->position, &point->position, &rope->force);
        vector_add(&point->position, &point->position, &point->velocity);
    }
    vector_copy3(&rope->points[0].position, anchor);
    for (i = 1; i < rope->count; i++) {
        RopePoint *before = &rope->points[i - 1];
        point = &rope->points[i];
        Vector link;
        vector_subtract(&link, &point->position, &before->position);
        vector_set_length(&link, &link, ROPE_LINK_LENGTH);
        // @hack spelling: add link to point[-1].position one component at a
        // time. vector_add could sum before->position and link
        point->position.x = point[-1].position.x + link.x;
        point->position.y = point[-1].position.y + link.y;
        point->position.z = point[-1].position.z + link.z;
        if (scene_clock <= FIRST_SPHERE_LAST) {
            const Vector *sphere = &zeppelin_01_rope_spheres[0];
            Vector out;
            vector_subtract(&out, &point->position, sphere);
            float distance = vector_length(&out);
            if (sphere->w > distance) {
                vector_scale(&out, &out, sphere->w / distance);
                vector_add(&point->position, sphere, &out);
            }
        } else {
            const Vector *sphere = &zeppelin_01_rope_spheres[1];
            Vector out;
            vector_subtract(&out, &point->position, sphere);
            float distance = vector_length(&out);
            if (sphere->w > distance) {
                vector_scale(&out, &out, sphere->w / distance);
                vector_add(&point->position, sphere, &out);
            }
        }
    }
    for (i = 0; i < rope->count; i++) {
        point = &rope->points[i];
        vector_subtract(&point->velocity, &point->position, &point->previous);
        vector_scale(&point->velocity, &point->velocity, ROPE_VELOCITY_KEPT);
        vector_copy3(&point->previous, &point->position);
    }
}

// ROPE_MESH stands along y. its foot, at a y of -ROPE_MESH_DEPTH, goes to the
// rope's last point, and each 1 / ROPE_LINKS_PER_UNIT up from there to the
// point before. ROPE_WIDTH_SCALE thins it
#define ROPE_MESH_DEPTH 2.0F
#define ROPE_LINKS_PER_UNIT 5.0F
#define ROPE_WIDTH_SCALE 0.2F

// move the current mesh copy's vertices to the rope points and draw it
void rope_queue(Model *model, Rope *rope)
{
    // @bug memory: a failed take left a null node, read and written through
    VertexRun *run = &rope->node->mesh->runs->runs[0];
    unsigned char *to;
    VertexCopies *copy = rope->node->vertex_copies;
    if (!copy) {
        to = 0;
    } else {
        D3DResource *buffer = &copy->copies[system_state.frame_count & 1];
        XPhysicalProtect(vertex_buffer_data(buffer), copy->size,
                         PAGE_READWRITE);
        to = vertex_buffer_data(buffer);
    }
    unsigned char *from;
    if (!rope->node->vertex_copies) {
        from = 0;
    } else {
        D3DResource *buffer = rope->node->vertex_copies->source;
        // @hack redundant: extra barrier before reading the vertex
        // buffer address
        _ReadWriteBarrier();
        from = vertex_buffer_data(buffer);
    }
    // @bug memory: if there was no room for the node's vertex copies, the loop
    // reads and writes through null pointers
    for (unsigned int i = 0; i < run->vertex_count; i++) {
        float *source = (float *)from;
        float *target = (float *)to;
        // distance along the rope in links back from its last point
        float links = (source[1] + ROPE_MESH_DEPTH) * ROPE_LINKS_PER_UNIT;
        unsigned int from_end = !(links - floor(links) < 0.5F)
                                    ? (unsigned int)FLOAT_WORD((links + 1.0F))
                                    : (unsigned int)FLOAT_WORD(links);
        RopePoint *point = &rope->points[rope->count - from_end - 1];
        // @hack spelling: subtract source[1] from offset.y after the copy
        // instead of passing point->position.y - source[1] to vector_set_xyz
        Vector offset;
        vector_set_xyz(&offset, point->position.x, point->position.y,
                       point->position.z);
        offset.y -= source[1];
        target[0] = source[0] * ROPE_WIDTH_SCALE;
        target[1] = source[1];
        target[2] = source[2] * ROPE_WIDTH_SCALE;
        target[0] += offset.x;
        target[1] += offset.y;
        target[2] += offset.z;
        to += run->stride;
        from += run->stride;
    }
    // the vertices are in the world already, so the matrix is the identity
    matrix_push_base_inline();
    // @bug memory: a full matrix pool passes a null matrix to node_mesh_queue
    rope->node->matrix = matrix_pool_add(&matrix_current);
    matrix_stack_pop();
    rope->node->alpha = 1.0F;
    if (!world_paused) {
        model_node_light(model, rope->node);
    }
    node_mesh_queue(model, rope->node, DRAW_GROUP_FRAME);
}

// the kind that takes the ropes casts no shadow after this scene_clock, up to
// HELD_LAST
#define SHADOWLESS_AFTER 0x10e

void zeppelin_01_rope_scene_shadows_set(void)
{
    if (scene_current == SWAT_SCENE) {
        for (unsigned int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_SWAT) {
                if (scene_clock > SHADOWLESS_AFTER &&
                    scene_clock <= HELD_LAST) {
                    unit->casts_shadow = 0;
                } else {
                    unit->casts_shadow = 1;
                }
            }
        }
    } else if (scene_current == M_SWA_SCENE) {
        for (unsigned int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_M_SWA) {
                if (scene_clock > SHADOWLESS_AFTER &&
                    scene_clock <= HELD_LAST) {
                    unit->casts_shadow = 0;
                } else {
                    unit->casts_shadow = 1;
                }
            }
        }
    }
}

void zeppelin_99_lighting_copy(void)
{
    if (zeppelin_99_sets_copied == 1) {
        return;
    }
    if (!stage_signal_find(STG_ZPLN_99, ZEPPELIN_99_RELIGHT_SIGNAL)) {
        return;
    }
    LightingFile *file = (LightingFile *)map_sections[MAP_SECTION_LIGHTING];
    if (!file) {
        return;
    }
    LightingSet *unit_sets = file->unit_sets;
    if (!unit_sets) {
        return;
    }
    LightingSetCopy *copy = zeppelin_99_unit_set_copies;
    for (int i = 0; i < UNIT_SET_COPIES; i++, copy++) {
        unit_sets[copy->to] = unit_sets[copy->from];
    }
    LightingSet *sets = file->sets;
    if (!sets) {
        return;
    }
    copy = zeppelin_99_set_copies;
    for (int i = 0; i < SET_COPIES; i++, copy++) {
        sets[copy->to] = sets[copy->from];
    }
    zeppelin_99_sets_copied = 1;
}
