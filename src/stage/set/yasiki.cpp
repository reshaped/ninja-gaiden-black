// handlers for the STG_YASIK_ stages and STG_RM_YSK01 to _03, except
// STG_YASIK_00's rings (yasiki_00.cpp)

#include <d3d8types.h>
#include <stddef.h>
#include "game/play.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/box.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "model/stage_mesh.h"
#include "render/color.h"
#include "render/shader.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/piece/tint.h"
#include "stage/piece/wave.h"
#include "stage/set/casters.h"
#include "stage/set/yasiki.h"
#include "stage/stage.h"
#include "stage/zone.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/yasiki/values.inc"

// CHAR_MURAI hands the shadow to CHAR_R_MUR during this scene
#define HANDOVER_SCENE 2
// the texture of a SOBJ_GL_SDW02 that a shadow buffer is drawn into
#define GL_SDW02_SHADOW_TEXTURE 0

// a box in the map's space. size runs from corner along the box's own axes
struct RadianBox {
    Vector corner;
    Vector size;
    Vector turn; // about each axis, in radians
};

int yasiki_00_box_signal_update(void);
int piece_tint_step(void);
int yasiki_r_mur_shadow_want(void *argument);
int yasiki_r_mur_shadow_list(void *argument);
int yasiki_r_mur_shadow_draw(void *argument);
int yasiki_murai_shadow_want(void *argument);
int yasiki_murai_shadow_list(void *argument);
int yasiki_murai_shadow_draw(void *argument);
int yasiki_ayane_shadow_want(void *argument);
int yasiki_ayane_shadow_list(void *argument);
int yasiki_ayane_shadow_draw(void *argument);
int yasiki_99_water_sounds_step(void);

unsigned int yasiki_99_declaration[5] = {
#include "stage/set/yasiki/yasiki_99_declaration.inc"
};

unsigned int yasiki_99_program[537] = {
#include "stage/set/yasiki/yasiki_99_program.inc"
};

ShadowProjector yasiki_r_mur_shadow = {NULL,
                                       YASIKI_R_MUR_SHADOW_IMAGE,
                                       yasiki_r_mur_shadow_want,
                                       yasiki_r_mur_shadow_list,
                                       yasiki_r_mur_shadow_draw,
                                       NULL};

ShadowProjector yasiki_murai_shadow = {NULL,
                                       YASIKI_MURAI_SHADOW_IMAGE,
                                       yasiki_murai_shadow_want,
                                       yasiki_murai_shadow_list,
                                       yasiki_murai_shadow_draw,
                                       NULL};

ShadowProjector yasiki_ayane_shadow = {NULL,
                                       YASIKI_AYANE_SHADOW_IMAGE,
                                       yasiki_ayane_shadow_want,
                                       yasiki_ayane_shadow_list,
                                       yasiki_ayane_shadow_draw,
                                       NULL};

// the shadow boxes (shadow/light.h) of STG_YASIK_02, _03 and _06. the second of
// each only ends the list
TurnedBox yasiki_02_boxes[2] = {
#include "stage/set/yasiki/yasiki_02_boxes.inc"
};

TurnedBox yasiki_03_boxes[2] = {
#include "stage/set/yasiki/yasiki_03_boxes.inc"
};

TurnedBox yasiki_06_boxes[2] = {
#include "stage/set/yasiki/yasiki_06_boxes.inc"
};

#define YASIKI_06_STENCIL_MESHES 28
int yasiki_06_stencil_meshes[YASIKI_06_STENCIL_MESHES] = {
#include "stage/set/yasiki/yasiki_06_stencil_meshes.inc"
};

// the receiver rules (shadow/light.h) of STG_YASIK_00 and, below, _04
unsigned short yasiki_00_rules[53] = {
#include "stage/set/yasiki/yasiki_00_rules.inc"
};

// player trigger region for YASIKI_00_IN_BOX_SIGNAL
RadianBox yasiki_00_box = {
#include "stage/set/yasiki/yasiki_00_box.inc"
};

unsigned short yasiki_04_rules[18] = {
#include "stage/set/yasiki/yasiki_04_rules.inc"
};

PieceTint piece_tint = {
#include "stage/set/yasiki/piece_tint.inc"
};

ZoneBox yasiki_99_water_zone_boxes[2] = {
#include "stage/set/yasiki/yasiki_99_water_zone_boxes.inc"
};

