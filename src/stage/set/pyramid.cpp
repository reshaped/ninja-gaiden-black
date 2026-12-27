// handlers for STG_PYRMD_01. the camera, reflected in the mirror's plane, draws
// the scene into the textures of SOBJ_PY_MIROR

#include <d3d8.h>
#include <d3d8types.h>
#include <d3dx8math.h>
#include <stddef.h>
#include <xgraphics.h>
#include "camera/view.h"
#include "character/info.h"
#include "character/move.h"
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "game/play.h"
#include "item/info.h"
#include "item/table.h"
#include "map/frame.h"
#include "map/link.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "object/info.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "render/texture_animation.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "stage/piece/scroll.h"
#include "stage/piece/shown.h"
#include "stage/set/pyramid.h"
#include "stage/stage.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/pyramid/values.inc"

// from this chapter on, the mirror draws flipped items higher and the start
// sets pyramid_moved_2_4
#define RAISED_CHAPTER 14

#define GLINTS 4
#define GLINT_MESH 6

// the SOBJ_PY_PYRMD's move in which the scene is drawn mirrored
#define MIRROR_MOVE 6

// the mirror plane, the saved camera and its reflected view
struct PlaneMirror {
    char unk_0[0x10];
    Vector point; // a point of the plane
    Vector normal; // of length 1
    char unk_30[0x40];
    // the camera as plane_mirror_begin found it
    Vector position;
    Vector target;
    float roll;
    char pad_94[0xc]; // to view's 16-byte boundary, which matrix_copy needs
    Matrix view;
    Matrix projection;
    // the view and projection the mirrored scene is drawn with
    Matrix mirrored_view;
    Matrix mirrored_projection;
};

void pyramid_move_flags_set(void);
void pyramid_mirror_queue(void);
void pyramid_mirror_depth_prepare(Unit *mirror);
void pyramid_mirror_begin(Unit *mirror);
void pyramid_mirror_scene_draw(Unit *pyramid);
void pyramid_mirror_unit_draw(Unit *unit);
void pyramid_mirror_end(Unit *mirror);
void pyramid_targets_clear(D3DTexture *color, D3DTexture *depth);
void pyramid_targets_keep(void);
void plane_mirror_begin(PlaneMirror *plane);
void plane_mirror_end(PlaneMirror *plane);
void plane_mirror_reflect(PlaneMirror *plane);
void pyramid_mirror_states_set(void);
int pyramid_mirror_states_end(void);
int pyramid_player_in_boxes(void);
int pyramid_shadow_want(void);
int pyramid_shadow_list(void);
int pyramid_shadow_draw(void);
void pyramid_glints_draw(Stage *stage);
void pyramid_sparks_emit(void);

// vertex declaration passed to D3DDevice_CreateVertexShader for the mirror
unsigned int pyramid_mirror_declaration[6] = {
#include "stage/set/pyramid/pyramid_mirror_declaration.inc"
};

unsigned int pyramid_mirror_program[61] = {
#include "stage/set/pyramid/pyramid_mirror_program.inc"
};

ShadowProjector pyramid_shadow = {NULL,
                                  PYRAMID_SHADOW_IMAGE,
                                  (ProjectorTest)pyramid_shadow_want,
                                  (ProjectorTest)pyramid_shadow_list,
                                  (ProjectorTest)pyramid_shadow_draw,
                                  NULL};

unsigned short pyramid_rules[21] = {
#include "stage/set/pyramid/pyramid_rules.inc"
};

// in the space of the current MapFrame
Vector pyramid_glint_positions[GLINTS] = {
#include "stage/set/pyramid/pyramid_glint_positions.inc"
};

// the sparks' red, green, blue and alpha, each from 0 to 255
float pyramid_spark_color[4] = {
#include "stage/set/pyramid/pyramid_spark_color.inc"
};

ModelNode *pyramid_glint_nodes[GLINTS];

PlaneMirror pyramid_mirror;

int pyramid_shadow_unit;

// made by the first start, and kept from then on
VertexShaderHandle pyramid_mirror_shader = 0;

// set when the depth texture can serve as a depth buffer. reset at stage start
unsigned char pyramid_mirror_depth_ready = 0;

// the render target and the depth buffer that pyramid_mirror_end sets back.
// each holds a reference meanwhile
D3DSurface *pyramid_kept_target = 0;

D3DSurface *pyramid_kept_depth = 0;

int pyramid_step(void)
{
    shadow_projector_step(&pyramid_shadow, 0);
    pyramid_move_flags_set();
    pyramid_sparks_emit();
    return 0;
}

// the mirror stands upright along this line in world space
#define MIRROR_LINE_Y 3.1344F
#define MIRROR_LINE_START_X -215.567F
#define MIRROR_LINE_START_Z -168.098F
#define MIRROR_LINE_END_X -213.441F
#define MIRROR_LINE_END_Z -165.982F

