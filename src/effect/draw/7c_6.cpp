// the draw of EFFECT_MARUB_PILLAR, and EFFECT_DEFLECT's draw on a CHAR_MARUB

#include "effect/draw.h"
#include "effect/effect.h"
#include "file/loaded.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/distortion.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "system/main.h"
#include "unit/unit.h"

static inline void matrix_rotate_x_radians_by_rows(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    rows_rotate(&matrix_current.m[MATRIX_ROW_Y],
                &matrix_current.m[MATRIX_ROW_Z], s, c);
}

// the steps the two copies of mesh 0x69 take to rise to their full height
#define EFFECT_MARUB_PILLAR_GROWTH_STEPS 20

// two copies of mesh 0x69 rise an eighth of a turn apart about y. the start
// also makes a node for mesh 0x59, which animates and never draws
void effect_marub_pillar_draw(Effect *effect)
{
    float size = effect->marub_pillar.pillar_size;
    ModelNode **at = &effect->nodes[0];
    for (int i = 0; i < 2; i++, at++) {
        if (*at) {
            if ((*at)->animations && !world_paused) {
                texture_animations_tick((*at)->animations);
            }
            texture_animations_queue(&(*at)->states, (*at)->animations);
        }
    }
    float grown = effect->age * (1.0F / EFFECT_MARUB_PILLAR_GROWTH_STEPS);
    if (grown > 1.0F) {
        grown = 1.0F;
    } else if (grown < 0.0F) {
        grown = 0.0F;
    }
    Vector point;
    floats3_copy_stepped(&point.x, &effect->position.x);
    point.y += 0.2F;
    matrix_load_base();
    matrix_move(&point.x);
    matrix_scale(size, size, size);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x68, &matrix, effect->fade, DRAW_GROUP_FRAME);
    float flat = size * 2.2F;
    point.y -= 0.05F;
    matrix_load_base();
    matrix_rotate_x_radians_by_rows(QUARTER_TURN_RADIANS);
    matrix_move(&point.x);
    matrix_scale(flat, flat, flat);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x66, &matrix, effect->fade, DRAW_GROUP_FRAME);
    flat = size * 2.0F;
    point.y -= 0.1F;
    matrix_load_base();
    matrix_rotate_x_radians_by_rows(QUARTER_TURN_RADIANS);
    matrix_move(&point.x);
    matrix_scale(flat, flat, flat);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x5e, &matrix, effect->fade, DRAW_GROUP_FRAME);
    if (!effect->nodes[0]) {
        return;
    }
    for (int copy = 0; copy < 2; copy++) {
        matrix_load_base();
        matrix_move(&effect->position.x);
        matrix_rotate_y_radians(copy * (TURN_RADIANS / 8));
        float wide = size * 1.5F;
        float *m = matrix_current.m;
        m[0] *= wide;
        m[4] = m[4] * wide * grown * 1.5F;
        m[8] *= wide;
        m[1] *= wide;
        m[5] = m[5] * wide * grown * 1.5F;
        m[9] *= wide;
        m[2] *= wide;
        m[6] = m[6] * wide * grown * 1.5F;
        m[10] *= wide;
        matrix_current_get(&matrix);
        mesh_queue(effect->model, effect->nodes[0]->states, 0x69, &matrix,
                   effect->fade, DRAW_GROUP_FRAME);
    }
}

// mesh 0x7f animates offscreen. meshes 0x80 through 0x82 use the first model
// nodes. effect_deflect_s_aru_draw uses the nodes allocated at startup. with no
// free distortion slot, only 0x7e and 0x80 through 0x82 draw
void effect_deflect_marub_draw(Effect *effect)
{
    short meshes[4] = {0x7f, 0x80, 0x81, 0x82};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    float alpha;
    float scale;
    __declspec(align(16)) Matrix matrix;
    if (effect->age < EFFECT_DEFLECT_FIRST_STEPS) {
        scale = (effect->age * 0.18F + 0.7F) * 0.8F;
        alpha = 1.0F - effect->age * 0.1F;
        matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x7e, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    if (effect->age >= EFFECT_DEFLECT_LATER_STEPS) {
        return;
    }
    scale = (effect->age * 0.20333333F + 0.7F) * 0.8F;
    alpha = 1.0F - effect->age * (1.0F / EFFECT_DEFLECT_LATER_STEPS);
    matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    // @bug memory: a model with no node for mesh 0x80, 0x81 or 0x82 makes one
    // of these read states through null. the loop above tests for that
    //
    // @hack redundant: the three nodes found again after the loop
    mesh_queue(effect->model, model_node_find(effect->model, 0x80)->states,
               0x80, &matrix, effect->fade, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, model_node_find(effect->model, 0x81)->states,
               0x81, &matrix, effect->fade, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, model_node_find(effect->model, 0x82)->states,
               0x82, &matrix, alpha, DRAW_GROUP_FRAME);
    if (system_state.unk_f4) {
        return;
    }
    Distortion *distortion = distortion_new();
    if (!distortion) {
        return;
    }
    short mesh;
    unsigned short age = effect->age;
    if (age < EFFECT_DEFLECT_RUN_FADE_AGE) {
        mesh = age + EFFECT_RUN_FIRST_MESH;
        if (age >= EFFECT_RUN_LAST_MESH - EFFECT_RUN_FIRST_MESH) {
            mesh = EFFECT_RUN_LAST_MESH;
        }
        alpha = 1.0F;
    } else {
        mesh = EFFECT_RUN_LAST_MESH;
        alpha = 1.0F - (age - EFFECT_DEFLECT_RUN_FADE_AGE) * 0.167F;
    }
    scale = (age * 0.1F + 1.0F) * 0.8F;
    matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue((Model *)loaded_files[LOADED_MODEL].data, 0, mesh, &matrix,
               alpha * 0.7F, DRAW_GROUP_FRAME);
    // @hack redundant: reread the same age for the distortion
    age = effect->age;
    if (age > EFFECT_DEFLECT_DISTORTION_FADE_AGE) {
        alpha = 1.0F - (age - EFFECT_DEFLECT_DISTORTION_FADE_AGE) * 0.2F;
    } else {
        alpha = 1.0F;
    }
    scale = (age * 0.1F + 1.0F) * 0.8F;
    matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    distortion->alpha = alpha;
    ModelNode *node =
        model_node_distortion_queue((Model *)loaded_files[LOADED_MODEL].data,
                                    EFFECT_DISTORTED_MESH, distortion);
    if (node && node->states) {
        mesh_queue((Model *)loaded_files[LOADED_MODEL].data, node->states,
                   EFFECT_DISTORTED_MESH, &matrix, alpha, DRAW_GROUP_FRAME);
    }
}
