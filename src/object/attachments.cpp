// four groups of nodes follow parts 2, 0, 6 and 4. all but part 0 use the same
// meshes. all objects share the four groups

#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "object/feature.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "stage/ids.h"
#include "unit/unit.h"
#include "object/attachments/values.inc"

#define ATTACHMENT_NODES 14
#define ATTACHMENT_PART_0_NODES 5
// scenes that show the groups on parts 6 and 4
#define PART_6_TABLE_SCENE 0x37
#define PART_4_TABLE_SCENE 0x38
// indices into attachment_matrices by part
#define ON_PART_2 0
#define ON_PART_0 1
#define ON_PART_6 2
#define ON_PART_4 3
#define ATTACHMENT_TABLES 4

// @hack type: convert the integer 15 to a float for the y offset
const int attachment_part_0_offset_y = 15;

int attachment_meshes[ATTACHMENT_NODES] = {
#include "object/attachments/attachment_meshes.inc"
};

int attachment_part_0_meshes[ATTACHMENT_PART_0_NODES] = {
#include "object/attachments/attachment_part_0_meshes.inc"
};

float unread_4461bc[5] = {
#include "object/attachments/unread_4461bc.inc"
};

// offset from part 0 in object coordinates
Vector attachment_part_0_offset = {ATTACHMENT_PART_0_OFFSET_X_INITIAL,
                                   (float)attachment_part_0_offset_y, -26.45F,
                                   1.0F};

ModelNode *attachment_nodes_on_part_0[ATTACHMENT_PART_0_NODES];

// world transform per group
Matrix attachment_matrices[ATTACHMENT_TABLES];

ModelNode *attachment_nodes_on_part_4[ATTACHMENT_NODES];

ModelNode *attachment_nodes_on_part_2[ATTACHMENT_NODES];

ModelNode *attachment_nodes_on_part_6[ATTACHMENT_NODES];

static inline bool attachment_part_0_shows(const Unit *unit)
{
    return unit->bound_stage == STG_SUIRO_02 || scene_is_playing();
}

int *attachments_feature_take(int index, int *feature)
{
    Unit *unit = &units[index];
    // @bug memory: each loop writes through null if a mesh is missing or the
    // node pool is full
    for (unsigned int i = 0; i < ATTACHMENT_NODES; i++) {
        attachment_nodes_on_part_2[i] = node_add(
            unit->model->file, &unit->model->nodes, attachment_meshes[i]);
        attachment_nodes_on_part_2[i]->matrix = &attachment_matrices[ON_PART_2];
    }
    for (unsigned int i = 0; i < ATTACHMENT_PART_0_NODES; i++) {
        attachment_nodes_on_part_0[i] =
            node_add(unit->model->file, &unit->model->nodes,
                     attachment_part_0_meshes[i]);
        attachment_nodes_on_part_0[i]->matrix = &attachment_matrices[ON_PART_0];
    }
    for (unsigned int i = 0; i < ATTACHMENT_NODES; i++) {
        attachment_nodes_on_part_6[i] = node_add(
            unit->model->file, &unit->model->nodes, attachment_meshes[i]);
        attachment_nodes_on_part_6[i]->matrix = &attachment_matrices[ON_PART_6];
    }
    for (unsigned int i = 0; i < ATTACHMENT_NODES; i++) {
        attachment_nodes_on_part_4[i] = node_add(
            unit->model->file, &unit->model->nodes, attachment_meshes[i]);
        attachment_nodes_on_part_4[i]->matrix = &attachment_matrices[ON_PART_4];
    }
    return feature + FEATURE_WORDS;
}

int *attachments_feature_release(int index, int *feature)
{
    Unit *unit = &units[index];
    for (unsigned int i = 0; i < ATTACHMENT_NODES; i++) {
        node_remove(&unit->model->nodes, attachment_nodes_on_part_2[i]);
    }
    for (unsigned int i = 0; i < ATTACHMENT_PART_0_NODES; i++) {
        node_remove(&unit->model->nodes, attachment_nodes_on_part_0[i]);
    }
    for (unsigned int i = 0; i < ATTACHMENT_NODES; i++) {
        node_remove(&unit->model->nodes, attachment_nodes_on_part_6[i]);
    }
    for (unsigned int i = 0; i < ATTACHMENT_NODES; i++) {
        node_remove(&unit->model->nodes, attachment_nodes_on_part_4[i]);
    }
    return feature + FEATURE_WORDS;
}

int *attachments_feature_step(int index, int *feature)
{
    Unit *unit = &units[index];
    vector_set(&unit->velocities[0], 0.0F, 0.0F, 0.0F, 1.0F);
    for (unsigned int i = 0; i < ATTACHMENT_NODES; i++) {
        ModelNode *node = attachment_nodes_on_part_2[i];
        if (node->shown && node->animations) {
            texture_animations_tick(node->animations);
        }
    }
    if (attachment_part_0_shows(unit)) {
        for (unsigned int i = 0; i < ATTACHMENT_PART_0_NODES; i++) {
            ModelNode *node = attachment_nodes_on_part_0[i];
            if (node->shown && node->animations) {
                texture_animations_tick(node->animations);
            }
        }
    }
    if (scene_current == PART_6_TABLE_SCENE) {
        for (unsigned int i = 0; i < ATTACHMENT_NODES; i++) {
            ModelNode *node = attachment_nodes_on_part_6[i];
            if (node->shown && node->animations) {
                texture_animations_tick(node->animations);
            }
        }
    } else if (scene_current == PART_4_TABLE_SCENE) {
        for (unsigned int i = 0; i < ATTACHMENT_NODES; i++) {
            ModelNode *node = attachment_nodes_on_part_4[i];
            if (node->shown && node->animations) {
                texture_animations_tick(node->animations);
            }
        }
    }
    return feature + FEATURE_WORDS;
}

