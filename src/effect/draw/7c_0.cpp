// the draws of EFFECT_MARUB_BALL and EFFECT_MARUB_BALL_BURST

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"

// mesh 0x4e, and two copies of 0x51 that turn opposite ways about z. the
// start's nodes for meshes 0x4f and 0x50 animate and never draw
void effect_marub_ball_draw(Effect *effect)
{
    short meshes[2] = {0x4e, 0x51};
    ModelNode *node_51 = model_node_find(effect->model, meshes[1]);
    ModelNode **nodes = &effect->nodes[0];
    ModelNode *first = nodes[0];
    ModelNode **at = nodes;
    for (int i = 0; i < 3; i++, at++) {
        ModelNode *node = *at;
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    const Vector *point = &effect->position;
    matrix_load_base();
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_move(&point->x);
    matrix_scale(0.5F, 0.5F, 0.5F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    // @bug memory: allocation failure leaves nodes[0] null. the loop above
    // checks it, but this draw still dereferences first
    mesh_queue(effect->model, first->states, meshes[0], &matrix, effect->fade,
               DRAW_GROUP_FRAME);
    matrix_load_base();
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_rows_rotate_radians(&matrix_current, MATRIX_ROW_X, MATRIX_ROW_Y,
                               effect->marub_ball.copy_turn);
    matrix_move(&point->x);
    matrix_scale(0.6F, 0.6F, 0.6F);
    matrix_current_get(&matrix);
    // @bug memory: a model with no node for mesh 0x51 leaves node_51 null, and
    // both copies read its states through it
    mesh_queue(effect->model, node_51->states, meshes[1], &matrix, effect->fade,
               DRAW_GROUP_FRAME);
    matrix_load_base();
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_rows_rotate_radians(&matrix_current, MATRIX_ROW_X, MATRIX_ROW_Y,
                               effect->marub_ball.other_copy_turn);
    matrix_move(&point->x);
    matrix_scale(0.6F, 0.6F, 0.6F);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_51->states, meshes[1], &matrix, effect->fade,
               DRAW_GROUP_FRAME);
}

#define EFFECT_MARUB_BALL_BURST_PAIR_STEPS 20 // mesh 0x5b draws in these
// meshes 0x5c, 0x55 and 0x56 draw past this age
#define EFFECT_MARUB_BALL_BURST_LATE_AGE 8

// meshes 0x55 and 0x56 animate even before they draw
void effect_marub_ball_burst_draw(Effect *effect)
{
    short meshes[2] = {0x55, 0x56};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @bug memory: a model with no node for mesh 0x55 or 0x56 leaves one of
    // these null. the loop above tests for that, and the draws below don't
    //
    // @hack redundant: both nodes found again after the loop
    ModelNode *node_55 = model_node_find_inline(effect->model, 0x55);
    ModelNode *node_56 = model_node_find_inline(effect->model, 0x56);
    Vector point;
    vector_copy3(&point, &effect->position);
    point.y += 0.2F;
    // @hack redundant: consecutive draws reload pair_alpha and column_alpha
    // even when alpha already holds the right value
    float alpha = effect->marub_ball_burst.spread_alpha;
    __declspec(align(16)) Matrix matrix;
    matrix_load_base();
    point.y -= 0.05F;
    matrix_move(&point.x);
    point.y += 0.05F;
    matrix_scale_by(&effect->marub_ball_burst.spread_scale.x);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x58, &matrix, alpha);
    if (effect->age < EFFECT_MARUB_BALL_BURST_PAIR_STEPS) {
        alpha = effect->marub_ball_burst.pair_alpha;
        matrix_load_base();
        matrix_move(&point.x);
        matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_z_radians(effect->marub_ball_burst.pair_turn);
        matrix_scale_by(&effect->marub_ball_burst.pair_scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, 0x5b, &matrix, alpha);
        alpha = effect->marub_ball_burst.pair_alpha;
        matrix_load_base();
        {
            const Vector *offset = &point;
            matrix_current.m[12] = (matrix_current.m[12] + offset->x);
            matrix_current.m[13] += offset->y;
            matrix_current.m[14] += offset->z;
        }
        matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_z_radians(effect->marub_ball_burst.other_pair_turn);
        matrix_scale_by(&effect->marub_ball_burst.pair_scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, 0x5b, &matrix, alpha);
    }
    alpha = effect->marub_ball_burst.flat_mesh_alpha;
    float scale_x = effect->marub_ball_burst.spread_scale.x * 2.5F;
    float scale_y = effect->marub_ball_burst.spread_scale.z * 2.5F;
    float scale_z = 1.0F;
    matrix_load_base();
    matrix_move(&point.x);
    matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x5e, &matrix, alpha);
    if (effect->age <= EFFECT_MARUB_BALL_BURST_LATE_AGE) {
        return;
    }
    scale_x = effect->marub_ball_burst.facing_column_width * 2.0F;
    scale_y = 4.5F;
    scale_z = 2.0F;
    alpha = effect->marub_ball_burst.column_alpha;
    matrix_load_base();
    matrix_rotate_y(camera.angle_y);
    matrix_move(&point.x);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x5c, &matrix, alpha);
    alpha = effect->marub_ball_burst.column_alpha;
    scale_x = effect->marub_ball_burst.column_widths[0];
    scale_y = 1.5F;
    scale_z = effect->marub_ball_burst.column_widths[0];
    matrix_load_base();
    matrix_move(&point.x);
    matrix_rotate_y_radians(effect->marub_ball_burst.column_turns.x);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_55->states, 0x55, &matrix, alpha);
    alpha = effect->marub_ball_burst.column_alpha;
    scale_x = effect->marub_ball_burst.column_widths[1];
    scale_y = 1.5F;
    scale_z = effect->marub_ball_burst.column_widths[1];
    matrix_load_base();
    matrix_move(&point.x);
    matrix_rotate_y_radians(effect->marub_ball_burst.column_turns.y);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_56->states, 0x56, &matrix, alpha);
    alpha = effect->marub_ball_burst.column_alpha;
    scale_x = effect->marub_ball_burst.column_widths[2];
    scale_y = 1.5F;
    scale_z = effect->marub_ball_burst.column_widths[2];
    matrix_load_base();
    matrix_move(&point.x);
    matrix_rotate_y_radians(effect->marub_ball_burst.column_turns.z);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_55->states, 0x55, &matrix, alpha);
    alpha = effect->marub_ball_burst.column_alpha;
    scale_x = effect->marub_ball_burst.column_widths[3];
    scale_y = 1.5F;
    scale_z = effect->marub_ball_burst.column_widths[3];
    matrix_load_base();
    matrix_move(&point.x);
    matrix_rotate_y_radians(effect->marub_ball_burst.column_turns.w);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_56->states, 0x56, &matrix, alpha);
}