int pyramid_start(Stage *stage)
{
    Vector point = {MIRROR_LINE_START_X, MIRROR_LINE_Y, MIRROR_LINE_START_Z};
    Vector end = {MIRROR_LINE_END_X, MIRROR_LINE_Y, MIRROR_LINE_END_Z};
    pyramid_mirror_depth_ready = 0;
    floats3_copy(&pyramid_mirror.point.x, &point.x);
    floats3_subtract(&point.x, &end.x, &point.x);
    float slope = point.z / point.x;
    vector_set_xyz(&point, -slope, 0.0F, 1.0F);
    vector_normalize(&pyramid_mirror.normal, &point);
    if (!pyramid_mirror_shader) {
        D3DDevice_CreateVertexShader(pyramid_mirror_declaration,
                                     pyramid_mirror_program,
                                     &pyramid_mirror_shader, 0);
    }
    stage_shadow_rules_set(stage, pyramid_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, pyramid_rules, SHADOW_BUFFER_CASTER);
    shadow_mode = SHADOW_MODE_IDLE;
    pyramid_moved_2_4 = chapter >= RAISED_CHAPTER;
    pyramid_move_not_2_3 = 0;
    Model *model = stage->model;
    // @hack link: a loop inlines node_slot_take, so keep four calls
    //
    // @bug memory: pyramid_glints_draw writes through null when no node is free
    node_slot_take(model, &pyramid_glint_nodes[0], GLINT_MESH);
    node_slot_take(model, &pyramid_glint_nodes[1], GLINT_MESH);
    node_slot_take(model, &pyramid_glint_nodes[2], GLINT_MESH);
    node_slot_take(model, &pyramid_glint_nodes[3], GLINT_MESH);
    return 0;
}

int pyramid_draw(Stage *stage)
{
    // @hack redundant: the steps_left test always passes. stage_dispatch_draw
    // runs only on a frame's last step
    if (!steps_left().count && pyramid_player_in_boxes()) {
        pyramid_mirror_queue();
    }
    pyramid_glints_draw(stage);
    return 0;
}

// the first SOBJ_PY_PYRMD sets the flags. without one they keep their values
void pyramid_move_flags_set(void)
{
    unsigned int i;
    Unit *pyramid = units;
    for (i = 0; i < UNITS; i++, pyramid++) {
        if (pyramid->family == UNIT_OBJECT && pyramid->kind == SOBJ_PY_PYRMD) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    int move = pyramid->move;
    if (move >= 6 && move <= 8) {
        pyramid_move_not_6_8 = 0;
    } else {
        pyramid_move_not_6_8 = 1;
    }
    switch (move) {
    case 2:
    case 3:
        pyramid_moved_2_4 = 1;
        pyramid_move_not_2_3 = 0;
        break;
    case 4:
        pyramid_moved_2_4 = 1;
        pyramid_move_not_2_3 = 1;
        break;
    default:
        pyramid_move_not_2_3 = 1;
        break;
    }
}

// @hack spelling: use bitwise & for in_move and pyramid_move_not_6_8
unsigned char pyramid_in_move_b(void)
{
    int in_move = 0;
    Unit *pyramid = units;
    for (unsigned int i = 0; i < UNITS; i++, pyramid++) {
        if (pyramid->family == UNIT_OBJECT && pyramid->kind == SOBJ_PY_PYRMD) {
            if (pyramid->move == 0xb) {
                in_move = 1;
            }
            break;
        }
    }
    return pyramid_move_not_6_8 & in_move;
}

// the three draws take consecutive orders in DRAW_FIRST
#define MIRROR_ORDER 0x1229

void pyramid_mirror_queue(void)
{
    Unit *mirror = units;
    Unit *pyramid = units;
    unsigned int i = 0;
    while (i < UNITS) {
        if (mirror->family == UNIT_OBJECT && mirror->kind == SOBJ_PY_MIROR) {
            break;
        }
        i++;
        mirror++;
    }
    if (i == UNITS) {
        return;
    }
    i = 0;
    while (i < UNITS) {
        if (pyramid->family == UNIT_OBJECT && pyramid->kind == SOBJ_PY_PYRMD) {
            break;
        }
        i++;
        pyramid++;
    }
    if (i == UNITS) {
        return;
    }
    if (pyramid->move != MIRROR_MOVE) {
        return;
    }
    if (!pyramid_mirror_depth_ready) {
        pyramid_mirror_depth_prepare(mirror);
    }
    // @bug logic: if the draw pool runs out after the first draw,
    // pyramid_mirror_end never runs. later draws go to the mirror's texture
    // through the reflected camera
    DrawItem item;
    item.argument = (DrawArgument)mirror;
    item.function = DRAW_CALLBACK(pyramid_mirror_begin);
    item.key.order = MIRROR_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FIRST);
    item.argument = (DrawArgument)pyramid;
    item.function = DRAW_CALLBACK(pyramid_mirror_scene_draw);
    item.key.order = MIRROR_ORDER + 1;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FIRST);
    item.argument = (DrawArgument)mirror;
    item.function = DRAW_CALLBACK(pyramid_mirror_end);
    item.key.order = MIRROR_ORDER + 2;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FIRST);
}

#define MIRROR_COLOR_TEXTURE 0
#define MIRROR_DEPTH_TEXTURE 1
#define DEPTH_PIXEL_BYTES 4 // of D3DFMT_LIN_D24S8

