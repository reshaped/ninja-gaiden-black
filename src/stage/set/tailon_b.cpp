// the handlers of the STG_TLNB_ stages, STG_EF_TB_01 and STG_RM_TLB01, and the
// glows of STG_TLNB_01 to _05

#include <d3d8types.h>
#include <math.h>
#include <stddef.h>
#include "camera/view.h"
#include "effect/water.h"
#include "game/play.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/room.h"
#include "math/box.h"
#include "math/float_word.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/reflector.h"
#include "scene/scene.h"
#include "screen/filter.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/piece.h"
#include "stage/set/casters.h"
#include "stage/set/tailon_a.h"
#include "stage/set/tailon_b.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/tailon_b/values.inc"

// after its own glows, STG_TLNB_01 keeps seven that stand in for _02's first
// seven, and _02 keeps two that stand in for _01's first two
#define TLNB_01_GLOWS 23
#define TLNB_01_OWN_GLOWS 16
#define TLNB_02_GLOWS 15
#define TLNB_02_OWN_GLOWS 13
#define TLNB_03_GLOWS 23
#define TLNB_04_05_GLOWS 15

// the mesh of each stage's glows
#define TLNB_01_GLOW_MESH 12
#define TLNB_02_GLOW_MESH 9
#define TLNB_03_GLOW_MESH 12
#define TLNB_04_05_GLOW_MESH 13

// STG_TLNB_01 to _05, and then STG_EF_TB_01
#define GLOW_STAGES 6

// how far from its place toward the camera a glow is drawn
#define GLOW_TOWARD_CAMERA 0.4F

void tailon_b_glows_draw(int id);
void tailon_b_01_glows_draw(void);
void tailon_b_02_glows_draw(void);
void tailon_b_03_glows_draw(void);
void tailon_b_04_glows_draw(void);
void tailon_b_05_glows_draw(void);
int tailon_b_hyudo_shadow_want(void *argument);
int tailon_b_hyudo_shadow_list(void *argument);
int tailon_b_hyudo_shadow_draw(void *argument);

// nothing steps this projector, so its callbacks never run
ShadowProjector tailon_b_hyudo_shadow = {
    NULL,
    TAILON_B_HYUDO_SHADOW_IMAGE,
    (ProjectorTest)tailon_b_hyudo_shadow_want,
    (ProjectorTest)tailon_b_hyudo_shadow_list,
    (ProjectorTest)tailon_b_hyudo_shadow_draw,
    NULL};

// the shadow boxes (shadow/light.h) of STG_TLNB_02 to _05. _12 to _14 share
// those of _02 to _04
TurnedBox tailon_b_02_shadow_boxes[2] = {
#include "stage/set/tailon_b/tailon_b_02_shadow_boxes.inc"
};

TurnedBox tailon_b_03_shadow_boxes[2] = {
#include "stage/set/tailon_b/tailon_b_03_shadow_boxes.inc"
};

TurnedBox tailon_b_04_shadow_boxes[2] = {
#include "stage/set/tailon_b/tailon_b_04_shadow_boxes.inc"
};

TurnedBox tailon_b_05_shadow_boxes[2] = {
#include "stage/set/tailon_b/tailon_b_05_shadow_boxes.inc"
};

// the receiver rules of both shadow buffers
unsigned short tailon_b_03_rules[12] = {
#include "stage/set/tailon_b/tailon_b_03_rules.inc"
};

unsigned short tailon_b_13_rules[12] = {
#include "stage/set/tailon_b/tailon_b_13_rules.inc"
};

// the glows' places in the map frame. w is the room that must be ready for the
// glow to be drawn, which the stand-ins don't test. while STG_EF_TB_01 runs,
// the glows are drawn into the screen filter's texture (screen/filter.h)
Vector tailon_b_01_glows[TLNB_01_GLOWS] = {
#include "stage/set/tailon_b/tailon_b_01_glows.inc"
};

Vector tailon_b_02_glows[TLNB_02_GLOWS] = {
#include "stage/set/tailon_b/tailon_b_02_glows.inc"
};

Vector tailon_b_03_glows[TLNB_03_GLOWS] = {
#include "stage/set/tailon_b/tailon_b_03_glows.inc"
};

Vector tailon_b_04_05_glows[TLNB_04_05_GLOWS] = {
#include "stage/set/tailon_b/tailon_b_04_05_glows.inc"
};

ReflectorDesc tailon_b_04_reflector = {
#include "stage/set/tailon_b/tailon_b_04_reflector.inc"
};

