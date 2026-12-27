// the draw of EFFECT_ARUMA, from the model of a CHAR_ARUMA, a CHAR_ARUB or a
// CHAR_S_ARU. a CHAR_S_ARU's model numbers each mesh 4 higher

#include <math.h>
#include "camera/view.h"
#include "collision/probe.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "unit/unit.h"

// after launch, stretch three meshes back toward the launch point. use width on
// x and y, twice depth on z. two meshes fade over
// EFFECT_ARUMA_STRETCH_FADE_STEPS
#define EFFECT_ARUMA_STRETCH_DISTANCE_MIN 1.5F
#define EFFECT_ARUMA_STRETCH_WIDTH_MAX 1.5F
#define EFFECT_ARUMA_STRETCH_DEPTH_MAX 2.0F
#define EFFECT_ARUMA_STRETCH_FADE_STEPS 30

// laser mesh offset toward the camera
#define EFFECT_ARUMA_TOWARD_CAMERA 0.05F

// how far an EFFECT_ARUMA_MARIO's meshes stand above the ground or the item
#define EFFECT_ARUMA_MESH_RISE 5.6F
// duration of the camera-facing mesh in EFFECT_ARUMA_MARIO
#define EFFECT_ARUMA_FACING_MESH_STEPS 40

// the turns of an EFFECT_ARUMA_MARIO_HOLD's second pair of meshes. the first
// pair turns the opposite way
#define EFFECT_ARUMA_X_TURN (TURN_RADIANS / 8)
#define EFFECT_ARUMA_Z_TURN DEGREES_RADIANS(25.0F)

void effect_aruma_ball_draw(Effect *effect);
void effect_aruma_s_aru_ball_draw(Effect *effect);
void effect_aruma_laser_draw(Effect *effect);
void effect_aruma_s_aru_laser_draw(Effect *effect);
void effect_aruma_mario_draw(Effect *effect);
void effect_aruma_s_aru_mario_draw(Effect *effect);
void effect_aruma_mario_hold_draw(Effect *effect);
void effect_aruma_s_aru_mario_hold_draw(Effect *effect);
void effect_aruma_long_glow_draw(Effect *effect);
void effect_aruma_s_aru_long_glow_draw(Effect *effect);
void effect_aruma_short_glow_draw(Effect *effect);
void effect_aruma_s_aru_short_glow_draw(Effect *effect);

static inline void matrix_rotate_z_radians_one_pointer(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    float *m = matrix_current.m;
    float x = m[0];
    float y = m[1];
    float z = m[2];
    m[0] = m[4] * s + x * c;
    m[1] = m[5] * s + y * c;
    m[2] = m[6] * s + z * c;
    float negative = -s;
    m[4] = negative * x + m[4] * c;
    m[5] = negative * y + m[5] * c;
    m[6] = negative * z + m[6] * c;
}
static inline void matrix_rotate_x_radians_scaled_apart(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    float *row = &matrix_current.m[MATRIX_ROW_Y];
    float *other = &matrix_current.m[MATRIX_ROW_Z];
    float x = row[0];
    float y = row[1];
    float z = row[2];
    row[0] = other[0] * s + x * c;
    row[1] = other[1] * s + y * c;
    row[2] = other[2] * s + z * c;
    float negative = -s;
    float scaled = other[0] * c;
    other[0] = negative * x + scaled;
    scaled = other[1] * c;
    other[1] = negative * y + scaled;
    scaled = other[2] * c;
    other[2] = negative * z + scaled;
}
static inline float turned_back_away_first(float toward, float away, float s,
                                           float c)
{
    float scaled = away * c;
    return scaled + toward * (-s);
}
static inline void matrix_rotate_z_radians_by_element(float radians)
{
    float c = cos(radians);
    float s = sin(radians);
    float *row = &matrix_current.m[MATRIX_ROW_X];
    float *other = &matrix_current.m[MATRIX_ROW_Y];
    float x = row[0];
    float y = row[1];
    float z = row[2];
    row[0] = other[0] * s + x * c;
    row[1] = other[1] * s + y * c;
    row[2] = other[2] * s + z * c;
    other[0] = turned_back_away_first(x, other[0], s, c);
    other[1] = turned_back_away_first(y, other[1], s, c);
    other[2] = turned_back_away_first(z, other[2], s, c);
}
static inline void matrix_rotate_y_radians_compound(float radians)
{
    float c = cosf(radians);
    float s = sinf(radians);
    rows_rotate_compound(&matrix_current.m[MATRIX_ROW_Z],
                         &matrix_current.m[MATRIX_ROW_X], s, c);
}