// give the depth texture a new header, over the storage of its first level,
// that makes it a depth buffer of the same size
void pyramid_mirror_depth_prepare(Unit *mirror)
{
    D3DTexture *texture =
        model_file_texture(mirror->model->file, MIRROR_DEPTH_TEXTURE);
    D3DSURFACE_DESC description;
    D3DTexture_GetLevelDesc(texture, 0, &description);
    // @bug memory: the first mirror draw after each start leaks a surface. if
    // the heap is full, surface->Data reads through null
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2_inline(texture, 0);
    XGSetTextureHeader(description.Width, description.Height, 1,
                       D3DFMT_LIN_D24S8, texture, surface->Data,
                       description.Width * DEPTH_PIXEL_BYTES);
    pyramid_mirror_depth_ready = 1;
}

void pyramid_mirror_begin(Unit *mirror)
{
    D3DTexture *color = model_texture(mirror->model, MIRROR_COLOR_TEXTURE);
    D3DTexture *depth = model_texture(mirror->model, MIRROR_DEPTH_TEXTURE);
    pyramid_targets_keep();
    pyramid_targets_clear(color, depth);
    plane_mirror_begin(&pyramid_mirror);
}

// the SOBJ_PY_PYRMD's part that the mirror shows, and its mesh
#define PYRAMID_PART 2
#define PYRAMID_MESH 5

// draw PYRAMID_MESH unlit before the units. unless paused, its texture
// animations advance both here and in unit_part_node_step
void pyramid_mirror_scene_draw(Unit *pyramid)
{
    ModelNode *node = pyramid->part_nodes[PYRAMID_PART];
    if (!node || node->mesh_index != PYRAMID_MESH) {
        return;
    }
    Mesh *mesh = model_file_mesh(pyramid->model->file, PYRAMID_MESH);
    __declspec(align(16)) Matrix world;
    matrix_push_base();
    matrix_load_at(pyramid->matrices, pyramid->position);
    matrix_current_get(&world);
    matrix_pop(1);
    PassStates *states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    StateCommand *command = state_commands_take(0);
    if (!command) {
        return;
    }
    command->kind = STATE_RENDER_STATE;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DRS_LIGHTING;
    command->second = FALSE;
    command->next = states->draw;
    states->draw = command;
    command++;
    state_command_count = command - state_commands;
    if (state_command_count >= STATE_COMMANDS) {
        return;
    }
    if (!world_paused && node->animations) {
        texture_animations_tick(node->animations);
    }
    // @bug memory: if no unit draws below, state_cache keeps the address of the
    // local world after return. world_set_cached skips a later matrix at that
    // address
    mesh_draw(mesh, &world, states, 1.0F);
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        pyramid_mirror_unit_draw(unit);
    }
}

// the moves in which ITEM_CATEGORY_BOW and ITEM_CATEGORY_ARW flip. a flipped
// item keeps its turn about y, and the flip sets its height and turn about x
#define BOW_FLIP_MOVE 0x10
#define ARW_FLIP_MOVE 0x12
#define FLIP_TURN_X 3.0837812F // in radians, near a half turn
#define FLIP_Y 0.58F
// a flipped item's y from RAISED_CHAPTER on
#define RAISED_FLIP_Y 6.58F
// the motion in which an item of ITEM_CATEGORY_ARW draws nothing
#define ARW_HIDDEN_MOTION 0x123

