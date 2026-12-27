// the draws of EFFECT_DOKU_BURST on a CHAR_DRAGN, of EFFECT_GUNSHOT and of kind
// 0x5d

#include "camera/view.h"
#include "character/move.h"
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
#include "unit/unit.h"

static inline void matrix_rotate_y_radians_parenthesized(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    rows_rotate_parenthesized(&matrix_current.m[MATRIX_ROW_Z],
                              &matrix_current.m[MATRIX_ROW_X], s, c);
}

// the slot of UNIT_SLOT_MOVES whose move picks the first of the two places
#define EFFECT_DOKU_PLACE_SLOT 2
#define EFFECT_DOKU_NODE_MESHES 5

// the unit move selects one of two fixed world positions. meshes 0x3a and 0x3b
// face the camera using the bearing from the effect point
void effect_doku_burst_dragn_draw(Effect *effect)
{
    short meshes[EFFECT_DOKU_NODE_MESHES] = {0x37, 0x38, 0x39, 0x3a, 0x3b};
    for (unsigned int i = 0; EFFECT_DOKU_NODE_MESHES > i; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector to;
    int tilt;
    int turn;
    camera_facing(&effect->position, &to, &tilt, &turn);
    Vector place;
    if (effect->unit->move ==
        unit_move_for_slot_inline(effect->unit, EFFECT_DOKU_PLACE_SLOT)) {
        vector_set_xyz(&place, -123.15F, 19.72F, -110.95F);
    } else {
        vector_set_xyz(&place, -120.79F, 19.7F, -110.68F);
    }
    place.y += 0.1F;
    __declspec(align(16)) Matrix matrix;
    ModelNode *node = model_node_find_inline(effect->model, meshes[0]);
    if (node) {
        matrix_load_base();
        matrix_move(&place.x);
        matrix_scale(effect->doku_burst.mesh_scales[0].x,
                     effect->doku_burst.mesh_scales[0].x,
                     effect->doku_burst.mesh_scales[0].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[0], &matrix,
                            effect->doku_burst.mesh_scales[0].w);
    }
    node = model_node_find_inline(effect->model, meshes[1]);
    if (node) {
        matrix_load_base();
        matrix_move(&place.x);
        matrix_current_get(&matrix);
        // @bug logic: scaling after the copy leaves the queued matrix unchanged
        matrix_scale(effect->doku_burst.mesh_scales[1].x,
                     effect->doku_burst.mesh_scales[1].x,
                     effect->doku_burst.mesh_scales[1].x);
        mesh_queue_unculled(effect->model, node->states, meshes[1], &matrix,
                            effect->doku_burst.mesh_scales[1].w);
    }
    node = model_node_find_inline(effect->model, meshes[2]);
    if (node) {
        matrix_load_base();
        matrix_move(&place.x);
        matrix_scale(effect->doku_burst.mesh_scales[2].x,
                     effect->doku_burst.mesh_scales[2].x,
                     effect->doku_burst.mesh_scales[2].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[2], &matrix,
                            effect->doku_burst.mesh_scales[2].w);
    }
    matrix_load_base();
    matrix_move(&place.x);
    matrix_scale(effect->doku_burst.mesh_scales[5].x,
                 effect->doku_burst.mesh_scales[5].x,
                 effect->doku_burst.mesh_scales[5].x);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x3c, &matrix,
                        effect->doku_burst.mesh_scales[5].w);
    node = model_node_find_inline(effect->model, meshes[3]);
    if (node) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_move(&place.x);
        matrix_scale(effect->doku_burst.mesh_scales[3].x,
                     effect->doku_burst.mesh_scales[3].y,
                     effect->doku_burst.mesh_scales[3].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[3], &matrix,
                            effect->doku_burst.mesh_scales[3].w);
    }
    node = model_node_find_inline(effect->model, meshes[4]);
    if (node) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_move(&place.x);
        matrix_scale(effect->doku_burst.mesh_scales[4].x,
                     effect->doku_burst.mesh_scales[4].y,
                     effect->doku_burst.mesh_scales[4].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[4], &matrix,
                            effect->doku_burst.mesh_scales[4].w);
    }
}