// alpha moves by up to half of this either way
#define EFFECT_ARUMA_FLICKER_RANGE 0.6F

// flicker between opaque_age and fade_out_age. the update holds alpha at 1
// during this interval, so flicker can only dim the mesh
static inline float effect_aruma_flicker(Effect *effect, float alpha)
{
    float flicker;
    if (effect->aruma_glow_words.opaque_age < effect->age &&
        effect->aruma_glow_words.fade_out_age > effect->age) {
        flicker = random_around(alpha, EFFECT_ARUMA_FLICKER_RANGE);
    } else {
        flicker = alpha;
    }
    return level_clamp(flicker);
}

// the bursts have no draw. they are only particles
void effect_aruma_draw(Effect *effect)
{
    switch (effect->variant) {
    case EFFECT_ARUMA_BALL:
        effect_aruma_ball_draw(effect);
        break;
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL:
        effect_aruma_s_aru_ball_draw(effect);
        break;
    case EFFECT_ARUMA_LASER:
        effect_aruma_laser_draw(effect);
        break;
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER:
        effect_aruma_s_aru_laser_draw(effect);
        break;
    case EFFECT_ARUMA_MARIO:
        effect_aruma_mario_draw(effect);
        break;
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_MARIO:
        effect_aruma_s_aru_mario_draw(effect);
        break;
    case EFFECT_ARUMA_MARIO_HOLD:
        effect_aruma_mario_hold_draw(effect);
        break;
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_MARIO_HOLD:
        effect_aruma_s_aru_mario_hold_draw(effect);
        break;
    case EFFECT_ARUMA_LONG_GLOW:
        effect_aruma_long_glow_draw(effect);
        break;
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LONG_GLOW:
        effect_aruma_s_aru_long_glow_draw(effect);
        break;
    case EFFECT_ARUMA_SHORT_GLOW:
        effect_aruma_short_glow_draw(effect);
        break;
    case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_SHORT_GLOW:
        effect_aruma_s_aru_short_glow_draw(effect);
        break;
    }
}

void effect_aruma_ball_draw(Effect *effect)
{
    short meshes[6] = {0x4b, 0x4c, 0x4d, 0x83, 0x84, 0x85};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @bug memory: allocation failure leaves a null node. only the loop above
    // and the last three nodes have null checks
    ModelNode *first = effect->nodes[0];
    ModelNode *second = effect->nodes[1];
    ModelNode *third = effect->nodes[2];
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    matrix_scale(0.5F, 0.5F, 0.5F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, first->states, meshes[0], &matrix,
                        effect->fade);

    // @hack redundant: loads the base here and below, then matrix_load replaces
    // it at once
    //
    // @hack redundant: rebuilds for meshes[2] the matrix already made
    // for meshes[1]
    matrix_load_base();
    matrix_load(&facing);
    matrix_scale(0.6F, 0.6F, 0.6F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, second->states, meshes[1], &matrix,
                        effect->fade);

    matrix_load_base();
    matrix_load(&facing);
    matrix_scale(0.6F, 0.6F, 0.6F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, third->states, meshes[2], &matrix,
                        effect->fade);

    matrix_load(&facing);
    matrix_rotate_z_radians_one_pointer(effect->aruma_ball.turn);
    matrix_scale(0.5F, 0.5F, 0.5F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x49, &matrix,
                        effect->aruma_ball.pulse_alpha);

    if (effect->unit->move == 1) {
        Vector toward_start;
        vector_subtract(&toward_start,
                        (const Vector *)effect->aruma_ball.launch_point,
                        &effect->position);
        float length = vector_length(&toward_start);
        if (length > EFFECT_ARUMA_STRETCH_DISTANCE_MIN) {
            matrix_load_base();
            matrix_rotate_y_radians(atan2(toward_start.x, toward_start.z));
            matrix_rotate_x_radians(
                -atan2(toward_start.y, sqrt(toward_start.x * toward_start.x +
                                            toward_start.z * toward_start.z)));
            const float *point = effect->unit->position;
            matrix_move(point);
            float width = length * 0.5F;
            float depth = length * 0.8F;
            // @hack redundant: the lower bounds, which a length above
            // EFFECT_ARUMA_STRETCH_DISTANCE_MIN never reaches
            if (depth > EFFECT_ARUMA_STRETCH_DEPTH_MAX) {
                depth = EFFECT_ARUMA_STRETCH_DEPTH_MAX;
            } else if (depth < 0.0F) {
                depth = 0.0F;
            }
            if (width > EFFECT_ARUMA_STRETCH_WIDTH_MAX) {
                width = EFFECT_ARUMA_STRETCH_WIDTH_MAX;
            } else if (width < 0.0F) {
                width = 0.0F;
            }
            matrix_scale(width, width, depth * 2.0F);
            matrix_current_get(&matrix);
            effect->aruma_ball.stretch_alpha =
                1.0F - (effect->age - effect->aruma_ball_words.launch_age) *
                           (1.0F / EFFECT_ARUMA_STRETCH_FADE_STEPS);
            effect->aruma_ball.stretch_alpha =
                effect->aruma_ball.stretch_alpha > 1.0F
                    ? 1.0F
                    : effect->aruma_ball.stretch_alpha;
            effect->aruma_ball.stretch_alpha =
                effect->aruma_ball.stretch_alpha < 0.0F
                    ? 0.0F
                    : effect->aruma_ball.stretch_alpha;
            // @bug logic: model_node_additive_queue sets blending on the first
            // node for each mesh. the stretched mesh uses the last node, so an
            // existing model node gets the blend instead
            ModelNode *node = effect->nodes[3];
            if (node) {
                model_node_additive_queue(effect->model, meshes[3]);
                mesh_queue(effect->model, node->states, meshes[3], &matrix,
                           effect->aruma_ball.stretch_alpha, DRAW_GROUP_FRAME);
            }
            node = effect->nodes[4];
            if (node) {
                model_node_additive_queue(effect->model, meshes[4]);
                mesh_queue(effect->model, node->states, meshes[4], &matrix,
                           effect->aruma_ball.stretch_alpha, DRAW_GROUP_FRAME);
            }
            node = effect->nodes[5];
            if (node) {
                model_node_additive_queue(effect->model, meshes[5]);
                mesh_queue(effect->model, node->states, meshes[5], &matrix,
                           effect->fade, DRAW_GROUP_FRAME);
            }
        }
    }
}