// skip the pyramid. draw placed character parts and joints, active object parts
// and visible item nodes on active parts. omit z rotation and x offset for bow
// and arrow parts. bow joints follow the adjusted parts
//
// @hack redundant: each flip copies y before replacing it
void pyramid_mirror_unit_draw(Unit *unit)
{
    Model *model = unit->model;
    if (unit->family == UNIT_NO_FAMILY || !unit->shown || !unit->model) {
        return;
    }
    if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_PY_PYRMD) {
        return;
    }
    matrix_stack_push();
    matrix_load_at(unit->matrices, unit->position);
    if (unit->family == UNIT_CHARACTER) {
        // @bug logic: the mirror draws even hidden character nodes. a hidden
        // joint uses a matrix its step never placed
        if (character_infos[unit->record].in_use) {
            int count = model_mesh_count(unit->model);
            ModelNode *node = unit->model->nodes.first;
            for (int i = 0; i < count; i++) {
                int kind = model_file_mesh(unit->model->file, i)->kind;
                matrix_stack_push();
                if (kind == MESH_KIND_PLACED_PART) {
                    matrix_product(&matrix_current,
                                   &unit->matrices[UNIT_OWN_MATRICES + i],
                                   &matrix_current);
                    Mesh *mesh = model_file_mesh(model->file, node->mesh_index);
                    // @bug memory: when matrix_pool fills up, mesh_draw passes
                    // a null world matrix to SetTransform, which dereferences
                    // the pointer
                    node->matrix = matrix_pool_add(&matrix_current);
                    node->alpha = 1.0F;
                    node_draw_prepare(node);
                    mesh_draw(mesh, node->matrix, node->states, node->alpha);
                } else if (kind == MESH_KIND_FOCUS_SHADOW) {
                } else if (kind == MESH_KIND_JOINT) {
                    Mesh *mesh = model_file_mesh(model->file, node->mesh_index);
                    node->alpha = 1.0F;
                    node_draw_prepare(node);
                    mesh_draw(mesh, node->matrix, node->states, node->alpha);
                }
                matrix_pop(1);
                node = node->first_of_next_mesh;
            }
        }
    } else if (unit->family == UNIT_OBJECT) {
        ObjectInfo *info = &object_infos[unit->record];
        if (info->used) {
            for (unsigned int i = 0; i < info->part_count; i++) {
                if (unit->part_used[i]) {
                    ModelNode *node = unit->part_nodes[i];
                    Mesh *mesh = model_file_mesh(model->file, node->mesh_index);
                    node_draw_prepare(node);
                    mesh_draw(mesh, node->matrix, node->states, node->alpha);
                }
            }
        }
    } else if (unit->family == UNIT_ITEM) {
        if (item_infos[unit->record].in_use) {
            int count = model_mesh_count(unit->model);
            ModelNode *node = unit->model->nodes.first;
            // save rotated matrices by mesh index for a bow's joints. indices
            // must be below seven. after drawing, restore the node matrix of
            // each bow or arrow part, and the node matrix and D3DTS_WORLD1 of
            // each bow joint
            __declspec(align(16)) Matrix parts[7];
            __declspec(align(16)) Matrix kept_matrix;
            __declspec(align(16)) Matrix kept_second_world;
            for (int i = 0; i < count; i++) {
                int kind = model_file_mesh(unit->model->file, i)->kind;
                if (node->shown &&
                    !(item_category(unit->kind) == ITEM_CATEGORY_ARW &&
                      unit->motion == ARW_HIDDEN_MOTION)) {
                    matrix_push(0);
                    if (kind == MESH_KIND_PLACED_PART) {
                        if (unit->part_used[i]) {
                            if (item_category(unit->kind) ==
                                    ITEM_CATEGORY_BOW ||
                                item_category(unit->kind) ==
                                    ITEM_CATEGORY_ARW) {
                                matrix_copy(&kept_matrix, node->matrix);
                                if (unit->move == BOW_FLIP_MOVE &&
                                    item_category(unit->kind) ==
                                        ITEM_CATEGORY_BOW) {
                                    Vector position;
                                    floats3_copy(&position.x, unit->position);
                                    position.y = FLIP_Y;
                                    if (chapter >= RAISED_CHAPTER) {
                                        position.y = RAISED_FLIP_Y;
                                    }
                                    float angles[3];
                                    matrix_angle_radians_xyz(angles,
                                                             unit->matrices);
                                    matrix_push_base();
                                    matrix_rotate_x_radians(FLIP_TURN_X);
                                    matrix_rotate_y_radians(angles[1]);
                                    __declspec(align(16)) Matrix turned;
                                    matrix_current_get(&turned);
                                    matrix_pop(1);
                                    matrix_load_at(&turned, &position.x);
                                } else if (unit->move == ARW_FLIP_MOVE &&
                                           item_category(unit->kind) ==
                                               ITEM_CATEGORY_ARW) {
                                    Vector position;
                                    floats3_copy(&position.x, unit->position);
                                    position.y = FLIP_Y;
                                    if (chapter >= RAISED_CHAPTER) {
                                        position.y = RAISED_FLIP_Y;
                                    }
                                    float angles[3];
                                    matrix_angle_radians_xyz(angles,
                                                             unit->matrices);
                                    matrix_push_base();
                                    matrix_rotate_x_radians(FLIP_TURN_X);
                                    matrix_rotate_y_radians(angles[1]);
                                    __declspec(align(16)) Matrix turned;
                                    matrix_current_get(&turned);
                                    matrix_pop(1);
                                    matrix_load_at(&turned, &position.x);
                                }
                            }
                            matrix_multiply(
                                &unit->matrices[UNIT_OWN_MATRICES + i]);
                            if (item_category(unit->kind) ==
                                    ITEM_CATEGORY_BOW ||
                                item_category(unit->kind) ==
                                    ITEM_CATEGORY_ARW) {
                                __declspec(align(16)) Matrix inverse;
                                matrix_inverse_rigid(
                                    &inverse,
                                    &unit->matrices[UNIT_OWN_MATRICES + i]);
                                Vector place;
                                place.y =
                                    unit->matrices[UNIT_OWN_MATRICES + i]._42;
                                place.z =
                                    unit->matrices[UNIT_OWN_MATRICES + i]._43;
                                float angles[3];
                                matrix_angle_radians_xyz(
                                    angles,
                                    &unit->matrices[UNIT_OWN_MATRICES + i]);
                                matrix_product(&matrix_current, &inverse,
                                               &matrix_current);
                                matrix_push_base();
                                matrix_rotate_x_radians(angles[0]);
                                matrix_rotate_y_radians(angles[1]);
                                matrix_current._41 = 0.0F;
                                matrix_current._42 = place.y;
                                matrix_current._43 = place.z;
                                // @hack redundant: turned copies parts[i] even
                                // though the code can use parts[i] directly
                                __declspec(align(16)) Matrix turned;
                                matrix_current_get(&turned);
                                matrix_current_get(&parts[i]);
                                matrix_pop(1);
                                matrix_product(&matrix_current, &turned,
                                               &matrix_current);
                            }
                            Mesh *mesh =
                                model_file_mesh(model->file, node->mesh_index);
                            // @bug memory: a full matrix_pool leaves mesh_draw
                            // a null matrix for SetTransform. restoring a
                            // turned part writes through it too
                            node->matrix = matrix_pool_add(&matrix_current);
                            node->alpha = 1.0F;
                            node_draw_prepare(node);
                            mesh_draw(mesh, node->matrix, node->states,
                                      node->alpha);
                            if (item_category(unit->kind) ==
                                    ITEM_CATEGORY_BOW ||
                                item_category(unit->kind) ==
                                    ITEM_CATEGORY_ARW) {
                                matrix_copy(node->matrix, &kept_matrix);
                            }
                        }
                    } else if (kind == MESH_KIND_FOCUS_SHADOW) {
                    } else if (kind == MESH_KIND_JOINT) {
                        PartTreeEntry *joint =
                            model_tree_entry(unit->model, node->mesh_index);
                        short parent = joint->parent;
                        PartTreeEntry *above =
                            model_tree_entry(unit->model, parent);
                        if (unit->part_used[parent] &&
                            unit->part_nodes[parent]->shown) {
                            // @bug memory: if the PassStates or state command
                            // pool is full, node_joint_place leaves
                            // node->states null. both loops below dereference
                            // node->states
                            if (item_category(unit->kind) ==
                                ITEM_CATEGORY_BOW) {
                                for (StateCommand *command =
                                         node->states->before;
                                     command; command = command->next) {
                                    if (command->first == D3DTS_WORLD1) {
                                        matrix_copy(&kept_second_world,
                                                    (Matrix *)command->second);
                                        matrix_push(0);
                                        matrix_load_at(unit->matrices,
                                                       unit->position);
                                        if (unit->move == BOW_FLIP_MOVE) {
                                            Vector position;
                                            floats3_copy(&position.x,
                                                         unit->position);
                                            position.y = FLIP_Y;
                                            if (chapter >= RAISED_CHAPTER) {
                                                position.y = RAISED_FLIP_Y;
                                            }
                                            float angles[3];
                                            matrix_angle_radians_xyz(
                                                angles, unit->matrices);
                                            matrix_push_base();
                                            matrix_rotate_x_radians(
                                                FLIP_TURN_X);
                                            matrix_rotate_y_radians(angles[1]);
                                            __declspec(align(16)) Matrix turned;
                                            matrix_current_get(&turned);
                                            matrix_pop(1);
                                            matrix_load_at(&turned,
                                                           &position.x);
                                        }
                                        matrix_multiply(&parts[joint->parent]);
                                        matrix_current_get(
                                            (Matrix *)command->second);
                                        matrix_pop(1);
                                    }
                                }
                                matrix_copy(&kept_matrix, node->matrix);
                                matrix_push(0);
                                matrix_load_base();
                                matrix_rotate_by(parts[above->parent].m);
                                Vector direction;
                                matrix_current_transform_direction(
                                    &direction.x,
                                    model_file_mesh(unit->model->file,
                                                    joint->parent)
                                        ->offset);
                                // @hack spelling: a copy in offset, where
                                // matrix_translate could use
                                // parts[above->parent] directly
                                Vector offset;
                                floats3_copy(&offset.x,
                                             &parts[above->parent]._41);
                                matrix_load_at(unit->matrices, unit->position);
                                if (unit->move == BOW_FLIP_MOVE) {
                                    Vector position;
                                    floats3_copy(&position.x, unit->position);
                                    position.y = FLIP_Y;
                                    if (chapter >= RAISED_CHAPTER) {
                                        position.y = RAISED_FLIP_Y;
                                    }
                                    float angles[3];
                                    matrix_angle_radians_xyz(angles,
                                                             unit->matrices);
                                    matrix_push_base();
                                    matrix_rotate_x_radians(FLIP_TURN_X);
                                    matrix_rotate_y_radians(angles[1]);
                                    __declspec(align(16)) Matrix turned;
                                    matrix_current_get(&turned);
                                    matrix_pop(1);
                                    matrix_load_at(&turned, &position.x);
                                }
                                matrix_translate(&offset.x);
                                matrix_translate(&direction.x);
                                matrix_rotate_by(parts[above->parent].m);
                                matrix_current_get(node->matrix);
                                matrix_pop(1);
                            }
                            Mesh *mesh =
                                model_file_mesh(model->file, node->mesh_index);
                            node->alpha = 1.0F;
                            node_draw_prepare(node);
                            mesh_draw(mesh, node->matrix, node->states,
                                      node->alpha);
                            if (item_category(unit->kind) ==
                                ITEM_CATEGORY_BOW) {
                                StateCommand *command = node->states->before;
                                matrix_copy(node->matrix, &kept_matrix);
                                for (; command; command = command->next) {
                                    if (command->first == D3DTS_WORLD1) {
                                        matrix_copy((Matrix *)command->second,
                                                    &kept_second_world);
                                    }
                                }
                            }
                        }
                    } else if (kind == MESH_KIND_PART) {
                        if (unit->part_used[i]) {
                            Mesh *mesh =
                                model_file_mesh(model->file, node->mesh_index);
                            node->alpha = 1.0F;
                            node_draw_prepare(node);
                            mesh_draw(mesh, node->matrix, node->states,
                                      node->alpha);
                        }
                    }
                    matrix_pop(1);
                }
                node = node->first_of_next_mesh;
            }
        }
    }
    matrix_pop(1);
}

