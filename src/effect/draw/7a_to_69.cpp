// ice shards, bone trails, bone bursts and EFFECT_VELOCITY_ALIGNED

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/unit.h"

// squared camera distances. fade reaches zero inside the nearer limit
#define EFFECT_FURAU_ICE_PIECE_FADE_FROM 8.0F
#define EFFECT_FURAU_ICE_PIECE_GONE_WITHIN 4.0F
#define EFFECT_FURAU_ICE_PIECE_DRAWN_ABOVE 0.01F

void effect_furau_ice_piece_draw(Effect *effect)
{
    ModelNode *node = model_node_find(effect->model, 0x50);
    float distance_squared =
        vector_distance_squared_inline(&camera.position, &effect->position);
    float near_alpha = 1.0F;
    if (distance_squared < EFFECT_FURAU_ICE_PIECE_GONE_WITHIN) {
        effect->fade = 0.0F;
    }
    if (distance_squared < EFFECT_FURAU_ICE_PIECE_FADE_FROM) {
        near_alpha =
            1.0F - (EFFECT_FURAU_ICE_PIECE_FADE_FROM - distance_squared) *
                       (1.0F / (EFFECT_FURAU_ICE_PIECE_FADE_FROM -
                                EFFECT_FURAU_ICE_PIECE_GONE_WITHIN));
        if (near_alpha > 1.0F) {
            near_alpha = 1.0F;
        } else if (near_alpha < 0.0F) {
            near_alpha = 0.0F;
        }
    }
    float alpha = effect->fade * near_alpha;
    if (alpha > EFFECT_FURAU_ICE_PIECE_DRAWN_ABOVE) {
        matrix_load_base();
        matrix_rotate_z_radians(effect->angles[2]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_move(&effect->position.x);
        matrix_scale_by(&effect->furau_ice.mesh_scale.x);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        // @bug memory: for a model with no node of mesh 0x50, model_node_find
        // returns null, and the draw reads states through it
        mesh_queue(effect->model, node->states, 0x50, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    }
}

void effect_bone_tail_draw(Effect *effect)
{
    if (effect->bone_tail.tail_scale.z > 0.0F) {
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_rotate_y_radians(HALF_TURN_RADIANS);
        matrix_scale_by(&effect->bone_tail.tail_scale.x);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 1, &matrix, 1.0F, DRAW_GROUP_FRAME);
    }
}

void effect_bone_burst_draw(Effect *effect)
{
    Vector raised;
    vector_copy3(&raised, &effect->position);
    raised.y += 0.1F;
    matrix_load_at(&effect->unit->matrices[0], &raised.x);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    const float *scale = &effect->bone_burst.first_scale.x;
    float *m = matrix_current.m;
    for (int i = 0; i < 3; i++, m++) {
        m[0] *= scale[0];
        m[4] *= scale[1];
        m[8] *= scale[2];
    }
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x4d, &matrix,
               effect->bone_burst.first_scale.w, DRAW_GROUP_FRAME);
    // @hack redundant: raised worked out again
    vector_copy3(&raised, &effect->position);
    raised.y += 0.1F;
    matrix_load_at(&effect->unit->matrices[0], &raised.x);
    matrix_scale_by(&effect->bone_burst.second_scale.x);
    matrix_current_get(&matrix);
    ModelNode *node = model_node_find(effect->model, 0x4c);
    // @bug memory: for a model with no node of mesh 0x4c, model_node_find
    // returns null, and the draw reads states through it
    mesh_queue(effect->model, node->states, 0x4c, &matrix,
               effect->bone_burst.second_scale.w, DRAW_GROUP_FRAME);
}

void effect_69_draw(Effect *effect)
{
    matrix_load_base();
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_move(&effect->position.x);
    matrix_scale(0.8F, 0.8F, 0.8F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, effect->frame, &matrix, effect->fade,
               DRAW_GROUP_FRAME);
}