// effect_aruma_ball_draw with a CHAR_S_ARU's meshes
void effect_aruma_s_aru_ball_draw(Effect *effect)
{
    short meshes[6] = {0x4f, 0x50, 0x51, 0x87, 0x88, 0x89};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @bug memory: any of these may be null, as in effect_aruma_ball_draw
    ModelNode *first = effect->nodes[0];
    ModelNode *second = effect->nodes[1];
    ModelNode *third = effect->nodes[2];
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    matrix_scale(0.5F, 0.5F, 0.5F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, first->states, meshes[0], &matrix,
                        effect->fade);

    // @hack redundant: the base replaced at once and the matrix made twice, as
    // in effect_aruma_ball_draw
    matrix_load_base();
    matrix_load(&facing);
    matrix_scale(0.6F, 0.6F, 0.6F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, second->states, meshes[1], &matrix,
                        effect->fade);

    matrix_load_base();
    matrix_load(&facing);
    matrix_scale(0.6F, 0.6F, 0.6F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, third->states, meshes[2], &matrix,
                        effect->fade);

    matrix_load(&facing);
    matrix_rotate_z_radians_one_pointer(effect->aruma_ball.turn);
    matrix_scale(0.5F, 0.5F, 0.5F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x4d, &matrix,
                        effect->aruma_ball.pulse_alpha);

    if (effect->unit->move == 1) {
        Vector toward_start;
        vector_subtract(&toward_start,
                        (const Vector *)effect->aruma_ball.launch_point,
                        &effect->position);
        float length = vector_length(&toward_start);
        if (length > EFFECT_ARUMA_STRETCH_DISTANCE_MIN) {
            matrix_load_base();
            matrix_rotate_y_radians(atan2(toward_start.x, toward_start.z));
            matrix_rotate_x_radians(
                -atan2(toward_start.y, sqrt(toward_start.x * toward_start.x +
                                            toward_start.z * toward_start.z)));
            const float *point = effect->unit->position;
            matrix_move(point);
            float width = length * 0.5F;
            float depth = length * 0.8F;
            // @hack redundant: clamps below 0, as in effect_aruma_ball_draw
            if (depth > EFFECT_ARUMA_STRETCH_DEPTH_MAX) {
                depth = EFFECT_ARUMA_STRETCH_DEPTH_MAX;
            } else if (depth < 0.0F) {
                depth = 0.0F;
            }
            if (width > EFFECT_ARUMA_STRETCH_WIDTH_MAX) {
                width = EFFECT_ARUMA_STRETCH_WIDTH_MAX;
            } else if (width < 0.0F) {
                width = 0.0F;
            }
            matrix_scale(width, width, depth * 2.0F);
            matrix_current_get(&matrix);
            // @hack spelling: the alpha held by two more stores, as in
            // effect_aruma_ball_draw
            effect->aruma_ball.stretch_alpha =
                1.0F - (effect->age - effect->aruma_ball_words.launch_age) *
                           (1.0F / EFFECT_ARUMA_STRETCH_FADE_STEPS);
            effect->aruma_ball.stretch_alpha =
                effect->aruma_ball.stretch_alpha > 1.0F
                    ? 1.0F
                    : effect->aruma_ball.stretch_alpha;
            effect->aruma_ball.stretch_alpha =
                effect->aruma_ball.stretch_alpha < 0.0F
                    ? 0.0F
                    : effect->aruma_ball.stretch_alpha;
            // @bug logic: the blend can miss the start's node, as in
            // effect_aruma_ball_draw
            ModelNode *node = effect->nodes[3];
            if (node) {
                model_node_additive_queue(effect->model, meshes[3]);
                mesh_queue(effect->model, node->states, meshes[3], &matrix,
                           effect->aruma_ball.stretch_alpha, DRAW_GROUP_FRAME);
            }
            node = effect->nodes[4];
            if (node) {
                model_node_additive_queue(effect->model, meshes[4]);
                mesh_queue(effect->model, node->states, meshes[4], &matrix,
                           effect->aruma_ball.stretch_alpha, DRAW_GROUP_FRAME);
            }
            node = effect->nodes[5];
            if (node) {
                model_node_additive_queue(effect->model, meshes[5]);
                mesh_queue(effect->model, node->states, meshes[5], &matrix,
                           effect->fade, DRAW_GROUP_FRAME);
            }
        }
    }
}