BoxZone yasiki_99_water_zone = {
    YASIKI_99_WATER_ZONE_STEPS, YASIKI_99_WATER_ZONE_BOX_COUNT,
    yasiki_99_water_zone_boxes, YASIKI_99_WATER_ZONE_TIMER_INITIAL,
    YASIKI_99_WATER_ZONE_STATE_INITIAL};

// each water sound follows the player along a segment. it can move toward
// the player by up to its reach beyond that segment
Vector yasiki_99_water_first_start = {
#include "stage/set/yasiki/yasiki_99_water_first_start.inc"
};

Vector yasiki_99_water_first_end = {
#include "stage/set/yasiki/yasiki_99_water_first_end.inc"
};

float yasiki_99_water_first_reach = YASIKI_99_WATER_FIRST_REACH_INITIAL;

Vector yasiki_99_water_second_start = {
#include "stage/set/yasiki/yasiki_99_water_second_start.inc"
};

Vector yasiki_99_water_second_end = {
#include "stage/set/yasiki/yasiki_99_water_second_end.inc"
};

float yasiki_99_water_second_reach = YASIKI_99_WATER_SECOND_REACH_INITIAL;

Vector unread_4423b0[3] = {
#include "stage/set/yasiki/unread_4423b0.inc"
};

// the CHAR_R_MUR or the CHAR_MURAI that casts the shadow
Unit *yasiki_06_shadow_unit;

Unit *yasiki_ayane_shadow_unit;

// the ITEM_RCHAK that casts with yasiki_06_shadow_unit, or null
Unit *yasiki_06_shadow_item;

ModelNode *yasiki_02_mesh_1_node_a;

ModelNode *yasiki_02_mesh_1_node_b;

ModelNode *yasiki_02_mesh_1_node_c;

ModelNode *yasiki_02_mesh_1_node_d;

ModelNode *yasiki_02_mesh_1_node_e;

ModelNode *yasiki_02_mesh_0_node;

// where each water sound plays. its channel reads the point again each frame
Vector yasiki_99_sound_point_second;

ModelNode *yasiki_01_mesh_1b_node_a;

ModelNode *yasiki_01_mesh_1b_node_b;

ModelNode *yasiki_01_mesh_1b_node_c;

ModelNode *yasiki_01_mesh_1b_node_d;

ModelNode *yasiki_01_mesh_1b_node_e;

ModelNode *yasiki_01_mesh_1a_node;

Vector yasiki_99_sound_point_first;

// 1 once HANDOVER_SCENE has handed the shadow over
int yasiki_r_mur_shadow_restarted;

int yasiki_01_start(Stage *stage)
{
    Model *model = stage->model;
    node_slot_take(model, &yasiki_01_mesh_1b_node_a, 0x1b);
    node_slot_take(model, &yasiki_01_mesh_1b_node_b, 0x1b);
    node_slot_take(model, &yasiki_01_mesh_1b_node_c, 0x1b);
    node_slot_take(model, &yasiki_01_mesh_1b_node_d, 0x1b);
    node_slot_take(model, &yasiki_01_mesh_1b_node_e, 0x1b);
    node_slot_take(model, &yasiki_01_mesh_1a_node, 0x1a);
    return 0;
}

int yasiki_02_start(Stage *stage)
{
    Model *model = stage->model;
    node_slot_take(model, &yasiki_02_mesh_1_node_a, 1);
    node_slot_take(model, &yasiki_02_mesh_1_node_b, 1);
    node_slot_take(model, &yasiki_02_mesh_1_node_c, 1);
    node_slot_take(model, &yasiki_02_mesh_1_node_d, 1);
    node_slot_take(model, &yasiki_02_mesh_1_node_e, 1);
    node_slot_take(model, &yasiki_02_mesh_0_node, 0);
    stage_shadow_boxes_set(stage, yasiki_02_boxes);
    return 0;
}

int yasiki_03_start(Stage *stage)
{
    stage_shadow_boxes_set(stage, yasiki_03_boxes);
    return 0;
}

int yasiki_06_start(Stage *stage)
{
    shadow_mode = SHADOW_MODE_IDLE;
    stage_shadow_boxes_set(stage, yasiki_06_boxes);
    stage_meshes_stencil_disable(stage, YASIKI_06_STENCIL_MESHES,
                                 yasiki_06_stencil_meshes);
    return 0;
}

