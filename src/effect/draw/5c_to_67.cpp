// the draws of kinds EFFECT_SLASH_HAZE, 0x3b, EFFECT_ARROW_STREAK, 0x56 and
// 0x67. the last two have one mesh each in effect_meshes, so effects_update
// ends them at their first update, and each draws once at most, at age 0

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "file/loaded.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// this never runs, as effects_update ends the effect before its first draw
void effect_slash_haze_draw(Effect *effect)
{
    short mesh;
    float alpha;
    if (effect->age <
        (EFFECT_EARLIER_RUN_LAST_MESH - EFFECT_EARLIER_RUN_FIRST_MESH) * 2) {
        alpha = 1.0F;
        mesh = effect->age / 2 + EFFECT_EARLIER_RUN_FIRST_MESH;
    } else {
        mesh = EFFECT_EARLIER_RUN_LAST_MESH;
        alpha = 1.0F - (effect->age - 6) * 0.1F;
    }
    matrix_load_base();
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_move(&effect->position.x);
    float scale[3] = {2.4F, 2.4F, 1.0F};
    matrix_scale_by(scale);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, mesh, &matrix, alpha, DRAW_GROUP_FRAME);
}

// the mesh narrows and fades over the life. its height grows, at a rate that
// steps up each quarter of the life
void effect_3b_draw(Effect *effect)
{
    float t = effect->age * (1.0F / effect->life);
    Unit *unit = effect->unit;
    float heights[4] = {0.1F, 0.2F, 0.3F, 0.4F};
    Model *model = unit->model;
    if (unit->shown != 1) {
        return;
    }
    unsigned int quarter = effect->life / 4;
    float width = (1.0F - t * 0.9F) * 0.3F;
    // @bug memory: at age 4 * quarter, index 4 reads the next float on the
    // stack past heights. kind 0x3b lasts 51 to 70 steps. this can affect at
    // most the last three steps, when alpha is at most 0.06
#ifdef NGB_ARM64
    // on the xbox that float is matrix's first, before anything sets it, so no
    // height is right. leave out a mesh that has all but faded
    if (effect->age / quarter >= 4) {
        return;
    }
#endif
    float height = heights[effect->age / quarter] * (t * 10.0F);
    float alpha = 1.0F - t;
    matrix_load_base();
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_move(&effect->position.x);
    matrix_scale(width, height, 1.0F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(model, 0, effect->frame, &matrix, alpha, DRAW_GROUP_FRAME);
}

#define EFFECT_ARROW_STREAK_FADE_STEPS 10
#define EFFECT_ARROW_STREAK_LONG_LIFE 30
#define EFFECT_ARROW_STREAK_ADDED_LAST_STEP 8

// an ITEM_SARW adds EFFECT_RYU_HIT_FLASH's meshes at its muzzle, with the
// alphas effect_ryu_hit_flash_draw gives them
void effect_arrow_streak_draw(Effect *effect)
{
    Model *model = effect->model;
    if (!effect->unit || !model) {
        effect_release(effect);
        return;
    }
    float alpha;
    if (effect->age > effect->life - EFFECT_ARROW_STREAK_FADE_STEPS) {
        alpha = (effect->life - effect->age) *
                (1.0F / EFFECT_ARROW_STREAK_FADE_STEPS);
    } else if (effect->life > EFFECT_ARROW_STREAK_LONG_LIFE) {
        alpha = 1.0F;
    } else {
        alpha = effect->fade;
    }
    if (effect->arrow_streak_words.shown == 0) {
        return;
    }
    matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
    matrix_scale(0.5F, 0.3F, effect->size);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(model, 0, effect->frame, &matrix, alpha, DRAW_GROUP_FRAME);
    mesh_queue(model, 0, effect->frame, &matrix, alpha, DRAW_GROUP_BUFFER);
    if (effect->unit->kind != ITEM_SARW) {
        return;
    }
    if (effect->age > EFFECT_ARROW_STREAK_ADDED_LAST_STEP) {
        return;
    }
    model = (Model *)loaded_files[LOADED_MODEL].data;
    float size =
        0.7F * (effect->age * (1.0F / EFFECT_ARROW_STREAK_ADDED_LAST_STEP)) +
        0.5F;
    if (effect->age > 5) {
        alpha = 0.35F - (effect->age - 5) * 0.0875F;
    } else {
        alpha = 0.35F;
    }
    float scale[4] = {size, size, 1.0F, 1.0F};
    matrix_load_base();
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_move(&effect->arrow_streak.muzzle.x);
    matrix_scale_by(scale);
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    mesh_queue(model, 0, 0xb7, &placed, alpha, DRAW_GROUP_FRAME);
    mesh_queue(model, 0, 0xb7, &placed, alpha, DRAW_GROUP_BUFFER);
    mesh_queue(model, 0, 0xb9, &placed, alpha, DRAW_GROUP_FRAME);
    mesh_queue(model, 0, 0xb9, &placed, alpha, DRAW_GROUP_BUFFER);
    if (effect->age > 3) {
        alpha = 1.0F - (effect->age - 3) * 0.25F;
        if (alpha > 1.0F) {
            alpha = 1.0F;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
    } else {
        alpha = 1.0F;
    }
    mesh_queue(model, 0, 0xbb, &placed, alpha, DRAW_GROUP_FRAME);
    mesh_queue(model, 0, 0xbb, &placed, alpha, DRAW_GROUP_BUFFER);
    mesh_queue(model, 0, 0xb8, &placed, alpha, DRAW_GROUP_FRAME);
    mesh_queue(model, 0, 0xb8, &placed, alpha, DRAW_GROUP_BUFFER);
}

void effect_56_draw(Effect *effect)
{
    matrix_load_base();
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_move(&effect->position.x);
    matrix_scale(2.0F, 2.0F, 2.0F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 1, &matrix, effect->fade, DRAW_GROUP_FRAME);
}

void effect_67_draw(Effect *effect)
{
    float grow = (float)effect->age / effect->life * 0.25F + 1.0F;
    Vector scale = {2.0F, 2.0F, 2.0F, 1.0F};
    vector_scale(&scale, &scale, grow);
    matrix_load_base();
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_move(&effect->position.x);
    matrix_scale_by(&scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 2, &matrix, effect->fade, DRAW_GROUP_FRAME);
}