void effect_aruma_laser_draw(Effect *effect)
{
    short meshes[4] = {0x4e, 0x4f, 0x51, 0x52};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @bug logic: the loop animates the nodes appended at startup. the draw
    // uses the first node for each mesh. an existing model node therefore draws
    // without that animation
    //
    // @bug memory: if the model lacks a node and startup fails to allocate one,
    // the queue reads states through null
    ModelNode *node_4e = model_node_find_inline(effect->model, meshes[0]);
    ModelNode *node_4f = model_node_find_inline(effect->model, meshes[1]);
    ModelNode *node_51 = model_node_find_inline(effect->model, meshes[2]);
    ModelNode *node_52 = model_node_find_inline(effect->model, meshes[3]);
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    Vector offset;
    vector_set_length(&offset, &toward_camera, EFFECT_ARUMA_TOWARD_CAMERA);
    Vector position;
    vector_add(&position, &effect->position, &offset);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    __declspec(align(16)) Matrix matrix;

    matrix_scale(0.4F, 0.4F, 0.4F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_4e->states, 0x4e, &matrix,
                        effect->fade);

    // @hack redundant: here and below, loads the base only for matrix_load to
    // replace it at once
    //
    // @hack redundant: rebuilds the matrix of mesh 0x4e for 0x4f, 0x50 and 0x52
    matrix_load_base();
    matrix_load(&facing);
    matrix_scale(0.4F, 0.4F, 0.4F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_4f->states, 0x4f, &matrix,
                        effect->fade);

    matrix_load_base();
    matrix_load(&facing);
    matrix_current.m[0] *= 0.4F;
    matrix_current.m[4] *= 0.4F;
    matrix_current.m[8] *= 0.4F;
    matrix_current.m[1] *= 0.4F;
    matrix_current.m[5] *= 0.4F;
    matrix_current.m[9] *= 0.4F;
    matrix_current.m[2] *= 0.4F;
    matrix_current.m[6] *= 0.4F;
    matrix_current.m[10] *= 0.4F;
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x50, &matrix,
                        effect->aruma_laser.pulse_alpha);

    matrix_load(&facing);
    matrix_rotate_z_radians_inline(effect->aruma_laser.turn);
    matrix_scale(0.4F, 0.4F, 0.4F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_51->states, 0x51, &matrix,
                        effect->fade);

    matrix_load(&facing);
    matrix_scale(0.4F, 0.4F, 0.4F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_52->states, 0x52, &matrix,
                        effect->fade);
}

