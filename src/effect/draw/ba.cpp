// the EFFECT_DEFLECT draw, which selects a draw by unit kind, and three of
// those draws. the three differ only in which meshes of the unit they draw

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

void effect_deflect_s_aru_draw(Effect *effect);
void effect_deflect_aruma_draw(Effect *effect);
void effect_deflect_whip_draw(Effect *effect);

void effect_deflect_draw(Effect *effect)
{
    switch (effect->unit->kind) {
    case CHAR_DOKU:
        effect_doku_deflect_draw(effect);
        break;
    case CHAR_ARUMA:
    case CHAR_ARUB:
        effect_deflect_aruma_draw(effect);
        break;
    case CHAR_S_ARU:
        effect_deflect_s_aru_draw(effect);
        break;
    case CHAR_MARUB:
        effect_deflect_marub_draw(effect);
        break;
    case CHAR_WHIP:
        effect_deflect_whip_draw(effect);
        break;
    }
}

// the unit's own meshes, and over them a run and a distorted mesh of the
// effects' file. without a free distortion neither of those two draws
void effect_deflect_s_aru_draw(Effect *effect)
{
    short meshes[4] = {0x49, 0x4a, 0x4b, 0x4c};
    for (unsigned int i = 0; i < 4; i++) {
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
        mesh_queue(effect->model, 0, 0x48, &matrix, alpha, DRAW_GROUP_FRAME);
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
    // @bug logic: the loop animates the first node of each mesh. the draw uses
    // the last node, allocated at startup. an existing node on the model
    // receives the animation instead
    if (effect->nodes[1]) {
        mesh_queue(effect->model, effect->nodes[1]->states, 0x4a, &matrix,
                   effect->fade, DRAW_GROUP_FRAME);
    }
    if (effect->nodes[2]) {
        mesh_queue(effect->model, effect->nodes[2]->states, 0x4b, &matrix,
                   effect->fade, DRAW_GROUP_FRAME);
    }
    if (effect->nodes[3]) {
        mesh_queue(effect->model, effect->nodes[3]->states, 0x4c, &matrix,
                   alpha, DRAW_GROUP_FRAME);
    }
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

void effect_deflect_aruma_draw(Effect *effect)
{
    // advance all four texture animations from effect_deflect_aruma_start.
    // mesh 0x45 never draws here. the first ten steps use 0x44 instead
    short meshes[4] = {0x45, 0x46, 0x47, 0x48};
    for (unsigned int i = 0; i < 4; i++) {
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
        mesh_queue(effect->model, 0, 0x44, &matrix, alpha, DRAW_GROUP_FRAME);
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
    // @bug logic: the loop animates the first node for each mesh. if a node
    // already existed, the new node drawn here misses the update
    if (effect->nodes[1]) {
        mesh_queue(effect->model, effect->nodes[1]->states, 0x46, &matrix,
                   effect->fade, DRAW_GROUP_FRAME);
    }
    if (effect->nodes[2]) {
        mesh_queue(effect->model, effect->nodes[2]->states, 0x47, &matrix,
                   effect->fade, DRAW_GROUP_FRAME);
    }
    if (effect->nodes[3]) {
        mesh_queue(effect->model, effect->nodes[3]->states, 0x48, &matrix,
                   alpha, DRAW_GROUP_FRAME);
    }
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

void effect_deflect_whip_draw(Effect *effect)
{
    short meshes[4] = {0x2f, 0x30, 0x31, 0x32};
    for (unsigned int i = 0; i < 4; i++) {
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
        mesh_queue(effect->model, 0, 0x2f, &matrix, alpha, DRAW_GROUP_FRAME);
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
    // @bug logic: a mesh can draw without its animation, as in
    // effect_deflect_s_aru_draw
    if (effect->nodes[1]) {
        mesh_queue(effect->model, effect->nodes[1]->states, 0x30, &matrix,
                   effect->fade, DRAW_GROUP_FRAME);
    }
    if (effect->nodes[2]) {
        mesh_queue(effect->model, effect->nodes[2]->states, 0x31, &matrix,
                   effect->fade, DRAW_GROUP_FRAME);
    }
    if (effect->nodes[3]) {
        mesh_queue(effect->model, effect->nodes[3]->states, 0x32, &matrix,
                   alpha, DRAW_GROUP_FRAME);
    }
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
