// the draws of EFFECT_ROD_HIT, EFFECT_DROP_COLLECT, EFFECT_ROD_RISE and
// EFFECT_ROD_SPREAD

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

// meshes 0xf and 0x10 grow as they move along direction. their alpha falls from
// 1 at age 1 to 0 at age life, and is below 0 in the last draw, a step later
void effect_rod_hit_draw(Effect *effect)
{
    short meshes[] = {0xf, 0x10};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    float alpha;
    unsigned int age = effect->age;
    if (age < 1) {
        alpha = 1.0F;
    } else {
        // @hack type: fading_steps is unsigned, not int
        unsigned int fading_steps = effect->life - 1;
        alpha = 1.0F - (age - 1) / (float)fading_steps;
    }
    float flown = effect->age * 0.1F;
    float scale = effect->age * 0.12F;
    Vector moved;
    vector_scale(&moved, &effect->rod_hit.direction, flown);
    Vector place;
    vector_add(&place, &effect->position, &moved);
    // @hack redundant: an array of 13 ints set to 0, which nothing reads
    int unread[13] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    matrix_load_base();
    matrix_rotate_z_radians_in(&matrix_current, effect->angles[2]);
    matrix_rotate_y_radians_in(&matrix_current, effect->angles[1]);
    matrix_rotate_x_radians_in(&matrix_current,
                               effect->angles[0] + QUARTER_TURN_RADIANS);
    matrix_rotate_y_radians_in(&matrix_current, effect->rod_hit.turn);
    matrix_move(&place.x);
    matrix_translate(&effect->rod_hit.offset.x);
    matrix_scale(scale, scale, scale);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    // @hack redundant: each node is found twice, not once
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        // @hack spelling: mesh_queue_unculled written out, not called
        Model *model = effect->model;
        ModelNode *node = model_node_find_inline(model, meshes[i]);
        // @bug memory: for a model with no node of the mesh, this loop reads
        // the node's states through null. the first loop tests the same find
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[i], 0.0F);
        mesh_queue(model, states, meshes[i], &matrix, alpha, DRAW_GROUP_FRAME);
    }
}

// two camera-facing meshes sit 0.1 behind the unit point and rotate around the
// view axis
void effect_drop_collect_draw(Effect *effect)
{
    // by Drop.kind
    short meshes[][EFFECT_DROP_COLLECT_MESHES] = {{1, 2}, {4, 5}, {7, 8}};
    Vector place;
    vector_subtract(
        &place, &camera.position,
        &effect->unit->points[effect->drop_collect_words.point_index]);
    vector_set_length(&place, &place, -0.1F);
    vector_add(&place,
               &effect->unit->points[effect->drop_collect_words.point_index],
               &place);
    for (int i = 0; i < EFFECT_DROP_COLLECT_MESHES; i++) {
        ModelNode *node = model_node_find_inline(
            effect->model, meshes[effect->drop_collect_words.drop_kind][i]);
        if (!node) {
            continue;
        }
        node_texture_animations_tick_and_queue(node);
        matrix_load_base();
        matrix_translate(&place.x);
        matrix_multiply(&camera_matrices.rotation);
        matrix_rotate_z_radians(effect->drop_collect.meshes[i].turn);
        matrix_scale(effect->drop_collect.meshes[i].scale,
                     effect->drop_collect.meshes[i].scale,
                     effect->drop_collect.meshes[i].scale);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states,
                            meshes[effect->drop_collect_words.drop_kind][i],
                            &matrix, effect->drop_collect.meshes[i].alpha);
    }
}

#define EFFECT_ROD_RISE_TILT (TURN_RADIANS / 12)

// raise the rod meshes from Ryu's starting position
void effect_rod_rise_draw(Effect *effect)
{
    short meshes[] = {0xf, 0x10};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    matrix_load_base();
    matrix_translate(&effect->position.x);
    matrix_rotate_y_radians(effect->rod_rise.turn);
    matrix_rotate_x_radians(EFFECT_ROD_RISE_TILT);
    matrix_scale(effect->rod_rise.width_scale, effect->rod_rise.height_scale,
                 effect->rod_rise.width_scale);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    // @hack redundant: two finds fetch each node. one result can cover both
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        // @bug memory: the node is read untested, as in effect_rod_hit_draw
        mesh_queue_unculled(
            effect->model,
            model_node_find_inline(effect->model, meshes[i])->states, meshes[i],
            &matrix, effect->rod_rise.alpha);
    }
}

// the rod's meshes at the CHAR_RYU, turned about y as the camera is
void effect_rod_spread_draw(Effect *effect)
{
    short meshes[] = {0x11, 0x12, 0x13};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    matrix_load_base();
    matrix_translate(effect->other->position);
    matrix_rotate_y(camera.angle_y);
    matrix_scale(effect->rod_spread.width_scale,
                 effect->rod_spread.height_scale,
                 effect->rod_spread.width_scale);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    // @hack redundant: each node is found twice, not once
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find(effect->model, meshes[i]);
        // @bug memory: the node is read untested, as in effect_rod_hit_draw
        mesh_queue_unculled(effect->model, node->states, meshes[i], &matrix,
                            effect->rod_spread.alpha);
    }
}