// effect_aruma_laser_draw with a CHAR_S_ARU's meshes
void effect_aruma_s_aru_laser_draw(Effect *effect)
{
    short meshes[4] = {0x52, 0x53, 0x55, 0x56};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = effect->nodes[i];
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @bug logic: a mesh can draw without its animation, as in
    // effect_aruma_laser_draw
    //
    // @bug memory: any of these may be null, as there
    ModelNode *node_52 = model_node_find_inline(effect->model, meshes[0]);
    ModelNode *node_53 = model_node_find_inline(effect->model, meshes[1]);
    ModelNode *node_55 = model_node_find_inline(effect->model, meshes[2]);
    ModelNode *node_56 = model_node_find_inline(effect->model, meshes[3]);
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    Vector offset;
    vector_set_length(&offset, &toward_camera, EFFECT_ARUMA_TOWARD_CAMERA);
    Vector position;
    vector_add(&position, &effect->position, &offset);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_move(&position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    __declspec(align(16)) Matrix matrix;

    matrix_scale(0.4F, 0.4F, 0.4F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_52->states, 0x52, &matrix,
                        effect->fade);

    // @hack redundant: the base replaced at once and the matrix made again for
    // 0x53, 0x54 and 0x56, as in effect_aruma_laser_draw
    matrix_load_base();
    matrix_load(&facing);
    matrix_scale(0.4F, 0.4F, 0.4F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_53->states, 0x53, &matrix,
                        effect->fade);

    matrix_load_base();
    matrix_load(&facing);
    // @hack spelling: the scale written out, as in effect_aruma_laser_draw
    matrix_current.m[0] *= 0.4F;
    matrix_current.m[4] *= 0.4F;
    matrix_current.m[8] *= 0.4F;
    matrix_current.m[1] *= 0.4F;
    matrix_current.m[5] *= 0.4F;
    matrix_current.m[9] *= 0.4F;
    matrix_current.m[2] *= 0.4F;
    matrix_current.m[6] *= 0.4F;
    matrix_current.m[10] *= 0.4F;
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x54, &matrix,
                        effect->aruma_laser.pulse_alpha);

    matrix_load(&facing);
    matrix_rotate_z_radians_inline(effect->aruma_laser.turn);
    matrix_scale(0.4F, 0.4F, 0.4F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_55->states, 0x55, &matrix,
                        effect->fade);

    matrix_load(&facing);
    matrix_scale(0.4F, 0.4F, 0.4F);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node_56->states, 0x56, &matrix,
                        effect->fade);
}

// how far below the item the draw looks for the ground
#define EFFECT_ARUMA_GROUND_REACH 10.0F