WaterSurfaceDesc tailon_b_04_water = {
#include "stage/set/tailon_b/tailon_b_04_water.inc"
};

ReflectorDesc tailon_b_05_reflector = {
#include "stage/set/tailon_b/tailon_b_05_reflector.inc"
};

WaterSurfaceDesc tailon_b_05_water = {
#include "stage/set/tailon_b/tailon_b_05_water.inc"
};

ModelNode *tailon_b_05_glow_nodes[TLNB_04_05_GLOWS];

ModelNode *tailon_b_room_7_node;

ModelNode *tailon_b_04_glow_nodes[TLNB_04_05_GLOWS];

ModelNode *tailon_b_05_mesh_4_node;

// the casting CHAR_HYUDO's index in units
int tailon_b_hyudo_shadow_unit;

ModelNode *tailon_b_room_30_node;

ModelNode *tailon_b_05_rooms_8_9_node;

// taken by STG_TLNB_05's start. nothing draws it
ModelNode *tailon_b_05_mesh_10_node;

// each stage as it last started. nothing reads STG_EF_TB_01's
Stage *tailon_b_glow_stages[GLOW_STAGES];

ModelNode *tailon_b_room_5_mesh_2_node;

ModelNode *tailon_b_room_5_mesh_0_node;

ModelNode *tailon_b_room_3_node;

ModelNode *tailon_b_02_glow_nodes[TLNB_02_GLOWS];

ModelNode *tailon_b_05_scene_node;

// messages saved when the glow stages start. nothing reads these pointers
StageMessage *tailon_b_glow_messages[GLOW_STAGES];

ModelNode *tailon_b_01_glow_nodes[TLNB_01_GLOWS];

// index in units, or HYU_UNIT_NONE
int tailon_b_hyudo_shadow_hyu_l_unit;

ModelNode *tailon_b_room_2_nodes[ROOM_2_NODES];

// index in units, or HYU_UNIT_NONE
int tailon_b_hyudo_shadow_hyu_r_unit;

ModelNode *tailon_b_03_glow_nodes[TLNB_03_GLOWS];

ModelNode *tailon_b_room_5_mesh_f_node;

ModelNode *tailon_b_room_5_mesh_10_node;

ModelNode *tailon_b_04_14_mesh_f_node;

ModelNode *tailon_b_04_14_mesh_10_node;

// scale the first twelve SOBJ_TLB_WALL part positions relative to the wall
// origin in STG_TLNB_05
#define WALL_SCALE 10.0F

int tailon_b_step(Stage *stage, StageMessage *message)
{
    tailon_b_glows_draw(message->id);
    switch (message->id) {
    case STG_TLNB_04:
        tailon_b_04_garra_shadow_set();
        break;
    case STG_TLNB_05: {
        Unit *unit = units;
        if (!world_paused) {
            for (int i = 0; i < UNITS; i++, unit++) {
                if (unit->kind == SOBJ_TLB_WALL &&
                    unit->family == UNIT_OBJECT) {
                    // vector_scale clears w, so each _44 is set to 1 again
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 0]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 0]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 1]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 1]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 2]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 2]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 3]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 3]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 4]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 4]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 5]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 5]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 6]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 6]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 7]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 7]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 8]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 8]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 9]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 9]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 10]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 10]._41,
                        WALL_SCALE);
                    vector_scale(
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 11]._41,
                        (Vector *)&unit->matrices[UNIT_OWN_MATRICES + 11]._41,
                        WALL_SCALE);
                    unit->matrices[UNIT_OWN_MATRICES + 0]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 1]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 2]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 3]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 4]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 5]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 6]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 7]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 8]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 9]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 10]._44 = 1.0F;
                    unit->matrices[UNIT_OWN_MATRICES + 11]._44 = 1.0F;
                    break;
                }
            }
        }
        break;
    }
    }
    return 0;
}

// @hack link: forced in line, not just inline. tailon_b_start needs both room
// helpers in line
static __forceinline void room_5_nodes_take(Model *model)
{
    node_slot_take(model, &tailon_b_room_5_mesh_2_node, 2);
    node_slot_take(model, &tailon_b_room_5_mesh_0_node, 0);
}

