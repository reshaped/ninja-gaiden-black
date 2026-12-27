// the draws of EFFECT_HITODAMA_PULSE, of EFFECT_KOTEI and of EFFECT_SUMAU, but
// for EFFECT_SUMAU_PULSE

#include <math.h>
#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "unit/unit.h"

void effect_kotei_spin_draw(Effect *effect);
void effect_sumau_fire_draw(Effect *effect);
void effect_sumau_ball_draw(Effect *effect);
void effect_sumau_burst_draw(Effect *effect);
void effect_sumau_wave_draw(Effect *effect);

static inline void node_mesh_queue_scaled_at_least(Model *model,
                                                   ModelNode *node, float scale)
{
    if (scale < NODE_SCALE_LEAST) {
        scale = NODE_SCALE_LEAST;
    }
    node_mesh_queue_scaled(model, node, scale);
}

static inline void effect_node_queue_at_alpha(Effect *effect, ModelNode *node,
                                              const Matrix *matrix,
                                              const float *alpha)
{
    if (node) {
        // @bug memory: where matrix_pool is spent, the node's matrix is null.
        // node_mesh_queue's view test reads through it
        node->matrix = matrix_pool_add(matrix);
        node->alpha = *alpha;
        node_mesh_queue_scaled(effect->model, node, 1.0F);
    }
}

static inline void effect_node_queue_at_fade(Effect *effect, ModelNode *node,
                                             const Matrix *matrix)
{
    if (node) {
        // @bug memory: as in effect_node_queue_at_alpha
        node->matrix = matrix_pool_add(matrix);
        node->alpha = effect->fade;
        node_mesh_queue_scaled_at_least(effect->model, node,
                                        effect->kotei.late_scale.z);
    }
}

static void effect_kotei_state_1_draw(Effect *effect)
{
}

void effect_hitodama_pulse_draw(Effect *effect)
{
    ModelNode *node;
    short meshes[] = {0xd, 0xe, 0xf};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    int tilt;
    int turn;
    Vector toward;
    camera_facing(&effect->position, &toward, &tilt, &turn);
    matrix_load_base();
    matrix_move(&effect->position.x);
    // @hack redundant: placed, which nothing reads
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    __declspec(align(16)) Matrix matrix;
    Vector *first_scale = &effect->hitodama.mesh_scales[0];
    matrix_load(&facing);
    matrix_scale_by(&first_scale->x);
    matrix_current_get(&matrix);
    float first_alpha = first_scale->w;
    mesh_queue_unculled(effect->model, 0, 0xc, &matrix, first_alpha);
    Vector *second_scale = &effect->hitodama.mesh_scales[1];
    matrix_load(&facing);
    matrix_scale_by(&second_scale->x);
    matrix_current_get(&matrix);
    float second_alpha = second_scale->w;
    mesh_queue_unculled(effect->model, 0, 0xb, &matrix, second_alpha);
    node = model_node_find_inline(effect->model, 0xd);
    if (node) {
        // @hack redundant: here and below, each block makes the matrix itself
        // instead of sharing one made before the finds
        matrix_load(&facing);
        matrix_scale_by(&effect->hitodama.mesh_scales[2].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, 0xd, &matrix,
                            effect->hitodama.mesh_scales[2].w);
    }
    node = model_node_find_inline(effect->model, 0xe);
    if (node) {
        matrix_load(&facing);
        matrix_scale_by(&effect->hitodama.mesh_scales[2].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, 0xe, &matrix,
                            effect->hitodama.mesh_scales[2].w);
    }
    node = model_node_find_inline(effect->model, 0xf);
    if (node) {
        matrix_load(&facing);
        matrix_scale_by(&effect->hitodama.mesh_scales[2].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, 0xf, &matrix,
                            effect->hitodama.mesh_scales[2].w);
    }
}

