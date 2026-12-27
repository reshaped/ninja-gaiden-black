// the draw of EFFECT_DOKU, but for EFFECT_DOKU_HOMING and a CHAR_DRAGN's
// EFFECT_DOKU_BURST

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "file/loaded.h"
#include "game/play.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/distortion.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_doku_fire_draw(Effect *effect);
void effect_doku_burst_draw(Effect *effect);
void effect_doku_flash_draw(Effect *effect);

void effect_doku_draw(Effect *effect)
{
    switch (effect->doku_words.state) {
    case EFFECT_DOKU_FIRE:
        effect_doku_fire_draw(effect);
        break;
    case EFFECT_DOKU_BURST:
        if (effect->unit->kind == CHAR_DRAGN) {
            effect_doku_burst_dragn_draw(effect);
        } else {
            effect_doku_burst_draw(effect);
        }
        break;
    case EFFECT_DOKU_DEFLECT:
        effect_doku_deflect_draw(effect);
        break;
    case EFFECT_DOKU_PUFFS:
    case EFFECT_DOKU_SOUNDING:
        break;
    case EFFECT_DOKU_FLASH:
        effect_doku_flash_draw(effect);
        break;
    case EFFECT_DOKU_HOMING:
        effect_doku_homing_draw(effect);
        break;
    default:
        effect_release(effect);
        break;
    }
}

void effect_doku_fire_draw(Effect *effect)
{
    ModelNode *node = model_node_find_inline(effect->model, 0x40);
    if (node) {
        node_texture_animations_tick_and_queue(node);
    }
    // @hack redundant: the second lookup returns the same node
    node = model_node_find_inline(effect->model, 0x40);
    if (!node) {
        return;
    }
    Vector toward;
    int tilt;
    int turn;
    camera_facing(&effect->unit->positions[0], &toward, &tilt, &turn);
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 1]);
    matrix_rotate_z(-tilt);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node->states, 0x40, &matrix,
                        effect->doku_fire.alpha);
}

// mesh_scales are those of meshes 0x4d to 0x52, in order
void effect_doku_burst_draw(Effect *effect)
{
    short meshes[] = {0x4d, 0x4e, 0x4f, 0x50, 0x51};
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
    Vector raised;
    vector_copy3(&raised, &effect->position);
    raised.y += 0.1F;
    __declspec(align(16)) Matrix matrix;
    // @hack redundant: here and below, nodes found again after the loop
    ModelNode *node = model_node_find_inline(effect->model, 0x4d);
    if (node) {
        matrix_load_base();
        matrix_move(&raised.x);
        matrix_scale(effect->doku_burst.mesh_scales[0].x,
                     effect->doku_burst.mesh_scales[0].x,
                     effect->doku_burst.mesh_scales[0].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, 0x4d, &matrix,
                            effect->doku_burst.mesh_scales[0].w);
    }
    node = model_node_find_inline(effect->model, 0x4e);
    if (node) {
        matrix_load_base();
        matrix_move(&raised.x);
        matrix_current_get(&matrix);
        // @bug logic: mesh 0x4e uses a copy made before scaling and draws at
        // its original size
        matrix_scale(effect->doku_burst.mesh_scales[1].x,
                     effect->doku_burst.mesh_scales[1].x,
                     effect->doku_burst.mesh_scales[1].x);
        mesh_queue_unculled(effect->model, node->states, 0x4e, &matrix,
                            effect->doku_burst.mesh_scales[1].w);
    }
    node = model_node_find_inline(effect->model, 0x4f);
    if (node) {
        matrix_load_base();
        matrix_move(&raised.x);
        matrix_scale(effect->doku_burst.mesh_scales[2].x,
                     effect->doku_burst.mesh_scales[2].x,
                     effect->doku_burst.mesh_scales[2].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, 0x4f, &matrix,
                            effect->doku_burst.mesh_scales[2].w);
    }
    matrix_load_base();
    matrix_move(&raised.x);
    matrix_scale(effect->doku_burst.mesh_scales[5].x,
                 effect->doku_burst.mesh_scales[5].x,
                 effect->doku_burst.mesh_scales[5].x);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x52, &matrix,
                        effect->doku_burst.mesh_scales[5].w);
    node = model_node_find_inline(effect->model, 0x50);
    if (node) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_move(&effect->position.x);
        matrix_scale(effect->doku_burst.mesh_scales[3].x,
                     effect->doku_burst.mesh_scales[3].y,
                     effect->doku_burst.mesh_scales[3].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, 0x50, &matrix,
                            effect->doku_burst.mesh_scales[3].w);
    }
    node = model_node_find_inline(effect->model, 0x51);
    if (node) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_move(&effect->position.x);
        matrix_scale(effect->doku_burst.mesh_scales[4].x,
                     effect->doku_burst.mesh_scales[4].y,
                     effect->doku_burst.mesh_scales[4].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, 0x51, &matrix,
                            effect->doku_burst.mesh_scales[4].w);
    }
}