static __forceinline void rooms_5_2_nodes_take(Model *model)
{
    node_slot_take(model, &tailon_b_room_5_mesh_f_node, 15);
    node_slot_take(model, &tailon_b_room_5_mesh_10_node, 16);
    node_slot_take(model, &tailon_b_room_2_nodes[0], 0);
    node_slot_take(model, &tailon_b_room_2_nodes[1], 1);
    node_slot_take(model, &tailon_b_room_2_nodes[2], 3);
    node_slot_take(model, &tailon_b_room_2_nodes[3], 15);
    node_slot_take(model, &tailon_b_room_2_nodes[4], 16);
}

#define EF_TB_01_FILTER_TEXTURE 8 // what the glows are drawn into
#define EF_TB_01_WORK_TEXTURE 9 // first of two glow blur textures

int tailon_b_start(Stage *stage, StageMessage *message)
{
    Model *model = stage->model;
    switch (message->id) {
    case STG_TLNB_01: {
        ModelNode **node_at = tailon_b_01_glow_nodes;
        for (int i = 0; i < TLNB_01_GLOWS; i++, node_at++) {
            node_slot_take(model, node_at, TLNB_01_GLOW_MESH);
        }
        node_slot_take(model, &tailon_b_room_30_node, 8);
        tailon_b_glow_stages[0] = stage;
        tailon_b_glow_messages[0] = message;
        break;
    }
    case STG_TLNB_02: {
        ModelNode **node_at = tailon_b_02_glow_nodes;
        for (int i = 0; i < TLNB_02_GLOWS; i++, node_at++) {
            node_slot_take(model, node_at, TLNB_02_GLOW_MESH);
        }
        room_5_nodes_take(model);
        tailon_b_glow_stages[1] = stage;
        tailon_b_glow_messages[1] = message;
        stage_shadow_boxes_set(stage, tailon_b_02_shadow_boxes);
        tailon_b_02_flakes_start(stage);
        node_slot_take(stage->model, &tailon_b_room_3_node, 13);
        break;
    }
    case STG_TLNB_03: {
        ModelNode **node_at = tailon_b_03_glow_nodes;
        for (int i = 0; i < TLNB_03_GLOWS; i++, node_at++) {
            node_slot_take(model, node_at, TLNB_03_GLOW_MESH);
        }
        rooms_5_2_nodes_take(model);
        tailon_b_glow_stages[2] = stage;
        tailon_b_glow_messages[2] = message;
        stage_shadow_boxes_set(stage, tailon_b_03_shadow_boxes);
        stage_shadow_rules_set(stage, tailon_b_03_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, tailon_b_03_rules, SHADOW_BUFFER_CASTER);
        node_slot_take(model, &tailon_b_room_7_node, 22);
        tailon_b_room_nodes_start(stage);
        break;
    }
    case STG_TLNB_04: {
        ModelNode **node_at = tailon_b_04_glow_nodes;
        for (int i = 0; i < TLNB_04_05_GLOWS; i++, node_at++) {
            node_slot_take(model, node_at, TLNB_04_05_GLOW_MESH);
        }
        tailon_b_glow_stages[3] = stage;
        tailon_b_glow_messages[3] = message;
        stage_shadow_boxes_set(stage, tailon_b_04_shadow_boxes);
        int stage_index = message->index;
        reflector_start(stage->model->file, &tailon_b_04_reflector);
        water_surface_take(stage, &tailon_b_04_water, stage_index);
        node_slot_take(stage->model, &tailon_b_04_14_mesh_f_node, 15);
        node_slot_take(stage->model, &tailon_b_04_14_mesh_10_node, 16);
        break;
    }
    case STG_TLNB_05: {
        ModelNode **node_at = tailon_b_05_glow_nodes;
        for (int i = 0; i < TLNB_04_05_GLOWS; i++, node_at++) {
            node_slot_take(model, node_at, TLNB_04_05_GLOW_MESH);
        }
        tailon_b_glow_stages[4] = stage;
        tailon_b_glow_messages[4] = message;
        node_slot_take(model, &tailon_b_05_scene_node, 19);
        stage_shadow_boxes_set(stage, tailon_b_05_shadow_boxes);
        shadow_mode = SHADOW_MODE_IDLE;
        node_slot_take(stage->model, &tailon_b_05_mesh_4_node, 4);
        tailon_b_05_spinners_reset();
        tailon_b_05_drifters_reset();
        int stage_index = message->index;
        reflector_start(stage->model->file, &tailon_b_05_reflector);
        water_surface_take(stage, &tailon_b_05_water, stage_index);
        node_slot_take(stage->model, &tailon_b_05_rooms_8_9_node, 15);
        node_slot_take(stage->model, &tailon_b_05_mesh_10_node, 16);
        break;
    }
    case STG_EF_TB_01: {
        tailon_b_glow_stages[5] = stage;
        tailon_b_glow_messages[5] = message;
        ModelFile *file = stage->model->file;
        screen_filter_mode = SCREEN_FILTER_BLUR;
        screen_filter_texture =
            model_file_texture(file, EF_TB_01_FILTER_TEXTURE);
        screen_filter_work_a = model_file_texture(file, EF_TB_01_WORK_TEXTURE);
        screen_filter_work_b =
            model_file_texture(file, EF_TB_01_WORK_TEXTURE + 1);
        screen_filter_work_c = 0;
        if (screen_filter_texture) {
            screen_filter_texture_prepare();
        } else {
            screen_filter_mode = SCREEN_FILTER_OFF;
        }
        stage->pieces[0].shown = 0;
        break;
    }
    case STG_TLNB_11:
        node_slot_take(model, &tailon_b_room_30_node, 8);
        break;
    case STG_TLNB_12:
        stage_shadow_boxes_set(stage, tailon_b_02_shadow_boxes);
        room_5_nodes_take(model);
        tailon_b_room_3_node_start(stage);
        break;
    case STG_TLNB_13:
        stage_shadow_boxes_set(stage, tailon_b_03_shadow_boxes);
        stage_shadow_rules_set(stage, tailon_b_13_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, tailon_b_13_rules, SHADOW_BUFFER_CASTER);
        node_slot_take(model, &tailon_b_room_7_node, 22);
        rooms_5_2_nodes_take(model);
        tailon_b_room_nodes_start(stage);
        break;
    case STG_TLNB_14:
        stage_shadow_boxes_set(stage, tailon_b_04_shadow_boxes);
        tailon_b_14_water_start(stage, message);
        tailon_b_14_rooms_8_9_start(stage);
        break;
    case STG_TLNB_98:
        tailon_b_98_proximity_nodes_start(model);
        tailon_b_98_orbiters_start(stage);
        break;
    }
    return 0;
}

