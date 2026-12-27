// the draw of EFFECT_SWAT, but for its flash and an ITEM_M_STICK's glow

#include <math.h>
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
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_swat_ball_draw(Effect *effect);

void effect_swat_draw(Effect *effect)
{
    switch (effect->swat_words.state) {
    case EFFECT_SWAT_FLASH:
        effect_swat_flash_draw(effect);
        break;
    case EFFECT_SWAT_STICK: {
        if (effect->unit->kind == ITEM_M_STICK) {
            effect_stick_glow_draw(effect);
            break;
        }
        float alpha = effect->unit->alpha * effect->fade;
        Model *model = effect->unit->model;
        Vector position;
        position.x = effect->unit->position[0];
        position.y = effect->unit->position[1];
        position.z = effect->unit->position[2];
        matrix_load_at(&effect->unit->matrices[0], &position.x);
        matrix_scale(0.17F, 0.17F, 0.17F);
        matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_x(camera.angle_y);
        matrix_translate_xyz(-0.6F, 0.0F, 0.0F);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        mesh_queue(model, 0, effect->frame, &matrix, alpha, DRAW_GROUP_FRAME);
        break;
    }
    case EFFECT_SWAT_BALL:
        effect_swat_ball_draw(effect);
        break;
    }
}

static inline void matrix_rows_rotate_radians_parenthesized(Matrix *matrix,
                                                            int row, int other,
                                                            float radians)
{
    float c = cosf(radians);
    float s = sinf(radians);
    // @hack redundant: three ints nothing reads
    int unread[3] = {0, 0, 0};
    rows_rotate_parenthesized(&matrix->m[row], &matrix->m[other], s, c);
}

// squared camera distances for the start and end of the fade
#define EFFECT_SWAT_BALL_FADE_SQUARED 6.0F
#define EFFECT_SWAT_BALL_GONE_SQUARED 2.0F
// copies of mesh 0 at 60-degree intervals
#define EFFECT_SWAT_BALL_COPIES 5

void effect_swat_ball_draw(Effect *effect)
{
    short meshes[] = {1, 2, 4, 5};
    float distance_squared =
        vector_distance_squared_inline(&camera.position, &effect->position);
    float near_fade = 1.0F;
    if (distance_squared < EFFECT_SWAT_BALL_GONE_SQUARED) {
        // @hack redundant: fade cleared before effects_update sets it again
        effect->fade = 0.0F;
    }
    if (distance_squared < EFFECT_SWAT_BALL_FADE_SQUARED) {
        // @hack spelling: extra parentheses around the fade, mesh 4's alpha
        // and the z product below
        near_fade =
            (1.0F - ((EFFECT_SWAT_BALL_FADE_SQUARED - distance_squared) *
                     (1.0F / (EFFECT_SWAT_BALL_FADE_SQUARED -
                              EFFECT_SWAT_BALL_GONE_SQUARED))));
        if (near_fade > 1.0F) {
            near_fade = 1.0F;
        } else if (near_fade < 0.0F) {
            near_fade = 0.0F;
        }
    }
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward, &tilt, &turn);
    matrix_load_base();
    matrix_move(&effect->position.x);
    // @hack redundant: placed, the base at the point, which nothing reads
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    // @hack redundant: 23 pointers nothing reads
    const float *unread_pointers[23] = {&matrix_current.m[15],
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0};
    __declspec(align(16)) Matrix matrix;

    matrix_load(&facing);
    matrix_rows_rotate_radians_parenthesized(
        &matrix_current, MATRIX_ROW_X, MATRIX_ROW_Y, effect->swat.mesh_3_turn);
    matrix_scale_by(&effect->swat.every_phase_scale.x);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 3, &matrix,
                        near_fade * effect->swat.every_phase_scale.w);
    if (effect->swat_words.phase == EFFECT_SWAT_BALL_STARTED) {
        matrix_load(&facing);
        matrix_rotate_z_radians(effect->swat.mesh_6_turn);
        matrix_scale_by(&effect->swat.started_scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, 6, &matrix,
                            near_fade * effect->swat.every_phase_scale.w);
        // @hack redundant: here and below, the code finds the node again after
        // the loop already found it
        ModelNode *node = model_node_find_inline(effect->model, 4);
        if (node) {
            matrix_load(&facing);
            matrix_scale_by(&effect->swat.started_scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, node->states, 4, &matrix,
                                (((near_fade * effect->swat.started_scale.w))));
        }
        node = model_node_find_inline(effect->model, 5);
        if (node) {
            matrix_load(&facing);
            matrix_scale_by(&effect->swat.started_scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, node->states, 5, &matrix,
                                near_fade * effect->swat.started_scale.w);
        }
    }
    if (effect->swat_words.phase != EFFECT_SWAT_BALL_STARTED) {
        for (int i = 0; i < EFFECT_SWAT_BALL_COPIES; i++) {
            float angle =
                ((float)i) * (TURN_RADIANS / 6) + effect->swat.mesh_0_turn;
            matrix_load(&facing);
            matrix_rows_rotate_radians_parenthesized(
                &matrix_current, MATRIX_ROW_X, MATRIX_ROW_Y, angle);
            // @hack spelling: matrix_scale_by written out, not called
            const Vector *scale = &effect->swat.thrown_scale;
            float *m = matrix_current.m;
            for (int column = 0; column < 3; column++, m++) {
                m[MATRIX_ROW_X] *= scale->x;
                m[MATRIX_ROW_Y] *= scale->y;
                m[MATRIX_ROW_Z] = (m[MATRIX_ROW_Z] * scale->z);
            }
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, 0, &matrix,
                                near_fade * scale->w);
        }
        ModelNode *node = model_node_find_inline(effect->model, 1);
        if (node) {
            matrix_load(&facing);
            matrix_scale_by(&effect->swat.thrown_scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, node->states, 1, &matrix,
                                near_fade * effect->swat.thrown_scale.w);
        }
        node = model_node_find_inline(effect->model, 2);
        if (node) {
            matrix_load(&facing);
            matrix_scale_by(&effect->swat.thrown_scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, node->states, 2, &matrix,
                                near_fade * effect->swat.thrown_scale.w);
        }
    }
    if (effect->swat_words.phase == EFFECT_SWAT_BALL_BURST_MOVE &&
        effect->swat_words.touched_player == 1) {
        Unit *other = effect->other;
        if (other && other->kind == CHAR_S_SWA && other->shown) {
            ModelNode *node = model_node_find_inline(other->model, 0x1e);
            if (node) {
                matrix_load(&facing);
                matrix_scale_by(&effect->swat.thrown_scale.x);
                matrix_scale(1.2F, 1.2F, 1.2F);
                matrix_current_get(&matrix);
                mesh_queue_unculled(
                    effect->other->model, node->states, 0x1e, &matrix,
                    near_fade * effect->swat.thrown_scale.w * 0.7F);
            }
        }
        for (int i = 0; i < effect->swat_words.spark_count; i++) {
            ModelNode *node = model_node_find_inline(effect->model, 5);
            if (node) {
                matrix_load(&facing);
                matrix_move(&effect->swat.sparks[i].x);
                matrix_current_get(&matrix);
                mesh_queue_unculled(effect->model, node->states, 5, &matrix,
                                    near_fade * effect->swat.sparks[i].w);
            }
        }
    }
}
