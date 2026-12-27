// the draw of EFFECT_KL_TWIST: some meshes stand along rest_normal, and others
// turn about y to face the camera

#include <math.h>
#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "unit/unit.h"

// @hack redundant: 19 ints nothing reads
static inline void matrix_rotate_y_radians_in_parenthesized(Matrix *matrix,
                                                            float radians)
{
    int unread[19] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    float c = (cosf(radians));
    float s = sinf(radians);
    float x = matrix->m[8];
    float y = matrix->m[9];
    float z = matrix->m[10];
    matrix->m[8] = (matrix->m[0] * s) + (x * c);
    matrix->m[9] = (matrix->m[1] * s) + (y * c);
    matrix->m[10] = (matrix->m[2] * s) + (z * c);
    matrix->m[0] = (((-s) * x) + (matrix->m[0] * c));
    matrix->m[1] = (((-s) * y) + (matrix->m[1] * c));
    matrix->m[2] = (((-s) * z) + (matrix->m[2] * c));
}

// rest_normal is 0, by the bug in the start, and a turn onto a normal of no
// length leaves the upright meshes at about no size. orbit.z, the turn from
// mesh 0x1e to mesh 0x1f, stays 0, so the two stand in one place
void effect_kl_twist_draw(Effect *effect)
{
    short meshes[6] = {0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector to;
    int tilt;
    int turn;
    camera_facing(&effect->position, &to, &tilt, &turn);
    Vector axis;
    vector_cross_inline(&axis, &axis_y, &effect->kl_twist.rest_normal);
    vector_normalize(&axis, &axis);
    matrix_load_base();
    matrix_move(&effect->position.x);
    matrix_rotate_axis_angle_in_inline(
        &matrix_current, &axis.x,
        vector_angle_units(&axis_y, &effect->kl_twist.rest_normal));
    __declspec(align(16)) Matrix upright;
    matrix_current_get(&upright);
    float wide =
        (effect->kl_twist.orbit.x + effect->kl_twist.facing_scale.x) * 0.65F;
    matrix_scale(wide, effect->kl_twist.facing_scale.y * 0.75F, wide);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    vector_scale(&axis, &effect->kl_twist.rest_normal, 0.05F);
    matrix.m[12] += axis.x;
    matrix.m[13] += axis.y;
    matrix.m[14] += axis.z;
    mesh_queue(effect->model, 0, 0x1d, &matrix, effect->kl_twist.facing_scale.w,
               DRAW_GROUP_FRAME);

    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    __declspec(align(16)) Matrix turned;
    matrix_base_get(&turned);
    matrix_copy_rotation(turned.m, effect->unit->matrices[0].m);
    matrix_rotate_y_radians_in_parenthesized(&turned, effect->kl_twist.orbit.y);
    {
        Vector offset;
        vector_set(&offset, 0.0F, 0.0F, effect->kl_twist.orbit.x, 0.0F);
        point_transform_inline(&offset.x, &offset.x, &turned);
        matrix_move(&offset.x);
        matrix_scale_by(&effect->kl_twist.facing_scale.x);
        matrix_current_get(&matrix);
        // @bug memory: here and below, the draw reads states through the node
        // without testing it. model_node_find_inline returns null for a model
        // with no node of the mesh
        mesh_queue(effect->model,
                   model_node_find_inline(effect->model, 0x1e)->states, 0x1e,
                   &matrix, effect->kl_twist.facing_scale.w, DRAW_GROUP_FRAME);
    }
    matrix_load(&facing);
    matrix_rotate_y_radians_in_parenthesized(&turned, effect->kl_twist.orbit.z);
    {
        Vector offset;
        vector_set(&offset, 0.0F, 0.0F, effect->kl_twist.orbit.x, 0.0F);
        point_transform_inline(&offset.x, &offset.x, &turned);
        matrix_move(&offset.x);
        matrix_scale_by(&effect->kl_twist.facing_scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model,
                   model_node_find_inline(effect->model, 0x1f)->states, 0x1f,
                   &matrix, effect->kl_twist.facing_scale.w, DRAW_GROUP_FRAME);
    }
    const Vector *upright_scale = &effect->kl_twist.upright_scale;
    matrix_load(&upright);
    matrix_scale_by(&upright_scale->x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model,
               model_node_find_inline(effect->model, 0x20)->states, 0x20,
               &matrix, upright_scale->w, DRAW_GROUP_FRAME);

    matrix_load(&upright);
    matrix_scale_by(&upright_scale->x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model,
               model_node_find_inline(effect->model, 0x21)->states, 0x21,
               &matrix, upright_scale->w, DRAW_GROUP_FRAME);

    matrix_load(&upright);
    matrix_rotate_y_radians(effect->kl_twist.turn);
    matrix_scale_by(&effect->kl_twist.turning_scale.x);
    matrix_current_get(&matrix);
    vector_scale(&axis, &effect->kl_twist.rest_normal, 0.1F);
    matrix.m[12] += axis.x;
    matrix.m[13] += axis.y;
    matrix.m[14] += axis.z;
    mesh_queue(effect->model,
               model_node_find_inline(effect->model, 0x22)->states, 0x22,
               &matrix, upright_scale->w, DRAW_GROUP_FRAME);
}