int tailon_b_end(Stage *stage, StageMessage *message)
{
    node_slots_release(stage->model);
    screen_filter_reset();
    switch (message->id) {
    case STG_TLNB_04:
        tailon_b_04_water_end(stage);
        break;
    case STG_TLNB_05:
        tailon_b_05_water_end(stage);
        break;
    case STG_TLNB_14:
        tailon_b_14_water_end(stage);
        break;
    }
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_CASTER);
    // @bug logic: the shadow boxes stay set. the next stage in this slot keeps
    // them unless it sets its own
    return 0;
}

int rm_tailon_b_01_start(Stage *stage, StageMessage *message)
{
    rm_tailon_b_01_drifters_start(stage);
    return 0;
}

int rm_tailon_b_01_draw(Stage *stage, StageMessage *message)
{
    rm_tailon_b_01_drifters_draw(stage);
    return 0;
}

int tailon_b_draw(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_TLNB_05:
        tailon_b_05_spinners_move(stage);
        tailon_b_05_scene_node_draw(stage);
        tailon_b_05_rooms_8_9_draw(stage);
        break;
    case STG_TLNB_02:
        tailon_b_02_flakes_draw(stage);
        tailon_b_room_5_nodes_draw(stage, message);
        tailon_b_room_3_node_draw(stage);
        break;
    case STG_TLNB_12:
        tailon_b_room_5_nodes_draw(stage, message);
        tailon_b_room_3_node_draw(stage);
        break;
    case STG_TLNB_01:
        tailon_b_room_30_node_draw(stage);
        break;
    case STG_TLNB_11:
        tailon_b_room_30_node_draw(stage);
        break;
    case STG_TLNB_98:
        tailon_b_98_proximity_nodes_draw(stage);
        tailon_b_98_orbiters_draw(stage);
        tailon_a_proximity_fog_apply();
        tailon_b_proximity_lighting_apply();
        break;
    case STG_TLNB_03:
    case STG_TLNB_13:
        tailon_b_room_7_node_draw(stage);
        tailon_b_room_5_nodes_draw(stage, message);
        tailon_b_room_2_nodes_draw(stage);
        tailon_b_room_nodes_draw(stage);
        break;
    case STG_TLNB_04:
    case STG_TLNB_14:
        tailon_b_04_14_rooms_8_9_draw(stage);
        break;
    }
    return 0;
}