void effect_kotei_draw(Effect *effect)
{
    switch (effect->kotei_words.state) {
    case EFFECT_KOTEI_SPIN:
        effect_kotei_spin_draw(effect);
        break;
    // @hack redundant: a case that calls an empty draw
    case 1:
        effect_kotei_state_1_draw(effect);
        break;
    }
}

// effect_kotei_spin_start says which mesh each node is. nodes[0] to [7] show
// while early_shown is 1, and nodes[8] and [9] while late_shown is
void effect_kotei_spin_draw(Effect *effect)
{
    // @hack redundant: 12 bytes nothing reads or writes
    char unused[12];
    Effect *linked = effect->linked;
    if (effect->kotei_words.early_shown == 0 &&
        effect->kotei_words.late_shown == 0) {
        return;
    }
    for (int i = 0; i < 10; i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    if (effect->kotei_words.early_shown == 1) {
        Vector toward;
        int tilt;
        int turn;
        __declspec(align(16)) Matrix facing;
        __declspec(align(16)) Matrix unturned;
        __declspec(align(16)) Matrix spun;
        camera_facing(&effect->position, &toward, &tilt, &turn);
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_move(&effect->position.x);
        float scale[3];
        scale[0] = effect->kotei.early_scale.x;
        scale[1] = effect->kotei.early_scale.y;
        scale[2] = 1.0F;
        matrix_scale_by(scale);
        matrix_copy(&facing, &matrix_current);
        matrix_load_base();
        matrix_move(&effect->position.x);
        matrix_scale_by(&effect->kotei.early_scale.x);
        matrix_copy(&unturned, &matrix_current);
        // @hack redundant: unturned loaded, which the current matrix holds
        matrix_copy(&matrix_current, &unturned);
        matrix_rotate_z_radians(effect->kotei.turn);
        matrix_copy(&spun, &matrix_current);
        mesh_queue_unculled(effect->model, 0, 0x2f, &spun,
                            effect->kotei.first_alpha);
        matrix_copy(&matrix_current, &facing);
        matrix_rotate_z_radians(effect->kotei.counter_turn);
        matrix_copy(&spun, &matrix_current);
        mesh_queue_unculled(effect->model, 0, 0x30, &spun,
                            effect->kotei.second_alpha);
        effect_node_queue_at_alpha(effect, effect->nodes[0], &facing,
                                   &effect->kotei.first_alpha);
        effect_node_queue_at_alpha(effect, effect->nodes[1], &facing,
                                   &effect->kotei.first_alpha);
        effect_node_queue_at_alpha(effect, effect->nodes[2], &facing,
                                   &effect->kotei.first_alpha);
        effect_node_queue_at_alpha(effect, effect->nodes[3], &facing,
                                   &effect->kotei.first_alpha);
        effect_node_queue_at_alpha(effect, effect->nodes[4], &unturned,
                                   &effect->kotei.second_alpha);
        effect_node_queue_at_alpha(effect, effect->nodes[5], &unturned,
                                   &effect->kotei.second_alpha);
        effect_node_queue_at_alpha(effect, effect->nodes[6], &unturned,
                                   &effect->kotei.second_alpha);
        effect_node_queue_at_alpha(effect, effect->nodes[7], &unturned,
                                   &effect->kotei.second_alpha);
    }
    if (effect->kotei_words.late_shown == 1) {
        __declspec(align(16)) Matrix placed;
        matrix_load_at(&effect->other->matrices[0], &effect->position.x);
        matrix_scale_by(&effect->kotei.late_scale.x);
        matrix_copy(&placed, &matrix_current);
        effect_node_queue_at_fade(effect, effect->nodes[8], &placed);
        effect_node_queue_at_fade(effect, effect->nodes[9], &placed);
        if (linked) {
            effect_node_queue_at_fade(effect, linked->nodes[0], &placed);
        } else {
            float alpha = effect->fade;
            mesh_queue_unculled(effect->model, 0, 0x35, &placed, alpha);
        }
    }
}

void effect_sumau_draw(Effect *effect)
{
    switch (effect->sumau_words.state) {
    case EFFECT_SUMAU_FIRE:
        effect_sumau_fire_draw(effect);
        break;
    case EFFECT_SUMAU_BALL:
        effect_sumau_ball_draw(effect);
        break;
    case EFFECT_SUMAU_BURST:
        effect_sumau_burst_draw(effect);
        break;
    case EFFECT_SUMAU_WAVE:
        effect_sumau_wave_draw(effect);
        break;
    case EFFECT_SUMAU_PULSE:
        effect_sumau_pulse_draw(effect);
        break;
    }
}

// the mesh stands at the effect's point, its z along the throw's way
void effect_sumau_fire_draw(Effect *effect)
{
    ModelNode *node;
    if (effect->sumau_fire_words.throwing != 1) {
        return;
    }
    short meshes[] = {0x45};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    float alpha =
        effect->life < 0 ? 1.0F : 1.0F - (1.0F / effect->life) * effect->age;
    node = model_node_find_inline(effect->model, 0x45);
    if (!node) {
        return;
    }
    Vector toward;
    int tilt;
    int turn;
    camera_facing(&effect->unit->positions[0], &toward, &tilt, &turn);
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &effect->unit->matrices[0]);
    vector_copy((Vector *)&matrix.m[12], &effect->unit->positions[0]);
    matrix_product(
        &matrix,
        &effect->unit->matrices[UNIT_OWN_MATRICES + EFFECT_SUMAU_THROW_PART],
        &matrix);
    vector_copy((Vector *)&matrix.m[12],
                &effect->unit->points[EFFECT_SUMAU_THROW_PART]);
    Vector at;
    point_transform_by(&at.x, &matrix, &effect->sumau_fire.aim_offset.x);
    Vector along;
    vector_subtract(&along, &at,
                    &effect->unit->points[EFFECT_SUMAU_THROW_PART]);
    Vector direction;
    vector_normalize(&direction, &along);
    Vector side;
    vector_cross_inline(&side, &axis_y, &direction);
    vector_normalize(&side, &side);
    Vector up;
    vector_cross_inline(&up, &direction, &side);
    vector_normalize(&up, &up);
    matrix_copy_inline(&matrix, &matrix_base);
    matrix.m[0] = side.x;
    matrix.m[1] = side.y;
    matrix.m[2] = side.z;
    matrix.m[4] = up.x;
    matrix.m[5] = up.y;
    matrix.m[6] = up.z;
    matrix.m[8] = direction.x;
    matrix.m[9] = direction.y;
    matrix.m[10] = direction.z;
    matrix.m[12] = effect->position.x;
    matrix.m[13] = effect->position.y;
    matrix.m[14] = effect->position.z;
    matrix_load(&matrix);
    matrix_rotate_z(-tilt);
    matrix_scale_by(&effect->sumau_fire.scale.x);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node->states, 0x45, &matrix, alpha);
}