int yasiki_06_end(Stage *stage)
{
    // all projectors share this cleanup because none has an end callback
    shadow_projector_end(&yasiki_murai_shadow, 0);
    stage_shadow_boxes_set(stage, 0);
    return 0;
}

int yasiki_nodes_end(Stage *stage)
{
    node_slots_release(stage->model);
    return 0;
}

int yasiki_02_end(Stage *stage)
{
    node_slots_release(stage->model);
    stage_shadow_boxes_set(stage, 0);
    return 0;
}

int rm_yasiki_03_end(void)
{
    shadow_projector_end(&yasiki_ayane_shadow, 0);
    return 0;
}

#define YASIKI_03_BOX_ROOM_FIRST 36
#define YASIKI_03_BOX_ROOM_LAST 38

int yasiki_03_draw(Stage *stage)
{
    if (units[0].room >= YASIKI_03_BOX_ROOM_FIRST &&
        units[0].room <= YASIKI_03_BOX_ROOM_LAST) {
        stage_shadow_boxes_set(stage, yasiki_03_boxes);
    } else {
        stage_shadow_boxes_set(stage, 0);
    }
    return 0;
}

#define HANDOVER_CLOCK 0xf0
// shadow intervals in SCENE_YASIKI_AYANE. each _END is exclusive
#define R_MUR_FIRST_END 0x2f3
#define R_MUR_SECOND_START 0x438
#define R_MUR_SECOND_END 0x1045
#define AYANE_START 0x1045
#define AYANE_END 0x118f
#define R_MUR_THIRD_START 0x15a4
#define R_MUR_THIRD_END 0x1608
#define AYANE_SCENE_FOCUS_ROLL (-10.125F)

int yasiki_06_draw(Stage *stage, StageMessage *message)
{
    // @hack redundant: no other stage has this draw
    if (message->id != STG_YASIK_06) {
        return 0;
    }
    // SHADOW_MODE_IDLE has the next projector start afresh. HANDOVER_SCENE
    // begins without it, for CHAR_MURAI's shadow runs already
    if (scene_current == HANDOVER_SCENE) {
        if (scene_clock == 0) {
            yasiki_r_mur_shadow_restarted = 0;
        }
        if (scene_clock < HANDOVER_CLOCK) {
            shadow_projector_step(&yasiki_murai_shadow, 0);
        } else {
            if (!yasiki_r_mur_shadow_restarted) {
                shadow_mode = SHADOW_MODE_IDLE;
                yasiki_r_mur_shadow_restarted = 1;
            }
            shadow_projector_step(&yasiki_r_mur_shadow, 0);
        }
    } else if (scene_current == SCENE_YASIKI_AYANE) {
        focus_view_roll = AYANE_SCENE_FOCUS_ROLL;
        if (scene_clock < R_MUR_FIRST_END ||
            (scene_clock >= R_MUR_SECOND_START &&
             scene_clock < R_MUR_SECOND_END) ||
            (scene_clock >= R_MUR_THIRD_START &&
             scene_clock < R_MUR_THIRD_END)) {
            if (scene_clock == 0 || scene_clock == R_MUR_SECOND_START ||
                scene_clock == R_MUR_THIRD_START) {
                shadow_mode = SHADOW_MODE_IDLE;
            }
            shadow_projector_step(&yasiki_r_mur_shadow, 0);
        }
        if (scene_clock >= AYANE_START && scene_clock < AYANE_END) {
            if (scene_clock == AYANE_START) {
                shadow_mode = SHADOW_MODE_IDLE;
            }
            shadow_projector_step(&yasiki_ayane_shadow, 0);
        }
        for (unsigned int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_OBJECT &&
                units[i].kind == SOBJ_GL_SDW02) {
                if (units[i].fresh) {
                    focus_shadow_texture_set(model_file_texture(
                        units[i].model->file, GL_SDW02_SHADOW_TEXTURE));
                }
                break;
            }
        }
    } else {
        shadow_projector_step(&yasiki_murai_shadow, 0);
    }
    if (map_current == MAP_MISSION_00) {
        fog_clear_asked = 1;
        fog_clear_wanted = 1;
    }
    return 0;
}