void tailon_b_glows_draw(int id)
{
    switch (id) {
    case STG_TLNB_01:
        tailon_b_01_glows_draw();
        break;
    case STG_TLNB_02:
        tailon_b_02_glows_draw();
        break;
    case STG_TLNB_03:
        tailon_b_03_glows_draw();
        break;
    case STG_TLNB_04:
        tailon_b_04_glows_draw();
        break;
    case STG_TLNB_05:
        tailon_b_05_glows_draw();
        break;
    }
}

// a glow fades out as the camera comes from GLOW_FAR to GLOW_NEAR of it
#define GLOW_NEAR 1.0F
#define GLOW_FAR 1.5F
// just below 1, so that the parts are drawn far first (render/mesh_queue.h)
#define GLOW_ALPHA 0.9999999F

// @hack spelling: float casts on the x and z products and the first sum, not a
// matrix_translate call
static inline void matrix_translate_cast(const Vector *offset)
{
    float *m = matrix_current.m;
    float x = offset->x, y = offset->y, z = offset->z;
    m[12] = (float)((float)(m[0] * x) + m[4] * y) + (float)(m[8] * z) + m[12];
    m[13] = (float)((float)(m[1] * x) + m[5] * y) + (float)(m[9] * z) + m[13];
    m[14] = (float)((float)(m[2] * x) + m[6] * y) + (float)(m[10] * z) + m[14];
}

static inline float glow_alpha(float distance)
{
    if (distance > GLOW_FAR) {
        return GLOW_ALPHA;
    }
    if (distance > GLOW_NEAR) {
        return (distance - GLOW_NEAR) / (GLOW_FAR - GLOW_NEAR) * GLOW_ALPHA;
    }
    return 0.0F;
}

