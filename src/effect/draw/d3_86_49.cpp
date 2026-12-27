// the draws of EFFECT_MSQUARE, EFFECT_WARP and EFFECT_FIRE_NINPO

#include <math.h>
#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "file/loaded.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "stage/ids.h"
#include "unit/unit.h"

void effect_msquare_full_draw(Effect *effect);
void effect_msquare_scaled_draw(Effect *effect, float size);
void effect_msquare_stretched_draw(Effect *effect);
void effect_msquare_rising_draw(Effect *effect);

static inline void vector_to_camera(Vector *to, const Vector *point)
{
    vector_subtract(to, &camera.position, point);
}

// EFFECT_MSQUARE_STRETCHED scale. meshes with their own height use x and z only
float effect_msquare_sizes[3] = {
#include "effect/draw/d3_86_49/effect_msquare_sizes.inc"
};

// the ring EFFECT_FIRE_NINPO draws from level 3
EffectRing effect_fire_ninpo_ring = {
#include "effect/draw/d3_86_49/effect_fire_ninpo_ring.inc"
};

void effect_msquare_draw(Effect *effect)
{
    switch (effect->msquare_words.state) {
    case EFFECT_MSQUARE_FULL:
    case EFFECT_MSQUARE_FULL_ALT:
        effect_msquare_full_draw(effect);
        break;
    case EFFECT_MSQUARE_RISING:
        effect_msquare_rising_draw(effect);
        break;
    case EFFECT_MSQUARE_HALF_MOVE_2:
    case EFFECT_MSQUARE_HALF_MOVE_3:
    case EFFECT_MSQUARE_HALF_MOVE_4:
    case EFFECT_MSQUARE_HALF_MOVE_6:
        effect_msquare_scaled_draw(effect, 0.5F);
        break;
    case EFFECT_MSQUARE_WIDE_MOVE_5:
    case EFFECT_MSQUARE_WIDE_MOVE_7:
        effect_msquare_scaled_draw(effect, 0.7F);
        break;
    case EFFECT_MSQUARE_STRETCHED:
        effect_msquare_stretched_draw(effect);
        break;
    }
}

// effect_msquare_full_start says which mesh each node is. STG_HELL_01 goes
// without meshes 0 and 1
void effect_msquare_full_draw(Effect *effect)
{
    // @hack redundant: 12 bytes nothing reads or writes
    char unused[12];
    float scale = 1.05F * 1.2F;
    float width = 1.05F * 1.5F;
    int tilt;
    int turn;
    Vector toward_camera;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    matrix_load_base();
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    matrix_rotate_y(turn);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    for (int i = 0; i < 7; i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @hack redundant: mesh 4's matrix made again for mesh 5
    __declspec(align(16)) Matrix matrix;
    matrix_load(&placed);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 4, &matrix,
                        effect->msquare.base_alpha);
    matrix_load(&placed);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 5, &matrix,
                        effect->msquare.base_alpha);

    if (effect->nodes[5]) {
        matrix_load(&placed);
        matrix_rotate_y_radians(effect->msquare.first_turn);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[5]->states, 6, &matrix,
                            effect->msquare.turning_alpha);
    }
    if (effect->nodes[6]) {
        matrix_load(&placed);
        matrix_rotate_y_radians(effect->msquare.second_turn);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[6]->states, 7, &matrix,
                            effect->msquare.turning_alpha);
    }
    if (effect->unit->stage != STG_HELL_01) {
        if (effect->nodes[0]) {
            matrix_load(&turned);
            matrix_scale(scale, scale, scale);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, effect->nodes[0]->states, 0,
                                &matrix, effect->msquare.facing_alpha);
        }
        if (effect->nodes[1]) {
            matrix_load(&turned);
            matrix_scale(scale, scale, scale);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, effect->nodes[1]->states, 1,
                                &matrix, effect->msquare.facing_alpha);
        }
    }
    if (effect->nodes[2]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.first_height, width);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[2]->states, 2, &matrix,
                            effect->msquare.first_height_alpha);
    }
    if (effect->nodes[3]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.second_height, width);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[3]->states, 8, &matrix,
                            effect->msquare.second_height_alpha);
    }
    if (effect->nodes[4]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.second_height, width);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[4]->states, 9, &matrix,
                            effect->msquare.second_height_alpha);
    }
}