// the SOBJ_PY_MIROR's part that draws the mirror, and its mesh
#define MIRROR_PART 0
#define MIRROR_MESH 0

// put the camera and the render targets back, then draw the mirror itself
void pyramid_mirror_end(Unit *mirror)
{
    Model *model = mirror->model;
    ModelNode *node = mirror->part_nodes[MIRROR_PART];
    D3DDevice_SetRenderTarget(pyramid_kept_target, pyramid_kept_depth);
    if (pyramid_kept_target) {
        D3DResource_Release(pyramid_kept_target);
    }
    if (pyramid_kept_depth) {
        D3DResource_Release(pyramid_kept_depth);
    }
    plane_mirror_end(&pyramid_mirror);
    if (!node || node->mesh_index != MIRROR_MESH) {
        return;
    }
    Mesh *mesh = model_file_mesh(model->file, MIRROR_MESH);
    __declspec(align(16)) Matrix world;
    matrix_push_base();
    matrix_load_at(mirror->matrices, mirror->position);
    matrix_current_get(&world);
    matrix_pop(1);
    PassStates *states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    // @bug memory: state_commands_take(0) accepts a single free slot. the
    // second command then overwrites the start of the frame's PassStates
    // pool
    StateCommand *command = state_commands_take(0);
    if (!command) {
        return;
    }
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)STATE_CALLBACK(pyramid_mirror_states_set);
    command->second = 0;
    command->next = states->draw;
    states->draw = command;
    command++;
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)STATE_CALLBACK(pyramid_mirror_states_end);
    command->second = 0;
    command->next = states->after;
    states->after = command;
    command++;
    state_command_count = command - state_commands;
    if (state_command_count >= STATE_COMMANDS) {
        return;
    }
    // @bug memory: state_cache keeps the address of the local world after
    // return. transform_set_cached and world_set_cached skip a later matrix at
    // that address
    transform_set_cached(D3DTS_WORLD, &world);
    mesh_draw(mesh, &world, states, 1.0F);
}

