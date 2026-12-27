// STG_RM_TMB02 spawns three kinds of wisps at the first point.
// STG_TOMB_14 adds regular and slow wisps at the second

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "map/frame.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"

// spawn positions in map coordinates and the spread around each one
#define FIRST_X (-46.16F)
#define FIRST_Y (-128.0F)
#define FIRST_Z 36.15F
#define FIRST_SPREAD_Y 6.0F
#define SECOND_X (-3.4F)
#define SECOND_Y (-154.22F)
#define SECOND_Z 19.91F
#define SECOND_SPREAD 3.0F

// add a random wait to each lifetime. regular and slow wisps appear while
// frames_left is positive and below WISP_COUNT or SLOW_WISP_COUNT. the
// second spawn point uses the corresponding SECOND_ limits
#define WISP_COUNT 60
#define WISP_WAIT 100
#define SLOW_WISP_COUNT 90
#define SLOW_WISP_WAIT 200
#define SECOND_WISP_COUNT 35
#define SECOND_WISP_WAIT 30
#define SECOND_SLOW_WISP_COUNT 50
#define SECOND_SLOW_WISP_WAIT 60

#define WISP_ALPHA 0.7F
#define FADE_FRAMES 20
// an alpha just below 1 makes node_mesh_queue sort back to front
#define SORTED_ALPHA 0.99999F

// what velocity.y loses each frame, and what size and trail_size gain
#define WISP_FALL 0.005F
#define WISP_GROWTH 0.03F
#define TRAIL_GROWTH 0.05F
#define SLOW_WISP_FALL 0.001F
#define LARGE_WISP_FALL 0.003F

// large wisps rotate as they drift
struct LargeWisp {
    Vector position;
    Vector velocity; // per frame
    int turn_x; // angles (math/angle.h)
    int turn_y;
    float unk_28; // 1. nothing reads it
    float pad_2c;
    float alpha;
    // the wisp appears when frames_left drops below this threshold
    unsigned char moves_below;
    unsigned char frames_left;
    char pad_36[0xa];
};

void large_wisp_start(LargeWisp *wisp, int index);

// return a random float from -0.5 to just below 0.5
static inline float random_centred(void)
{
    return random_fraction() - 0.5F;
}

static inline void drift_wisp_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    m[12] = (m[4] * y + m[8] * z) + m[0] * x + m[12];
    m[13] = (m[5] * y + m[1] * x) + m[9] * z + m[13];
    m[14] = (m[6] * y + m[2] * x) + m[10] * z + m[14];
}

static inline void drift_slow_large_translate(float x, float y, float z)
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

static inline void large_wisp_rows_rotate(Matrix *matrix, int row, int other,
                                          int angle)
{
    float sine, cosine;
    sin_cos_single(ANGLE_RADIANS(angle), &sine, &cosine);
    float x = matrix->m[row + 0];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row + 0] = x * cosine + matrix->m[other + 0] * sine;
    matrix->m[row + 1] = y * cosine + matrix->m[other + 1] * sine;
    matrix->m[row + 2] = z * cosine + matrix->m[other + 2] * sine;
    float other_x = matrix->m[other + 0] * cosine;
    matrix->m[other + 0] = other_x + x * (-sine);
    float other_y = matrix->m[other + 1] * cosine;
    matrix->m[other + 1] = other_y + y * (-sine);
    float other_z = matrix->m[other + 2] * cosine;
    matrix->m[other + 2] = other_z + z * (-sine);
}

static inline void second_wisp_translate(float x, float y, float z)
{
    float a, b;
    a = matrix_current.m[0] * x;
    b = matrix_current.m[4] * y;
    float sum0 = b + matrix_current.m[8] * z;
    matrix_current.m[12] = sum0 + a + matrix_current.m[12];
    a = matrix_current.m[1] * x;
    b = matrix_current.m[5] * y;
    float sum1 = b + matrix_current.m[9] * z;
    matrix_current.m[13] = sum1 + a + matrix_current.m[13];
    a = matrix_current.m[2] * x;
    b = matrix_current.m[6] * y;
    float sum2 = b + matrix_current.m[10] * z;
    matrix_current.m[14] = sum2 + a + matrix_current.m[14];
}

