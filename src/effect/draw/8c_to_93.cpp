// the draws of EFFECT_HIT_DEBRIS, EFFECT_BOMB_BURST, EFFECT_WRECK_BURST,
// EFFECT_S_DOK and EFFECT_S_DOK_AURA

#include <math.h>
#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/scene.h"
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
#include "screen/shade.h"
#include "unit/unit.h"

void effect_s_dok_fire_draw(Effect *effect);
void effect_s_dok_sword_draw(Effect *effect);
void effect_s_dok_flash_draw(Effect *effect);
void effect_s_dok_homing_draw(Effect *effect);

// the offset and the tint that EFFECT_S_DOK_AURA gives screen_shade.forced
Vector effect_s_dok_aura_shade_offset = {
#include "effect/draw/8c_to_93/effect_s_dok_aura_shade_offset.inc"
};

Vector effect_s_dok_aura_shade_tint = {
#include "effect/draw/8c_to_93/effect_s_dok_aura_shade_tint.inc"
};

// meshes 0xb8 and 0xb9 face the camera at the effect's point
void effect_hit_debris_draw(Effect *effect)
{
    Vector to;
    int tilt;
    int turn;
    camera_facing_inline(&effect->position, &to, &tilt, &turn);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_scale(effect->hit_debris.still_mesh_scale.x,
                 effect->hit_debris.still_mesh_scale.x,
                 effect->hit_debris.still_mesh_scale.x);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0xb8, &matrix,
               effect->hit_debris.still_mesh_scale.w, DRAW_GROUP_FRAME);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_scale(effect->hit_debris.growing_mesh_scale.x,
                 effect->hit_debris.growing_mesh_scale.x,
                 effect->hit_debris.growing_mesh_scale.x);
    matrix_move(&effect->position.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0xb9, &matrix,
               effect->hit_debris.growing_mesh_scale.w, DRAW_GROUP_FRAME);
}

// visible lifetime of each EFFECT_BOMB_BURST copy in steps
#define EFFECT_BOMB_BURST_COPY_STEPS 33
// copy i's mesh 5 fades through this many steps of its age, plus i
#define EFFECT_BOMB_BURST_FADE_STEPS 5

// a separate mesh 2 node lets each copy start its own texture animation
void effect_bomb_burst_draw(Effect *effect)
{
    for (int i = 0; i < effect->bomb_burst_words.copy_count; i++) {
        int age = effect->age - effect->bomb_burst_words.copy_interval * i;
        if (age >= 0 && age < EFFECT_BOMB_BURST_COPY_STEPS &&
            effect->nodes[i]) {
            Vector to;
            int tilt;
            int turn;
            camera_facing(&effect->bomb_burst.copies[i], &to, &tilt, &turn);
            Vector back;
            vector_set_length(&back, &to, -0.1F);
            matrix_load_base();
            matrix_rotate_y(turn);
            matrix_rotate_x(tilt);
            matrix_rotate_z_radians(effect->bomb_burst.copies[i].w);
            matrix_scale(4.0F, 4.0F, 4.0F);
            matrix_move(&effect->bomb_burst.copies[i].x);
            __declspec(align(16)) Matrix matrix;
            matrix_current_get(&matrix);
            if (effect->nodes[i]->animations && !world_paused) {
                texture_animations_tick(effect->nodes[i]->animations);
            }
            texture_animations_queue(&effect->nodes[i]->states,
                                     effect->nodes[i]->animations);
            mesh_queue(effect->model, effect->nodes[i]->states, 2, &matrix,
                       1.0F, DRAW_GROUP_FRAME);
            mesh_queue(effect->model, effect->nodes[i]->states, 2, &matrix,
                       1.0F, DRAW_GROUP_BUFFER);
            if (age <= i + EFFECT_BOMB_BURST_FADE_STEPS) {
                // @hack redundant: clamps alpha to 1 as well, a limit it never
                // passes. the clamp to 0 can stand alone
                float alpha =
                    1.0F - (1.0F / (i + EFFECT_BOMB_BURST_FADE_STEPS)) * age;
                if (alpha > 1.0F) {
                    alpha = 1.0F;
                } else if (0.0F > alpha) {
                    alpha = 0.0F;
                }
                matrix.m[12] += back.x;
                matrix.m[13] += back.y;
                matrix.m[14] += back.z;
                mesh_queue(effect->model, 0, 5, &matrix, alpha,
                           DRAW_GROUP_FRAME);
                mesh_queue(effect->model, 0, 5, &matrix, alpha,
                           DRAW_GROUP_BUFFER);
            }
        }
    }
}

// meshes of the unit's second model, facing the camera. the update counts
// frame up from 0 to 12
void effect_wreck_burst_draw(Effect *effect)
{
    int tilt;
    int turn;
    Vector to;
    camera_facing(&effect->position, &to, &tilt, &turn);
    Vector nearer;
    vector_set_length(&nearer, &to, 0.2F);
    Vector point;
    vector_add(&point, &effect->position, &nearer);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    __declspec(align(16)) Matrix matrix;
    if (effect->age < effect->wreck_burst_words.flash_steps) {
        matrix_scale_by(&effect->wreck_burst.flash_scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x11, &matrix,
                   effect->wreck_burst.flash_scale.w, DRAW_GROUP_FRAME);
        mesh_queue(effect->model, 0, 0x11, &matrix,
                   effect->wreck_burst.flash_scale.w, DRAW_GROUP_BUFFER);
    }
    if (effect->age < effect->wreck_burst_words.animation_steps) {
        matrix_load(&placed);
        matrix_scale_by(&effect->wreck_burst.frame_scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, effect->frame, &matrix,
                   effect->wreck_burst.frame_scale.w, DRAW_GROUP_FRAME);
        mesh_queue(effect->model, 0, effect->frame, &matrix,
                   effect->wreck_burst.frame_scale.w, DRAW_GROUP_BUFFER);
    }
}