#define MIRROR_CLEAR_COLOR OPAQUE_BLACK

void pyramid_targets_clear(D3DTexture *color, D3DTexture *depth)
{
    D3DSurface *target = D3DTexture_GetSurfaceLevel2(color, 0);
    D3DSurface *depth_surface = D3DTexture_GetSurfaceLevel2(depth, 0);
    D3DDevice_SetRenderTarget(target, depth_surface);
    D3DDevice_Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
                    MIRROR_CLEAR_COLOR, 1.0F, 0);
    D3DResource_Release(target);
    D3DResource_Release(depth_surface);
}

void pyramid_targets_keep(void)
{
    pyramid_kept_target = D3DDevice_GetRenderTarget();
    pyramid_kept_depth = D3DDevice_GetDepthStencilSurface();
}

// reflect the camera in plane until plane_mirror_end
void plane_mirror_begin(PlaneMirror *plane)
{
    plane->position = camera.position;
    plane->target = camera.target;
    plane->roll = camera.roll;
    matrix_copy(&plane->view, &camera_matrices.view);
    matrix_copy(&plane->projection, &camera_matrices.projection);
    plane_mirror_reflect(plane);
    matrix_copy(&plane->mirrored_view, &camera_matrices.view);
    matrix_copy(&plane->mirrored_projection, &camera_matrices.projection);
    view_set_cached(&plane->mirrored_view);
    projection_set_cached(&plane->mirrored_projection);
    // @hack redundant: both transforms set again after the cached sets, here
    // and in plane_mirror_end
    D3DDevice_SetTransform(D3DTS_VIEW,
                           (const D3DMATRIX *)&plane->mirrored_view);
    D3DDevice_SetTransform(D3DTS_PROJECTION,
                           (const D3DMATRIX *)&plane->mirrored_projection);
}

void plane_mirror_end(PlaneMirror *plane)
{
    matrix_copy(&camera_matrices.view, &plane->view);
    matrix_copy(&camera_matrices.projection, &plane->projection);
    camera.position = plane->position;
    camera.target = plane->target;
    camera.roll = plane->roll;
    view_set_cached(&camera_matrices.view);
    projection_set_cached(&camera_matrices.projection);
    D3DDevice_SetTransform(D3DTS_VIEW,
                           (const D3DMATRIX *)&camera_matrices.view);
    D3DDevice_SetTransform(D3DTS_PROJECTION,
                           (const D3DMATRIX *)&camera_matrices.projection);
}