// effect_msquare_full_draw with its scales times size. first_height and
// second_height stay as they are
void effect_msquare_scaled_draw(Effect *effect, float size)
{
    // @hack redundant: 12 bytes nothing reads or writes
    char unused[12];
    float scale = size * 1.05F * 1.2F;
    float width = size * 1.05F * 1.5F;
    int tilt;
    int turn;
    Vector toward_camera;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    matrix_load_base();
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    matrix_rotate_y(turn);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    for (int i = 0; i < 7; i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @hack redundant: mesh 4's matrix made again for mesh 5
    __declspec(align(16)) Matrix matrix;
    matrix_load(&placed);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 4, &matrix,
                        effect->msquare.base_alpha);
    matrix_load(&placed);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 5, &matrix,
                        effect->msquare.base_alpha);

    if (effect->nodes[5]) {
        matrix_load(&placed);
        matrix_rotate_y_radians(effect->msquare.first_turn);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[5]->states, 6, &matrix,
                            effect->msquare.turning_alpha);
    }
    if (effect->nodes[6]) {
        matrix_load(&placed);
        matrix_rotate_y_radians(effect->msquare.second_turn);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[6]->states, 7, &matrix,
                            effect->msquare.turning_alpha);
    }
    if (effect->unit->stage != STG_HELL_01) {
        if (effect->nodes[0]) {
            matrix_load(&turned);
            matrix_scale(scale, scale, scale);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, effect->nodes[0]->states, 0,
                                &matrix, effect->msquare.facing_alpha);
        }
        if (effect->nodes[1]) {
            matrix_load(&turned);
            matrix_scale(scale, scale, scale);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, effect->nodes[1]->states, 1,
                                &matrix, effect->msquare.facing_alpha);
        }
    }
    if (effect->nodes[2]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.first_height, width);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[2]->states, 2, &matrix,
                            effect->msquare.first_height_alpha);
    }
    if (effect->nodes[3]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.second_height, width);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[3]->states, 8, &matrix,
                            effect->msquare.second_height_alpha);
    }
    if (effect->nodes[4]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.second_height, width);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[4]->states, 9, &matrix,
                            effect->msquare.second_height_alpha);
    }
}

// effect_msquare_full_draw scaled by effect_msquare_sizes. STG_HELL_01 gets
// meshes 0 and 1 too
void effect_msquare_stretched_draw(Effect *effect)
{
    // @hack redundant: 12 bytes nothing reads or writes
    char unused[12];
    float scale_x = effect_msquare_sizes[0] * 1.05F * 1.2F;
    float scale_y = effect_msquare_sizes[1] * 1.05F * 1.2F;
    float scale_z = effect_msquare_sizes[2] * 1.05F * 1.2F;
    float width_x = effect_msquare_sizes[0] * 1.05F * 1.5F;
    float width_z = effect_msquare_sizes[2] * 1.05F * 1.5F;
    int tilt;
    int turn;
    Vector toward_camera;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    matrix_load_base();
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    matrix_rotate_y(turn);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    for (int i = 0; i < 7; i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @hack redundant: mesh 4's matrix made again for mesh 5
    __declspec(align(16)) Matrix matrix;
    matrix_load(&placed);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 4, &matrix,
                        effect->msquare.base_alpha);
    matrix_load(&placed);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 5, &matrix,
                        effect->msquare.base_alpha);

    if (effect->nodes[5]) {
        matrix_load(&placed);
        matrix_rotate_y_radians(effect->msquare.first_turn);
        matrix_scale(scale_x, scale_y, scale_z);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[5]->states, 6, &matrix,
                            effect->msquare.turning_alpha);
    }
    if (effect->nodes[6]) {
        matrix_load(&placed);
        matrix_rotate_y_radians(effect->msquare.second_turn);
        matrix_scale(scale_x, scale_y, scale_z);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[6]->states, 7, &matrix,
                            effect->msquare.turning_alpha);
    }
    if (effect->nodes[0]) {
        matrix_load(&turned);
        matrix_scale(scale_x, scale_y, scale_z);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[0]->states, 0, &matrix,
                            effect->msquare.facing_alpha);
    }
    if (effect->nodes[1]) {
        matrix_load(&turned);
        matrix_scale(scale_x, scale_y, scale_z);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[1]->states, 1, &matrix,
                            effect->msquare.facing_alpha);
    }
    if (effect->nodes[2]) {
        matrix_load(&turned);
        matrix_scale(width_x, effect->msquare.first_height, width_z);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[2]->states, 2, &matrix,
                            effect->msquare.first_height_alpha);
    }
    if (effect->nodes[3]) {
        matrix_load(&turned);
        matrix_scale(width_x, effect->msquare.second_height, width_z);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[3]->states, 8, &matrix,
                            effect->msquare.second_height_alpha);
    }
    if (effect->nodes[4]) {
        matrix_load(&turned);
        matrix_scale(width_x, effect->msquare.second_height, width_z);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[4]->states, 9, &matrix,
                            effect->msquare.second_height_alpha);
    }
}