// without a free distortion, neither the run from EFFECT_RUN_FIRST_MESH nor the
// distorted mesh draws
void effect_doku_deflect_draw(Effect *effect)
{
    short meshes[] = {0x4a, 0x4b, 0x4c};
    matrix_load_base();
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    __declspec(align(16)) Matrix matrix;
    if (effect->age < EFFECT_DEFLECT_FIRST_STEPS) {
        float scale = (effect->age * 0.18F + 0.7F) * 0.8F;
        float alpha = 1.0F - effect->age * 0.1F;
        matrix_load(&turned);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, 0x49, &matrix, alpha);
        // @hack redundant: matrix_load and matrix_current_get copy turned into
        // matrix again. mesh_queue_unculled could take &turned
        matrix_load(&turned);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, 0x42, &matrix, alpha);
    }
    if (effect->age >= EFFECT_DEFLECT_LATER_STEPS) {
        return;
    }
    float scale = (effect->age * 0.20333333F + 0.7F) * 0.8F;
    scale *= 0.8F;
    float alpha = 1.0F - effect->age * (1.0F / EFFECT_DEFLECT_LATER_STEPS);
    matrix_load(&turned);
    matrix_rotate_z_radians(effect->deflect.roll);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    // @bug memory: a model with no node for mesh 0x4a, 0x4b or 0x4c makes one
    // of these read states through null. the loop above tests for that
    //
    // @hack redundant: the nodes found again after the loop
    mesh_queue_unculled(effect->model,
                        model_node_find_inline(effect->model, 0x4a)->states,
                        0x4a, &matrix, alpha);
    mesh_queue_unculled(effect->model,
                        model_node_find_inline(effect->model, 0x4b)->states,
                        0x4b, &matrix, alpha);
    mesh_queue_unculled(effect->model,
                        model_node_find_inline(effect->model, 0x4c)->states,
                        0x4c, &matrix, alpha);
    if (system_state.unk_f4) {
        return;
    }
    Model *effects_model = (Model *)loaded_files[LOADED_MODEL].data;
    Distortion *distortion = distortion_new();
    if (!distortion) {
        return;
    }
    unsigned short age = effect->age;
    short mesh;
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
    scale *= 0.8F;
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effects_model, 0, mesh, &matrix, alpha * 0.7F);
    // @hack redundant: reread the same age for the distortion
    age = effect->age;
    if (age > EFFECT_DEFLECT_DISTORTION_FADE_AGE) {
        alpha = 1.0F - (age - EFFECT_DEFLECT_DISTORTION_FADE_AGE) * 0.2F;
    } else {
        alpha = 1.0F;
    }
    // @hack redundant: the run's scale and matrix made again
    scale = (age * 0.1F + 1.0F) * 0.8F;
    scale *= 0.8F;
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    distortion->alpha = alpha;
    ModelNode *node = model_node_distortion_queue(
        effects_model, EFFECT_DISTORTED_MESH, distortion);
    if (node && node->states) {
        mesh_queue_unculled(effects_model, node->states, EFFECT_DISTORTED_MESH,
                            &matrix, alpha);
    }
}

#define EFFECT_DOKU_FLASH_TILT 3.4906585F // 200 degrees, about x

// the flash stands where part 0 would, were the unit at the effect's point
void effect_doku_flash_draw(Effect *effect)
{
    if (!effect->nodes[0]) {
        return;
    }
    if (effect->nodes[0]->animations && !world_paused) {
        texture_animations_tick(effect->nodes[0]->animations);
    }
    texture_animations_queue(&effect->nodes[0]->states,
                             effect->nodes[0]->animations);
    matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
    matrix_rotate_x_radians(EFFECT_DOKU_FLASH_TILT);
    matrix_scale_by(&effect->doku_flash.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, effect->nodes[0]->states, 5, &matrix,
               effect->fade, DRAW_GROUP_FRAME);
}