int rm_yasiki_01_start(Stage *stage)
{
    model_file_mesh(stage->model->file, 1)->parts[0].material->fog = 1;
    return 0;
}

#define RM_YSK03_AYANE_START 0x2f3
#define RM_YSK03_AYANE_END 0x3ed // the step after the last

int rm_yasiki_03_draw(Stage *stage, StageMessage *message)
{
    // @hack redundant: a test of the id. no other stage has this draw
    if (message->id == STG_RM_YSK03 && scene_clock >= RM_YSK03_AYANE_START &&
        scene_clock < RM_YSK03_AYANE_END) {
        if (scene_clock == RM_YSK03_AYANE_START) {
            shadow_mode = SHADOW_MODE_IDLE;
        }
        shadow_projector_step(&yasiki_ayane_shadow, 0);
    }
    return 0;
}

#define FOCUS_KEPT_FIRST 0x7b9
#define FOCUS_KEPT_LAST 0x8d4

int rm_yasiki_02_step(void)
{
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_SDW02) {
            if (unit->fresh) {
                focus_shadow_texture_set(model_file_texture(
                    unit->model->file, GL_SDW02_SHADOW_TEXTURE));
            }
            break;
        }
    }
    if (scene_clock >= FOCUS_KEPT_FIRST && scene_clock <= FOCUS_KEPT_LAST) {
        focus_view_kept = 1;
    }
    return 0;
}

int yasiki_00_start(Stage *stage)
{
    stage_shadow_rules_set(stage, yasiki_00_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, yasiki_00_rules, SHADOW_BUFFER_CASTER);
    yasiki_00_rings_start(stage->model);
    return 0;
}

#define RINGS_SCENE 0x6e

int yasiki_00_step(Stage *stage, StageMessage *message)
{
    yasiki_00_box_signal_update();
    if (scene_current == RINGS_SCENE) {
        yasiki_00_rings_step(stage->model);
    }
    return 0;
}

int yasiki_00_box_signal_update(void)
{
    if (world_paused) {
        return 0;
    }
    Vector point;
    point_transform_inline(&point.x, units[0].position,
                           &map_frames[map_frame_current].from_world);
    // transform the point from map space to box space, with the origin at the
    // centre of the box
    Matrix to_box;
    matrix_copy_inline(&to_box, &matrix_base);
    matrix_translate_xyz_in(yasiki_00_box.size.x * -0.5F,
                            yasiki_00_box.size.y * -0.5F,
                            yasiki_00_box.size.z * -0.5F, &to_box);
    matrix_rotate_z_radians_in(&to_box, -yasiki_00_box.turn.z);
    matrix_rotate_x_radians_in(&to_box, -yasiki_00_box.turn.x);
    matrix_rotate_y_radians_in(&to_box, -yasiki_00_box.turn.y);
    matrix_translate_xyz_in_grouped(-yasiki_00_box.corner.x,
                                    -yasiki_00_box.corner.y,
                                    -yasiki_00_box.corner.z, &to_box, true);
    Vector local;
    point_transform_inline(&local.x, &point.x, &to_box);
    local.x = local.x < 0.0F ? -local.x : local.x;
    local.y = local.y < 0.0F ? -local.y : local.y;
    local.z = local.z < 0.0F ? -local.z : local.z;
    if (local.x <= yasiki_00_box.size.x * 0.5F &&
        local.y <= yasiki_00_box.size.y * 0.5F &&
        local.z <= yasiki_00_box.size.z * 0.5F) {
        // @hack redundant: stage_signal_raise leaves a raised signal alone
        if (!stage_signal_find(STG_YASIK_00, YASIKI_00_IN_BOX_SIGNAL)) {
            stage_signal_raise(STG_YASIK_00, YASIKI_00_IN_BOX_SIGNAL);
        }
        return 0;
    }
    stage_signal_clear(STG_YASIK_00, YASIKI_00_IN_BOX_SIGNAL);
    return 0;
}

int yasiki_04_start(Stage *stage)
{
    stage_shadow_rules_set(stage, yasiki_04_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, yasiki_04_rules, SHADOW_BUFFER_CASTER);
    return 0;
}

int yasiki_rules_end(Stage *stage)
{
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_CASTER);
    return 0;
}

#define TINT_BLEND_STEPS 240