static inline void second_slow_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    float a, c;
    a = m[0] * x;
    c = m[8] * z;
    m[12] = (a + m[4] * y) + c + m[12];
    a = m[1] * x;
    c = m[9] * z;
    m[13] = (a + m[5] * y) + c + m[13];
    a = m[2] * x;
    c = m[10] * z;
    m[14] = (a + m[6] * y) + c + m[14];
}

static inline void second_trail_back_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    float p, t;
    p = m[0] * x;
    t = m[4] * y;
    m[12] = (t + m[8] * z) + p + m[12];
    p = m[1] * x;
    t = m[5] * y;
    m[13] = (t + p) + m[9] * z + m[13];
    p = m[2] * x;
    t = m[6] * y;
    m[14] = (t + p) + m[10] * z + m[14];
}

static inline void second_trail_translate(float x, float y, float z,
                                          float first_row_x)
{
    float *m = matrix_current.m;
    float a0 = m[0] * first_row_x;
    float b0 = m[4] * y;
    float c0 = m[8] * z;
    m[12] = (b0 + c0) + a0 + m[12];
    float a1 = m[1] * x;
    float b1 = m[5] * y;
    float c1 = m[9] * z;
    m[13] = (b1 + c1) + a1 + m[13];
    float a2 = m[2] * x;
    float b2 = m[6] * y;
    float c2 = m[10] * z;
    m[14] = (b2 + c2) + a2 + m[14];
}

static inline void second_place_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    float a0 = m[0] * x;
    float b0 = m[4] * y;
    float sum0 = b0 + m[8] * z;
    m[12] = sum0 + a0 + m[12];
    float a1 = m[1] * x;
    float b1 = m[5] * y;
    float sum1 = b1 + m[9] * z;
    m[13] = sum1 + a1 + m[13];
    float a2 = m[2] * x;
    float b2 = m[6] * y;
    float sum2 = b2 + m[10] * z;
    m[14] = sum2 + a2 + m[14];
}

static inline void second_slow_scale(float x, float y, float z)
{
    float *m = &matrix_current.m[4];
    for (int i = 0; i < 3; i++, m++) {
        m[-4] *= x;
        m[0] *= y;
        m[4] *= z;
    }
}

// positions of meshes 0x45 and 0x46. w is the yaw in degrees
Vector tomb_wisp_second_place = {
#include "stage/set/tomb_wisps_drift/tomb_wisp_second_place.inc"
};

Vector tomb_wisp_second_scale = {
#include "stage/set/tomb_wisps_drift/tomb_wisp_second_scale.inc"
};

LargeWisp tomb_large_wisps[TOMB_LARGE_WISPS];

void tomb_wisps_drift_start(void)
{
    int i;
    Wisp *wisp;
    for (wisp = tomb_wisps, i = TOMB_WISPS; i; i--, wisp++) {
        wisp_start(wisp);
    }
    for (wisp = tomb_slow_wisps, i = TOMB_SLOW_WISPS; i; i--, wisp++) {
        slow_wisp_start(wisp);
    }
    LargeWisp *large;
    for (large = tomb_large_wisps, i = 0; i < TOMB_LARGE_WISPS; large++, i++) {
        large_wisp_start(large, i);
    }
}

void wisp_start(Wisp *wisp)
{
    wisp->position.x = random_fraction() - 0.5F + FIRST_X;
    wisp->position.y = (random_fraction() - 0.5F) * FIRST_SPREAD_Y + FIRST_Y;
    wisp->position.z = random_fraction() - 0.5F + FIRST_Z;
    wisp->size = random_fraction() + 1.0F;
    wisp->trail_size = random_fraction() + 1.0F;
    wisp->velocity.x = -0.042F - (random_fraction() - 0.5F) * 0.01F;
    wisp->velocity.y = -0.06F;
    wisp->velocity.z = (random_fraction() - 0.5F) * 0.03F + 0.138F;
    wisp->alpha = SORTED_ALPHA;
    wisp->least_frames_left = WISP_COUNT;
    wisp->frames_left = rand() % WISP_WAIT + WISP_COUNT;
    wisp->position.x += wisp->velocity.x;
    wisp->position.y += wisp->velocity.y;
    wisp->position.z += wisp->velocity.z;
}