// move the effect onto the ground or an object below the item. keep its
// previous position if the probe misses
void effect_aruma_mario_draw(Effect *effect)
{
    ModelNode *node;
    short meshes[7] = {0x53, 0x54, 0x57, 0x58, 0x59, 0x5a, 0x5b};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector top;
    floats3_copy(&top.x, effect->unit->position);
    Vector bottom;
    floats3_copy(&bottom.x, effect->unit->position);
    bottom.y -= EFFECT_ARUMA_GROUND_REACH;
    Vector ground;
    Vector slope;
    float distance;
    unsigned short surface;
    if (probe_segment(0, &top.x, &bottom.x, &ground, &slope, &distance,
                      &surface)) {
        floats3_copy(&effect->position.x, &ground.x);
    }
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    Vector position;
    floats3_copy(&position.x, &effect->position.x);
    position.y += EFFECT_ARUMA_MESH_RISE;
    __declspec(align(16)) Matrix matrix;
    Model *model;
    PassStates *states;
    if (effect->age < EFFECT_ARUMA_FACING_MESH_STEPS) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.facing_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->aruma_mario.facing_scale.w;
        model = effect->model;
        model_file_mesh_sphere_scale(model->file, 0x55, 0.0F);
        mesh_queue(model, 0, 0x55, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    matrix_load_base();
    matrix_move(&position.x);
    matrix_scale_by(&effect->aruma_mario.still_mesh_scale.x);
    matrix_current_get(&matrix);
    float alpha = effect->aruma_mario.still_mesh_scale.w;
    model = effect->model;
    model_file_mesh_sphere_scale(model->file, 0x56, 0.0F);
    mesh_queue(model, 0, 0x56, &matrix, alpha, DRAW_GROUP_FRAME);
    // @hack redundant: the same matrix made again in each block
    node = model_node_find_inline(effect->model, meshes[0]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[0], 0.0F);
        mesh_queue(model, states, meshes[0], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[1]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[1], 0.0F);
        mesh_queue(model, states, meshes[1], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[2]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[2], 0.0F);
        mesh_queue(model, states, meshes[2], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[3]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[3], 0.0F);
        mesh_queue(model, states, meshes[3], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[4]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[4], 0.0F);
        mesh_queue(model, states, meshes[4], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[5]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[5], 0.0F);
        mesh_queue(model, states, meshes[5], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[6]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[6], 0.0F);
        mesh_queue(model, states, meshes[6], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
}

// effect_aruma_mario_draw with a CHAR_S_ARU's meshes. they stand above the item
// itself, and the effect keeps its point
void effect_aruma_s_aru_mario_draw(Effect *effect)
{
    // @hack spelling: one node throughout, as in effect_aruma_mario_draw
    ModelNode *node;
    short meshes[7] = {0x57, 0x58, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    Vector position;
    floats3_copy(&position.x, effect->unit->position);
    position.y += EFFECT_ARUMA_MESH_RISE;
    __declspec(align(16)) Matrix matrix;
    // @hack spelling: these blocks expand mesh_queue_unculled inline, as in
    // effect_aruma_mario_draw
    Model *model;
    PassStates *states;
    if (effect->age < EFFECT_ARUMA_FACING_MESH_STEPS) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.facing_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->aruma_mario.facing_scale.w;
        model = effect->model;
        model_file_mesh_sphere_scale(model->file, 0x59, 0.0F);
        mesh_queue(model, 0, 0x59, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    matrix_load_base();
    matrix_move(&position.x);
    Vector *scale = &effect->aruma_mario.still_mesh_scale;
    matrix_scale_by(&scale->x);
    matrix_current_get(&matrix);
    float alpha = scale->w;
    model = effect->model;
    model_file_mesh_sphere_scale(model->file, 0x5a, 0.0F);
    mesh_queue(model, 0, 0x5a, &matrix, alpha, DRAW_GROUP_FRAME);
    // @hack spelling: a block for each of the seven meshes, as in
    // effect_aruma_mario_draw
    //
    // @hack redundant: the same matrix made again in each block, as there
    node = model_node_find_inline(effect->model, meshes[0]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[0], 0.0F);
        mesh_queue(model, states, meshes[0], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[1]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[1], 0.0F);
        mesh_queue(model, states, meshes[1], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[2]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[2], 0.0F);
        mesh_queue(model, states, meshes[2], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[3]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[3], 0.0F);
        mesh_queue(model, states, meshes[3], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[4]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[4], 0.0F);
        mesh_queue(model, states, meshes[4], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[5]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[5], 0.0F);
        mesh_queue(model, states, meshes[5], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
    node = model_node_find_inline(effect->model, meshes[6]);
    if (node) {
        matrix_load_base();
        matrix_move(&position.x);
        matrix_scale_by(&effect->aruma_mario.animated_scale.x);
        matrix_current_get(&matrix);
        float node_alpha = effect->aruma_mario.animated_scale.w;
        model = effect->model;
        states = node->states;
        model_file_mesh_sphere_scale(model->file, meshes[6], 0.0F);
        mesh_queue(model, states, meshes[6], &matrix, node_alpha,
                   DRAW_GROUP_FRAME);
    }
}

// two pairs tilt in opposite directions about x and z. the third pair faces the
// camera
void effect_aruma_mario_hold_draw(Effect *effect)
{
    const short second_mesh = 0x6b;
    short meshes[6] = {0x6a, second_mesh, 0x6c, 0x6d, 0x6e, 0x6f};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    matrix_load_base();
    matrix_rotate_x_radians_scaled_apart(-EFFECT_ARUMA_X_TURN);
    matrix_rotate_z_radians_inline(-EFFECT_ARUMA_Z_TURN);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix turned_negative;
    matrix_current_get(&turned_negative);
    matrix_load_base();
    matrix_rotate_x_radians_inline(EFFECT_ARUMA_X_TURN);
    matrix_rotate_z_radians_by_element(EFFECT_ARUMA_Z_TURN);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix turned_positive;
    matrix_current_get(&turned_positive);
    __declspec(align(16)) Matrix matrix;
    ModelNode *node;

    // @hack redundant: a pair's matrix made again for its second mesh
    node = model_node_find_inline(effect->model, meshes[0]);
    if (node) {
        matrix_load(&turned_negative);
        Vector *scale = &effect->aruma_mario_hold.first_pair_scale;
        matrix_scale_by(&scale->x);
        matrix_current_get(&matrix);
        float alpha = scale->w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[0], &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, second_mesh);
    if (node) {
        matrix_load(&turned_negative);
        Vector *scale = &effect->aruma_mario_hold.first_pair_scale;
        matrix_scale_by(&scale->x);
        matrix_current_get(&matrix);
        float alpha = scale->w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, second_mesh, &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, meshes[2]);
    if (node) {
        matrix_load(&turned_positive);
        matrix_scale_by(&effect->aruma_mario_hold.second_pair_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->aruma_mario_hold.second_pair_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[2], &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, meshes[3]);
    if (node) {
        matrix_load(&turned_positive);
        matrix_scale_by(&effect->aruma_mario_hold.second_pair_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->aruma_mario_hold.second_pair_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[3], &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, meshes[4]);
    if (node) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_move(&effect->position.x);
        matrix_scale_by(&effect->aruma_mario_hold.facing_pair_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->aruma_mario_hold.facing_pair_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[4], &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, meshes[5]);
    if (node) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_move(&effect->position.x);
        Vector *scale = &effect->aruma_mario_hold.facing_pair_scale;
        matrix_scale_by(&scale->x);
        matrix_current_get(&matrix);
        float alpha = scale->w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[5], &matrix, alpha);
    }
}

// effect_aruma_mario_hold_draw with a CHAR_S_ARU's meshes
void effect_aruma_s_aru_mario_hold_draw(Effect *effect)
{
    // @hack spelling: use a separate constant for the second mesh, as in
    // effect_aruma_mario_hold_draw
    const short second_mesh = 0x6f;
    short meshes[6] = {0x6e, second_mesh, 0x70, 0x71, 0x72, 0x73};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    matrix_load_base();
    matrix_rotate_x_radians_scaled_apart(-EFFECT_ARUMA_X_TURN);
    matrix_rotate_z_radians_inline(-EFFECT_ARUMA_Z_TURN);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix turned_negative;
    matrix_current_get(&turned_negative);
    matrix_load_base();
    matrix_rotate_x_radians_inline(EFFECT_ARUMA_X_TURN);
    matrix_rotate_z_radians_by_element(EFFECT_ARUMA_Z_TURN);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix turned_positive;
    matrix_current_get(&turned_positive);
    __declspec(align(16)) Matrix matrix;
    // @hack spelling: one node for all, as in effect_aruma_mario_hold_draw
    ModelNode *node;

    // @hack redundant: a pair's matrix made again for its second mesh, as in
    // effect_aruma_mario_hold_draw
    node = model_node_find_inline(effect->model, meshes[0]);
    if (node) {
        matrix_load(&turned_negative);
        Vector *scale = &effect->aruma_mario_hold.first_pair_scale;
        matrix_scale_by(&scale->x);
        matrix_current_get(&matrix);
        float alpha = scale->w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[0], &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, second_mesh);
    if (node) {
        matrix_load(&turned_negative);
        Vector *scale = &effect->aruma_mario_hold.first_pair_scale;
        matrix_scale_by(&scale->x);
        matrix_current_get(&matrix);
        float alpha = scale->w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, second_mesh, &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, meshes[2]);
    if (node) {
        matrix_load(&turned_positive);
        matrix_scale_by(&effect->aruma_mario_hold.second_pair_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->aruma_mario_hold.second_pair_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[2], &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, meshes[3]);
    if (node) {
        matrix_load(&turned_positive);
        matrix_scale_by(&effect->aruma_mario_hold.second_pair_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->aruma_mario_hold.second_pair_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[3], &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, meshes[4]);
    if (node) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_move(&effect->position.x);
        matrix_scale_by(&effect->aruma_mario_hold.facing_pair_scale.x);
        matrix_current_get(&matrix);
        float alpha = effect->aruma_mario_hold.facing_pair_scale.w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[4], &matrix, alpha);
    }
    node = model_node_find_inline(effect->model, meshes[5]);
    if (node) {
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_move(&effect->position.x);
        Vector *scale = &effect->aruma_mario_hold.facing_pair_scale;
        matrix_scale_by(&scale->x);
        matrix_current_get(&matrix);
        float alpha = scale->w;
        Model *model = effect->model;
        PassStates *states = node->states;
        mesh_queue_unculled(model, states, meshes[5], &matrix, alpha);
    }
}

// mesh 0x62 faces the camera. meshes 0x5c through 0x61 rotate with part 0. the
// top three mesh IDs flicker independently while the other four keep the update
// alpha
void effect_aruma_long_glow_draw(Effect *effect)
{
    short meshes[4] = {0x5c, 0x5d, 0x5e, 0x5f};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        if (ModelNode *node =
                model_node_find_inline(effect->model, meshes[i])) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    float alpha = effect->aruma_glow.glow_alpha;
    matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             effect->unit->matrices[UNIT_OWN_MATRICES].m);
    matrix_rotate_y_radians_compound(HALF_TURN_RADIANS);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    __declspec(align(16)) Matrix matrix;
    float flicker = effect_aruma_flicker(effect, alpha);
    float scale = effect->aruma_glow.glow_scale.x;
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_move(&effect->position.x);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x62, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    // @hack redundant: the matrix made again for each mesh that shares it
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x60, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x61, &matrix, flicker);
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[0])) {
        float node_scale = effect->aruma_glow.fixed_scale;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[0], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[1])) {
        float node_scale = effect->aruma_glow.fixed_scale;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[1], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[2])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[2], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[3])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[3], &matrix,
                            alpha);
    }
}

