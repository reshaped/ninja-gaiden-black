// the draws of kinds EFFECT_STICK_GLOW, EFFECT_SYURI_COPIES, EFFECT_ITEM_HIT,
// EFFECT_BULLET_HIT, EFFECT_ARROW_HIT, EFFECT_ITEM_HIT_FLASH,
// EFFECT_BULLET_BURST, 0x26, EFFECT_KAGE_GLOW, EFFECT_WATER_RING,
// EFFECT_BLADE_GLINT and EFFECT_ARMED_FLASH

#include <math.h>
#include "camera/view.h"
#include "character/state.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/run.h"
#include "effect/trail.h"
#include "file/loaded.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "math/angle.h"
#include "math/curve.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/meshes.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define MATRIX_TURN_X(matrix, s, c)                                            \
    do {                                                                       \
        float x = (matrix).m[4];                                               \
        float y = (matrix).m[5];                                               \
        float z = (matrix).m[6];                                               \
        (matrix).m[4] = (matrix).m[8] * (s) + x * (c);                         \
        (matrix).m[5] = (matrix).m[9] * (s) + y * (c);                         \
        (matrix).m[6] = (matrix).m[10] * (s) + z * (c);                        \
        x = (-(s)) * x;                                                        \
        y = (-(s)) * y;                                                        \
        z = (-(s)) * z;                                                        \
        (matrix).m[8] = x + (matrix).m[8] * (c);                               \
        (matrix).m[9] = y + (matrix).m[9] * (c);                               \
        (matrix).m[10] = z + (matrix).m[10] * (c);                             \
    } while (0)

// offsets from the effect point in camera-facing space for both Kage glows
Vector effect_kage_glow_offset = {
#include "effect/draw/66_to_5e/effect_kage_glow_offset.inc"
};

// the period of EFFECT_STICK_GLOW's pulse, in steps
#define EFFECT_STICK_GLOW_PULSE_STEPS 80