int yasiki_99_start(Stage *stage, StageMessage *message)
{
    piece_tint.state = PIECE_TINT_FIRST;
    piece_tint.step = 0;
    piece_tint.steps = TINT_BLEND_STEPS;
    piece_tint.texture_factor = PIECE_TINT_WHITE;
    piece_tint.color = OPAQUE_WHITE;
    int index = message->index;
    stage_shader_pairs[index] =
        shader_pair_acquire(yasiki_99_declaration, yasiki_99_program, 0);
    yasiki_99_water_zone.state = ZONE_OFF;
    yasiki_99_water_zone.timer = 0;
    return 0;
}

int yasiki_99_end(Stage *stage, StageMessage *message)
{
    shader_pair_release(stage_shader_pairs[message->index]);
    return 0;
}

int yasiki_99_step(Stage *stage, StageMessage *message)
{
    piece_tint_step();
    yasiki_99_water_sounds_step();
    return 0;
}

int piece_tint_step(void)
{
    if (!world_paused) {
        // @bug logic: PIECE_TINT_SECOND has no case, so the tint never leaves
        // the second colour, and never reaches the third
        switch (piece_tint.state) {
        case PIECE_TINT_FIRST:
            // @hack redundant: the state and step hold these values already
            if (stage_signal_find(STG_YASIK_99, YASIKI_99_TINT_FIRST_SIGNAL)) {
                piece_tint.state = PIECE_TINT_FIRST;
                piece_tint.step = 0;
            }
            if (stage_signal_find(STG_YASIK_99, YASIKI_99_TINT_BLEND_SIGNAL)) {
                piece_tint.state = PIECE_TINT_FIRST_TO_SECOND;
                piece_tint.step = 0;
            }
            if (stage_signal_find(STG_YASIK_99, YASIKI_99_TINT_SECOND_SIGNAL)) {
                piece_tint.state = PIECE_TINT_SECOND;
                piece_tint.step = 0;
            }
            break;
        case PIECE_TINT_FIRST_TO_SECOND:
            if (piece_tint.step >= piece_tint.steps) {
                piece_tint.state = PIECE_TINT_SECOND;
                piece_tint.step = 0;
            } else {
                piece_tint.step++;
            }
            break;
        case PIECE_TINT_SECOND_TO_THIRD:
            if (piece_tint.step >= piece_tint.steps) {
                piece_tint.state = PIECE_TINT_THIRD;
                piece_tint.step = 0;
            } else {
                piece_tint.step++;
            }
            break;
        case PIECE_TINT_THIRD_TO_FIRST:
            if (piece_tint.step >= piece_tint.steps) {
                piece_tint.state = PIECE_TINT_FIRST;
                piece_tint.step = 0;
            } else {
                piece_tint.step++;
            }
            break;
        }
    }
    float t;
    float *from;
    float *to;
    switch (piece_tint.state) {
    case PIECE_TINT_FIRST:
        t = 0.0F;
        from = piece_tint.colors[0];
        to = piece_tint.colors[0];
        break;
    case PIECE_TINT_FIRST_TO_SECOND:
        t = (float)piece_tint.step / (float)piece_tint.steps;
        from = piece_tint.colors[0];
        to = piece_tint.colors[1];
        break;
    case PIECE_TINT_SECOND:
        t = 0.0F;
        from = piece_tint.colors[1];
        to = piece_tint.colors[1];
        break;
    case PIECE_TINT_SECOND_TO_THIRD:
        t = (float)piece_tint.step / (float)piece_tint.steps;
        from = piece_tint.colors[1];
        to = piece_tint.colors[2];
        break;
    case PIECE_TINT_THIRD:
        t = 0.0F;
        from = piece_tint.colors[2];
        to = piece_tint.colors[2];
        break;
    case PIECE_TINT_THIRD_TO_FIRST:
        t = (float)piece_tint.step / (float)piece_tint.steps;
        from = piece_tint.colors[2];
        to = piece_tint.colors[0];
        break;
    }
    piece_tint.texture_factor = (int)(t * 255.0F) << 24 | PIECE_TINT_WHITE;
    piece_tint.color = 0;
    piece_tint.color |= (int)(((1.0F - t) * from[0] + t * to[0]) * 255.0F)
                        << 24;
    piece_tint.color |=
        ((int)(((1.0F - t) * from[1] + t * to[1]) * 255.0F) & 0xff) << 16;
    piece_tint.color |=
        ((int)(((1.0F - t) * from[2] + t * to[2]) * 255.0F) & 0xff) << 8;
    piece_tint.color |=
        (int)(((1.0F - t) * from[3] + t * to[3]) * 255.0F) & 0xff;
    return 0;
}