// effect_aruma_long_glow_draw with a CHAR_S_ARU's meshes
void effect_aruma_s_aru_long_glow_draw(Effect *effect)
{
    short meshes[4] = {0x60, 0x61, 0x62, 0x63};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        if (ModelNode *node =
                model_node_find_inline(effect->model, meshes[i])) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    float alpha = effect->aruma_glow.glow_alpha;
    matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             effect->unit->matrices[UNIT_OWN_MATRICES].m);
    matrix_rotate_y_radians_compound(HALF_TURN_RADIANS);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    __declspec(align(16)) Matrix matrix;
    float flicker = effect_aruma_flicker(effect, alpha);
    // @hack spelling: here and below, the scale read again for each mesh that
    // flickers, as in effect_aruma_long_glow_draw
    float scale = effect->aruma_glow.glow_scale.x;
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_move(&effect->position.x);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x66, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    // @hack redundant: here and below, the matrix made again for each mesh that
    // shares it, as there
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x64, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x65, &matrix, flicker);
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[0])) {
        float node_scale = effect->aruma_glow.fixed_scale;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[0], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[1])) {
        float node_scale = effect->aruma_glow.fixed_scale;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[1], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[2])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[2], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[3])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[3], &matrix,
                            alpha);
    }
}

// mesh 0x69 faces the camera. meshes 0x63 through 0x68 rotate with part 14.
// meshes 0x66 through 0x69 flicker. the other three keep the update alpha
void effect_aruma_short_glow_draw(Effect *effect)
{
    short meshes[3] = {0x63, 0x64, 0x65};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        if (ModelNode *node =
                model_node_find_inline(effect->model, meshes[i])) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    float alpha = effect->aruma_glow.glow_alpha;
    matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             effect->unit->matrices[UNIT_OWN_MATRICES + 14].m);
    matrix_rotate_y_radians_compound(HALF_TURN_RADIANS);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    __declspec(align(16)) Matrix matrix;
    float flicker = effect_aruma_flicker(effect, alpha);
    // @hack spelling: here and below, the scale read again for each mesh that
    // flickers, as in effect_aruma_long_glow_draw
    float scale = effect->aruma_glow.glow_scale.x;
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_move(&effect->position.x);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x69, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    // @hack redundant: here and below, the matrix made again for each mesh that
    // shares it, as there
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x66, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x67, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x68, &matrix, flicker);
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[0])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[0], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[1])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[1], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[2])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[2], &matrix,
                            alpha);
    }
}