// ITEM_M_STICK substitutes meshes 1 and 2. the default mesh applies the unit's
// alpha twice
void effect_stick_glow_draw(Effect *effect)
{
    float unit_alpha = effect->unit->alpha;
    Model *model = effect->unit->model;
    if (effect->unit->kind == ITEM_M_STICK) {
        float angle =
            effect->age * (TURN_RADIANS / EFFECT_STICK_GLOW_PULSE_STEPS);
        float pulse = sin(angle) * 0.3F;
        pulse += 0.3F;
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        mesh_queue(model, 0, 1, &matrix_current, pulse * unit_alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(model, 0, 2, &matrix_current, 1.0F, DRAW_GROUP_FRAME);
        return;
    }
    float faded = effect->unit->alpha * effect->fade;
    Vector position;
    position.x = effect->unit->position[0];
    position.y = effect->unit->position[1];
    position.z = effect->unit->position[2];
    matrix_load_at(&effect->unit->matrices[0], &position.x);
    matrix_scale(0.17F, 0.17F, 0.17F);
    matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
    matrix_rotate_x(camera.angle_y);
    matrix_translate_xyz(-0.6F, 0.0F, 0.0F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(model, 0, effect->frame, &matrix, faded * unit_alpha,
               DRAW_GROUP_FRAME);
}

#define EFFECT_SYURI_COPIES_TRAIL_KIND TRAIL_RIBBON
#define EFFECT_SYURI_COPIES_TRAIL_SAMPLES 3
#define EFFECT_SYURI_COPIES_SPEED_SQUARED 0.1F
#define EFFECT_SYURI_COPIES_COPIES 10

// place progressively larger copies along two Catmull-Rom spans from the effect
// position through past_points[1] to past_points[3]. fade the copies on the
// second span
void effect_syuri_copies_draw(Effect *effect)
{
    Model *model = effect->unit->model;
    if (!model) {
        return;
    }
    Trail *trail =
        unit_trail_find(effect->unit, EFFECT_SYURI_COPIES_TRAIL_KIND);
    if (!trail) {
        return;
    }
    if (trail->count < EFFECT_SYURI_COPIES_TRAIL_SAMPLES) {
        return;
    }
    Vector *velocity = &effect->unit->velocities[0];
    if (vector_dot_inline(velocity, velocity) <
        EFFECT_SYURI_COPIES_SPEED_SQUARED) {
        return;
    }
    int kind = effect->unit->kind;
    if (kind <= ITEM_SYURI_03) {
        if (kind != ITEM_SYURI_03 && kind != ITEM_SYURI &&
            kind != ITEM_SYURI_02) {
            return;
        }
    } else if (kind != ITEM_E_SYURI) {
        return;
    }
    float s = sin(QUARTER_TURN_RADIANS);
    float c = cos(QUARTER_TURN_RADIANS);
    CurveSpan span;
    __declspec(align(16)) Matrix matrix;
    vector_copy3(&span.points[0], &effect->position);
    vector_copy3(&span.points[1], &effect->position);
    vector_copy3(&span.points[2], &effect->syuri_copies.past_points[1]);
    vector_copy3(&span.points[3], &effect->syuri_copies.past_points[2]);
    for (int i = 0; i < EFFECT_SYURI_COPIES_COPIES; i++) {
        span.t = i * 0.1F;
        catmull_rom_point(&span.point, &span.points[0], &span.points[1],
                          &span.points[2], &span.points[3], span.t);
        matrix_copy_inline(&matrix, &effect->unit->matrices[0]);
        vector_copy3((Vector *)&matrix.m[12], &span.point);
        MATRIX_TURN_X(matrix, s, c);
        float shrink = 1.0F - i * 0.05F;
        float scale = 1.0F - shrink + 1.0F;
        matrix_load(&matrix);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue(model, 0, effect->frame, &matrix, 1.0F, DRAW_GROUP_FRAME);
    }
    vector_copy3(&span.points[0], &effect->position);
    vector_copy3(&span.points[1], &effect->syuri_copies.past_points[1]);
    vector_copy3(&span.points[2], &effect->syuri_copies.past_points[3]);
    vector_copy3(&span.points[3], &effect->syuri_copies.past_points[4]);
    for (int i = 0; i < EFFECT_SYURI_COPIES_COPIES; i++) {
        span.t = i * 0.1F;
        catmull_rom_point(&span.point, &span.points[0], &span.points[1],
                          &span.points[2], &span.points[3], span.t);
        matrix_copy_inline(&matrix, &effect->unit->matrices[0]);
        vector_copy3((Vector *)&matrix.m[12], &span.point);
        MATRIX_TURN_X(matrix, s, c);
        float shrink = 1.0F - (i + EFFECT_SYURI_COPIES_COPIES) * 0.05F;
        float scale = 1.0F - shrink + 1.0F;
        matrix_load(&matrix);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue(model, 0, effect->frame, &matrix, 1.0F - i * 0.1F,
                   DRAW_GROUP_FRAME);
    }
}

#define EFFECT_BULLET_HIT_LAST_STEP 6

// variant is the effect's kind, one of the four that draw here, so the case of
// EFFECT_ARROW_STREAK and the default never run
void effect_item_hit_draw(Effect *effect)
{
    float t = effect->age * (1.0F / effect->life);
    float scale;
    float x;
    float y;
    float z;
    matrix_load_base();
    switch (effect->variant) {
    case EFFECT_ARROW_HIT:
        scale = (t * 0.8F + 1.2F) * 1.5F;
        x = scale;
        y = scale;
        z = scale;
        break;
    case EFFECT_ITEM_HIT_FLASH:
        scale = t * 0.8F + 1.2F;
        x = scale;
        y = scale;
        z = scale;
        break;
    case EFFECT_BULLET_HIT:
        if (effect->age > EFFECT_BULLET_HIT_LAST_STEP) {
            return;
        }
        // fall through to EFFECT_ITEM_HIT's scale
    case EFFECT_ITEM_HIT:
        x = 3.75F;
        y = 2.7F;
        z = 3.75F;
        break;
    case EFFECT_ARROW_STREAK:
        x = 7.5F;
        y = 5.4F;
        z = 7.5F;
        break;
    default:
        x = 1.0F;
        y = 1.0F;
        z = 1.0F;
        break;
    }
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    matrix_scale(x, y, z);
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(model, 0, effect->frame, &matrix, effect->fade,
               DRAW_GROUP_FRAME);
    mesh_queue(model, 0, effect->frame, &matrix, effect->fade,
               DRAW_GROUP_BUFFER);
}

#define EFFECT_BULLET_BURST_LAST_STEP 10

// until the burst has faded out, the draw leaves the current matrix facing the
// camera at the effect's point, turned about z by angles[2]. nothing is queued
// with that matrix
void effect_bullet_burst_draw(Effect *effect)
{
    // @hack spelling: gives each case its own break. the five labels
    // could share one
    switch (effect->unit->kind) {
    case ITEM_BULLT_02:
        break;
    case ITEM_BULLT_08:
        break;
    case ITEM_BULLT_10:
        break;
    case ITEM_BULLT_11:
        break;
    case ITEM_M_BLT_10:
        break;
    default:
        effect_release(effect);
        return;
    }
    for (int i = 0; i < 2; i++) {
        ModelNode *node = model_node_find(
            effect->model, effect->bullet_burst_words.first_mesh + i);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    if (effect->age > EFFECT_BULLET_BURST_LAST_STEP) {
        return;
    }
    float alpha =
        (1.0F - (effect->age * (1.0F / EFFECT_BULLET_BURST_LAST_STEP)));
    if (alpha > 1.0F) {
        alpha = 1.0F;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    __declspec(align(16)) Matrix placed;
    __declspec(align(16)) Matrix turned;
    __declspec(align(16)) Matrix matrix;
    const Vector *point = &effect->position;
    matrix_load_base();
    matrix_move(&point->x);
    matrix_current_get(&placed);
    matrix_load_base();
    matrix_multiply(&camera_matrices.rotation);
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_move(&point->x);
    matrix_current_get(&turned);
    matrix_load(&placed);
    matrix_scale_by(&effect->bullet_burst.mesh_scale.x);
    matrix_current_get(&matrix);
    ModelNode *node =
        model_node_find(effect->model, effect->bullet_burst_words.first_mesh);
    if (node) {
        mesh_queue(effect->model, node->states,
                   effect->bullet_burst_words.first_mesh, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find(effect->model,
                           effect->bullet_burst_words.first_mesh + 1);
    if (node) {
        mesh_queue(effect->model, node->states,
                   effect->bullet_burst_words.first_mesh + 1, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    }
    matrix_load(&turned);
    matrix_current_get(&matrix);
}

#define EFFECT_KAGE_GLOW_LIMITED_MOTION 0x26c
#define EFFECT_KAGE_GLOW_LIMITED_STEPS 0xf
#define EFFECT_KAGE_GLOW_HIDDEN_MOTION 0x26d

// the two meshes after the effect's own stand at its point, in the colour of
// the unit's tag. once effects_queued_late is set, three more trail behind at
// past_points. a unit without a record of EFFECT_UNIT_IN_WATER has no glow
void effect_kage_glow_draw(Effect *effect)
{
    Model *model = effect->unit->model;
    // @hack redundant: the initializer, which every case sets again
    // @hack type: the colour aligned to 16 bytes, which nothing needs
    __declspec(align(16)) float color[4] = {255.0F, 255.0F, 255.0F, 255.0F};
    if (effect->unit->family == UNIT_NO_FAMILY) {
        return;
    }
    Unit *unit = effect->unit;
    if (unit->shown != 1) {
        return;
    }
    if (unit->motion == EFFECT_KAGE_GLOW_LIMITED_MOTION &&
        character_states[unit->record].move_steps >=
            EFFECT_KAGE_GLOW_LIMITED_STEPS) {
        return;
    }
    if (unit->motion == EFFECT_KAGE_GLOW_HIDDEN_MOTION) {
        return;
    }
    if (!unit_effect_record(unit, EFFECT_UNIT_IN_WATER)) {
        return;
    }
    float unit_alpha = unit->alpha;
    float seen = fog_visibility(&effect->position);
    switch (effect->unit->tag) {
    case 1:
        color[0] = 255.0F;
        color[1] = 0.0F;
        color[2] = 100.0F;
        color[3] = 255.0F;
        break;
    case 2:
        color[0] = 255.0F;
        color[1] = 255.0F;
        color[2] = 0.0F;
        color[3] = 255.0F;
        break;
    default:
        color[0] = 255.0F;
        color[1] = 255.0F;
        color[2] = 255.0F;
        color[3] = 255.0F;
        break;
    }
    __declspec(align(16)) Matrix facing;
    __declspec(align(16)) Matrix matrix;
    matrix_push_base();
    matrix_translate(&effect->position.x);
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    matrix_current_get(&facing);
    matrix_pop(1);
    int mesh = effect->frame;
    ModelNode *node;
    for (int i = 0; i < 2; i++) {
        float alpha = seen * unit_alpha * effect->fade;
        if (++mesh > effect_meshes[effect->kind].last) {
            mesh = effect_meshes[effect->kind].first;
        }
        matrix_load(&facing);
        if (world_paused != 1) {
            matrix_rotate_z_radians(random_fraction() * (TURN_RADIANS / 64));
        }
        matrix_translate(&effect_kage_glow_offset.x);
        matrix_scale(0.35F, 0.5F, 0.35F);
        matrix_current_get(&matrix);
        // @bug logic: color[3] keeps the first mesh's product, so the second
        // is coloured at alpha squared
        color[3] = alpha * color[3];
        node = model_node_color_queue(effect->unit->model, mesh, color);
        if (node) {
            mesh_queue(model, node->states, mesh, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
    }
    if (!effects_queued_late) {
        return;
    }
    // the meshes below are queued on the node of the second mesh above, and
    // not at all where that mesh has none
    mesh = effect->frame;
    for (int i = 0; i < 3; i++) {
        float share = i * 0.33333334F;
        float scale = 0.35F - share * 0.1F;
        matrix_push_base();
        Vector point;
        const Vector *sample = &effect->kage_glow.past_points[i];
        vector_set_xyz(&point, sample->x, sample->y, sample->z);
        point.y += i * 0.05F;
        matrix_translate(&point.x);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_translate(&effect_kage_glow_offset.x);
        matrix_scale(scale, scale + 0.15F, scale);
        matrix_current_get(&matrix);
        matrix_pop(1);
        if (++mesh > effect_meshes[effect->kind].last) {
            mesh = effect_meshes[effect->kind].first;
        }
        if (node) {
            mesh_queue(model, node->states, mesh, &matrix,
                       ((1.0F - share) * unit_alpha) * seen, DRAW_GROUP_FRAME);
        }
    }
}

void effect_water_ring_draw(Effect *effect)
{
    float t = (1.0F / effect->life) * effect->age;
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    __declspec(align(16)) Matrix matrix;
    matrix_load_base();
    float scale = t * 1.5F + 1.0F;
    matrix_scale(scale, scale, scale);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_move(&effect->position.x);
    matrix_current_get(&matrix);
    mesh_queue(model, 0, effect->frame, &matrix, effect->fade,
               DRAW_GROUP_FRAME);
    mesh_queue(model, 0, effect->frame, &matrix, effect->fade,
               DRAW_GROUP_BUFFER);
}

void effect_blade_glint_draw(Effect *effect)
{
    Model *model = effect->unit->model;
    float scale = effect->fade;
    if (scale < 0.5F) {
        scale = 0.5F;
    }
    matrix_load_base();
    matrix_scale(scale, scale, scale);
    matrix_multiply(&camera_matrices.rotation);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(model, 0, effect->frame, &matrix, effect->fade,
               DRAW_GROUP_FRAME);
}

#define EFFECT_ARMED_FLASH_FADE_FROM 5

void effect_armed_flash_draw(Effect *effect)
{
    float scale = 3.0F;
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    float alpha;
    if (effect->age < EFFECT_ARMED_FLASH_FADE_FROM) {
        alpha = 1.0F;
    } else {
        float fade = (effect->age - EFFECT_ARMED_FLASH_FADE_FROM) * 0.1F;
        alpha = 1.0F - fade;
        scale -= fade;
    }
    matrix_load_base();
    matrix_scale(scale, scale, scale);
    matrix_multiply(&camera_matrices.rotation);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(model, 0, effect->frame, &matrix, alpha, DRAW_GROUP_FRAME);
}