// effect_msquare_rising_start says which mesh each of the first nine nodes is.
// nodes[9] and nodes[10] are null. every mesh stands 1 nearer the camera than
// the effect
void effect_msquare_rising_draw(Effect *effect)
{
    // @hack redundant: 12 bytes nothing reads or writes
    char unused[12];
    float scale = 1.5F;
    float width = 2.25F;
    short meshes[2] = {0xa, 0xb};
    int tilt;
    int turn;
    Vector toward_camera;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    Vector offset;
    vector_set_length(&offset, &toward_camera, 1.0F);
    Vector point;
    vector_add(&point, &effect->position, &offset);
    matrix_load_base();
    matrix_move(&point.x);
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    matrix_rotate_y(turn);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    for (int i = 0; i < 11; i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    __declspec(align(16)) Matrix matrix;
    matrix_load(&placed);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 8, &matrix,
                        effect->msquare.base_alpha);
    ModelNode *node = model_node_find_inline(effect->model, 0xb);
    if (node) {
        matrix_load(&placed);
        matrix_rotate_y_radians(effect->msquare.first_turn);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.turning_alpha;
        mesh_queue_unculled(effect->model, node->states, 0xb, &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, 0xa);
    if (node) {
        matrix_load(&placed);
        matrix_rotate_y_radians(effect->msquare.second_turn);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.turning_alpha;
        mesh_queue_unculled(effect->model, node->states, 0xa, &matrix, alpha);
    }
    matrix_load(&placed);
    matrix_scale(width, effect->msquare.first_height, width);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x11, &matrix,
                        effect->msquare.first_height_alpha);

    if (effect->nodes[0]) {
        matrix_load(&turned);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.facing_alpha;
        mesh_queue_unculled(effect->model, effect->nodes[0]->states, 0, &matrix,
                            alpha);
    }
    if (effect->nodes[1]) {
        matrix_load(&turned);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.facing_alpha;
        mesh_queue_unculled(effect->model, effect->nodes[1]->states, 1, &matrix,
                            alpha);
    }
    if (effect->nodes[2]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.first_height, width);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.first_height_alpha;
        mesh_queue_unculled(effect->model, effect->nodes[2]->states, 0xe,
                            &matrix, alpha);
    }
    if (effect->nodes[3]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.first_height, width);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.first_height_alpha;
        mesh_queue_unculled(effect->model, effect->nodes[3]->states, 0xf,
                            &matrix, alpha);
    }
    if (effect->nodes[4]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.first_height, width);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.first_height_alpha;
        mesh_queue_unculled(effect->model, effect->nodes[4]->states, 0x10,
                            &matrix, alpha);
    }
    if (effect->nodes[5]) {
        matrix_load(&turned);
        matrix_scale(width, 1.0F, width);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.fixed_height_alpha;
        mesh_queue_unculled(effect->model, effect->nodes[5]->states, 0x12,
                            &matrix, alpha);
    }
    if (effect->nodes[6]) {
        matrix_load(&turned);
        matrix_scale(width, 1.0F, width);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.fixed_height_alpha;
        mesh_queue_unculled(effect->model, effect->nodes[6]->states, 0x13,
                            &matrix, alpha);
    }
    if (effect->nodes[7]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.second_height, width);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.second_height_alpha;
        mesh_queue_unculled(effect->model, effect->nodes[7]->states, 0xc,
                            &matrix, alpha);
    }
    if (effect->nodes[8]) {
        matrix_load(&turned);
        matrix_scale(width, effect->msquare.second_height, width);
        matrix_current_get(&matrix);
        float alpha = effect->msquare.second_height_alpha;
        mesh_queue_unculled(effect->model, effect->nodes[8]->states, 0xd,
                            &matrix, alpha);
    }
}

// the surge_steps at which the fade of meshes 8 and 9 starts and ends
#define EFFECT_WARP_FADE_START 40
#define EFFECT_WARP_FADE_END 60.0F