// every mesh stands 0.1 from the effect's point toward the camera. the flash
// keeps the unit's turn, and the rest face the camera
void effect_gunshot_draw(Effect *effect)
{
    float per_step = 1.0F / effect->life;
    float gone = (effect->age - 1) * per_step;
    float left = 1.0F - gone;
    float alpha = 1.0F - (effect->age * per_step * 0.4F);
    Vector to_camera;
    vector_subtract(&to_camera, &camera.position, &effect->position);
    short mesh = effect->gunshot_words.flash_mesh;
    vector_normalize(&to_camera, &to_camera);
    Vector offset;
    vector_scale(&offset, &to_camera, 0.1F);
    Vector nearer;
    vector_add(&nearer, &effect->position, &offset);
    matrix_load_at(&effect->unit->matrices[0], &nearer.x);
    matrix_rotate_y_radians(-QUARTER_TURN_RADIANS);
    matrix_rotate_z(-camera.angle_x);
    matrix_scale_by(&effect->gunshot.flash_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, mesh, &matrix, alpha, DRAW_GROUP_FRAME);

    float scale = gone * 0.8F + 0.1F;
    matrix_load_at(&camera_matrices.rotation, &nearer.x);
    matrix_rotate_z_radians(effect->gunshot.growing_turn);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x3a, &matrix, alpha * 0.6F, DRAW_GROUP_FRAME);

    scale = left * 0.5F + 0.1F;
    matrix_load_at(&camera_matrices.rotation, &nearer.x);
    matrix_rotate_z_radians(effect->gunshot.shrinking_turn);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x3a, &matrix, alpha * 0.4F, DRAW_GROUP_FRAME);

    matrix_load_at(&camera_matrices.rotation, &nearer.x);
    matrix_rotate_z_radians(effect->gunshot.steady_turn);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x39, &matrix, alpha * 0.8F, DRAW_GROUP_FRAME);
}

void effect_5d_draw(Effect *effect)
{
    Model *model = effect->unit->model;
    __declspec(align(16)) Matrix space;
    for (int i = 0; i < 4; i++) {
        vector_copy((Vector *)&space.m[i * 4], &effect->kind_5d.space_rows[i]);
    }
    Vector *at = &effect->position;
    matrix_load_at(&space, &at->x);
    matrix_scale(1.3F, 1.3F, 1.3F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(model, 0, effect->frame, &matrix, effect->fade,
               DRAW_GROUP_FRAME);

    short mesh = effect->age % 2 + 1;
    float scale = effect->age * 0.1F + 1.0F;
    matrix_load_at(&space, &at->x);
    matrix_scale(scale, scale, scale);
    matrix_rotate_y_radians_parenthesized(QUARTER_TURN_RADIANS);
    matrix_current_get(&matrix);
    mesh_queue(model, 0, mesh, &matrix, effect->fade * 0.6F, DRAW_GROUP_FRAME);

    matrix_load_at(&space, &at->x);
    matrix_scale(0.35F, 0.35F, 0.35F);
    matrix_rotate_y_radians_parenthesized(-QUARTER_TURN_RADIANS);
    matrix_rotate_x(camera.angle_y);
    short turn = -camera.angle_x;
    float s, c;
    sin_cos_single(angle_radians(turn), &s, &c);
    rows_rotate_parenthesized(&matrix_current.m[MATRIX_ROW_Z],
                              &matrix_current.m[MATRIX_ROW_X], s, c);
    matrix_current_get(&matrix);
    mesh_queue(model, 0, 6, &matrix, effect->fade * 0.6F, DRAW_GROUP_FRAME);
}