// the game keeps these seven among its read-only tables, in this order.
// scale the group on part 0 by the vertical gap from part 2 to the offset
// divided by span_height. move the group by span_drop times that scale
extern const float span_drop = -5.4F;
extern const float span_height = 7.0F;
// stretch the group on part 2 around a pivot stretch_pivot from it. the group
// collapses to zero height when the part is stretch_depth below the object,
// and gains its own height with each stretch_height above that
extern const float stretch_pivot = -2.55F;
extern const float stretch_height = 10.0F;
extern const float stretch_depth = 3.4F;
// the groups on parts 4 and 6 stand part_lift above them at part_scale
extern const float part_scale = 0.8F;
extern const float part_lift = 0.15F;

int *attachments_feature_queue(int index, int *feature)
{
    // @hack redundant: unused matrix reads
    (void)attachment_matrices[ON_PART_2]._41;
    (void)attachment_matrices[ON_PART_2]._42;
    (void)attachment_matrices[ON_PART_2]._43;
    (void)attachment_matrices[ON_PART_2]._44;
    Unit *unit = &units[index];
    Model *model = unit->model;
    float stretch = FLOAT_QUOTIENT(
        (unit->matrices[UNIT_OWN_MATRICES + 2]._42 + stretch_depth),
        stretch_height);
    float span = FLOAT_QUOTIENT((attachment_part_0_offset.y -
                                 unit->matrices[UNIT_OWN_MATRICES + 2]._42),
                                span_height);
    // @hack redundant: unused z offset
    (void)attachment_part_0_offset.z;
    unsigned int i;
    ModelNode *node;
    matrix_stack_push();
    matrix_load_at(unit->matrices, unit->position);
    matrix_translate(&unit->matrices[UNIT_OWN_MATRICES + 2]._41);
    matrix_translate_xyz(0.0F, -stretch_pivot, 0.0F);
    matrix_scale(1.0F, stretch, 1.0F);
    matrix_translate_xyz(0.0F, stretch_pivot, 0.0F);
    matrix_copy_inline(&attachment_matrices[ON_PART_2], &matrix_current);
    matrix_pop(1);
    for (i = 0; i < ATTACHMENT_NODES; i++) {
        node = attachment_nodes_on_part_2[i];
        node->alpha = 1.0F;
        if (node->shown) {
            texture_animations_queue(&node->states, node->animations);
            node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        }
    }
    if (attachment_part_0_shows(unit)) {
        matrix_stack_push();
        matrix_load_at(unit->matrices, unit->position);
        matrix_translate(&unit->matrices[UNIT_OWN_MATRICES + 0]._41);
        matrix_translate(&attachment_part_0_offset.x);
        matrix_scale(1.0F, span, 1.0F);
        matrix_translate_xyz(0.0F, span_drop, 0.0F);
        matrix_copy_inline(&attachment_matrices[ON_PART_0], &matrix_current);
        matrix_stack_pop();
        for (i = 0; i < ATTACHMENT_PART_0_NODES; i++) {
            node = attachment_nodes_on_part_0[i];
            node->alpha = 1.0F;
            if (node->shown) {
                texture_animations_queue(&node->states, node->animations);
                node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            }
        }
    }
    if (scene_current == PART_6_TABLE_SCENE) {
        matrix_stack_push();
        matrix_load_at(unit->matrices, unit->position);
        matrix_translate(&unit->matrices[UNIT_OWN_MATRICES + 6]._41);
        matrix_translate_xyz(0.0F, part_lift, 0.0F);
        matrix_scale(part_scale, part_scale, part_scale);
        matrix_copy_inline(&attachment_matrices[ON_PART_6], &matrix_current);
        matrix_stack_pop();
        for (i = 0; i < ATTACHMENT_NODES; i++) {
            node = attachment_nodes_on_part_6[i];
            node->alpha = 1.0F;
            if (node->shown) {
                texture_animations_queue(&node->states, node->animations);
                node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            }
        }
    } else if (scene_current == PART_4_TABLE_SCENE) {
        matrix_stack_push();
        matrix_load_at(unit->matrices, unit->position);
        // @hack spelling: clear v[1], then copy the part position through v
        // into offset before translating
        float offset[3];
        float *v = offset;
        v[1] = 0.0F;
        v[2] = unit->matrices[UNIT_OWN_MATRICES + 4]._43;
        v[1] = unit->matrices[UNIT_OWN_MATRICES + 4]._42;
        v[0] = unit->matrices[UNIT_OWN_MATRICES + 4]._41;
        matrix_translate(v);
        matrix_translate_xyz(0.0F, part_lift, 0.0F);
        matrix_scale(part_scale, part_scale, part_scale);
        matrix_copy_inline(&attachment_matrices[ON_PART_4], &matrix_current);
        matrix_stack_pop();
        for (i = 0; i < ATTACHMENT_NODES; i++) {
            node = attachment_nodes_on_part_4[i];
            node->alpha = 1.0F;
            if (node->shown) {
                texture_animations_queue(&node->states, node->animations);
                node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            }
        }
    }
    return feature + FEATURE_WORDS;
}