// camera_reflect, but the camera keeps its roll
void plane_mirror_reflect(PlaneMirror *plane)
{
    if (!plane) {
        return;
    }
    const Vector *normal = &plane->normal;
    Vector offset;
    offset.x = camera.position.x - plane->point.x;
    offset.y = camera.position.y - plane->point.y;
    offset.z = camera.position.z - plane->point.z;
    vector_scale(&offset, normal, vector_dot_inline(normal, &offset) * -2.0F);
    camera.position.x += offset.x;
    camera.position.y += offset.y;
    camera.position.z += offset.z;
    offset.x = camera.target.x - plane->point.x;
    offset.y = camera.target.y - plane->point.y;
    offset.z = camera.target.z - plane->point.z;
    vector_scale(&offset, normal, vector_dot_inline(normal, &offset) * -2.0F);
    camera.target.x += offset.x;
    camera.target.y += offset.y;
    camera.target.z += offset.z;
    matrix_look_at(&camera_matrices.view, &camera.position, &camera.target,
                   camera.roll);
    camera_matrices.projection._31 *= -1.0F;
}

// the constants of the mirror's vertex shader. it takes each transform, from
// the mirror's space to the screen, transposed
#define CAMERA_TRANSFORM_CONSTANT 0x60
#define MIRRORED_TRANSFORM_CONSTANT 0x7e
#define ONES_CONSTANT 0x68
#define ZEROS_CONSTANT 0x6a
#define FLIP_CONSTANT 0x6f
#define HALF_FLIP_CONSTANT 0x70

// mesh_draw has just put the mirror's world matrix in state_cache
void pyramid_mirror_states_set(void)
{
    Vector ones = {1.0F, 1.0F, 1.0F, 1.0F};
    Vector zeros = {0.0F, 0.0F, 0.0F, 0.0F};
    Vector flip = {1.0F, -1.0F, 1.0F, 1.0F};
    Vector half_flip = {0.5F, -0.5F, 0.5F, 0.5F};
    Matrix world = *state_cache.transforms[D3DTS_WORLD];
    Matrix product;
    Matrix transform;
    D3DXMatrixMultiply(&product, &world, &camera_matrices.view);
    D3DXMatrixMultiply(&transform, &product, &camera_matrices.projection);
    D3DXMatrixTranspose(&transform, &transform);
    D3DDevice_SetVertexShaderConstant4(CAMERA_TRANSFORM_CONSTANT, transform.m);
    D3DXMatrixMultiply(&product, &world, &pyramid_mirror.mirrored_view);
    D3DXMatrixMultiply(&transform, &product,
                       &pyramid_mirror.mirrored_projection);
    D3DXMatrixTranspose(&transform, &transform);
    D3DDevice_SetVertexShaderConstant4(MIRRORED_TRANSFORM_CONSTANT,
                                       transform.m);
    D3DDevice_SetVertexShaderConstant1(ONES_CONSTANT, &ones.x);
    D3DDevice_SetVertexShaderConstant1(ZEROS_CONSTANT, &zeros.x);
    D3DDevice_SetVertexShaderConstant1(FLIP_CONSTANT, &flip.x);
    D3DDevice_SetVertexShaderConstant1(HALF_FLIP_CONSTANT, &half_flip.x);
    vertex_shader_set_cached_inline(pyramid_mirror_shader);
    pixel_shader_set_cached(0);
    for (int stage = 1; stage < D3DTSS_MAXSTAGES; stage++) {
        texture_set_cached(stage, 0);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_MIPMAPLODBIAS, 0);
    }
    render_state_set_cached_inline(D3DRS_FOGENABLE, FALSE);
}

int pyramid_mirror_states_end(void)
{
    vertex_shader_set_cached_inline(0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, TRUE);
    return 1;
}

// the chapter whose boxes stand lower
#define LOW_BOXES_CHAPTER 13

int pyramid_player_in_boxes(void)
{
    int found = 0;
    TurnedBox low_boxes[3] = {
        {{-223.05F, -1.46F, -175.61F},
         {17.88F, 7.53F, 14.26F},
         {0.0F, 316.52F, 0.0F}},
        {{-220.02F, -1.34F, -166.91F},
         {7.97F, 5.67F, 10.63F},
         {0.0F, 316.52F, 0.0F}},
        {{-1.0F, -1.0F, -1.0F}, {-1.0F, -1.0F, -1.0F}, {-1.0F, -1.0F, -1.0F}},
    };
    TurnedBox boxes[3] = {
        {{-223.05F, 4.54F, -175.61F},
         {17.88F, 7.53F, 14.26F},
         {0.0F, 316.52F, 0.0F}},
        {{-220.02F, 4.66F, -166.91F},
         {7.97F, 5.67F, 10.63F},
         {0.0F, 316.52F, 0.0F}},
        {{-1.0F, -1.0F, -1.0F}, {-1.0F, -1.0F, -1.0F}, {-1.0F, -1.0F, -1.0F}},
    };
    Vector point;
    Vector offset;
    Vector turned;
    TurnedBox *box = chapter == LOW_BOXES_CHAPTER ? low_boxes : boxes;
    point_transform_by(&point.x, &map_frames[map_frame_current].from_world,
                       &units[0].vectors[1].x);
    // a negative size[0] ends the box list
    while (box->size[0] >= 0.0F) {
        float size_x = box->size[0];
        float size_y = box->size[1];
        float size_z = box->size[2];
        floats3_subtract(&offset.x, &point.x, box->corner);
        // @hack redundant: offset's w, which nothing reads
        offset.w = 1.0F;
        matrix_push_base();
        matrix_rotate_y(angle_from_degrees_by_reciprocal(box->angles[1]));
        matrix_rotate_x(angle_from_degrees_by_reciprocal(box->angles[0]));
        matrix_rotate_z(angle_from_degrees_by_reciprocal(box->angles[2]));
        matrix_invert_rigid();
        matrix_transform_direction(&matrix_current, &turned.x, &offset.x);
        matrix_pop(1);
        // @bug logic: the upper bounds use the offset before the turn and the
        // lower bounds use it after. the accepted region differs from each box,
        // as both turn about y
        if (!(offset.x > size_x || 0.0F > turned.x || offset.y > size_y ||
              0.0F > turned.y || offset.z > size_z || 0.0F > turned.z)) {
            found = 1;
            break;
        }
        box++;
    }
    return found;
}