void tailon_b_01_glows_draw(void)
{
    Stage *stage = tailon_b_glow_stages[0];

    // @hack redundant: a read of camera.target.y whose value nothing uses
    (void)camera.target.y;
    matrix_stack_push();
    for (int i = 0; i < TLNB_01_OWN_GLOWS; i++) {
        if (room_is_ready(FLOAT_WORD(tailon_b_01_glows[i].w)) &&
            (map_current == MAP_TAILON_B_01 || map_current == MAP_TAILON_B_02 ||
             map_current == MAP_TAILON_B_03 || map_current == MAP_TAILON_B_04 ||
             map_current == MAP_TAILON_A_01 || map_current == MAP_TAILON_A_03 ||
             map_current == MAP_TAILON_A_04)) {
            Vector point;
            Vector to_camera;
            const Matrix *to_world = &map_frames[map_frame_current].to_world;
            matrix_transform_point(to_world, &point.x, &tailon_b_01_glows[i].x);
            matrix_load_base();
            matrix_translate(&point.x);
            to_camera.x = camera.position.x - point.x;
            to_camera.y = camera.position.y - point.y;
            to_camera.z = camera.position.z - point.z;
            float distance = sqrtf(vector_dot_inline(&to_camera, &to_camera));
            vector_set_length(&to_camera, &to_camera, GLOW_TOWARD_CAMERA);
            matrix_translate(&to_camera.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            // @bug memory: a failed allocation leaves a null node here. if the
            // matrix pool fills, node_mesh_queue dereferences a null matrix
            tailon_b_01_glow_nodes[i]->matrix =
                matrix_pool_add(&matrix_current);
            tailon_b_01_glow_nodes[i]->alpha = glow_alpha(distance);
            tailon_b_01_glow_nodes[i]->states =
                screen_filter_states_queue(stage->model, 0, TLNB_01_GLOW_MESH);
            node_mesh_queue(stage->model, tailon_b_01_glow_nodes[i],
                            DRAW_GROUP_FRAME);
        }
    }
    unsigned int index;
    const Stage *other;
    for (index = 0, other = stages; index < STAGES; index++, other++) {
        if (other->id == STG_TLNB_02 && other->used) {
            break;
        }
    }
    // the stand-ins are drawn only while STG_TLNB_02 isn't loaded
    if (index == STAGES) {
        for (int i = TLNB_01_OWN_GLOWS; i < TLNB_01_GLOWS; i++) {
            if (map_current == MAP_TAILON_B_01 ||
                map_current == MAP_TAILON_B_02 ||
                map_current == MAP_TAILON_B_03 ||
                map_current == MAP_TAILON_B_04 ||
                map_current == MAP_TAILON_B_05) {
                Vector point;
                Vector to_camera;
                const Matrix *to_world =
                    &map_frames[map_frame_current].to_world;
                matrix_transform_point(to_world, &point.x,
                                       &tailon_b_01_glows[i].x);
                matrix_load_base();
                matrix_translate_cast(&point);
                vector_subtract(&to_camera, &camera.position, &point);
                float distance =
                    sqrtf(vector_dot_inline(&to_camera, &to_camera));
                vector_set_length(&to_camera, &to_camera, GLOW_TOWARD_CAMERA);
                matrix_translate_cast(&to_camera);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                tailon_b_01_glow_nodes[i]->matrix =
                    matrix_pool_add(&matrix_current);
                tailon_b_01_glow_nodes[i]->alpha = glow_alpha(distance);
                tailon_b_01_glow_nodes[i]->states = screen_filter_states_queue(
                    stage->model, 0, TLNB_01_GLOW_MESH);
                node_mesh_queue(stage->model, tailon_b_01_glow_nodes[i],
                                DRAW_GROUP_FRAME);
            }
        }
    }
    matrix_pop(1);
}

void tailon_b_02_glows_draw(void)
{
    Stage *stage = tailon_b_glow_stages[1];

    // @hack redundant: a read of camera.target.y whose value nothing uses
    (void)camera.target.y;
    matrix_stack_push();
    for (int i = 0; i < TLNB_02_OWN_GLOWS; i++) {
        if (room_is_ready(FLOAT_WORD(tailon_b_02_glows[i].w)) &&
            (map_current == MAP_TAILON_B_01 || map_current == MAP_TAILON_B_02 ||
             map_current == MAP_TAILON_B_03 || map_current == MAP_TAILON_B_04 ||
             map_current == MAP_TAILON_B_05)) {
            Vector point;
            Vector to_camera;
            const Matrix *to_world = &map_frames[map_frame_current].to_world;
            matrix_transform_point(to_world, &point.x, &tailon_b_02_glows[i].x);
            matrix_load_base();
            matrix_translate(&point.x);
            to_camera.x = camera.position.x - point.x;
            to_camera.y = camera.position.y - point.y;
            to_camera.z = camera.position.z - point.z;
            float distance = sqrtf(vector_dot_inline(&to_camera, &to_camera));
            vector_set_length(&to_camera, &to_camera, GLOW_TOWARD_CAMERA);
            matrix_translate(&to_camera.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            // @bug memory: a failed allocation leaves a null node here. if the
            // matrix pool fills, node_mesh_queue dereferences a null matrix
            tailon_b_02_glow_nodes[i]->matrix =
                matrix_pool_add(&matrix_current);
            tailon_b_02_glow_nodes[i]->alpha = glow_alpha(distance);
            tailon_b_02_glow_nodes[i]->states =
                screen_filter_states_queue(stage->model, 0, TLNB_02_GLOW_MESH);
            node_mesh_queue(stage->model, tailon_b_02_glow_nodes[i],
                            DRAW_GROUP_FRAME);
        }
    }
    unsigned int index;
    const Stage *other;
    for (index = 0, other = stages; index < STAGES; index++, other++) {
        if (other->id == STG_TLNB_01 && other->used) {
            break;
        }
    }
    // the stand-ins are drawn only while STG_TLNB_01 isn't loaded
    if (index == STAGES) {
        for (int i = TLNB_02_OWN_GLOWS; i < TLNB_02_GLOWS; i++) {
            if (map_current == MAP_TAILON_B_01 ||
                map_current == MAP_TAILON_B_02 ||
                map_current == MAP_TAILON_B_03 ||
                map_current == MAP_TAILON_B_04 ||
                map_current == MAP_TAILON_B_05) {
                Vector point;
                Vector to_camera;
                const Matrix *to_world =
                    &map_frames[map_frame_current].to_world;
                matrix_transform_point(to_world, &point.x,
                                       &tailon_b_02_glows[i].x);
                matrix_load_base();
                matrix_translate_cast(&point);
                vector_subtract(&to_camera, &camera.position, &point);
                float distance =
                    sqrtf(vector_dot_inline(&to_camera, &to_camera));
                vector_set_length(&to_camera, &to_camera, GLOW_TOWARD_CAMERA);
                matrix_translate_cast(&to_camera);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                tailon_b_02_glow_nodes[i]->matrix =
                    matrix_pool_add(&matrix_current);
                tailon_b_02_glow_nodes[i]->alpha = glow_alpha(distance);
                tailon_b_02_glow_nodes[i]->states = screen_filter_states_queue(
                    stage->model, 0, TLNB_02_GLOW_MESH);
                node_mesh_queue(stage->model, tailon_b_02_glow_nodes[i],
                                DRAW_GROUP_FRAME);
            }
        }
    }
    matrix_pop(1);
}

void tailon_b_03_glows_draw(void)
{
    Stage *stage = tailon_b_glow_stages[2];

    // @hack redundant: a read of camera.target.y whose value nothing uses
    (void)camera.target.y;

    matrix_stack_push();
    for (int i = 0; i < TLNB_03_GLOWS; i++) {
        if (room_is_ready(FLOAT_WORD(tailon_b_03_glows[i].w)) &&
            (map_current == MAP_TAILON_B_01 || map_current == MAP_TAILON_B_02 ||
             map_current == MAP_TAILON_B_03 || map_current == MAP_TAILON_B_04 ||
             map_current == MAP_TAILON_B_05)) {
            Vector point;
            Vector to_camera;
            const Matrix *to_world = &map_frames[map_frame_current].to_world;
            matrix_transform_point(to_world, &point.x, &tailon_b_03_glows[i].x);
            matrix_load_base();
            matrix_translate(&point.x);
            vector_subtract(&to_camera, &camera.position, &point);
            float distance = sqrtf(vector_dot_inline(&to_camera, &to_camera));
            vector_set_length(&to_camera, &to_camera, GLOW_TOWARD_CAMERA);
            matrix_translate(&to_camera.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            // @bug memory: a failed allocation leaves a null node here. if the
            // matrix pool fills, node_mesh_queue dereferences a null matrix
            tailon_b_03_glow_nodes[i]->matrix =
                matrix_pool_add(&matrix_current);
            tailon_b_03_glow_nodes[i]->alpha = glow_alpha(distance);
            tailon_b_03_glow_nodes[i]->states =
                screen_filter_states_queue(stage->model, 0, TLNB_03_GLOW_MESH);
            node_mesh_queue(stage->model, tailon_b_03_glow_nodes[i],
                            DRAW_GROUP_FRAME);
        }
    }
    matrix_pop(1);
}

void tailon_b_04_glows_draw(void)
{
    Stage *stage = tailon_b_glow_stages[3];

    // @hack redundant: a read of camera.target.y whose value nothing uses
    (void)camera.target.y;

    matrix_stack_push();
    for (int i = 0; i < TLNB_04_05_GLOWS; i++) {
        if (room_is_ready(FLOAT_WORD(tailon_b_04_05_glows[i].w)) &&
            (map_current == MAP_TAILON_B_01 || map_current == MAP_TAILON_B_02 ||
             map_current == MAP_TAILON_B_03 || map_current == MAP_TAILON_B_04 ||
             map_current == MAP_TAILON_B_05)) {
            Vector point;
            Vector to_camera;
            const Matrix *to_world = &map_frames[map_frame_current].to_world;
            matrix_transform_point(to_world, &point.x,
                                   &tailon_b_04_05_glows[i].x);
            matrix_load_base();
            matrix_translate(&point.x);
            vector_subtract(&to_camera, &camera.position, &point);
            float distance = sqrtf(vector_dot_inline(&to_camera, &to_camera));
            vector_set_length(&to_camera, &to_camera, GLOW_TOWARD_CAMERA);
            matrix_translate(&to_camera.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            // @bug memory: a failed allocation leaves a null node here. if the
            // matrix pool fills, node_mesh_queue dereferences a null matrix
            tailon_b_04_glow_nodes[i]->matrix =
                matrix_pool_add(&matrix_current);
            tailon_b_04_glow_nodes[i]->alpha = glow_alpha(distance);
            tailon_b_04_glow_nodes[i]->states = screen_filter_states_queue(
                stage->model, 0, TLNB_04_05_GLOW_MESH);
            node_mesh_queue(stage->model, tailon_b_04_glow_nodes[i],
                            DRAW_GROUP_FRAME);
        }
    }
    matrix_pop(1);
}

void tailon_b_05_glows_draw(void)
{
    Stage *stage = tailon_b_glow_stages[4];

    // @hack redundant: a read of camera.target.y whose value nothing uses
    (void)camera.target.y;

    matrix_stack_push();
    for (int i = 0; i < TLNB_04_05_GLOWS; i++) {
        if (room_is_ready(FLOAT_WORD(tailon_b_04_05_glows[i].w)) &&
            (map_current == MAP_TAILON_B_01 || map_current == MAP_TAILON_B_02 ||
             map_current == MAP_TAILON_B_03 || map_current == MAP_TAILON_B_04 ||
             map_current == MAP_TAILON_B_05)) {
            Vector point;
            Vector to_camera;
            const Matrix *to_world = &map_frames[map_frame_current].to_world;
            matrix_transform_point(to_world, &point.x,
                                   &tailon_b_04_05_glows[i].x);
            matrix_load_base();
            matrix_translate(&point.x);
            vector_subtract(&to_camera, &camera.position, &point);
            float distance = sqrtf(vector_dot_inline(&to_camera, &to_camera));
            vector_set_length(&to_camera, &to_camera, GLOW_TOWARD_CAMERA);
            matrix_translate(&to_camera.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            // @bug memory: a failed allocation leaves a null node here. if the
            // matrix pool fills, node_mesh_queue dereferences a null matrix
            tailon_b_05_glow_nodes[i]->matrix =
                matrix_pool_add(&matrix_current);
            tailon_b_05_glow_nodes[i]->alpha = glow_alpha(distance);
            tailon_b_05_glow_nodes[i]->states = screen_filter_states_queue(
                stage->model, 0, TLNB_04_05_GLOW_MESH);
            node_mesh_queue(stage->model, tailon_b_05_glow_nodes[i],
                            DRAW_GROUP_FRAME);
        }
    }
    matrix_pop(1);
}

// outside scenes, the last CHAR_HYUDO with a model casts, and with it the last
// CHAR_HYU_L and CHAR_HYU_R that have one
int tailon_b_hyudo_shadow_want(void *argument)
{
    int answer = 0;
    if (scene_current != SCENE_NONE) {
        return 0;
    }
    tailon_b_hyudo_shadow_hyu_l_unit = HYU_UNIT_NONE;
    tailon_b_hyudo_shadow_hyu_r_unit = HYU_UNIT_NONE;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER) {
            if (unit->kind == CHAR_HYUDO && unit->model != 0) {
                answer = PROJECTOR_START;
                tailon_b_hyudo_shadow_unit = i;
                tailon_b_hyudo_shadow.model =
                    units[tailon_b_hyudo_shadow_unit].model->file;
            }
            if (unit->kind == CHAR_HYU_L && unit->model != 0) {
                tailon_b_hyudo_shadow_hyu_l_unit = i;
            }
            if (unit->kind == CHAR_HYU_R && unit->model != 0) {
                tailon_b_hyudo_shadow_hyu_r_unit = i;
            }
        }
    }
    return answer;
}

// returning 0 keeps the projector in SHADOW_MODE_LIST
int tailon_b_hyudo_shadow_list(void *argument)
{
    ShadowCaster casters[HYUDO_MESHES + 2 * HYU_MESHES + 1];
    ShadowCaster *caster = casters;
    Unit *unit = &units[tailon_b_hyudo_shadow_unit];
    for (unsigned int i = 0; i < HYUDO_MESHES; caster++, i++) {
        caster->model = unit->model;
        caster->node = model_node_first(unit->model, i + HYUDO_FIRST_MESH);
    }
    if (tailon_b_hyudo_shadow_hyu_l_unit >= 0) {
        unit = &units[tailon_b_hyudo_shadow_hyu_l_unit];
        for (unsigned int i = 0; i < HYU_MESHES; i++) {
            Mesh *mesh = model_mesh(unit->model, i);
            if (mesh->kind == MESH_KIND_PLACED_PART ||
                mesh->kind == MESH_KIND_JOINT) {
                caster->model = unit->model;
                caster->node = model_node_first(unit->model, i);
                caster++;
            }
        }
    }
    if (tailon_b_hyudo_shadow_hyu_r_unit >= 0) {
        unit = &units[tailon_b_hyudo_shadow_hyu_r_unit];
        for (unsigned int i = 0; i < HYU_MESHES; i++) {
            Mesh *mesh = model_mesh(unit->model, i);
            if (mesh->kind == MESH_KIND_PLACED_PART ||
                mesh->kind == MESH_KIND_JOINT) {
                caster->model = unit->model;
                caster->node = model_node_first(unit->model, i);
                caster++;
            }
        }
    }
    caster->model = 0;
    caster->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 0;
}

int tailon_b_hyudo_shadow_draw(void *argument)
{
    shadow_light_place(&shadow_target, &shadow_eye,
                       &units[tailon_b_hyudo_shadow_unit].positions[0],
                       &shadow_direction, HYUDO_SHADOW_EYE_DISTANCE,
                       SHADOW_TARGET_CASTERS);
    return 1;
}