// effect_warp_start says each node's mesh. all stand along the unit's y axis
void effect_warp_draw(Effect *effect)
{
    // @hack redundant: 12 bytes nothing reads or writes
    char unused[12];
    for (unsigned int i = 0; i < sizeof effect->nodes / sizeof effect->nodes[0];
         i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @hack spelling: all twelve nodes are read into locals before the blocks,
    // not from effect->nodes[i] at each use
    ModelNode *node_0 = effect->nodes[0];
    ModelNode *node_1 = effect->nodes[1];
    ModelNode *node_2 = effect->nodes[2];
    ModelNode *node_3 = effect->nodes[3];
    ModelNode *node_4 = effect->nodes[4];
    ModelNode *node_5 = effect->nodes[5];
    ModelNode *node_6 = effect->nodes[6];
    ModelNode *node_7 = effect->nodes[7];
    ModelNode *node_8 = effect->nodes[8];
    ModelNode *node_9 = effect->nodes[9];
    ModelNode *node_10 = effect->nodes[10];
    ModelNode *node_11 = effect->nodes[11];
    Vector up;
    floats3_copy(&up.x, &effect->unit->matrices[0].m[MATRIX_ROW_Y]);
    Vector axis;
    vector_cross(&axis, &axis_y, &up);
    vector_normalize(&axis, &axis);
    matrix_load_base();
    matrix_move(&effect->position.x);
    matrix_rotate_axis_inline(&axis.x, vector_angle_units(&axis_y, &up));
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    __declspec(align(16)) Matrix matrix;
    Vector offset;

    // @bug memory: if no node is free or the file lacks a mesh, node_add leaves
    // a null node. the draw skips its animation but can still write through it
    // below
    //
    // @bug memory: an exhausted matrix_pool leaves the node with a null matrix.
    // node_mesh_queue reads through it
    if (effect->warp.mesh_5_scale.w > 0.0F) {
        matrix_load(&placed);
        matrix_scale(effect->warp.mesh_5_scale.x, effect->warp.mesh_5_scale.y,
                     effect->warp.mesh_5_scale.z);
        matrix_current_get(&matrix);
        vector_scale(&offset, &up, 0.05F);
        floats3_add(&matrix.m[12], &matrix.m[12], &offset.x);
        node_5->matrix = matrix_pool_add(&matrix);
        node_5->alpha = effect->warp.mesh_5_scale.w;
        node_mesh_queue_sized(effect->model, node_5,
                              &effect->warp.mesh_5_scale.x);
    }
    if (effect->warp.mesh_0_culling_scale.w > 0.0F) {
        matrix_load(&placed);
        matrix_current_get(&matrix);
        vector_scale(&offset, &up, 0.025F);
        floats3_add(&matrix.m[12], &matrix.m[12], &offset.x);
        node_0->matrix = matrix_pool_add(&matrix);
        node_0->alpha = effect->warp.mesh_0_culling_scale.w;
        node_mesh_queue_sized(effect->model, node_0,
                              &effect->warp.mesh_0_culling_scale.x);
    }
    if (effect->warp.mesh_1_scale.w > 0.0F) {
        matrix_load(&placed);
        matrix_scale(effect->warp.mesh_1_scale.x, effect->warp.mesh_1_scale.y,
                     effect->warp.mesh_1_scale.z);
        matrix_current_get(&matrix);
        vector_scale(&offset, &up, 0.0275F);
        floats3_add(&matrix.m[12], &matrix.m[12], &offset.x);
        node_1->matrix = matrix_pool_add(&matrix);
        node_1->alpha = effect->warp.mesh_1_scale.w;
        node_mesh_queue_sized(effect->model, node_1,
                              &effect->warp.mesh_1_scale.x);
    }
    if (effect->warp.meshes_2_3_scale.w > 0.0F) {
        matrix_load(&placed);
        matrix_scale(effect->warp.meshes_2_3_scale.x,
                     effect->warp.meshes_2_3_scale.y,
                     effect->warp.meshes_2_3_scale.z);
        matrix_current_get(&matrix);
        vector_scale(&offset, &up, 0.0275F);
        floats3_add(&matrix.m[12], &matrix.m[12], &offset.x);
        node_2->matrix = matrix_pool_add(&matrix);
        node_2->alpha = effect->warp.meshes_2_3_scale.w;
        node_mesh_queue_sized(effect->model, node_2,
                              &effect->warp.meshes_2_3_scale.x);
        node_3->matrix = matrix_pool_add(&matrix);
        node_3->alpha = effect->warp.meshes_2_3_scale.w;
        node_mesh_queue_sized(effect->model, node_3,
                              &effect->warp.meshes_2_3_scale.x);
    }
    if (effect->warp.mesh_4_scale.w > 0.0F) {
        matrix_load(&placed);
        matrix_scale(effect->warp.mesh_4_scale.x, effect->warp.mesh_4_scale.y,
                     effect->warp.mesh_4_scale.z);
        matrix_current_get(&matrix);
        vector_scale(&offset, &up, 0.0275F);
        floats3_add(&matrix.m[12], &matrix.m[12], &offset.x);
        node_4->matrix = matrix_pool_add(&matrix);
        node_4->alpha = effect->warp.mesh_4_scale.w;
        node_mesh_queue_sized(effect->model, node_4,
                              &effect->warp.mesh_4_scale.x);
        matrix_load(&placed);
        float degrees = effect->age * 0.05F + 45.0F;
        matrix_rotate_y(angle_from_degrees_by_reciprocal(degrees));
        matrix_scale(effect->warp.mesh_4_scale.x, effect->warp.mesh_4_scale.y,
                     effect->warp.mesh_4_scale.z);
        matrix_current_get(&matrix);
        // @hack redundant: the offset, and the alpha below, set again
        vector_scale(&offset, &up, 0.0275F);
        floats3_add(&matrix.m[12], &matrix.m[12], &offset.x);
        // @bug logic: both draws read the node matrix at execution time. this
        // assignment makes both copies of mesh 4 rotate
        node_4->matrix = matrix_pool_add(&matrix);
        node_4->alpha = effect->warp.mesh_4_scale.w;
        node_mesh_queue_sized(effect->model, node_4,
                              &effect->warp.mesh_4_scale.x);
    }
    // @hack type: this test and the next three compare w with the double
    // 0.0, not 0.0F
    if (effect->warp.mesh_6_fast_copy.w > 0.0) {
        matrix_load(&placed);
        matrix_rotate_y(angle_from_degrees_by_reciprocal(
            effect->age * effect->warp.mesh_6_fast_copy.z));
        matrix_scale(effect->warp.mesh_6_fast_copy.x,
                     effect->warp.mesh_6_fast_copy.y,
                     effect->warp.mesh_6_fast_copy.x);
        matrix_current_get(&matrix);
        node_6->matrix = matrix_pool_add(&matrix);
        node_6->alpha = effect->warp.mesh_6_fast_copy.w;
        // @bug logic: node_mesh_queue_sized interprets the z turn rate as a
        // scale for all four copies. a rate as high as 8 expands the culling
        // sphere and can keep offscreen copies in the queue
        node_mesh_queue_sized(effect->model, node_6,
                              &effect->warp.mesh_6_fast_copy.x);
    }
    if (effect->warp.mesh_7_fast_copy.w > 0.0) {
        matrix_load(&placed);
        matrix_rotate_y(angle_from_degrees_by_reciprocal(
            effect->age * effect->warp.mesh_7_fast_copy.z));
        matrix_scale(effect->warp.mesh_7_fast_copy.x,
                     effect->warp.mesh_7_fast_copy.y,
                     effect->warp.mesh_7_fast_copy.x);
        matrix_current_get(&matrix);
        node_7->matrix = matrix_pool_add(&matrix);
        node_7->alpha = effect->warp.mesh_7_fast_copy.w;
        node_mesh_queue_sized(effect->model, node_7,
                              &effect->warp.mesh_7_fast_copy.x);
    }
    if (effect->warp.mesh_6_slow_copy.w > 0.0) {
        matrix_load(&placed);
        matrix_rotate_y(angle_from_degrees_by_reciprocal(
            effect->age * effect->warp.mesh_6_slow_copy.z));
        matrix_scale(effect->warp.mesh_6_slow_copy.x,
                     effect->warp.mesh_6_slow_copy.y,
                     effect->warp.mesh_6_slow_copy.x);
        matrix_current_get(&matrix);
        node_8->matrix = matrix_pool_add(&matrix);
        node_8->alpha = effect->warp.mesh_6_slow_copy.w;
        node_mesh_queue_sized(effect->model, node_8,
                              &effect->warp.mesh_6_slow_copy.x);
    }
    if (effect->warp.mesh_7_slow_copy.w > 0.0) {
        matrix_load(&placed);
        matrix_rotate_y(angle_from_degrees_by_reciprocal(
            effect->age * effect->warp.mesh_7_slow_copy.z));
        matrix_scale(effect->warp.mesh_7_slow_copy.x,
                     effect->warp.mesh_7_slow_copy.y,
                     effect->warp.mesh_7_slow_copy.x);
        matrix_current_get(&matrix);
        node_9->matrix = matrix_pool_add(&matrix);
        node_9->alpha = effect->warp.mesh_7_slow_copy.w;
        node_mesh_queue_sized(effect->model, node_9,
                              &effect->warp.mesh_7_slow_copy.x);
    }
    if (effect->warp_words.surge_steps > 0) {
        float alpha = 1.0F;
        if (effect->warp_words.surge_steps >= EFFECT_WARP_FADE_START) {
            alpha = (EFFECT_WARP_FADE_END - effect->warp_words.surge_steps) *
                    (1.0F / (EFFECT_WARP_FADE_END - EFFECT_WARP_FADE_START));
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        matrix_load(&placed);
        matrix_rotate_y(camera.angle_y);
        matrix_current_get(&matrix);
        node_10->matrix = matrix_pool_add(&matrix);
        node_10->alpha = alpha;
        node_mesh_queue_scaled(effect->model, node_10, 1.0F);
        node_11->matrix = matrix_pool_add(&matrix);
        node_11->alpha = alpha;
        node_mesh_queue_scaled(effect->model, node_11, 1.0F);
    }
}

// velocity holds the rest normal of the unit's carrier or owner. below level 3
// the meshes stand along it, and from level 3 only 0x24 and 0x25 do. the flash
// is mesh 0x3d, from the effects' own file, behind mesh 0x15 or 0x1c
void effect_fire_ninpo_draw(Effect *effect)
{
    // @hack redundant: 12 bytes nothing reads or writes
    char unused[12];
    Model *effects_model = (Model *)loaded_files[LOADED_MODEL].data;
    Vector axis;
    vector_cross(&axis, &axis_y, &effect->velocity);
    vector_normalize(&axis, &axis);
    matrix_load_base();
    matrix_move(&effect->position.x);
    matrix_rotate_axis_inline(&axis.x,
                              vector_angle_units(&axis_y, &effect->velocity));
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    __declspec(align(16)) Matrix matrix;
    ModelNode *node;
    // @bug memory: here and below, a missing node makes model_node_find return
    // null. the draw reads its states through null
    if (effect->level < 3) {
        static const int first_meshes[2] = {0x11, 0x1a};
        matrix_load(&placed);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(effect->fire_ninpo.mesh_scales[0].x,
                     effect->fire_ninpo.mesh_scales[0].y,
                     effect->fire_ninpo.mesh_scales[0].z);
        matrix_current_get(&matrix);
        node = model_node_find(effect->model, first_meshes[0]);
        mesh_queue(effect->model, node->states, first_meshes[0], &matrix,
                   effect->fire_ninpo.mesh_scales[0].w, DRAW_GROUP_FRAME);
        matrix_load(&placed);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(effect->fire_ninpo.mesh_scales[0].x, 1.0F,
                     effect->fire_ninpo.mesh_scales[0].z);
        matrix_current_get(&matrix);
        // the alpha for mesh 0x1a combines two waves between 0.8 and 1. one
        // advances 3 degrees per step and the other 70
        //
        // @hack spelling: both waves are written out, not made by two calls to
        // one helper
        float alpha =
            ((cos(angle_radians(
                  angle_from_degrees_by_reciprocal(effect->age * 3))) +
              1.0F) *
                 0.1F +
             0.8F) *
            ((cos(angle_radians(
                  angle_from_degrees_by_reciprocal(effect->age * 70))) +
              1.0F) *
                 0.1F +
             0.8F) *
            effect->fire_ninpo.mesh_scales[0].w;
        node = model_node_find(effect->model, first_meshes[1]);
        mesh_queue(effect->model, node->states, first_meshes[1], &matrix, alpha,
                   DRAW_GROUP_FRAME);
        matrix_load(&placed);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(effect->fire_ninpo.mesh_scales[1].x,
                     effect->fire_ninpo.mesh_scales[1].y,
                     effect->fire_ninpo.mesh_scales[1].z);
        matrix_current_get(&matrix);
        node = model_node_find(effect->model, 0xe);
        mesh_queue(effect->model, node->states, 0xe, &matrix,
                   effect->fire_ninpo.mesh_scales[1].w, DRAW_GROUP_FRAME);
        matrix_load(&placed);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(effect->fire_ninpo.mesh_scales[2].x,
                     effect->fire_ninpo.mesh_scales[2].y,
                     effect->fire_ninpo.mesh_scales[2].z);
        matrix_current_get(&matrix);
        node = model_node_find(effect->model, 0xf);
        mesh_queue(effect->model, node->states, 0xf, &matrix,
                   effect->fire_ninpo.mesh_scales[2].w, DRAW_GROUP_FRAME);
        matrix_load(&placed);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(effect->fire_ninpo.mesh_scales[3].x,
                     effect->fire_ninpo.mesh_scales[3].y,
                     effect->fire_ninpo.mesh_scales[3].z);
        matrix_current_get(&matrix);
        node = model_node_find(effect->model, 0x10);
        mesh_queue(effect->model, node->states, 0x10, &matrix,
                   effect->fire_ninpo.mesh_scales[3].w, DRAW_GROUP_FRAME);
        matrix_load(&placed);
        matrix_scale(effect->fire_ninpo.mesh_scales[4].x,
                     effect->fire_ninpo.mesh_scales[4].y,
                     effect->fire_ninpo.mesh_scales[4].z);
        matrix_current_get(&matrix);
        node = model_node_find(effect->model, 0x12);
        mesh_queue(effect->model, node->states, 0x12, &matrix,
                   effect->fire_ninpo.mesh_scales[4].w, DRAW_GROUP_FRAME);
        // @hack redundant: each block's test of flash_alpha after the first
        if (effect->fire_ninpo.flash_alpha > 0.0F) {
            matrix_load_base();
            matrix_scale(effect->fire_ninpo.flash_scale,
                         effect->fire_ninpo.flash_scale,
                         effect->fire_ninpo.flash_scale);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            matrix_move(&effect->fire_ninpo.flash_point.x);
            matrix_current_get(&matrix);
            node = model_node_find(effects_model, 0x3d);
            mesh_queue(effects_model, node->states, 0x3d, &matrix,
                       effect->fire_ninpo.flash_alpha, DRAW_GROUP_FRAME);
        }
        // @hack redundant: a matrix turned by flash_turns, which the next block
        // writes over unread
        if (effect->fire_ninpo.flash_alpha > 0.0F) {
            matrix_load_base();
            matrix_scale(effect->fire_ninpo.flash_scale,
                         effect->fire_ninpo.flash_scale,
                         effect->fire_ninpo.flash_scale);
            matrix_rotate_x_radians(effect->fire_ninpo.flash_turns[0]);
            matrix_rotate_y_radians(effect->fire_ninpo.flash_turns[1]);
            matrix_rotate_z_radians(effect->fire_ninpo.flash_turns[2]);
            matrix_move(&effect->fire_ninpo.flash_point.x);
            matrix_current_get(&matrix);
        }
        if (effect->fire_ninpo.flash_alpha > 0.0F) {
            Vector toward_camera;
            vector_to_camera(&toward_camera, &effect->fire_ninpo.flash_point);
            vector_set_length(&toward_camera, &toward_camera, 0.8F);
            matrix_load_base();
            matrix_scale(1.25F, 1.25F, 1.25F);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            matrix_move(&effect->fire_ninpo.flash_point.x);
            matrix_move(&toward_camera.x);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x15, &matrix,
                       effect->fire_ninpo.flash_alpha, DRAW_GROUP_FRAME);
        }
        // two more copies of mesh 0x15 fade as flash_share rises, one growing
        // and the other shrinking
        if (effect->fire_ninpo.flash_share > 0.0F &&
            effect->fire_ninpo.flash_share < 1.0F) {
            matrix_load_base();
            matrix_scale(effect->fire_ninpo.flash_share * 0.5F,
                         effect->fire_ninpo.flash_share * 0.5F,
                         effect->fire_ninpo.flash_share * 0.5F);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            matrix_move(&effect->fire_ninpo.flash_point.x);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x15, &matrix,
                       1.0F - effect->fire_ninpo.flash_share, DRAW_GROUP_FRAME);
            float twice_scale = (1.0F - effect->fire_ninpo.flash_share) * 4.0F;
            matrix_load_base();
            matrix_scale(twice_scale * 0.5F, twice_scale * 0.5F,
                         twice_scale * 0.5F);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            matrix_move(&effect->fire_ninpo.flash_point.x);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x15, &matrix,
                       1.0F - effect->fire_ninpo.flash_share, DRAW_GROUP_FRAME);
        }
    } else {
        matrix_load_base();
        matrix_scale(effect->fire_ninpo.mesh_scales[0].z,
                     effect->fire_ninpo.mesh_scales[0].y * 1.3F,
                     effect->fire_ninpo.mesh_scales[0].z);
        matrix_rotate_y(camera.angle_y);
        matrix_move(&effect->position.x);
        float *m = matrix_current.m;
        m[13] += 0.1F;
        matrix_current_get(&matrix);
        node = model_node_find(effect->model, 0x22);
        mesh_queue(effect->model, node->states, 0x22, &matrix,
                   effect->fire_ninpo.mesh_scales[0].w * 0.45F,
                   DRAW_GROUP_FRAME);
        node = model_node_find(effect->model, 0x23);
        mesh_queue(effect->model, node->states, 0x23, &matrix,
                   effect->fire_ninpo.mesh_scales[0].w * 0.45F,
                   DRAW_GROUP_FRAME);
        node = model_node_find(effect->model, 0x1e);
        mesh_queue(effect->model, node->states, 0x1e, &matrix,
                   effect->fire_ninpo.mesh_scales[0].w * 0.45F,
                   DRAW_GROUP_FRAME);
        node = model_node_find(effect->model, 0x1f);
        mesh_queue(effect->model, node->states, 0x1f, &matrix,
                   effect->fire_ninpo.mesh_scales[0].w * 0.45F,
                   DRAW_GROUP_FRAME);
        node = model_node_find(effect->model, 0x20);
        mesh_queue(effect->model, node->states, 0x20, &matrix,
                   effect->fire_ninpo.mesh_scales[0].w * 0.45F,
                   DRAW_GROUP_FRAME);
        matrix_load_base();
        matrix_scale(effect->fire_ninpo.mesh_scales[0].y * 1.6F,
                     effect->fire_ninpo.mesh_scales[0].y * 1.1F,
                     effect->fire_ninpo.mesh_scales[0].y * 1.6F);
        matrix_rotate_y(camera.angle_y);
        matrix_move(&effect->position.x);
        matrix_current_get(&matrix);
        node = model_node_find(effect->model, 0x16);
        mesh_queue(effect->model, node->states, 0x16, &matrix,
                   effect->fire_ninpo.mesh_scales[0].w * 0.5F,
                   DRAW_GROUP_FRAME);
        matrix_load(&placed);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(effect->fire_ninpo.mesh_scales[1].x,
                     effect->fire_ninpo.mesh_scales[1].y * 1.4F,
                     effect->fire_ninpo.mesh_scales[1].z);
        matrix_current_get(&matrix);
        node = model_node_find(effect->model, 0x24);
        mesh_queue(effect->model, node->states, 0x24, &matrix,
                   effect->fire_ninpo.mesh_scales[1].w, DRAW_GROUP_FRAME);
        node = model_node_find(effect->model, 0x25);
        mesh_queue(effect->model, node->states, 0x25, &matrix,
                   effect->fire_ninpo.mesh_scales[1].w, DRAW_GROUP_FRAME);
        // tilt each offset before rotating it into place. the ring turns
        // halfway around in effect_fire_ninpo_ring.period steps
        //
        // @hack redundant: each copy recomputes the ring rotation
        matrix_load_base();
        matrix_rotate_y_radians(effect->age *
                                (1.0F / effect_fire_ninpo_ring.period) *
                                HALF_TURN_RADIANS);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(effect_fire_ninpo_ring.scale, 1.0F,
                     effect_fire_ninpo_ring.scale);
        m[12] += effect_fire_ninpo_ring.x;
        m[13] += effect_fire_ninpo_ring.y;
        m[14] += effect_fire_ninpo_ring.z;
        __declspec(align(16)) Matrix ring;
        matrix_current_get(&ring);
        for (int i = 0; i < effect_fire_ninpo_ring.count; i++) {
            matrix_load_base();
            matrix_move(&effect->position.x);
            matrix_rotate_y_radians(
                i * TURN_RADIANS / effect_fire_ninpo_ring.count +
                effect->age * (1.0F / effect_fire_ninpo_ring.period) *
                    HALF_TURN_RADIANS);
            matrix_rotate_x_radians(effect_fire_ninpo_ring.tilt *
                                    (TURN_RADIANS / TURN_DEGREES));
            matrix_product(&matrix_current, &ring, &matrix_current);
            matrix_current_get(&matrix);
            node = model_node_find(effect->model, 0x21);
            mesh_queue(effect->model, node->states, 0x21, &matrix,
                       effect->fire_ninpo.mesh_scales[1].w, DRAW_GROUP_FRAME);
        }
        if (effect->fire_ninpo.flash_alpha > 0.0F) {
            matrix_load_base();
            matrix_scale(effect->fire_ninpo.flash_scale,
                         effect->fire_ninpo.flash_scale,
                         effect->fire_ninpo.flash_scale);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            matrix_move(&effect->fire_ninpo.flash_point.x);
            matrix_current_get(&matrix);
            node = model_node_find(effects_model, 0x3d);
            mesh_queue(effects_model, node->states, 0x3d, &matrix,
                       effect->fire_ninpo.flash_alpha, DRAW_GROUP_FRAME);
        }
        if (effect->fire_ninpo.flash_alpha > 0.0F) {
            Vector toward_camera;
            vector_to_camera(&toward_camera, &effect->fire_ninpo.flash_point);
            vector_set_length(&toward_camera, &toward_camera, 0.8F);
            matrix_load_base();
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            matrix_move(&effect->fire_ninpo.flash_point.x);
            matrix_move(&toward_camera.x);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x1c, &matrix,
                       effect->fire_ninpo.flash_alpha, DRAW_GROUP_FRAME);
        }
    }
}