// each caster's meshes whose first nodes cast, as casters.h has them
#define R_MUR_FIRST_MESH 23
#define R_MUR_MESHES 21
#define MURAI_FIRST_MESH 17
#define MURAI_MESHES 15
#define RCHAK_FIRST_MESH 13
#define RCHAK_MESHES 13
#define R_MUR_SHADOW_TEXTURE 0x1c // in CHAR_R_MUR's own file

// CHAR_R_MUR casts with ITEM_RCHAK if present. in HANDOVER_SCENE use the
// texture from SOBJ_GL_SDW02 when available
int yasiki_r_mur_shadow_want(void *argument)
{
    int found = 0;
    yasiki_06_shadow_item = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_R_MUR &&
            units[i].model) {
            yasiki_06_shadow_unit = &units[i];
            found = PROJECTOR_START;
            yasiki_r_mur_shadow.model = yasiki_06_shadow_unit->model->file;
            yasiki_r_mur_shadow.texture = R_MUR_SHADOW_TEXTURE;
        }
        if (units[i].family == UNIT_ITEM && units[i].kind == ITEM_RCHAK &&
            units[i].model) {
            yasiki_06_shadow_item = &units[i];
        }
    }
    if (found && scene_current == HANDOVER_SCENE) {
        for (unsigned int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_OBJECT &&
                units[i].kind == SOBJ_GL_SDW02 && units[i].model) {
                yasiki_r_mur_shadow.model = units[i].model->file;
                yasiki_r_mur_shadow.texture = GL_SDW02_SHADOW_TEXTURE;
            }
        }
    }
    return found;
}

int yasiki_r_mur_shadow_list(void *argument)
{
    ShadowCaster list[R_MUR_MESHES + RCHAK_MESHES + 1];
    ShadowCaster *end = shadow_casters_from_unit(
        list, yasiki_06_shadow_unit, R_MUR_FIRST_MESH, R_MUR_MESHES);
    if (yasiki_06_shadow_item) {
        end = shadow_casters_from_unit(end, yasiki_06_shadow_item,
                                       RCHAK_FIRST_MESH, RCHAK_MESHES);
    }
    end->model = 0;
    end->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

int yasiki_r_mur_shadow_draw(void *argument)
{
    shadow_light_place(&shadow_target, &shadow_eye,
                       &yasiki_06_shadow_unit->points[0], &light_view_direction,
                       SHADOW_EYE_DISTANCE, SHADOW_TARGET_CASTERS);
    shadow_casters_update();
    return 1;
}

// CHAR_MURAI casts with ITEM_RCHAK if present
int yasiki_murai_shadow_want(void *argument)
{
    int found = 0;
    yasiki_06_shadow_item = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_MURAI &&
            units[i].model) {
            found = PROJECTOR_START;
            yasiki_06_shadow_unit = &units[i];
            yasiki_murai_shadow.model = yasiki_06_shadow_unit->model->file;
        }
        if (units[i].family == UNIT_ITEM && units[i].kind == ITEM_RCHAK &&
            units[i].model) {
            yasiki_06_shadow_item = &units[i];
        }
    }
    return found;
}

int yasiki_murai_shadow_list(void *argument)
{
    ShadowCaster list[MURAI_MESHES + RCHAK_MESHES + 1];
    ShadowCaster *end = shadow_casters_from_unit(
        list, yasiki_06_shadow_unit, MURAI_FIRST_MESH, MURAI_MESHES);
    if (yasiki_06_shadow_item) {
        end = shadow_casters_from_unit(end, yasiki_06_shadow_item,
                                       RCHAK_FIRST_MESH, RCHAK_MESHES);
    }
    end->model = 0;
    end->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

int yasiki_murai_shadow_draw(void *argument)
{
    Vector point;
    Vector eye;
    if (scene_current == SCENE_NONE) {
        vector_copy3(&point, &yasiki_06_shadow_unit->points[0]);
        shadow_light_behind(&eye, &point, &shadow_direction,
                            SHADOW_EYE_DISTANCE);
    } else {
        vector_copy3(&point, &yasiki_06_shadow_unit->points[0]);
        shadow_light_behind(&eye, &point, &light_view_direction,
                            SHADOW_EYE_DISTANCE);
    }
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

int yasiki_ayane_shadow_want(void *argument)
{
    int found = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_AYANE &&
            units[i].model) {
            found = PROJECTOR_START;
            yasiki_ayane_shadow_unit = &units[i];
            yasiki_ayane_shadow.model = yasiki_ayane_shadow_unit->model->file;
        }
    }
    return found;
}

