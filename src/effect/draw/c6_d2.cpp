// the draws of EFFECT_YOTO and EFFECT_KOKU

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "unit/unit.h"

#define EFFECT_YOTO_LEAST_ALPHA 0.05F

void effect_yoto_lasting_draw(Effect *effect);
void effect_yoto_brief_draw(Effect *effect);
void effect_yoto_motion_draw(Effect *effect);
void effect_yoto_flash_draw(Effect *effect);
void effect_yoto_homing_draw(Effect *effect);
void effect_koku_meshes_queue(Effect *effect);

void effect_yoto_draw(Effect *effect)
{
    switch (effect->yoto_words.state) {
    case EFFECT_YOTO_LASTING:
        effect_yoto_lasting_draw(effect);
        break;
    case EFFECT_YOTO_BRIEF:
        effect_yoto_brief_draw(effect);
        break;
    case EFFECT_YOTO_MOTION:
        effect_yoto_motion_draw(effect);
        break;
    case EFFECT_YOTO_FLASH:
        effect_yoto_flash_draw(effect);
        break;
    case EFFECT_YOTO_HOMING:
        effect_yoto_homing_draw(effect);
        break;
    }
}

// each of meshes 0x16 to 0x1f that has a node, at half height, and mesh 0x15 at
// its full height. mesh 0x15 needs no node
void effect_yoto_lasting_draw(Effect *effect)
{
    short meshes[] = {0x16, 0x17, 0x18, 0x19, 0x1a,
                      0x1b, 0x1c, 0x1d, 0x1e, 0x1f};
    if (!effect->unit->shown || effect->unit->alpha < EFFECT_YOTO_LEAST_ALPHA) {
        return;
    }
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
    __declspec(align(16)) Matrix part;
    matrix_current_get(&part);
    matrix_scale(1.0F, 0.5F, 1.0F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
            mesh_queue(effect->model, node->states, meshes[i], &matrix,
                       effect->fade, DRAW_GROUP_FRAME);
        }
    }
    mesh_queue(effect->unit->model, 0, 0x15, &part, effect->fade,
               DRAW_GROUP_FRAME);
}

void effect_yoto_brief_draw(Effect *effect)
{
    if (!effect->unit->shown || effect->unit->alpha < EFFECT_YOTO_LEAST_ALPHA) {
        return;
    }
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x21, &matrix, effect->fade, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, 0, 0x22, &matrix, effect->fade, DRAW_GROUP_FRAME);
}

// effect_yoto_lasting_draw's meshes, each at its full height
void effect_yoto_motion_draw(Effect *effect)
{
    short meshes[] = {0x16, 0x17, 0x18, 0x19, 0x1a,
                      0x1b, 0x1c, 0x1d, 0x1e, 0x1f};
    if (!effect->unit->shown || effect->unit->alpha < EFFECT_YOTO_LEAST_ALPHA) {
        return;
    }
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
            mesh_queue(effect->model, node->states, meshes[i], &matrix,
                       effect->fade, DRAW_GROUP_FRAME);
        }
    }
    mesh_queue(effect->unit->model, 0, 0x15, &matrix, effect->fade,
               DRAW_GROUP_FRAME);
}

// apply the unit's part 0 transform at the effect position. nodes[0] supplies
// the animation for mesh 0x20
void effect_yoto_flash_draw(Effect *effect)
{
    if (!effect->unit->shown || effect->unit->alpha < EFFECT_YOTO_LEAST_ALPHA) {
        return;
    }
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
    matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
    matrix_scale_by(&effect->yoto.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, effect->nodes[0]->states, 0x20, &matrix,
               effect->fade, DRAW_GROUP_FRAME);
}

// the meshes face the camera, 0.01 nearer to it than the effect's point
void effect_yoto_homing_draw(Effect *effect)
{
    if (!effect->unit->shown || effect->unit->alpha < EFFECT_YOTO_LEAST_ALPHA) {
        return;
    }
    int tilt;
    int turn;
    Vector toward;
    camera_facing(&effect->position, &toward, &tilt, &turn);
    Vector nearer;
    vector_set_length(&nearer, &toward, 0.01F);
    Vector point;
    // @hack redundant: the same point and matrix made for each mesh
    vector_add(&point, &effect->position, &nearer);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    matrix_scale_by(&effect->yoto.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x14, &matrix, effect->yoto.mesh_scale.w,
               DRAW_GROUP_FRAME);
    vector_add(&point, &effect->position, &nearer);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    matrix_scale_by(&effect->yoto.mesh_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x13, &matrix, effect->yoto.mesh_scale.w,
               DRAW_GROUP_FRAME);
    vector_add(&point, &effect->position, &nearer);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    matrix_scale_by(&effect->yoto.mesh_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x11, &matrix, effect->yoto.mesh_scale.w,
               DRAW_GROUP_FRAME);
}

void effect_koku_draw(Effect *effect)
{
    if (!effect->koku_words.state) {
        effect_koku_meshes_queue(effect);
    }
}

void effect_koku_meshes_queue(Effect *effect)
{
    short scene_meshes[] = {2, 3, 4, 5, 6, 7};
    short play_meshes[] = {13, 14, 15, 16, 17, 18};
    short *meshes;
    if (!scene_is_playing()) {
        meshes = play_meshes;
    } else {
        meshes = scene_meshes;
    }
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    for (unsigned int i = 0; i < sizeof play_meshes / sizeof play_meshes[0];
         i++) {
        short mesh = meshes[i];
        ModelNode *node = model_node_find(effect->model, mesh);
        if (node) {
            node_texture_animations_tick_and_queue(node);
            mesh_queue(effect->model, node->states, mesh, &matrix, effect->fade,
                       DRAW_GROUP_FRAME);
        }
    }
}