#define EFFECT_SUMAU_FLASH_MESH 0x4a
#define EFFECT_SUMAU_SCREEN_STEPS 10

// the flash and three animated layers (0x47 to 0x49) face the camera at the
// item's position. during the spray, a second flash tracks the thrower's
// part 9 in screen space and fades to zero at age 10
void effect_sumau_ball_draw(Effect *effect)
{
    ModelNode *node;
    short meshes[] = {0x47, 0x48, 0x49};
    if (effect->sumau_ball_words.followed_move != EFFECT_SUMAU_SPRAY_MOVE &&
        effect->sumau_ball_words.followed_move != EFFECT_SUMAU_END_MOVE) {
        return;
    }
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward;
    int tilt;
    int turn;
    camera_facing(&effect->other->positions[0], &toward, &tilt, &turn);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&effect->other->positions[0].x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    __declspec(align(16)) Matrix matrix;
    if (effect->sumau_ball_words.followed_move == EFFECT_SUMAU_SPRAY_MOVE &&
        effect->age <= EFFECT_SUMAU_SCREEN_STEPS) {
        Vector offset;
        offset.x = 0.0F;
        offset.y = 2.5F;
        offset.z = 0.6F;
        offset.w = 1.0F;
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES +
                                               EFFECT_SUMAU_THROW_PART],
                       &matrix_current);
        Vector point;
        matrix_current_transform_point(&point.x, &offset.x);
        float alpha = 1.0F - (effect->age * (1.0F / EFFECT_SUMAU_SCREEN_STEPS));
        matrix_push_base();
        matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
        matrix_product(&matrix_current, &matrix_current,
                       &camera_matrices.plain_projection);
        __declspec(align(16)) Matrix to_screen;
        matrix_current_get(&to_screen);
        matrix_pop(1);
        Vector screen;
        point_transform_inline(&screen.x, &point.x, &to_screen);
        // @bug logic: no check for zero or negative w. behind the camera,
        // a negative w mirrors the flash across the centre of the screen
        vector_scale_all(&screen, &screen, (1.0F / screen.w));
        // @hack type: x and y truncate to 16 bits before matrix_screen_point
        short x = float_to_int(present_parameters.BackBufferWidth *
                               ((screen.x + 1.0F) * 0.5F));
        short y = float_to_int(present_parameters.BackBufferHeight *
                               (1.0F - ((screen.y + 1.0F) * 0.5F)));
        matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, 0.2F, x, y);
        mesh_queue(effect->model, 0, EFFECT_SUMAU_FLASH_MESH, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    }
    matrix_copy_inline(&matrix_current, &facing);
    // @hack redundant: disabled draw of the flash at zero alpha
    if (0) {
        matrix_copy_inline(&matrix, &facing);
        mesh_queue(effect->model, 0, EFFECT_SUMAU_FLASH_MESH, &matrix, 0.0F,
                   DRAW_GROUP_FRAME);
    }
    matrix_scale_by(&effect->sumau_ball.scale.x);
    matrix_current_get(&matrix);
    float alpha = effect->sumau_ball.scale.w;
    Model *model = effect->model;
    model_file_mesh_sphere_scale(model->file, EFFECT_SUMAU_FLASH_MESH, 0.0F);
    mesh_queue(model, 0, EFFECT_SUMAU_FLASH_MESH, &matrix, alpha,
               DRAW_GROUP_FRAME);
    node = model_node_find_inline(effect->model, 0x47);
    if (node) {
        // @hack redundant: each animated layer rebuilds the flash matrix
        matrix_copy_inline(&matrix_current, &facing);
        matrix_scale_by(&effect->sumau_ball.scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->sumau_ball.scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, 0x47, 0.0F);
        mesh_queue(model, states, 0x47, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, 0x48);
    if (node) {
        matrix_copy_inline(&matrix_current, &facing);
        matrix_scale_by(&effect->sumau_ball.scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->sumau_ball.scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, 0x48, 0.0F);
        mesh_queue(model, states, 0x48, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, 0x49);
    if (node) {
        matrix_copy_inline(&matrix_current, &facing);
        matrix_scale_by(&effect->sumau_ball.scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->sumau_ball.scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        model_file_mesh_sphere_scale(model->file, 0x49, 0.0F);
        mesh_queue(model, states, 0x49, &matrix, alpha, DRAW_GROUP_FRAME);
    }
}

void effect_sumau_burst_draw(Effect *effect)
{
    short meshes[] = {0x4c, 0x4d};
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
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    // @hack redundant: the matrix stored in turned goes unread
    Vector up;
    floats3_copy(&up.x, &effect->unit->matrices[0].m[4]);
    Vector offset;
    vector_set_length(&offset, &up, 0.05F);
    Vector at;
    vector_add(&at, &effect->position, &offset);
    matrix_load_base();
    matrix_move(&at.x);
    // @bug uninitialized: nothing sets spin, the axis the turn below takes
    Vector spin;
    float lean = angle_radians(vector_angle_units(&axis_y, &up));
    matrix_rotate_axis_in(&matrix_current, &spin.x, sin(lean), cos(lean));
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    if (effect->age > effect->sumau_burst_words.flash_steps) {
        return;
    }
    ModelNode *node = model_node_find_inline(effect->model, 0x4d);
    if (!node) {
        return;
    }
    matrix_load(&facing);
    matrix_scale_by(&effect->sumau_burst.flash_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node->states, 0x4d, &matrix,
                        effect->sumau_burst.flash_scale.w);
}

#define MESH_QUEUE_WITH_NODE_STATES(model_, index, matrix, alpha)              \
    {                                                                          \
        Model *model = model_;                                                 \
        mesh_queue(model, model_node_find_inline(model, index)->states, index, \
                   matrix, alpha, DRAW_GROUP_FRAME);                           \
    }

// the lean about z, in radians, of the wave's meshes that turn to the camera
#define EFFECT_SUMAU_WAVE_LEAN 0.04F

void effect_sumau_wave_draw(Effect *effect)
{
    short meshes[] = {0x5b, 0x5c, 0x5d, 0x59, 0x5a, 0x5e, 0x5f};
    if (effect->sumau_wave_words.glowing == 0) {
        return;
    }
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward;
    int tilt;
    int turn;
    camera_facing(&effect->unit->positions[0], &toward, &tilt, &turn);
    Vector at;
    vector_copy3(&at, &effect->unit->positions[0]);
    __declspec(align(16)) Matrix matrix;
    matrix_load(&matrix_base);
    matrix_scale_by(&effect->sumau_wave.glow_scale.x);
    matrix_move(&at.x);
    matrix_current_get(&matrix);
    // @bug memory: the animation loop skips missing mesh nodes. the queue still
    // dereferences them to read states
    MESH_QUEUE_WITH_NODE_STATES(effect->model, 0x5b, &matrix,
                                effect->sumau_wave.glow_scale.w);
    MESH_QUEUE_WITH_NODE_STATES(effect->model, 0x5c, &matrix,
                                effect->sumau_wave.glow_scale.w);
    MESH_QUEUE_WITH_NODE_STATES(effect->model, 0x5d, &matrix,
                                effect->sumau_wave.glow_scale.w);
    matrix_load_base();
    matrix_rotate_z_radians(EFFECT_SUMAU_WAVE_LEAN);
    matrix_rotate_y(turn);
    matrix_scale_by(&effect->sumau_wave.glow_scale.x);
    matrix_move(&at.x);
    matrix_current_get(&matrix);
    MESH_QUEUE_WITH_NODE_STATES(effect->model, 0x59, &matrix,
                                effect->sumau_wave.glow_scale.w);
    MESH_QUEUE_WITH_NODE_STATES(effect->model, 0x5a, &matrix,
                                effect->sumau_wave.glow_scale.w);
    // @hack redundant: the tilted matrix rebuilt here and again for mesh 0x60.
    // mesh 0x59 already used the same transform
    matrix_load_base();
    matrix_rotate_z_radians(EFFECT_SUMAU_WAVE_LEAN);
    matrix_rotate_y(turn);
    matrix_scale_by(&effect->sumau_wave.glow_scale.x);
    matrix_move(&at.x);
    matrix_current_get(&matrix);
    MESH_QUEUE_WITH_NODE_STATES(effect->model, 0x5e, &matrix,
                                effect->sumau_wave.glow_scale.w);
    MESH_QUEUE_WITH_NODE_STATES(effect->model, 0x5f, &matrix,
                                effect->sumau_wave.glow_scale.w);
    matrix_load_base();
    matrix_rotate_z_radians(EFFECT_SUMAU_WAVE_LEAN);
    matrix_rotate_y(turn);
    matrix_scale_by(&effect->sumau_wave.glow_scale.x);
    matrix_move(&at.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x60, &matrix, effect->sumau_wave.glow_scale.w,
               DRAW_GROUP_FRAME);
}