int yasiki_ayane_shadow_list(void *argument)
{
    ShadowCaster list[AYANE_MESHES + 1];
    Model *model = yasiki_ayane_shadow_unit->model;
    unsigned int i;
    for (i = 0; i < AYANE_MESHES; i++) {
        list[i].model = model;
        list[i].node = model_node_first(model, AYANE_FIRST_MESH + i);
    }
    list[i].model = 0;
    list[i].node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

int yasiki_ayane_shadow_draw(void *argument)
{
    shadow_light_place(
        &shadow_target, &shadow_eye, &yasiki_ayane_shadow_unit->points[0],
        &light_view_direction, SHADOW_EYE_DISTANCE, SHADOW_TARGET_CASTERS);
    shadow_casters_update();
    return 1;
}

#define WATER_FIRST_SOUND                                                      \
    (BANK_SOUND_NUMBER(SOUND_BANK_MAP, MAP_YASIKI_00, 5) | SOUND_KEPT)
#define WATER_SECOND_SOUND                                                     \
    (BANK_SOUND_NUMBER(SOUND_BANK_MAP, MAP_YASIKI_00, 4) | SOUND_KEPT)

int yasiki_99_water_sounds_step(void)
{
    if (world_paused) {
        return 0;
    }
    int state = box_zone_step(units[0].position, &yasiki_99_water_zone);
    if (state == ZONE_OUT || state == ZONE_OFF) {
        // @bug mismatched-call: channels_stop_unit receives sound IDs that
        // match no unit. both sounds keep playing at their last fade volume
        channels_stop_unit(WATER_FIRST_SOUND);
        channels_stop_unit(WATER_SECOND_SOUND);
        return 0;
    }
    Vector point;
    point_transform(&point.x, units[0].position,
                    &map_frames[map_frame_current].from_world);
    segment_nearest_within(
        &yasiki_99_water_first_start, &yasiki_99_water_first_end,
        &yasiki_99_sound_point_first, &point, yasiki_99_water_first_reach);
    segment_nearest_within(
        &yasiki_99_water_second_start, &yasiki_99_water_second_end,
        &yasiki_99_sound_point_second, &point, yasiki_99_water_second_reach);
    if (!sound_is_playing(WATER_FIRST_SOUND, SOUND_NO_UNIT)) {
        bank_sound_start_at(WATER_FIRST_SOUND, SOUND_NO_UNIT, 0,
                            &yasiki_99_sound_point_first);
    }
    if (!sound_is_playing(WATER_SECOND_SOUND, SOUND_NO_UNIT)) {
        bank_sound_start_at(WATER_SECOND_SOUND, SOUND_NO_UNIT, 0,
                            &yasiki_99_sound_point_second);
    }
    // a full timer means that the player came from outside, so the sounds rise
    // from silence. a player who turned back partway finds them fading
    int timer = yasiki_99_water_zone.timer;
    if (state == ZONE_ENTER) {
        if (timer == yasiki_99_water_zone.steps) {
            channels_fade(WATER_FIRST_SOUND, 100, 0, timer);
            channels_fade(WATER_SECOND_SOUND, 100, 0, timer);
        } else {
            channels_fade(WATER_FIRST_SOUND, 100, FADE_FROM_CURRENT, timer);
            channels_fade(WATER_SECOND_SOUND, 100, FADE_FROM_CURRENT, timer);
        }
    } else if (state == ZONE_LEAVE) {
        channels_fade(WATER_FIRST_SOUND, 0, FADE_FROM_CURRENT, timer);
        channels_fade(WATER_SECOND_SOUND, 0, FADE_FROM_CURRENT, timer);
    }
    return 0;
}