// the run of CHAR_S_ARU's meshes whose first nodes cast
#define S_ARU_FIRST_MESH 0x1b
#define S_ARU_MESHES 25

int pyramid_shadow_want(void)
{
    int found = 0;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_S_ARU &&
            unit->model) {
            found = PROJECTOR_START;
            pyramid_shadow_unit = i;
            pyramid_shadow.model = units[i].model->file;
            break;
        }
    }
    return found;
}

int pyramid_shadow_list(void)
{
    ShadowCaster casters[S_ARU_MESHES + 1];
    ShadowCaster *at = shadow_casters_from_unit(
        casters, &units[pyramid_shadow_unit], S_ARU_FIRST_MESH, S_ARU_MESHES);
    at->model = 0;
    at->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

int pyramid_shadow_draw(void)
{
    Vector point;
    Vector eye;
    vector_copy3(&point, &units[pyramid_shadow_unit].positions[0]);
    shadow_light_behind(&eye, &point, &shadow_direction, SHADOW_EYE_DISTANCE);
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

// the scale of each glint's x and y axes
#define GLINT_SCALE 2.0F

void pyramid_glints_draw(Stage *stage)
{
    if (!pyramid_in_move_b()) {
        return;
    }
    matrix_stack_push();
    for (unsigned int i = 0; i < GLINTS; i++) {
        ModelNode *node = pyramid_glint_nodes[i];
        const Vector *position = &pyramid_glint_positions[i];
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(position->x, position->y, position->z);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(GLINT_SCALE, GLINT_SCALE, 1.0F);
        // @bug memory: a full matrix pool passes a null matrix to
        // node_mesh_queue
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        node->states = 0;
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

// every eighth frame, emit one spark per step from alternating parts of
// CHAR_S_A_F
#define SPARK_PERIOD 8
#define SPARK_PART 12
#define SPARK_OTHER_PART 15
// the CHAR_S_ARU calls for sparks in this motion, or in either slot's move
#define SPARK_MOTION 0x2c2
#define SPARK_SLOT 2
#define SPARK_OTHER_SLOT 3
#define SPARK_SIZE 8.0F
#define SPARK_LIFE 30 // in steps

void pyramid_sparks_emit(void)
{
    Unit *source = units;
    Unit *s_aru = units;
    if (world_paused) {
        return;
    }
    // @bug memory: without a CHAR_S_A_F, source points past units. the spark
    // reads its position there and keeps that address as its unit
    unsigned int i;
    for (i = 0; i < UNITS; i++, source++) {
        if (source->kind == CHAR_S_A_F && source->family == UNIT_CHARACTER) {
            break;
        }
    }
    for (i = 0; i < UNITS; i++, s_aru++) {
        if (s_aru->kind == CHAR_S_ARU && s_aru->family == UNIT_CHARACTER) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    if (s_aru->move != unit_move_for_slot(s_aru, SPARK_SLOT) &&
        s_aru->move != unit_move_for_slot(s_aru, SPARK_OTHER_SLOT) &&
        s_aru->motion != SPARK_MOTION) {
        return;
    }
    unsigned char phase = system_state.frame_count & (SPARK_PERIOD * 2 - 1);
    if (phase % SPARK_PERIOD != 0) {
        return;
    }
    Vector spread;
    Particle spark;
    particle_reset(&spark);
    spark.size.x = SPARK_SIZE;
    spark.size.y = SPARK_SIZE;
    spark.size.z = SPARK_SIZE;
    spark.trail_count = 0;
    spark.life = SPARK_LIFE;
    spark.fall = 0.0F;
    spark.kind = EFFECT_RISING_PUFFS;
    spark.blend = BLEND_MODE_ALPHA;
    spark.color = color_pack(pyramid_spark_color);
    spark.sets_states = 1;
    spark.tinted = 1;
    if (phase == SPARK_PERIOD) {
        floats3_copy(&spark.position.x, &source->points[SPARK_PART].x);
    } else {
        floats3_copy(&spark.position.x, &source->points[SPARK_OTHER_PART].x);
    }
    ParticleList *list = fade_drag_particles;
    spark.model = list->model;
    spark.meshes = list->meshes;
    spark.mesh = list->meshes->first;
    spark.velocity.x = 0.0F;
    spark.velocity.y = 0.0F;
    spark.velocity.z = 0.0F;
    spark.tied_to_unit = 1;
    spark.unit = source;
    spark.fades_near = 0;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle_emit(list, &spark, &spread.x);
}