#define SLOW_WISP_SPEED 0.3F

void slow_wisp_start(Wisp *wisp)
{
    wisp->position.x = random_fraction() - 0.5F + FIRST_X;
    wisp->position.y = (random_fraction() - 0.5F) * FIRST_SPREAD_Y + FIRST_Y;
    wisp->position.z = random_fraction() - 0.5F + FIRST_Z;
    wisp->size = 0.5F;
    wisp->velocity.x = -0.07F * SLOW_WISP_SPEED;
    wisp->velocity.y = -0.1F * SLOW_WISP_SPEED;
    wisp->velocity.z = 0.23F * SLOW_WISP_SPEED;
    wisp->alpha = WISP_ALPHA;
    wisp->least_frames_left = SLOW_WISP_COUNT;
    // @bug arithmetic: frames_left is a byte, so a wait of 166 or more wraps.
    // the wisp skips its wait and has at most 33 frames left
    wisp->frames_left = rand() % SLOW_WISP_WAIT + SLOW_WISP_COUNT;
    wisp->position.x += wisp->velocity.x;
    wisp->position.y += wisp->velocity.y;
    wisp->position.z += wisp->velocity.z;
}

// stagger the first LARGE_AT_POINT wisps at the spawn point. start the rest
// together at random offsets
#define LARGE_AT_POINT 5
#define LARGE_STAGGER 15
#define LARGE_COUNT 90
#define LARGE_FIRST_COUNT (LARGE_COUNT + (LARGE_AT_POINT - 1) * LARGE_STAGGER)

void large_wisp_start(LargeWisp *wisp, int index)
{
    wisp->unk_28 = 1.0F;
    wisp->velocity.x = -0.042F - (random_fraction() - 0.5F) * 0.03F;
    wisp->velocity.y = -0.02F;
    wisp->velocity.z = (random_fraction() - 0.5F) * 0.09F + 0.138F;
    wisp->turn_x = 0;
    wisp->turn_y = 0;
    wisp->alpha = SORTED_ALPHA;
    // @hack spelling: the two branches store moves_below in different orders
    if (index < LARGE_AT_POINT) {
        wisp->position.x = FIRST_X;
        wisp->position.y = FIRST_Y;
        wisp->position.z = FIRST_Z;
        wisp->moves_below = LARGE_FIRST_COUNT - index * LARGE_STAGGER;
        wisp->frames_left = LARGE_FIRST_COUNT;
    } else {
        wisp->moves_below = LARGE_COUNT;
        wisp->position.x = random_around(FIRST_X, 1.0F);
        wisp->position.y = random_around(FIRST_Y, FIRST_SPREAD_Y);
        wisp->position.z = random_around(FIRST_Z, 1.0F);
        wisp->frames_left = LARGE_COUNT;
    }
    // @hack redundant: unk_28 set to 1 again
    wisp->unk_28 = 1.0F;
    wisp->position.x += wisp->velocity.x;
    wisp->position.y += wisp->velocity.y;
    wisp->position.z += wisp->velocity.z;
}

// the scene_clock that starts all three kinds
#define DRIFT_START (RM_TOMB_02_FALL_LAST + 1)
#define LARGE_TURN_X_STEP 0x200
#define LARGE_TURN_Y_STEP 0x300
// switch wisps, trails and slow wisps to their late meshes over these
// scene_clock intervals. start at the highest index in each group
#define MESH_CHANGE_FIRST 145
#define MESH_CHANGE_LAST 205
#define LATE_WISP_MESH 0xe
#define LATE_TRAIL_MESH 0xf
#define LATE_SLOW_MESH 0x10

