// the draws of EFFECT_ONIBI and kind 0xa0

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"

// the trailing copies take the head's matrix and scale it by EFFECT_ONIBI_SCALE
// again. each copy after the first loses a fixed fraction of the first copy's
// scale and alpha
#define EFFECT_ONIBI_SCALE 0.7F
#define EFFECT_ONIBI_TRAIL_COPIES 5
#define EFFECT_ONIBI_TRAIL_ALPHA 0.4F
#define EFFECT_ONIBI_TRAIL_ALPHA_FALL 0.2F
#define EFFECT_ONIBI_TRAIL_SCALE_FALL 0.1F

void effect_onibi_draw(Effect *effect)
{
    short meshes[3] = {0x18, 0x19, 0x1a};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    int tilt;
    int turn;
    Vector toward_camera;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&effect->position.x);
    matrix_scale(EFFECT_ONIBI_SCALE, EFFECT_ONIBI_SCALE, EFFECT_ONIBI_SCALE);
    __declspec(align(16)) Matrix head;
    matrix_current_get(&head);
    // @hack redundant: each mesh of the head takes a fresh copy of head
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, effect->frame, &matrix, effect->fade,
               DRAW_GROUP_FRAME);
    ModelNode *node = model_node_find(effect->model, 0x18);
    if (node) {
        matrix_load(&head);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node->states, 0x18, &matrix, effect->fade,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find(effect->model, 0x19);
    if (node) {
        matrix_load(&head);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node->states, 0x19, &matrix, effect->fade,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find(effect->model, 0x1a);
    if (node) {
        matrix_load(&head);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node->states, 0x1a, &matrix, effect->fade,
                   DRAW_GROUP_FRAME);
    }
    for (int i = 1; i <= EFFECT_ONIBI_TRAIL_COPIES; i++) {
        float alpha =
            (effect->fade -
             (effect->fade * EFFECT_ONIBI_TRAIL_ALPHA_FALL) * (i - 1)) *
            EFFECT_ONIBI_TRAIL_ALPHA;
        float scale = (1.0F - (i - 1) * EFFECT_ONIBI_TRAIL_SCALE_FALL) *
                      EFFECT_ONIBI_SCALE;
        matrix_load(&head);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        floats3_copy(&matrix.m[12], &effect->onibi.past_points[i].x);
        mesh_queue(effect->model, 0, effect->frame, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        node = model_node_find(effect->model, 0x18);
        if (node) {
            mesh_queue(effect->model, node->states, 0x18, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
        node = model_node_find(effect->model, 0x19);
        if (node) {
            mesh_queue(effect->model, node->states, 0x19, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
        node = model_node_find(effect->model, 0x1a);
        if (node) {
            mesh_queue(effect->model, node->states, 0x1a, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
    }
}

#define EFFECT_A0_SCALE 1.2F

void effect_a0_draw(Effect *effect)
{
    int tilt;
    int turn;
    Vector toward_camera;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    matrix_scale(EFFECT_A0_SCALE, EFFECT_A0_SCALE, EFFECT_A0_SCALE);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    // @bug memory: without a node for 0x1b or 0x1c, the draw reads that node's
    // states through null
    ModelNode *node = model_node_find(effect->model, 0x1b);
    mesh_queue(effect->model, node->states, 0x1b, &matrix, 1.0F,
               DRAW_GROUP_FRAME);
    // @hack redundant: the matrix of 0x1b made again for 0x1c
    matrix_load(&facing);
    matrix_scale(EFFECT_A0_SCALE, EFFECT_A0_SCALE, EFFECT_A0_SCALE);
    matrix_current_get(&matrix);
    node = model_node_find(effect->model, 0x1c);
    mesh_queue(effect->model, node->states, 0x1c, &matrix, 1.0F,
               DRAW_GROUP_FRAME);
}
