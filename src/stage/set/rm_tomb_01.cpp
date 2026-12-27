// falling wisps in two sets for STG_RM_TMB01. as the second set starts, four
// nodes grow where the wisps fall from

#include <math.h>
#include "camera/view.h"
#include "game/play.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"

static inline void wisp_place_queue(Model *model, ModelNode *node)
{
    if (node->shown && node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
    node_mesh_queue(model, node, DRAW_GROUP_FRAME);
}
static inline void matrix_translate_xyz_yz_held(float x, float y, float z)
{
    float *m = matrix_current.m;
    float b, c;
    b = m[4] * y;
    c = m[8] * z;
    m[12] = (b + c) + m[0] * x + m[12];
    b = m[5] * y;
    c = m[9] * z;
    m[13] = (b + m[1] * x) + c + m[13];
    b = m[6] * y;
    c = m[10] * z;
    m[14] = (b + m[2] * x) + c + m[14];
}
static inline void matrix_translate_xyz_y_held(float x, float y, float z)
{
    float *m = matrix_current.m;
    float b;
    m[12] = (m[0] * x + m[4] * y) + m[8] * z + m[12];
    b = m[5] * y;
    m[13] = (b + m[1] * x) + m[9] * z + m[13];
    b = m[6] * y;
    m[14] = (b + m[2] * x) + m[10] * z + m[14];
}
static inline void matrix_rows_rotate_parenthesized(Matrix *matrix, int row,
                                                    int other, float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + x * c;
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + (y * c);
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + (z * c);
    matrix->m[other] = ((-s) * x) + (matrix->m[other] * c);
    matrix->m[other + 1] = ((-s) * y) + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = ((-s) * z) + (matrix->m[other + 2] * c);
}
static inline void matrix_rotate_y_radians_parenthesized(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    matrix_rows_rotate_parenthesized(&matrix_current, MATRIX_ROW_Z,
                                     MATRIX_ROW_X, s, c);
}
static inline void matrix_rotate_y_degrees_parenthesized(float degrees)
{
    (void)matrix_current.m[0];
    float radians = degrees * TURN_RADIANS;
    radians = ((FLOAT_QUOTIENT(radians, TURN_DEGREES)));
    matrix_rotate_y_radians_parenthesized(radians);
}
static inline void matrix_rows_rotate_other_parenthesized(Matrix *matrix,
                                                          int row, int other,
                                                          float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + x * c;
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + y * c;
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + z * c;
    matrix->m[other] = ((-s) * x) + (matrix->m[other] * c);
    matrix->m[other + 1] = ((-s) * y) + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = ((-s) * z) + (matrix->m[other + 2] * c);
}
static inline void matrix_rotate_y_radians_other_parenthesized(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    matrix_rows_rotate_other_parenthesized(&matrix_current, MATRIX_ROW_Z,
                                           MATRIX_ROW_X, s, c);
}
static inline void matrix_rows_rotate_back_held(Matrix *matrix, int row,
                                                int other, float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = matrix->m[other] * s + x * c;
    matrix->m[row + 1] = matrix->m[other + 1] * s + y * c;
    matrix->m[row + 2] = matrix->m[other + 2] * s + z * c;
    float back_x = (-s) * x;
    matrix->m[other] = back_x + matrix->m[other] * c;
    float back_y = (-s) * y;
    matrix->m[other + 1] = back_y + matrix->m[other + 1] * c;
    float back_z = (-s) * z;
    matrix->m[other + 2] = back_z + matrix->m[other + 2] * c;
}
static inline void matrix_rotate_z_back_held(int angle)
{
    float s, c;
    float &sine = s;
    float radians = ANGLE_RADIANS(angle);
    c = cosf(radians);
    sine = sinf(radians);
    matrix_rows_rotate_back_held(&matrix_current, MATRIX_ROW_X, MATRIX_ROW_Y,
                                 sine, c);
}
// @hack spelling: double parentheses in a helper used in place of
// radians_from_degrees
static inline float radians_from_degrees_parenthesized(float degrees)
{
    float radians = degrees * TURN_RADIANS;
    radians = ((FLOAT_QUOTIENT(radians, TURN_DEGREES)));
    return radians;
}

// initial frames for each set. wisps move once more at zero before the count
// wraps to WISP_RESTING
#define FIRST_FRAMES 20
#define SECOND_FRAMES 40
#define FADE_FRAMES 20
#define WISPS_ALPHA 0.1F
#define FIRST_GROWTH 0.01F // the size a wisp gains a frame
#define SECOND_GROWTH 0.008F
// the scene_clock at which each place's pair of nodes starts to grow. they grow
// steadily in height, and by its square root in width and depth
#define FIRST_PLACE_GROWS 660
#define SECOND_PLACE_GROWS 680
#define PLACE_GROW_STEPS 40
#define SECOND_DRAWN 100
// first index using a slow wisp node in each set. the second set's nodes
// follow the first set's nodes
#define FIRST_SLOW_FROM 24
#define SECOND_SLOW_FROM 90
#define FIRST_SLOW_WISPS (RM_TOMB_01_FIRST_WISPS - FIRST_SLOW_FROM)
#define SECOND_TRAIL_NODE 45 // the second set's first trail node

void rm_tomb_01_wisps_draw(Stage *stage)
{
    Model *model = stage->model;
    unsigned int clock = scene_clock;
    // the scene_clock at which each wave of each set starts
    unsigned short first_starts[4] = {620, 637, 642, 650};
    unsigned short second_starts[2] = {FIRST_PLACE_GROWS, SECOND_PLACE_GROWS};
    struct {
        Vector first;
        Vector second;
    } scales;
    if (clock < FIRST_PLACE_GROWS) {
        scales.first.x = scales.first.y = scales.first.z = 0.0F;
    } else if (clock < FIRST_PLACE_GROWS + PLACE_GROW_STEPS) {
        float gone = clock - (float)FIRST_PLACE_GROWS;
        scales.first.y = FLOAT_QUOTIENT(gone, PLACE_GROW_STEPS);
        scales.first.x = scales.first.z =
            sqrtf(FLOAT_QUOTIENT(gone, PLACE_GROW_STEPS));
    } else {
        scales.first.x = scales.first.y = scales.first.z = 1.0F;
    }
    if (clock < SECOND_PLACE_GROWS) {
        scales.second.x = scales.second.y = scales.second.z = 0.0F;
    } else if (clock < SECOND_PLACE_GROWS + PLACE_GROW_STEPS) {
        float gone = clock - (float)SECOND_PLACE_GROWS;
        scales.second.y = FLOAT_QUOTIENT(gone, PLACE_GROW_STEPS);
        scales.second.x = scales.second.z =
            sqrtf(FLOAT_QUOTIENT(gone, PLACE_GROW_STEPS));
    } else {
        scales.second.x = scales.second.y = scales.second.z = 1.0F;
    }
    Wisp *wisp;
    unsigned int i;
    if (!world_paused) {
        wisp = tomb_wisps;
        for (i = 0; i < RM_TOMB_01_FIRST_WISPS; wisp++, i++) {
            if (clock == first_starts[i & 3]) {
                wisp->frames_left = FIRST_FRAMES;
            }
            if (wisp->frames_left == WISP_RESTING) {
                continue;
            }
            wisp->position.x += wisp->velocity.x;
            wisp->position.y += wisp->velocity.y;
            wisp->position.z += wisp->velocity.z;
            wisp->alpha =
                (FLOAT_QUOTIENT(wisp->frames_left, (float)FIRST_FRAMES)) *
                WISPS_ALPHA;
            wisp->frames_left--;
            wisp->size += FIRST_GROWTH;
            wisp->frames++;
        }
        for (i = 0; i < RM_TOMB_01_SECOND_WISPS; wisp++, i++) {
            if (clock == second_starts[i & 1]) {
                wisp->frames_left = SECOND_FRAMES;
            }
            if (wisp->frames_left == WISP_RESTING) {
                continue;
            }
            wisp->position.x += wisp->velocity.x;
            wisp->position.y += wisp->velocity.y;
            wisp->position.z += wisp->velocity.z;
            float alpha;
            if (wisp->frames_left > FADE_FRAMES) {
                alpha = WISPS_ALPHA;
            } else {
                alpha = ((((FLOAT_QUOTIENT(wisp->frames_left,
                                           (float)FADE_FRAMES))))) *
                        WISPS_ALPHA;
            }
            wisp->frames_left--;
            wisp->alpha = alpha;
            wisp->size += SECOND_GROWTH;
            wisp->frames++;
        }
    }
    matrix_stack_push();
    ModelNode *node = rm_tomb_01_place_nodes[0];
    matrix_load(&map_frames[map_frame_current].to_world);
    matrix_translate(&rm_tomb_01_wisp_places[0].x);
    matrix_rotate_y_radians(
        radians_from_degrees_parenthesized(rm_tomb_01_wisp_places[0].w));
    matrix_scale_by(&scales.first.x);
    // @bug memory: when matrix_pool runs out, node_mesh_queue reads through a
    // null matrix here and below
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node->states = NULL;
    wisp_place_queue(model, node);
    node = rm_tomb_01_place_nodes[1];
    rm_tomb_01_place_nodes[1]->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node->states = NULL;
    wisp_place_queue(model, node);
    node = rm_tomb_01_place_nodes[2];
    matrix_load(&map_frames[map_frame_current].to_world);
    matrix_translate(&rm_tomb_01_wisp_places[1].x);
    matrix_rotate_y_radians_other_parenthesized(
        radians_from_degrees_parenthesized(rm_tomb_01_wisp_places[1].w));
    matrix_scale_by(&scales.second.x);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node->states = NULL;
    wisp_place_queue(model, node);
    node = rm_tomb_01_place_nodes[3];
    rm_tomb_01_place_nodes[3]->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node->states = NULL;
    wisp_place_queue(model, node);
    // even wisps fall from the first place and odd ones from the second
    wisp = tomb_wisps;
    for (i = 0; i < RM_TOMB_01_FIRST_WISPS; wisp++, i++) {
        if (wisp->frames_left == WISP_RESTING) {
            continue;
        }
        if (i < FIRST_SLOW_FROM) {
            node = tomb_wisp_trail_nodes[i];
        } else {
            node = tomb_slow_wisp_nodes[i - FIRST_SLOW_FROM];
        }
        matrix_copy_inline(&matrix_current,
                           &map_frames[map_frame_current].to_world);
        matrix_translate_xyz_yz_held(rm_tomb_01_wisp_places[i & 1].x,
                                     rm_tomb_01_wisp_places[i & 1].y,
                                     rm_tomb_01_wisp_places[i & 1].z);
        float degrees = rm_tomb_01_wisp_places[i & 1].w;
        matrix_rotate_y_degrees(degrees);
        matrix_translate(&wisp->position.x);
        matrix_rotate_y(camera.angle_y -
                        angle_from_degrees(rm_tomb_01_wisp_places[i & 1].w));
        matrix_rotate_z(wisp->frames * WISP_ROLL_STEP);
        matrix_scale(wisp->size, wisp->size, 1.0F);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        node->states = NULL;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
    // in the second set only the first SECOND_DRAWN wisps draw. all still move
    for (i = 0; i < SECOND_DRAWN; wisp++, i++) {
        if (wisp->frames_left == WISP_RESTING) {
            continue;
        }
        if (i < STRAIGHT_WISPS) {
            node = tomb_wisp_nodes[i];
        } else if (i < SECOND_SLOW_FROM) {
            node =
                tomb_wisp_trail_nodes[i + (SECOND_TRAIL_NODE - STRAIGHT_WISPS)];
        } else {
            node =
                tomb_slow_wisp_nodes[i - (SECOND_SLOW_FROM - FIRST_SLOW_WISPS)];
        }
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz_y_held(rm_tomb_01_wisp_places[i & 1].x,
                                    rm_tomb_01_wisp_places[i & 1].y,
                                    rm_tomb_01_wisp_places[i & 1].z);
        const float *place = &rm_tomb_01_wisp_places[i & 1].w;
        if (i < STRAIGHT_WISPS) {
            float degrees = *place;
            matrix_rotate_y_degrees(degrees);
            matrix_translate(&wisp->position.x);
            matrix_rotate_y(camera.angle_y - angle_from_degrees(*place));
        } else {
            float degrees = *place;
            matrix_rotate_y_degrees_parenthesized(degrees);
            matrix_translate(&wisp->position.x);
            matrix_rotate_y(camera.angle_y - angle_from_degrees(*place));
            matrix_rotate_z_back_held(wisp->frames * WISP_ROLL_STEP);
            matrix_scale(wisp->size, wisp->size, 1.0F);
        }
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        node->states = NULL;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}