void tomb_wisps_drift_draw(Stage *stage)
{
    Wisp *wisp;
    LargeWisp *large;
    float alpha;
    unsigned char count;
    ModelNode *node;
    int remaining;
    int i;
    if (scene_clock == DRIFT_START) {
        tomb_wisps_drift_start();
    }
    if (!world_paused) {
        wisp = tomb_wisps;
        for (remaining = TOMB_WISPS; remaining; remaining--, wisp++) {
            count = wisp->frames_left;
            if (count) {
                if (count < WISP_COUNT) {
                    wisp->position.x += wisp->velocity.x;
                    wisp->position.y += wisp->velocity.y;
                    wisp->position.z += wisp->velocity.z;
                    if (count > FADE_FRAMES) {
                        wisp->alpha = WISP_ALPHA;
                    } else {
                        // @bug arithmetic: the divisor counts the frames before
                        // the fade. alpha jumps from 0.7 to 0.35 on the first
                        // fade frame, or to 0.2 for slow wisps
                        wisp->alpha =
                            (float)count /
                            (float)(wisp->least_frames_left - FADE_FRAMES) *
                            WISP_ALPHA;
                    }
                    wisp->velocity.y -= WISP_FALL;
                    wisp->size += WISP_GROWTH;
                    wisp->trail_size += TRAIL_GROWTH;
                }
                wisp->frames_left = count - 1;
            } else {
                wisp_start(wisp);
            }
        }
        wisp = tomb_slow_wisps;
        for (remaining = TOMB_SLOW_WISPS; remaining; remaining--, wisp++) {
            count = wisp->frames_left;
            if (count) {
                if (count < SLOW_WISP_COUNT) {
                    wisp->position.x += wisp->velocity.x;
                    wisp->position.y += wisp->velocity.y;
                    wisp->position.z += wisp->velocity.z;
                    if (count > FADE_FRAMES) {
                        alpha = WISP_ALPHA;
                    } else {
                        alpha = (float)count /
                                (float)(wisp->least_frames_left - FADE_FRAMES) *
                                WISP_ALPHA;
                    }
                    wisp->alpha = alpha;
                    wisp->velocity.y -= SLOW_WISP_FALL;
                }
                wisp->frames_left = count - 1;
            } else {
                slow_wisp_start(wisp);
            }
        }
        large = tomb_large_wisps;
        for (remaining = TOMB_LARGE_WISPS; remaining; remaining--, large++) {
            count = large->frames_left;
            if (count && count < large->moves_below) {
                large->position.x += large->velocity.x;
                float height = large->position.y;
                large->position.y = height + large->velocity.y;
                large->position.z += large->velocity.z;
                large->velocity.y -= LARGE_WISP_FALL;
                large->turn_x += LARGE_TURN_X_STEP;
                large->turn_y += LARGE_TURN_Y_STEP;
            }
            // zero wraps to 255. the scene ends before the wisp can reappear
            large->frames_left = count - 1;
        }
    }
    // fraction of each group still using the first mesh
    //
    // @hack spelling: clamp before testing MESH_CHANGE_FIRST
    float kept = ((float)MESH_CHANGE_LAST - scene_clock) *
                 (1.0F / (MESH_CHANGE_LAST - MESH_CHANGE_FIRST));
    if (kept < 0.0F) {
        kept = 0.0F;
    }
    if (scene_clock < MESH_CHANGE_FIRST) {
        kept = 1.0F;
    }
    matrix_stack_push();
    wisp = tomb_wisps;
    for (i = 0; i < TOMB_WISPS; wisp++, i++) {
        if (!wisp->frames_left || wisp->frames_left >= WISP_COUNT) {
            continue;
        }
        node = tomb_wisp_nodes[i];
        // @bug memory: node_slot_change removes node from the model, but the
        // draw goes on to write it and queue it. the trails and the slow wisps
        // below do the same
        if (node->mesh_index == RM_TOMB_02_WISP_MESH &&
            i >= float_to_int(kept * TOMB_WISPS)) {
            node_slot_change(stage->model, &tomb_wisp_nodes[i], LATE_WISP_MESH);
        }
        matrix_load(&map_frames[map_frame_current].to_world);
        drift_wisp_translate(wisp->position.x, wisp->position.y,
                             wisp->position.z);
        {
            float sine, cosine;
            sin_cos_single(ANGLE_RADIANS(camera.angle_y), &sine, &cosine);
            matrix_rows_rotate_by_element(&matrix_current, MATRIX_ROW_Z,
                                          MATRIX_ROW_X, sine, cosine);
        }
        // align the node with its velocity in the xy plane
        matrix_rotate_z_radians(-atan(wisp->velocity.x / wisp->velocity.y));
        matrix_scale(wisp->size, wisp->size, 1.0F);
        // @bug memory: a full matrix_pool leaves node->matrix null here and
        // below. node_mesh_queue dereferences it
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        node = tomb_wisp_trail_nodes[i];
        if (node->mesh_index == RM_TOMB_02_TRAIL_MESH &&
            i >= float_to_int(kept * TOMB_WISPS)) {
            node_slot_change(stage->model, &tomb_wisp_trail_nodes[i],
                             LATE_TRAIL_MESH);
        }
        // draw the trail at the previous position
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate(&wisp->position.x);
        matrix_translate_xyz(-wisp->velocity.x, -wisp->velocity.y,
                             -wisp->velocity.z);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(wisp->trail_size, wisp->trail_size, 1.0F);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    matrix_stack_push();
    wisp = tomb_slow_wisps;
    for (i = 0; i < TOMB_SLOW_WISPS; wisp++, i++) {
        if (!wisp->frames_left || wisp->frames_left >= SLOW_WISP_COUNT) {
            continue;
        }
        node = tomb_slow_wisp_nodes[i];
        if (node->mesh_index == RM_TOMB_02_SLOW_MESH &&
            i >= float_to_int(kept * TOMB_SLOW_WISPS)) {
            node_slot_change(stage->model, &tomb_slow_wisp_nodes[i],
                             LATE_SLOW_MESH);
        }
        matrix_load(&map_frames[map_frame_current].to_world);
        drift_slow_large_translate(wisp->position.x, wisp->position.y,
                                   wisp->position.z);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(wisp->size, wisp->size, 1.0F);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    matrix_stack_push();
    large = tomb_large_wisps;
    for (int i = 0; i < TOMB_LARGE_WISPS; i++, large++) {
        if (!large->frames_left || large->frames_left >= large->moves_below) {
            continue;
        }
        node = tomb_large_wisp_nodes[i];
        matrix_load(&map_frames[map_frame_current].to_world);
        drift_slow_large_translate(large->position.x, large->position.y,
                                   large->position.z);
        large_wisp_rows_rotate(&matrix_current, MATRIX_ROW_Y, MATRIX_ROW_Z,
                               large->turn_x);
        matrix_rotate_y(large->turn_y);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = large->alpha;
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

// direction and speed at the second spawn point
#define SECOND_WAY_X (-0.25F)
#define SECOND_WAY_Y (-0.2F)
#define SECOND_WAY_Z (-0.2F)
#define SECOND_WISP_SPEED 0.3F
#define SECOND_SLOW_WISP_SPEED 0.25F

void wisp_start_second(Wisp *wisp)
{
    wisp->position.x = random_around(SECOND_X, SECOND_SPREAD);
    wisp->position.y = random_around(SECOND_Y, SECOND_SPREAD);
    wisp->position.z = random_around(SECOND_Z, SECOND_SPREAD);
    wisp->size = random_fraction() + 2.0F;
    wisp->trail_size = random_fraction() + 2.0F;
    wisp->velocity.x = SECOND_WAY_X * SECOND_WISP_SPEED;
    wisp->velocity.y = SECOND_WAY_Y * SECOND_WISP_SPEED;
    wisp->velocity.z = SECOND_WAY_Z * SECOND_WISP_SPEED;
    wisp->alpha = 0.8F;
    wisp->least_frames_left = SECOND_WISP_COUNT;
    wisp->frames_left = rand() % SECOND_WISP_WAIT + SECOND_WISP_COUNT;
    wisp->position.x += wisp->velocity.x;
    wisp->position.y += wisp->velocity.y;
    wisp->position.z += wisp->velocity.z;
}

void slow_wisp_start_second(Wisp *wisp)
{
    wisp->position.x = random_centred() * SECOND_SPREAD + SECOND_X;
    wisp->position.y = random_centred() * SECOND_SPREAD + SECOND_Y;
    wisp->position.z = random_centred() * SECOND_SPREAD + SECOND_Z;
    wisp->size = 1.5F;
    wisp->velocity.x = SECOND_WAY_X * SECOND_SLOW_WISP_SPEED;
    wisp->velocity.y = SECOND_WAY_Y * SECOND_SLOW_WISP_SPEED;
    wisp->velocity.z = SECOND_WAY_Z * SECOND_SLOW_WISP_SPEED;
    wisp->alpha = 0.5F;
    wisp->least_frames_left = SECOND_SLOW_WISP_COUNT;
    wisp->frames_left = rand() % SECOND_SLOW_WISP_WAIT + SECOND_SLOW_WISP_COUNT;
    wisp->position.x += wisp->velocity.x;
    wisp->position.y += wisp->velocity.y;
    wisp->position.z += wisp->velocity.z;
}

// underwater, queue only the far parts in DRAW_MIDDLE. randomize draw order
// starting at WATER_ORDER_LEAST
#define WATER_ORDER_LEAST 50
#define WATER_ORDERS 30

void tomb_wisps_second_draw(Stage *stage)
{
    Wisp *wisp;
    if (!world_paused) {
        wisp = tomb_wisps;
        for (int i = 0; i < TOMB_WISPS; i++, wisp++) {
            unsigned char count = wisp->frames_left;
            if (count) {
                if (count < SECOND_WISP_COUNT) {
                    wisp->position.x += wisp->velocity.x;
                    wisp->position.y += wisp->velocity.y;
                    wisp->position.z += wisp->velocity.z;
                    if (count > FADE_FRAMES) {
                        wisp->alpha = WISP_ALPHA;
                    } else {
                        // @bug arithmetic: the same divisor error changes alpha
                        // from 0.7 to 0.93 for regular wisps at the second
                        // point. for slow wisps it drops to 0.47
                        wisp->alpha =
                            ((((float)count / (float)(wisp->least_frames_left -
                                                      FADE_FRAMES)))) *
                            WISP_ALPHA;
                    }
                    wisp->velocity.y -= WISP_FALL;
                    wisp->size += WISP_GROWTH;
                    wisp->trail_size += TRAIL_GROWTH;
                }
                wisp->frames_left = count - 1;
            } else {
                wisp_start_second(wisp);
            }
        }
        wisp = tomb_slow_wisps;
        int i = TOMB_SLOW_WISPS;
        while (i) {
            unsigned char count = wisp->frames_left;
            if (count) {
                if (count < SECOND_SLOW_WISP_COUNT) {
                    wisp->position.x += wisp->velocity.x;
                    wisp->position.y += wisp->velocity.y;
                    wisp->position.z += wisp->velocity.z;
                    float alpha;
                    if (count > FADE_FRAMES) {
                        alpha = WISP_ALPHA;
                    } else {
                        alpha = (float)count /
                                (float)(wisp->least_frames_left - FADE_FRAMES) *
                                WISP_ALPHA;
                    }
                    wisp->alpha = alpha;
                    wisp->velocity.y -= SLOW_WISP_FALL;
                }
                wisp->frames_left = count - 1;
            } else {
                slow_wisp_start_second(wisp);
            }
            i--;
            wisp++;
        }
    }
    int i;
    ModelNode *node;
    int camera_volume_kind = volumes_kind_at(&camera.position.x, 0, 0, 0, 0);
    matrix_stack_push();
    wisp = tomb_wisps;
    for (i = 0; i < TOMB_WISPS; i++, wisp++) {
        bool shown = wisp->frames_left && wisp->frames_left < SECOND_WISP_COUNT;
        if (!shown) {
            continue;
        }
        node = tomb_wisp_nodes[i];
        matrix_load(&map_frames[map_frame_current].to_world);
        second_wisp_translate(wisp->position.x, wisp->position.y,
                              wisp->position.z);
        {
            float sine, cosine;
            sin_cos_single(ANGLE_RADIANS(camera.angle_y), &sine, &cosine);
            matrix_rows_rotate_by_element(&matrix_current, MATRIX_ROW_Z,
                                          MATRIX_ROW_X, sine, cosine);
        }
        matrix_scale(wisp->size, wisp->size, 1.0F);
        // @bug memory: a full matrix_pool leaves node->matrix null here and
        // below. both node_mesh_queue and node_far_parts_draw_queued
        // dereference it
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        if (camera_volume_kind != VOLUME_WATER) {
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        } else {
            DrawItem item = {(DrawArgument)node,
                             DRAW_CALLBACK(node_far_parts_draw_queued)};
            item.key.order = rand() % WATER_ORDERS + WATER_ORDER_LEAST;
            draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
        }
        node = tomb_wisp_trail_nodes[i];
        matrix_load(&map_frames[map_frame_current].to_world);
        float z = wisp->position.z;
        float y = wisp->position.y;
        float x = wisp->position.x;
        second_trail_translate(x, y, z, wisp->position.x);
        second_trail_back_translate(-wisp->velocity.x, -wisp->velocity.y,
                                    -wisp->velocity.z);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(wisp->trail_size, wisp->trail_size, 1.0F);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        if (camera_volume_kind != VOLUME_WATER) {
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        } else {
            DrawItem item = {(DrawArgument)node,
                             DRAW_CALLBACK(node_far_parts_draw_queued)};
            item.key.order = rand() % WATER_ORDERS + WATER_ORDER_LEAST;
            draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
        }
    }
    matrix_stack_pop();
    matrix_stack_push();
    wisp = tomb_slow_wisps;
    for (i = 0; i < TOMB_SLOW_WISPS; i++, wisp++) {
        if (!wisp->frames_left || wisp->frames_left >= SECOND_SLOW_WISP_COUNT) {
            continue;
        }
        node = tomb_slow_wisp_nodes[i];
        matrix_load(&map_frames[map_frame_current].to_world);
        second_slow_translate(wisp->position.x, wisp->position.y,
                              wisp->position.z);
        {
            float sine, cosine;
            sin_cos_single(ANGLE_RADIANS(camera.angle_y), &sine, &cosine);
            matrix_rows_rotate_by_element(&matrix_current, MATRIX_ROW_Z,
                                          MATRIX_ROW_X, sine, cosine);
        }
        matrix_rotate_x(-camera.angle_x);
        second_slow_scale(wisp->size, wisp->size, 1.0F);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        if (camera_volume_kind != VOLUME_WATER) {
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        } else {
            DrawItem item = {(DrawArgument)node,
                             DRAW_CALLBACK(node_far_parts_draw_queued)};
            item.key.order = rand() % WATER_ORDERS + WATER_ORDER_LEAST;
            draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
        }
    }
    matrix_stack_pop();
    matrix_stack_push();
    // @hack redundant: reads of values that nothing uses
    (void)matrix_current.m[0];
    (void)matrix_current.m[12];
    (void)matrix_current.m[13];
    (void)matrix_current.m[14];
    (void)camera.position.x;
    (void)tomb_wisp_second_place.x;
    (void)tomb_wisp_second_place.w;
    const Vector *place = &tomb_wisp_second_place;
    node = tomb_wisps_mesh_45_node;
    matrix_load(&map_frames[map_frame_current].to_world);
    second_place_translate(place->x, place->y, place->z);
    matrix_rotate_y(angle_from_degrees(place->w));
    matrix_scale(tomb_wisp_second_scale.x, tomb_wisp_second_scale.y,
                 tomb_wisp_second_scale.z);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node->states = NULL;
    if (node->shown && node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
    if (camera_volume_kind != VOLUME_WATER) {
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    } else {
        DrawItem item = {(DrawArgument)node,
                         DRAW_CALLBACK(node_far_parts_draw_queued)};
        item.key.order = rand() % WATER_ORDERS + WATER_ORDER_LEAST;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
    }
    node = tomb_wisps_mesh_46_node;
    matrix_load(&map_frames[map_frame_current].to_world);
    second_place_translate(place->x, place->y, place->z);
    matrix_rotate_y(angle_from_degrees(place->w));
    matrix_scale(tomb_wisp_second_scale.x, tomb_wisp_second_scale.y,
                 tomb_wisp_second_scale.z);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node->states = NULL;
    if (node->shown && node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
    if (camera_volume_kind != VOLUME_WATER) {
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    } else {
        DrawItem item = {(DrawArgument)node,
                         DRAW_CALLBACK(node_far_parts_draw_queued)};
        item.key.order = rand() % WATER_ORDERS + WATER_ORDER_LEAST;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
    }
    matrix_stack_pop();
}