void effect_s_dok_draw(Effect *effect)
{
    switch (effect->s_dok_words.state) {
    case EFFECT_S_DOK_FIRE:
        effect_s_dok_fire_draw(effect);
        break;
    case EFFECT_S_DOK_SWORD:
        effect_s_dok_sword_draw(effect);
        break;
    case EFFECT_S_DOK_FLASH:
        effect_s_dok_flash_draw(effect);
        break;
    case EFFECT_S_DOK_HOMING:
        effect_s_dok_homing_draw(effect);
        break;
    case EFFECT_S_DOK_TRAIL:
    case EFFECT_S_DOK_SOUNDING:
        break;
    default:
        effect_release(effect);
        break;
    }
}

void effect_s_dok_fire_draw(Effect *effect)
{
    Vector to;
    int tilt;
    int turn;
    camera_facing(&effect->unit->positions[0], &to, &tilt, &turn);
    ModelNode *node = model_node_find_inline(effect->model, 10);
    if (!node) {
        return;
    }
    node_texture_animations_tick_and_queue(node);
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES + 1],
                   &matrix_current);
    matrix_rotate_x(EFFECT_S_DOK_FIRE_TILT);
    matrix_rotate_z(-tilt);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node->states, 10, &matrix,
                        effect->s_dok_fire.alpha);
}

void effect_s_dok_sword_draw(Effect *effect)
{
    float alpha = effect->unit->alpha * effect->fade;
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES + 5],
                   &matrix_current);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->unit->model, 0, 7, &matrix, alpha, DRAW_GROUP_FRAME);
}

#define EFFECT_S_DOK_FLASH_TILT (200 * DEGREES_TO_RADIANS)

// use the transform of part 5 with the unit translated to the effect point
void effect_s_dok_flash_draw(Effect *effect)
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
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES + 5],
                   &matrix_current);
    matrix_rotate_x_radians(EFFECT_S_DOK_FLASH_TILT);
    matrix_scale_by(&effect->s_dok_flash.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, effect->nodes[0]->states, 8, &matrix,
               effect->fade, DRAW_GROUP_FRAME);
}

void effect_s_dok_homing_draw(Effect *effect)
{
    int tilt;
    int turn;
    Vector to;
    camera_facing(&effect->position, &to, &tilt, &turn);
    Vector nearer;
    vector_set_length(&nearer, &to, 0.01F);
    Vector point;
    // @hack redundant: every mesh rebuilds the same point and matrix
    vector_set_xyz(&point, effect->position.x + nearer.x,
                   effect->position.y + nearer.y,
                   effect->position.z + nearer.z);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    matrix_scale_by(&effect->s_dok_homing.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0xc, &matrix,
               effect->s_dok_homing.mesh_scale.w, DRAW_GROUP_FRAME);
    vector_set_xyz(&point, effect->position.x + nearer.x,
                   effect->position.y + nearer.y,
                   effect->position.z + nearer.z);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    matrix_scale_by(&effect->s_dok_homing.mesh_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0xb, &matrix,
               effect->s_dok_homing.mesh_scale.w, DRAW_GROUP_FRAME);
    vector_set_xyz(&point, effect->position.x + nearer.x,
                   effect->position.y + nearer.y,
                   effect->position.z + nearer.z);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&point.x);
    matrix_scale_by(&effect->s_dok_homing.mesh_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 9, &matrix, effect->s_dok_homing.mesh_scale.w,
               DRAW_GROUP_FRAME);
}

// the meshes stand along the y axis of the unit's part 0, turned about it so
// that their z axis points away from the camera. side is the opposite of the x
// axis a turn would give, so the matrix mirrors them
void effect_s_dok_aura_draw(Effect *effect)
{
    short meshes[2] = {7, 8};
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    Vector to_camera;
    floats3_subtract(&to_camera.x, &camera.position.x, effect->unit->position);
    vector_normalize(&to_camera, &to_camera);
    Vector up;
    floats3_copy(&up.x, &matrix.m[MATRIX_ROW_Y]);
    Vector side;
    vector_cross_inline(&side, &up, &to_camera);
    vector_normalize(&side, &side);
    Vector forward;
    vector_cross_inline(&forward, &up, &side);
    vector_normalize(&forward, &forward);
    floats3_copy(&matrix.m[MATRIX_ROW_X], &side.x);
    floats3_copy(&matrix.m[MATRIX_ROW_Z], &forward.x);
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
            mesh_queue(effect->model, node->states, meshes[i], &matrix,
                       effect->unit->alpha * 0.5F, DRAW_GROUP_FRAME);
        }
    }
    // @bug logic: every draw scales the shade tint and offset in place.
    // scene_43_light_level below 1 compounds the dimming each frame. setting it
    // back to 1 cannot restore the original values
    vector_scale(&effect_s_dok_aura_shade_tint, &effect_s_dok_aura_shade_tint,
                 scene_43_light_level);
    vector_scale(&effect_s_dok_aura_shade_offset,
                 &effect_s_dok_aura_shade_offset, scene_43_light_level);
    screen_shade.forced.tint = effect_s_dok_aura_shade_tint;
    screen_shade.forced.offset = effect_s_dok_aura_shade_offset;
}