// effect_aruma_short_glow_draw with a CHAR_S_ARU's meshes. the update places
// them by part 0, and they still turn with part 14
void effect_aruma_s_aru_short_glow_draw(Effect *effect)
{
    short meshes[3] = {0x67, 0x68, 0x69};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        if (ModelNode *node =
                model_node_find_inline(effect->model, meshes[i])) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward_camera;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    float alpha = effect->aruma_glow.glow_alpha;
    matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             effect->unit->matrices[UNIT_OWN_MATRICES + 14].m);
    matrix_rotate_y_radians_compound(HALF_TURN_RADIANS);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    __declspec(align(16)) Matrix matrix;
    float flicker = effect_aruma_flicker(effect, alpha);
    // @hack spelling: here and below, the scale read again for each mesh that
    // flickers, as in effect_aruma_long_glow_draw
    float scale = effect->aruma_glow.glow_scale.x;
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_move(&effect->position.x);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x6d, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    // @hack redundant: here and below, the matrix made again for each mesh that
    // shares it, as there
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x6a, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x6b, &matrix, flicker);
    flicker = effect_aruma_flicker(effect, alpha);
    scale = effect->aruma_glow.glow_scale.x;
    matrix_load(&turned);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x6c, &matrix, flicker);
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[0])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[0], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[1])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[1], &matrix,
                            alpha);
    }
    if (ModelNode *node = model_node_find_inline(effect->model, meshes[2])) {
        float node_scale = effect->aruma_glow.glow_scale.x;
        matrix_load(&turned);
        matrix_scale(node_scale, node_scale, node_scale);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, node->states, meshes[2], &matrix,
                            alpha);
    }
}
