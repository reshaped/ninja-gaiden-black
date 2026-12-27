// sohei flares, EFFECT_SOHEI_MESH and EFFECT_KATANA_OVERLAY

#include <math.h>
#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "unit/unit.h"

static inline void matrix_rotate_z_radians_by_element(float radians)
{
    float c = cosf(radians);
    float s = sinf(radians);
    rows_rotate_by_element(&matrix_current.m[MATRIX_ROW_X],
                           &matrix_current.m[MATRIX_ROW_Y], s, c);
}

// the turn about x of the second draw of meshes 0x23 and 0x15 to 0x18 below
#define PAIR_TURN (HALF_TURN_RADIANS * 0.6F)

// meshes 0x17, 0x15, 0x19 and 0x1c take the subtractive blend, though 0x19 is
// not drawn here. the draw sets the effect's fade itself, to 0 after age 20
void effect_sohei_magic_flare_draw(Effect *effect)
{
    short meshes[2] = {0x17, 0x15};
    short others[2] = {0x18, 0x16};
    ModelNode *subtracted[2];
    __declspec(align(16)) Matrix matrix;
    for (int i = 0; i < 2; i++) {
        subtracted[i] = model_node_subtractive_queue(effect->model, meshes[i]);
    }
    model_node_subtractive_queue(effect->model, 0x19);
    ModelNode *node_1c = model_node_subtractive_queue(effect->model, 0x1c);
    if (effect->age > 20) {
        effect->fade = 0.0F;
    } else {
        effect->fade = 1.0F - effect->age * 0.05F;
    }
    float scale;
    if (effect->age > 7) {
        float alpha;
        if (effect->age < 10) {
            alpha = 1.0F;
        } else {
            alpha = 1.0F - (effect->age - 10) * 0.18F;
            if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        scale = ((effect->age - 7) * 0.64799994F + 0.7F) * 0.5F;
        for (int i = 0; i < 2; i++) {
            matrix_load_base();
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            matrix_move(&effect->position.x);
            switch (i) {
            case 1:
                matrix_rotate_x_radians_inline(PAIR_TURN);
                break;
            }
            matrix_scale(scale, scale, scale);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x23, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
    }
    scale = (effect->age * 0.128F + 1.0F) * 0.5F;
    const float &scale_1c = scale;
    float alpha;
    if (effect->age > 21) {
        alpha = 0.0F;
    } else {
        alpha = (0.8F - effect->age * (0.8F / 21.0F)) * 0.8F;
    }
    Vector *turn = &effect->sohei_magic_flare.start_turns[0];
    for (int i = 0; i < 2; i++) {
        matrix_load_base();
        matrix_move(&effect->position.x);
        matrix_rotate_z_radians_by_element(turn->z);
        matrix_rotate_y_radians(turn->y);
        matrix_rotate_x_radians_inline(turn->x);
        matrix_scale(scale_1c, scale_1c, scale_1c);
        matrix_current_get(&matrix);
        if (node_1c) {
            mesh_queue(effect->model, node_1c->states, 0x1c, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
        turn++;
    }
    float pair_alpha = 1.0F - effect->age * 0.052F;
    if (pair_alpha < 0.0F) {
        pair_alpha = 0.0F;
    }
    scale = (effect->age * 0.17142858F) * 0.5F;
    for (int i = 0; i < 2; i++) {
        for (int k = 0; k < 2; k++) {
            matrix_load_base();
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            matrix_move(&effect->position.x);
            switch (i) {
            case 1:
                matrix_rotate_x_radians_inline(PAIR_TURN);
                break;
            }
            if (k > 0) {
                matrix_rotate_z_radians_by_element(
                    effect->sohei_magic_flare.spin_turns[i].y);
            } else {
                matrix_rotate_z_radians_by_element(
                    effect->sohei_magic_flare.spin_turns[i].x);
            }
            matrix_scale(scale, scale, scale);
            matrix_current_get(&matrix);
            if (subtracted[k]) {
                mesh_queue(effect->model, subtracted[k]->states, meshes[k],
                           &matrix, pair_alpha, DRAW_GROUP_FRAME);
            }
            mesh_queue(effect->model, 0, others[k], &matrix, pair_alpha,
                       DRAW_GROUP_FRAME);
        }
    }
    const float &shrink_scale = (3.0F - effect->age * 0.05F) * 0.5F;
    matrix_load_base();
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_move(&effect->position.x);
    matrix_scale(shrink_scale, shrink_scale, shrink_scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x20, &matrix, effect->fade, DRAW_GROUP_FRAME);
    float grow_scale = (effect->age * 0.4F + 1.0F) * 0.5F;
    matrix_load_base();
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_move(&effect->position.x);
    matrix_scale(grow_scale, grow_scale, grow_scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x20, &matrix, effect->fade, DRAW_GROUP_FRAME);
}

#define EFFECT_SOHEI_MESH_PART 15

void effect_sohei_mesh_draw(Effect *effect)
{
    float alpha = effect->unit->alpha * effect->fade;
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_multiply(
        &effect->unit->matrices[UNIT_OWN_MATRICES + EFFECT_SOHEI_MESH_PART]);
    matrix_translate_xyz(-0.63F, 0.0F, 1.9F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->unit->model, 0, effect->frame, &matrix, alpha,
               DRAW_GROUP_FRAME);
}

void effect_katana_overlay_draw(Effect *effect)
{
    float alpha = effect->unit->alpha * effect->fade;
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_scale_by(&effect->katana_overlay.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->unit->model, 0, effect->frame, &matrix, alpha,
               DRAW_GROUP_FRAME);
}
