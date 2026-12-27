// the draw of EFFECT_UNAGI_BALL

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "unit/unit.h"

void effect_unagi_ball_flight_draw(Effect *effect);

void effect_unagi_ball_draw(Effect *effect)
{
    switch (effect->unagi_ball_words.state) {
    case EFFECT_UNAGI_BALL_FLIGHT:
        effect_unagi_ball_flight_draw(effect);
        return;
    case EFFECT_UNAGI_BALL_HIT:
        return;
    case 2:
        return;
    default:
        effect_release(effect);
        return;
    }
}

// the last age at which the throw's two meshes show, one of them flat on the
// screen, and the age at which their alpha would reach 0
#define EFFECT_UNAGI_BALL_THROW_LAST_AGE 8
#define EFFECT_UNAGI_BALL_THROW_FADE_STEPS 9.0F

// the ball is meshes 0x31 to 0x34, 0x37 and 0x38, at other. the throw is 0x35
// and another 0x37, at the unit's EFFECT_UNAGI_BALL_THROW_PART
void effect_unagi_ball_flight_draw(Effect *effect)
{
    ModelNode *node;
    short meshes[] = {0x2d, 0x2e, 0x2f}; // this draw queues none of them
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @hack redundant: the next write replaces the camera-facing matrix in
    // at_other before use
    Vector toward;
    int tilt;
    int turn;
    camera_facing(&effect->other->positions[0], &toward, &tilt, &turn);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&effect->other->positions[0].x);
    __declspec(align(16)) Matrix at_other;
    matrix_current_get(&at_other);
    __declspec(align(16)) Matrix matrix;
    if (effect->age <= EFFECT_UNAGI_BALL_THROW_LAST_AGE &&
        effect->unagi_ball_words.item_move != EFFECT_UNAGI_BALL_BURST_MOVE) {
        Vector offset;
        offset.x = 0.0F;
        offset.y = 0.0F;
        offset.z = 0.7F;
        offset.w = 1.0F;
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES +
                                                EFFECT_UNAGI_BALL_THROW_PART]);
        Vector point;
        matrix_current_transform_point(&point.x, &offset.x);
        float alpha =
            1.0F -
            (FLOAT_QUOTIENT(effect->age, EFFECT_UNAGI_BALL_THROW_FADE_STEPS));
        matrix_push_base();
        matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
        matrix_product(&matrix_current, &matrix_current,
                       &camera_matrices.plain_projection);
        __declspec(align(16)) Matrix to_screen;
        matrix_current_get(&to_screen);
        matrix_stack_pop();
        Vector screen;
        point_transform_inline(&screen.x, &point.x, &to_screen);
        // @bug logic: no check for zero or negative w. behind the camera, a
        // negative w mirrors mesh 0x35 across the centre of the screen
        vector_scale_all(&screen, &screen, 1.0F / screen.w);
        // @hack type: x and y are declared short, not int
        short x = float_to_int(present_parameters.BackBufferWidth *
                               ((screen.x + 1.0F) * 0.5F));
        short y = float_to_int(present_parameters.BackBufferHeight *
                               (1.0F - ((screen.y + 1.0F) * 0.5F)));
        matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, 0.2F, x, y);
        mesh_queue(effect->model, 0, 0x35, &matrix, alpha, DRAW_GROUP_FRAME);
        matrix_load_at(&effect->unit->matrices[0], &point.x);
        matrix_rotate_by(
            effect->unit
                ->matrices[UNIT_OWN_MATRICES + EFFECT_UNAGI_BALL_THROW_PART]
                .m);
        matrix_scale_by(&effect->unagi_ball.throw_scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x37, &matrix, alpha * 0.7F,
                   DRAW_GROUP_FRAME);
    }
    matrix_load_at(&effect->other->matrices[0], effect->other->position);
    matrix_current_get(&at_other);
    node = model_node_find_inline(effect->model, 0x31);
    if (node) {
        // @hack redundant: each if (node) block here and below builds the same
        // matrix. one copy before the lookups covers all of them
        matrix_load(&at_other);
        matrix_scale_by(&effect->unagi_ball.ball_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->unagi_ball.ball_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, 0x31, 0.0F);
        mesh_queue(model, states, 0x31, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, 0x32);
    if (node) {
        matrix_load(&at_other);
        matrix_scale_by(&effect->unagi_ball.ball_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->unagi_ball.ball_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, 0x32, 0.0F);
        mesh_queue(model, states, 0x32, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, 0x33);
    if (node) {
        matrix_load(&at_other);
        matrix_scale_by(&effect->unagi_ball.ball_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->unagi_ball.ball_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, 0x33, 0.0F);
        mesh_queue(model, states, 0x33, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, 0x34);
    if (node) {
        matrix_load(&at_other);
        matrix_scale_by(&effect->unagi_ball.ball_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->unagi_ball.ball_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, 0x34, 0.0F);
        mesh_queue(model, states, 0x34, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, 0x37);
    if (node) {
        matrix_load(&at_other);
        matrix_scale_by(&effect->unagi_ball.ball_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->unagi_ball.ball_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, 0x37, 0.0F);
        mesh_queue(model, states, 0x37, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, 0x38);
    if (node) {
        matrix_load(&at_other);
        matrix_scale_by(&effect->unagi_ball.ball_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->unagi_ball.ball_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, 0x38, 0.0F);
        mesh_queue(model, states, 0x38, &matrix, alpha, DRAW_GROUP_FRAME);
    }
}
